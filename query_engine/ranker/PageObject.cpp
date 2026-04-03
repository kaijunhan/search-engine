#include "PageObject.h"
#include "index_views.h"
#include <cmath>

size_t bin_search(const Self::vector<WordPosition> &container, WordPosition target) {
    size_t left = 0, right = container.size() - 1;
    size_t mid;
    while (left < right - 1) {
        mid = (left + right) >> 1;
        if (container[mid] > target) {
            left = mid + 1;
        } else if (container[mid] < target) {
            right = mid - 1;
        } else {
            return container[mid];
        }
    }

    // Calculating difference but cannot do direct subtraction because of integer overflow
    if (std::max(container[left], target) - std::min(container[left], target) <
        std::max(container[right], target) - std::min(container[right], target)) {
        return container[left];
    }
    return container[right];
}


/*
BM25 computes a relevance score between a query q and a document d using three main components: 
Term Frequency (TF), Inverse Document Frequency (IDF) and Document Length Normalization

IDF = std::log(total number of documents / number of documents containing term)
term_freq_in_D = term frequency of the term in document D
doc_len = length of document D in words
avgdl = average doc length

k = [1.2, 2.0] (tuning parameter)
b = [0.75] (tuning parameter)

score = for each query word: IDF * [(term_freq_in_D * (k+1)) / 
                                   (term_freq_in_D + k * (1-b + b * (doc_len / avgdl)))]
*/
float PageObject::calculate_BM25_score(const Self::string &query) const {
    float score = 0.0f;
    Self::vector<Self::string> terms = query.split(' ');
    DictionaryView dict = index->getDictionaryView();

    uint32_t total_num_docs = index->getLinksView().getNumUrls();
    float avgdl = dict.getNumTokens() / (float)total_num_docs; // FIXME: over counting tokens 
    uint32_t doc_len = doc_end - doc_start;


    for (auto &term : terms) {
        auto isr = dict.openISR(term.data());
        if (!isr.has_value()) {
            continue;
        }
        uint32_t term_freq_in_D = 0;
        const WordView *view = isr->seek(doc_start);
        while (view != nullptr && view->getStartLocation() < doc_end) {
            ++term_freq_in_D;
            view = isr->next();
        }
        uint32_t num_docs_with_term = isr->getNumOccurrences();
        float IDF = std::log(total_num_docs / num_docs_with_term);
        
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

    */

    // TODO: Add decoration for the title words
    // TODO: Currently single-thread (obviously), multithread using a threadpool later

    uint64_t distance_score;

    Self::vector<Self::string> words = query.split(' ');
    Self::vector<WordPosition> occurrence_map(words.size(), 0);
    Self::vector<Self::vector<WordPosition>> posting_lists(words.size(),
                                                           Self::vector<WordPosition>());
    uint64_t num_non_rarest_words_in_doc = words.size() - 1; // Subtract 1 for rarest word

    // Create representation of posting lists in the query
    for (size_t i = 0; i < words.size(); ++i) {

        auto isr_result = index->getDictionaryView().openISR(words[i].data());
        if (isr_result.has_value()) {

            WordISR word_isr = isr_result.value();
            const WordView *view = word_isr.seek(doc_start);
            while (view->getStartLocation() < doc_end) {
                occurrence_map[i]++;
                posting_lists[i].pushBack(view->getStartLocation());
                view = word_isr.next();
            }
        }
    }

    // Find rarest word in query
    size_t rarest_index = UINT64_MAX;
    size_t rarest_count = UINT64_MAX;
    for (size_t i = 0; i < posting_lists.size(); ++i) {
        if (posting_lists[i].size() < rarest_count) {
            rarest_count = posting_lists[i].size();
            rarest_index = i;
        }
        if (!posting_lists[i].size()) {
            num_non_rarest_words_in_doc--;
        }
    }

    // Calculate distance for each span involving the rarest word
    for (size_t i = 0; i < posting_lists[rarest_index].size(); ++i) {
        for (size_t j = 0; j < posting_lists.size(); ++j) {

            if (j == rarest_index) {
                continue;
            }

            WordPosition target_word = posting_lists[rarest_index][i];
            WordPosition closest_word = bin_search(posting_lists[j], target_word);
            distance_score +=
                std::max(closest_word, target_word) - std::min(closest_word, target_word);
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
    return ((UPPER_BOUND - distance_score) / (float)UPPER_BOUND) *
           ((num_non_rarest_words_in_doc + 1) / (float)words.size());
}

// =====================
// TODO: ADJUST AS NEEDED 
// =====================
// TODO: should we add in precrawl_score here as well?
uint32_t PageObject::calculate_static_score() const {
    const StaticRankingData static_data = *get_link_data().data;

    uint8_t dist_from_seed = static_data.dist_from_seed;
    bool has_robots_file = static_data.has_robots_file;
    bool has_sitemap_file = static_data.has_sitemap_file;
    float HTML_to_words_ratio = static_data.HTML_to_words_ratio;
    float unique_to_total_words_ratio = static_data.unique_to_total_words_ratio;
    uint32_t num_incoming_links = static_data.num_incoming_links;

    // For each component cap each score between 0 and 1
    float dist_component = (MAX_DIST_ALLOWED - dist_from_seed) / MAX_DIST_ALLOWED; // lower dist_from_seed is better
    float robots_component  = has_robots_file  ? 1.0f : 0.0f;
    float sitemap_component = has_sitemap_file ? 1.0f : 0.0f;
    float html_ratio_component = 1.0f - std::min(HTML_to_words_ratio, 1.0f); // higher HTML to word ratio is worse?
    float unique_word_ratio_component = std::min(unique_to_total_words_ratio, 1.0f);
    float incoming_links_component = num_incoming_links / (num_incoming_links + 1.0f); // more incoming links is better

    float score = W_DIST_FROM_SEED * dist_component
                + W_HAS_ROBOTS_FILE * robots_component
                + W_HAS_SITEMAP_FILE * sitemap_component
                + W_HTML_TO_WORDS_RATIO * html_ratio_component
                + W_UNIQUE_TO_TOTAL_RATIO * unique_word_ratio_component
                + W_INCOMING_LINKS * incoming_links_component;

    return static_cast<uint32_t>(score);
}

uint32_t PageObject::calculate_score(const Self::string &query) const {
    // // TODO: Can make this a linear combination
    // return calculate_static_score() + calculate_dynamic_score(query);

    // For now just return static score for testing
    return calculate_static_score();
}

IndexedLinkView PageObject::get_link_data() const {
    return index->getLinksView().getUrl(doc_id);
}