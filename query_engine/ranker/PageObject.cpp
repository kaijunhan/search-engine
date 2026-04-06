#include "PageObject.h"
#include "index_views.h"
#include <cmath>

long bin_search(const Self::vector<uint32_t> &container, uint32_t target, bool look_before) {
    long left = 0, right = container.size() - 1;
    long mid;
    while (left <= right) {
        mid = (left + right) >> 1;
        if (container[mid] < target) {
            left = mid + 1;
        } else if (container[mid] > target) {
            right = mid - 1;
        } else {
            return mid;
        }
    }

    return look_before ? right : left;
}

/*
D: document
Q: query
f: q's term frequency in document D
|D|: length of document D in words
avgdl: average document length
k = [1.2, 2.0] (tuning parameter)
b = [0.75] (tuning parameter)

score(D, Q) = for each term q in Q:
    IDF(q) * (f * (k + 1) / f + k * (1 - b + b * (|D| / avgdl))))

 */
float PageObject::calculate_BM25_score(const Self::string &query) const {
    float score = 0.0f;
    Self::vector<Self::string> terms = query.split(' ');
    DictionaryView dict = index->getDictionaryView();

    uint32_t total_num_docs = index->getLinksView().getNumUrls();
    float avgdl = dict.getNumUniqueTokens() / (float)total_num_docs;
    uint32_t doc_len = doc_end - doc_start;


    for (auto &term : terms) {
        std::optional<WordISR> isr = dict.openISR(term.data());
        if (!isr.has_value()) {
            continue;
        }
        uint32_t num_docs_with_term = isr->getNumOccurrences();
        float IDF = std::log(total_num_docs / num_docs_with_term);

        uint32_t term_freq_in_D = 0;
        const WordView *view = isr->seek(doc_start);
        while (view != nullptr && view->getStartLocation() < doc_end) {
            ++term_freq_in_D;
            view = isr->next();
        }
        score += IDF * ((term_freq_in_D * (k+1)) /
                         (term_freq_in_D + k * (1-b + (b * (doc_len / avgdl)))));
    }

    return score;
}

uint32_t PageObject::calculate_dynamic_score(const Self::string &query) const {

    /*
    When calculating distance, it will be normalized off of the length of
    the page.
    So the upper bound for the distance metric is
    (num_non_rarest_words_in_doc - 1) * (doc_end - doc_start) because this would mean that all
    the words apart from the rarest word are the largest distance they can be
    from the rarest word.

    VERY OBVIOUSLY
    num_non_rarest_words_in_doc is the number of non-rarest words that are present in the doc
    This number can be calculated by checking how many vectors in occurrence_map are of size 0

    Heuristics to use:
    1.) Exact phrases
    2.) Number of spans near the top -> determined by whether we are in the top k% of the page,
    where k is a tuning parameter
    3.) Number of spans that are in order, BUT NOT EXACT PHRASES
    4.) use distance_score for spans that are not in order?
    5.) Factor of contribution based on whether
    title, body, or anchor text

    */

    // TODO: Add decoration for the title words, anchor text

    uint32_t num_exact_phrases = 0;
    uint32_t num_inorder_spans = 0;
    uint64_t distance_score = 0;

    Self::vector<Self::string> words = query.split(' ');
    Self::vector<Self::vector<WordPosition>> posting_lists(words.size(),
                                                           Self::vector<WordPosition>());
    uint64_t num_non_rarest_words_in_doc = words.size() - 1; // Subtract 1 for rarest word

    size_t rarest_index = UINT64_MAX;
    size_t rarest_count = UINT64_MAX;

    // Create representation of posting lists in the query
    for (size_t i = 0; i < words.size(); ++i) {

        auto isr_result = index->getDictionaryView().openISR(words[i].data());
        if (isr_result.has_value()) {

            WordISR word_isr = isr_result.value();
            const WordView *view = word_isr.seek(doc_start);
            while (view->getStartLocation() < doc_end) {
                posting_lists[i].pushBack(view->getStartLocation());
                view = word_isr.next();
            }

            if (0 < posting_lists[i].size() && posting_lists[i].size() < rarest_count) {
                rarest_count = posting_lists[i].size();
                rarest_index = i;
            }

        } else {
            num_non_rarest_words_in_doc--;
        }
    }

    uint32_t word_in_exact_phrase = 0;
    uint32_t word_in_order_match = 0;

    // Calculate distance for each span involving the rarest word
    for (size_t i = 0; i < posting_lists[rarest_index].size(); ++i) {
        word_in_exact_phrase = 0;
        word_in_order_match = 0;
        for (size_t j = 0; j < posting_lists.size(); ++j) {

            if (j == rarest_index || !posting_lists[j].size()) {
                continue;
            }

            WordPosition target_word = posting_lists[rarest_index][i];
            WordPosition closest_word;
            long found_idx = bin_search(posting_lists[j], target_word, j < rarest_index);
            /*
            found_idx can be 3 values:
            Case 1: 0 <= found_idx < .size()
                This means we were able to find a word in either exact/relative ordering
            Case 2: found_idx = -1
                This means that we tried finding a word that was before the rarest word in 
                relative ordering but were unable to
            Case 3: found_idx = .size()
                This means that we tried finding a word that was after the rarest word in 
                relative ordering but were unable to
            */

            if(0 <= found_idx && found_idx < posting_lists[j].size()) {
                
                closest_word = posting_lists[j][found_idx];

                if ((j < rarest_index && rarest_index - j == target_word - closest_word) ||
                    (j > rarest_index && j - rarest_index == closest_word - target_word)) {
                    word_in_exact_phrase++;
                } else if ((j < rarest_index && closest_word < target_word) ||
                           (j > rarest_index && closest_word > target_word)) {
                    word_in_order_match++;
                }
            } else {
                closest_word = found_idx == -1 ? posting_lists[j][0] : posting_lists[j].back();
                distance_score +=
                    std::max(closest_word, target_word) - std::min(closest_word, target_word);
            }
        }

        if (word_in_exact_phrase == num_non_rarest_words_in_doc) {
            num_exact_phrases++;
        } else if (word_in_order_match == num_non_rarest_words_in_doc) {
            num_inorder_spans++;
        }
    }

    // Calculate total dynamic score using distance
    /*
    dynamic_score will be calculated as follows:
    The base calculation will be the normalization of the distance_score.
    UPPER_BOUND will be the absolute greatest value that distance_score can be.

    Then once distance_score is normalized, it will be further penalized based on
    how many words in the query were matched to the document
    */
    uint64_t UPPER_BOUND = num_non_rarest_words_in_doc * (doc_end - doc_start);
    return (DISTANCE_SCORE_WEIGHT * ((UPPER_BOUND - distance_score) / (float)UPPER_BOUND) + 
            EXACT_PHRASE_WEIGHT * num_exact_phrases +
            IN_ORDER_WEIGHT * num_inorder_spans) *
           ((num_non_rarest_words_in_doc + 1) / (float)words.size());
}

uint32_t PageObject::calculate_static_score() const {
    const StaticRankingData static_data = *get_link_data().data;
    // TODO: Add static scoring from IndexedLink object
    return 0;
}

uint32_t PageObject::calculate_score(const Self::string &query) const {
    // // TODO: Can make this a linear combination
    // return calculate_static_score() + calculate_dynamic_score(query);

    // For now just return static score for testing
    return calculate_static_score();
}

IndexedLinkView PageObject::get_link_data() const { return index->getLinksView().getUrl(doc_id); }