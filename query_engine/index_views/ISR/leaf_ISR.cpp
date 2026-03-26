#include "leaf_ISR.h"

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

    // end doc posting list records delta (i.e. diff from prev end doc location to curr end doc
    // location). Since end doc itself takes 1 position, diff is 1 more than doc size
    return posting_list.getCurrent()->getStartLocation() - 1;
}
