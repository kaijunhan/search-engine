#include "leaf_ISR.h"
#include "base_types.h"

/*
##########################################################
|                       EndDocISR                        |
##########################################################
*/

uint32_t EndDocISR::getCurrentDocumentLength() {
    const WordView *current = getCurrent();
    if (current == nullptr) {
        return 0;
    }
    const auto *head = posting_list.getHeaderInfo();

    // NOTE: for end doc posting list, num_doc_occurrences == num_posts
    assert(head->num_doc_occurrences == head->num_posts);

    const auto prev_val = posting_list.getPrev(); // don't change the current
    const auto prev_doc_end = prev_val.has_value() ? prev_val.value() : WordView(0);
    // end doc posting list records delta (i.e. diff from prev end doc location to curr end doc
    // location)
    return posting_list.getCurrent()->getStartLocation() - prev_doc_end.getStartLocation();
}

WordPosition EndDocISR::getDocumentStart() {
    const auto prev_val = posting_list.getPrev();
    if (prev_val.has_value()) {
        return prev_val.value().getStartLocation() + 1;
    }
    return 0;
}