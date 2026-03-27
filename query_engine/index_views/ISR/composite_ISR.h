#pragma once

#include "VectorLib.h"
#include "base_types.h"
#include "leaf_ISR.h"
#include "smart_ptr.h"
#include "types.h"

using Self::UniquePtr;

/**
Composite ISRs operate on children ISRs
*/
class CompositeISR : public ISR {
  public:
    WordPosition getStartLocation() const override { return startLocation; }
    WordPosition getEndLocation() const override { return endLocation; }

  protected:
    CompositeISR() : startLocation(0), endLocation(0) {}
    CompositeISR(Self::vector<UniquePtr<ISR>> &&terms_in)
        : terms(std::move(terms_in)), startLocation(0), endLocation(0), nearestTermIndex(0), valid(false) {}
    ~CompositeISR() override = default;
    Self::vector<UniquePtr<ISR>> terms;
    WordPosition startLocation;
    WordPosition endLocation;
    size_t nearestTermIndex;
    bool valid;
};

// An OrISR simply merge the streams. No need to pay attention to document boundaries
class OrISR : public CompositeISR {
  public:
    OrISR(Self::vector<UniquePtr<ISR>> &&terms_in): CompositeISR(std::move(terms_in)) {}
    ~OrISR() override = default;
    const PostView *getCurrent() const override;
    const PostView *next() override;
    const PostView *seek(WordPosition num) override;
    // seek past all ISRS to the first occurence just past the end of the current doc
    // PostView *NextDocument() { return seek( DocumentEnd->GetEndLocation()+1); }
};

class ContainerISR : public CompositeISR {
  public:
    ContainerISR(Self::vector<UniquePtr<ISR>> &&contained,
                 EndDocISR &&end_doc_isr,
                 Self::vector<UniquePtr<ISR>> &&excluded = Self::vector<UniquePtr<ISR>>())
        : CompositeISR(std::move(contained)), excluded(std::move(excluded)), 
        documentEndISR(std::move(end_doc_isr)), count_contained(0), count_excluded(0) {}
    ~ContainerISR() override = default;
    const PostView *getCurrent() const override;
    const PostView *next() override;
    const PostView *seek(WordPosition num) override;

  private:
    Self::vector<UniquePtr<ISR>> excluded;
    EndDocISR documentEndISR;
    uint32_t count_contained;
    uint32_t count_excluded;
};

// AndISR is a special case of a ContainerISR with no excluded terms
class AndISR : public ContainerISR {
  public:
    AndISR(Self::vector<UniquePtr<ISR>> &&terms_in, EndDocISR &&end_doc_isr)
        : ContainerISR(std::move(terms_in), std::move(end_doc_isr)) {}
};

class PhraseISR : public CompositeISR {
  public:
    PhraseISR(Self::vector<UniquePtr<ISR>> &&terms_in)
        : CompositeISR(std::move(terms_in)), currentPhraseView(0, 0) {}
    ~PhraseISR() override = default;
    const PhraseView *getCurrent() const override;
    const PhraseView *next() override;
    const PhraseView *seek(WordPosition num) override;

  private:
    PhraseView currentPhraseView;
};