#include "PageObject.h"
#include "index_views.h"
#include "leaf_ISR.h"
#include "smart_ptr.h"
#include <cmath>

// Self::Mutex m;

PageObject::SpanFinder::SpanFinder(const Self::string &query, const PageObject* page, MatchType search_loc):
valid(false), words(query.split(' ')), rarest_index(UINT64_MAX), counts(words.size(), end - start), search_loc(search_loc),
start(search_loc == MatchType::ANCHOR ? page->anchor_doc_start : page->doc_start), 
end(search_loc == MatchType::ANCHOR ? page->anchor_doc_end : page->doc_end){
    if (words.empty() || words.size() == 1) {
        // Only use bm25 for one word queries
        return;
    }

    if (search_loc != MatchType::BODY){
        char c;
        switch (search_loc) {
            case MatchType::ANCHOR: {
                c = static_cast<char>(TokenType::AnchorText);
                break;
            }
            case MatchType::TITLE: {
                c = static_cast<char>(TokenType::Title);
                break;
            }
            case MatchType::URL: {
                c = static_cast<char>(TokenType::Url);
                break;
            }
            default: {
                c = '\0';
                break;
            }
        }
        for (Self::string& word : words){
            word.pushBack(c);
        }
    }

    isrs.reserve(words.size());

    const DictionaryViewWrapper* dict;
    if (search_loc == MatchType::ANCHOR){
        dict = &page->index->getAnchorView();
    } else {
        dict = &page->index->getDictionaryView();
    }
    start = search_loc == MatchType::ANCHOR ? page->anchor_doc_start : page->doc_start;
    end = search_loc == MatchType::ANCHOR ? page->anchor_doc_end : page->doc_end;

    size_t rarest_count = UINT64_MAX;

    for (ssize_t i = 0; i < words.size(); ++i) {
        if (auto isr_result = dict->openISR(words[i].data())) {
            isrs.emplaceBack(std::move(isr_result));
            if (!isrs[i]->seek(start) || isrs[i]->getStartLocation() >= end){
                // This is necessary because a matching doc may not contain everything in title, anchor, etc
                isrs[i] = Self::UniquePtr<WordISR>();
            } else {
                if (isrs[i]->getNumOccurrences() < rarest_count) {
                    rarest_count = isrs[i]->getNumOccurrences();
                    rarest_index = i;
                    valid = true; // Valid = contains at least one word in document
                } //
            }
        } else {
            // Ensure isrs is same size as words, and makes indices align
            isrs.emplaceBack(Self::UniquePtr<WordISR>());
        }
    }
}

bool PageObject::SpanFinder::find_spans(){
    if (!valid){
        return false;
    }

    Self::UniquePtr<WordISR>& rarest = isrs[rarest_index];

    do {
        WordPosition rarest_loc = rarest->getStartLocation();
        WordPosition furthest_in_span = rarest_loc; //position of first (position-wise) word in current span
        WordPosition nearest_in_span = rarest_loc; //position of last (position-wise) word in current span

        bool in_order = true;
        bool exact = true;
        size_t count = 0;

        WordPosition prev = 0;
        for (ssize_t i = 0; i < isrs.size(); ++i) {
            if (i == rarest_index) {
                if (rarest_loc < prev) {
                    in_order = false;
                }
                prev = rarest_loc;
                ++count;
                continue;
            }

            if (isrs[i] && repositionISR(i)) {
                WordPosition pos = isrs[i]->getStartLocation();
                if (pos < prev) {
                    in_order = false;
                }
                if ((ssize_t)pos != (ssize_t)rarest_loc + i - rarest_index) {
                    exact = false;
                }
                if (pos > furthest_in_span) {
                    furthest_in_span = pos;
                }
                if (pos < nearest_in_span) {
                    nearest_in_span = pos;
                }
                ++count;
                prev = pos;
            }
        }

        // We want to only look at spans containing at least 2 terms
        if (count >= 2){
            if (count <= MAX_SHORT){
                ++counts.span_count_short;
                counts.sum_distances_short += furthest_in_span - nearest_in_span;
            } else {
                ++counts.span_count_long;
                counts.sum_distances_long += furthest_in_span - nearest_in_span;
            }
            if (exact && count == isrs.size()) {
                ++counts.span_count_exact;
            }
            if (in_order && count == isrs.size()) {
                ++counts.span_count_inorder;
            }
            if (static_cast<float>(furthest_in_span - start) <= MIN_NEAR_TOP*static_cast<float>(end - start)){
                ++counts.span_count_neartop;
            }
        }
    } while (rarest->next() && rarest->getStartLocation() <= end);

    return true;
}

