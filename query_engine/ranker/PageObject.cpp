#include "PageObject.h"
#include "index_views.h"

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
    2.) Number of spans near the top -> determined by whether we are in the top k% of the page, where k is a tuning parameter
    3.) Number of spans that are in order, BUT NOT EXACT PHRASES
    4.) use distance_score for spans that are not in order?
    5.) Factor of contribution based on whether title, body, or anchor text

    */

    // TODO: Add decoration for the title words, anchor text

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

IndexedLinkView PageObject::get_link_data() const {
    return index->getLinksView().getUrl(doc_id);
}