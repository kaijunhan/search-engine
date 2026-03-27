#pragma once

#include "base_types.h"

/**
Leaf ISRs operate on PostingListType objects
*/
template <typename ViewType, typename PostingListType>
class LeafISR : public ISR {
  public:
    const ViewType *getCurrent() const override { return posting_list.getCurrent(); }
    const ViewType *next() override { return posting_list.next(); }
    const ViewType *seek(WordPosition num) override { return posting_list.seek(num); }
    WordPosition getStartLocation() const override {
        return posting_list.getCurrent()->getStartLocation();
    }
    WordPosition getEndLocation() const override {
        return posting_list.getCurrent()->getEndLocation();
    }

  protected:
    LeafISR(PostingListType &&plv) : posting_list(std::move(plv)) {}
    PostingListType posting_list;
};

class WordISR : public LeafISR<WordView, PostingListView> {
  public:
    WordISR(PostingListView &&plv) : LeafISR(std::move(plv)) {}
    uint32_t getNumOccurrences() const { return posting_list.getHeaderInfo()->num_doc_occurrences; }
};

class EndDocISR : public LeafISR<DocEndView, EndDocPostingListView> {
  public:
    EndDocISR(EndDocPostingListView &&plv) : LeafISR(std::move(plv)) {}

    uint32_t getCurrentDocumentLength();
    DocumentNumber getDocumentNumber() { return 0; } // TODO: get document id
    WordPosition getDocumentStart();
};