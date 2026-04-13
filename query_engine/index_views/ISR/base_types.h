#pragma once

#include "StringLib.h"
#include "VectorLib.h"
#include "types.h"
#include "utf8.h"
#include <cassert>
#include <cstdint>

//////// Return types for the various ISR classes /////////
struct PostView {
    virtual WordPosition getStartLocation() const = 0;
    virtual WordPosition getEndLocation() const = 0;
};

struct WordView : PostView {
    WordPosition getStartLocation() const override { return pos; }
    WordPosition getEndLocation() const override { return pos; }
    WordView(WordPosition n = 0) : pos(n) {}

    WordPosition pos;
};

struct AnchorWordView : WordView {
  public:
    AnchorWordView(WordPosition n = 0, uint8_t lc = 0) : WordView(n), log_count(lc) {}
    uint8_t getLogCount() const { return log_count; }

    uint8_t log_count;
};

struct PhraseView : PostView {
  public:
    WordPosition getStartLocation() const override { return pos_start; }
    WordPosition getEndLocation() const override { return pos_end; }
    PhraseView(uint32_t start, uint32_t end) : pos_start(start), pos_end(end) {}

    WordPosition pos_start;
    WordPosition pos_end;
};

struct DocEndView : PostView {
    WordPosition getStartLocation() const override { return pos; }
    WordPosition getEndLocation() const override { return pos; }
    DocumentNumber getDocNum() const { return doc_num; }

    DocEndView(WordPosition p = 0, DocumentNumber d = 0) : pos(p), doc_num(d) {}

    WordPosition pos;
    DocumentNumber doc_num;
};

// TODO: add a WordPosition for the regular dict's DocEnd
struct AnchorDocEndView : DocEndView {
  public:
    AnchorDocEndView(WordPosition p = 0, DocumentNumber d = 0) : DocEndView(p, d) {}
    WordPosition getCorrespondingDocEnd() const { return corresponding_doc_end; }
    WordPosition corresponding_doc_end;
};

// ISR for each token has to be able to report its current location and attributes, and needs a
// next() and seek() function. We also want a getStartNumber() and getEndNumber() function to
// know the range of word numbers that this ISR covers
class ISR {
  public:
    virtual const PostView *getCurrent() const = 0;
    virtual const PostView *next() = 0;
    virtual const PostView *seek(WordPosition num) = 0;
    virtual WordPosition getStartLocation() const = 0;
    virtual WordPosition getEndLocation() const = 0;
    virtual ~ISR() = default;
};
