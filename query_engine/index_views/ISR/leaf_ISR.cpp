#include "leaf_ISR.h"
#include "base_types.h"

/*
##########################################################
|                       EndDocISR                        |
##########################################################
*/

uint32_t EndDocISR::getCurrentDocumentLength() {
    const auto prev = posting_list.getPrev();
    if (!prev.has_value()) {
        // if no prev, this must be the first doc
        assert(posting_list.getCurrent()->getDocNum() == 0);
        assert(posting_list.getCurrent()->getStartLocation() ==
               posting_list.getCurrent()->getEndLocation());
        return posting_list.getCurrent()->getStartLocation();
    }
    const WordPosition curr_doc_end_pos = posting_list.getCurrent()->getStartLocation();
    // prev doc end + 1 is starting of curr_doc
    const WordPosition curr_doc_start_pos = prev.value().getStartLocation() + 1;
    assert(prev.value().getDocNum() == posting_list.getCurrent()->getDocNum() - 1);
    return curr_doc_end_pos - curr_doc_start_pos;
}

WordPosition EndDocISR::getDocumentStart() {
    const auto prev = posting_list.getPrev();
    return prev.has_value() ? prev.value().getStartLocation() + 1 : 0;
}