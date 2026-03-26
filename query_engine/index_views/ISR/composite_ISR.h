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
        : terms(std::move(terms_in)), startLocation(0), endLocation(0) {}
    ~CompositeISR() override = default;
    Self::vector<UniquePtr<ISR>> terms;
    WordPosition startLocation;
    WordPosition endLocation;
};

// An OrISR simply merge the streams. No need to pay attention to document boundaries
class OrISR : public CompositeISR {
  public:
    OrISR(Self::vector<UniquePtr<ISR>> &&terms_in)
        : CompositeISR(std::move(terms_in)), nearestTermIndex(0), valid(false) {}
    ~OrISR() override;
    const PostView *getCurrent() const override;
    const PostView *next() override;
    const PostView *seek(WordPosition num) override;
    // seek past all ISRS to the first occurence just past the end of the current doc
    // PostView *NextDocument() { return seek( DocumentEnd->GetEndLocation()+1); }

  private:
    size_t nearestTermIndex;
    bool valid;
};

class AndISR : public CompositeISR {
  public:
    AndISR(Self::vector<UniquePtr<ISR>> &&terms_in, EndDocISR &&end_doc_isr)
        : CompositeISR(std::move(terms_in)), documentEndISR(std::move(end_doc_isr)),
          nearestTermIndex(0), valid(false) {}
    ~AndISR() override;
    const PostView *getCurrent() const override;
    const PostView *next() override { return seek(startLocation + 1); }
    const PostView *seek(WordPosition num) override;

  private:
    EndDocISR documentEndISR;
    size_t nearestTermIndex;
    bool valid;
};

class ContainerISR : public CompositeISR {
  public:
    ContainerISR(UniquePtr<ISR> contained = UniquePtr<ISR>(),
                 UniquePtr<ISR> excluded = UniquePtr<ISR>())
        : Contained(std::move(contained)), Excluded(std::move(excluded)), count_contained(0),
          count_excluded(0) {}
    ~ContainerISR() override = default;
    const PostView *getCurrent() const override { return nullptr; }
    const PostView *next() override { return nullptr; }
    const PostView *seek(WordPosition num) override { return nullptr; }

  private:
    UniquePtr<ISR> Contained;
    UniquePtr<ISR> Excluded;
    uint32_t count_contained;
    uint32_t count_excluded;
};

class PhraseISR : public CompositeISR {
  public:
    PhraseISR(Self::vector<UniquePtr<ISR>> &&terms_in)
        : CompositeISR(std::move(terms_in)), currentPhraseView(0, 0), valid(false) {}
    ~PhraseISR() override;
    const PhraseView *getCurrent() const override;
    const PhraseView *next() override;
    const PhraseView *seek(WordPosition num) override;

  private:
    PhraseView currentPhraseView;
    bool valid;
};