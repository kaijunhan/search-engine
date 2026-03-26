#pragma once

#include "base_types.h"

/**
Leaf ISRs operate on PostingListView objects
*/
class LeafISR : public ISR {
  public:
    const WordView *getCurrent() const override { return posting_list.getCurrent(); }
    const WordView *next() override { return posting_list.next(); }
    const WordView *seek(WordPosition num) override { return posting_list.seek(num); }
    WordPosition getStartLocation() const override {
        return posting_list.getCurrent()->getStartLocation();
    }
    WordPosition getEndLocation() const override {
        return posting_list.getCurrent()->getEndLocation();
    }
    uint32_t getNumOccurrences() const { return posting_list.getHeaderInfo()->num_doc_occurrences; }

  protected:
    LeafISR(PostingListView &&plv) : posting_list(plv) {}
    PostingListView posting_list;
};

class WordISR : public LeafISR {
  public:
    WordISR(PostingListView &&plv) : LeafISR(std::move(plv)) {}
};

class EndDocISR : public LeafISR {
  public:
    EndDocISR(PostingListView &&plv) : LeafISR(std::move(plv)) {}
    uint32_t getCurrentDocumentLength();
    DocumentNumber getDocumentNumber() {return 0;} //TODO: get document id
    WordPosition getDocumentStart();
};