bool PageObject::SpanFinder::repositionISR(size_t idx){
    WordPosition rarest_pos = isrs[rarest_index]->getStartLocation();
    if (isrs[idx]->getStartLocation() > end){
        return false;
    }
    if (isrs[idx]->getStartLocation() >= rarest_pos){
        return true;
    }

    WordPosition before_pos;
    do {
        before_pos = isrs[idx]->getStartLocation();
    } while (isrs[idx]->next() && isrs[idx]->getStartLocation() < rarest_pos);
    
    if (isrs[idx]->getCurrent()){
        WordPosition after_pos = isrs[idx]->getStartLocation();
        // Instance after rarest is closer
        if (after_pos - rarest_pos <= rarest_pos - before_pos && after_pos <= end){
            return true;
        }

        // Instance before rarest is closer
        isrs[idx]->previous();
        assert(isrs[idx]->getCurrent() && isrs[idx]->getStartLocation() >= start);
        return true;
    }

    // ISR fell off the end, so we need move it back
    isrs[idx]->seek(before_pos);
    assert(isrs[idx]->getCurrent() && isrs[idx]->getStartLocation() >= start && isrs[idx]->getStartLocation() <= end);
    return true;

    // if (isrs[idx]->nearest(isrs[rarest_index]->getStartLocation())) {
    //     WordPosition pos = isrs[idx]->getStartLocation();
    //     if (start <= pos && pos <= end) {
    //         return true;
    //     }
    // }
    // return false;
}

PageObject::SpanCounts PageObject::SpanFinder::get_counts() const { return counts; }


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
BM25_k = [1.2, 2.0] (tuning parameter)
BM25_b = [0.75] (tuning parameter)

score(D, Q) = for each term q in Q:
    IDF(q) * (f * (k + 1) / f + k * (1 - b + b * (|D| / avgdl))))

 */
float PageObject::calculate_BM25_score(const Self::string &query) const {
    float score = 0.0f;
    Self::vector<Self::string> terms = query.split(' ');
    // if (terms.size() > 1){
    //     // Only use spans for long queries
    //     return 0;
    // }

    const DictionaryView& dict = index->getDictionaryView();
    uint32_t total_num_docs = index->getLinksView().getNumUrls();
    float avgdl = dict.getNumTokens() / (float)total_num_docs;
    uint32_t doc_len = doc_end - doc_start;

    for (auto &term : terms) {
        Self::UniquePtr<WordISR> isr = dict.openISR(term.data());
        if (!isr) {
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
        if (term_freq_in_D == 0) {
            continue;
        }
        score += IDF * ((term_freq_in_D * (BM25_k + 1)) /
                        (term_freq_in_D + BM25_k * (1 - BM25_b + (BM25_b * (doc_len / avgdl)))));
    }

    return score;
}

/*
Heuristics to use:
1.) Number of exact phrases
2.) Number of in-order (but not exact) matches
3.) Distance score for: short (few words in query) and long (more words in query) spans
4.) Number of spans near top of document

Each of the above (independently) for spans in body vs title vs anchor text
*/
float PageObject::calculate_span_score(const Self::string &query) const {
    SpanFinder body_spans(query, this, MatchType::BODY);
    body_spans.find_spans();
    float body_score = body_spans.get_counts().get_score();
    
    SpanFinder title_spans(query, this, MatchType::TITLE);
    title_spans.find_spans();
    float title_score = title_spans.get_counts().get_score();

    // Uncomment if we ever add url tokens to the index
    // SpanFinder url_spans(query, this, MatchType::URL);
    // url_spans.find_spans();
    // uint32_t url_score = url_spans.get_counts().get_score();
    float url_score = 0;
    
    float anchor_score = 0;
    if (match_type == MatchType::ANCHOR){
        // I set anchor_start_pos and anchor_stop_pos to both be 0 by default, so it is only safe to search anchor text if it is actually an anchor match
        SpanFinder anchor_spans(query, this, MatchType::ANCHOR);
        anchor_spans.find_spans();
        anchor_score = anchor_spans.get_counts().get_score();
    }

    return ANCHOR_SPAN_WEIGHT*anchor_score + TITLE_SPAN_WEIGHT*title_score + BODY_SPAN_WEIGHT*body_score + URL_SPAN_WEIGHT*url_score;
}

float PageObject::calculate_static_score() const { return static_cast<float>(get_link_data().score()); }

float PageObject::calculate_score(const Self::string &query) const {
    float static_score = calculate_static_score(); // ideal link = 1600 - 1800
    float bm25_score = calculate_BM25_score(query); // ranges from 0.2 - 2.5 -> make a bit bigger 
    float span_score = calculate_span_score(query); // ranges from 5 - 1200
    float score = static_score*STATIC_WEIGHT + bm25_score*BM25_WEIGHT + span_score*SPAN_WEIGHT;

    // Self::LockGuard g(m);
    // std::cerr << "SCORES: " << ' ' << static_score << ' ' << bm25_score << ' ' << span_score << ' ' << score << ' ' << get_link_data().link << std::endl;
    /*

    static ranking should have a somewhat decent score regarding how much content is on the page,
    how repetitive the content is, domain, num_incoming + link density.



    4 cases:
    dynamic ranking = span + bm25
    1.) high dynamic ranking, high static ranking -> ideal
    2.) high dynamic ranking, low static ranking -> kinda better than 3 because relevant to query
    3.) low dynamic ranking, high static ranking -> worse, because not relevant to query
    4.) low dynamic ranking, low static ranking -> garbage

    (SPAN_WEIGHT * log(span_score) + (BM25_WEIGHT * (bm25_score))^2 ) * (static_score)
    */


    return score;
}

IndexedLinkView PageObject::get_link_data() const { return index->getLinksView().getUrl(doc_id); }

LinksView::TitleAndDesc PageObject::get_title_and_description() const {
    return index->getLinksView().getTitleAndDescription(doc_id);
}

uint64_t PageObject::get_title_hash() const {
    return index->getLinksView().getSummaryHash(doc_id);
}