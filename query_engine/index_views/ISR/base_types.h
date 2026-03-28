#pragma once

#include "StringLib.h"
#include "VectorLib.h"
#include "types.h"
#include "utf8.h"
#include <cassert>
#include <cstdint>

//////// Return types for the various ISR classes /////////
class PostView {
  public:
    virtual WordPosition getStartLocation() const = 0;
    virtual WordPosition getEndLocation() const = 0;
};

class WordView : public PostView {
  public:
    WordPosition getStartLocation() const override { return pos; }
    WordPosition getEndLocation() const override { return pos; }
    WordView(WordPosition n) : pos(n) {}

  private:
    friend class WordISR;
    WordPosition pos;
};

class PhraseView : public PostView {
  public:
    WordPosition getStartLocation() const override { return pos_start; }
    WordPosition getEndLocation() const override { return pos_end; }
    PhraseView(uint32_t start, uint32_t end) : pos_start(start), pos_end(end) {}

  private:
    friend class PhraseISR;
    WordPosition pos_start;
    WordPosition pos_end;
};

class DocEndView : public PostView {
  public:
    WordPosition getStartLocation() const override { return pos; }
    WordPosition getEndLocation() const override { return pos; }
    DocumentNumber getDocNum() const { return doc_num; }

    // NOTE: we can use string_view here IFF we only support ASCII title chars
    // currently, HTMLParser keeps track of this and rejects NON-ASCII
    Self::vector<Self::string_view> getTitleWords() {
        Self::vector<Self::string_view> res;
        const Utf8 *curr = title_start;
        uint32_t size;
        while (curr < title_end) {
            size = ReadUtf8(&curr, title_end);
            res.emplaceBack(reinterpret_cast<const char *>(curr), size);
            curr += size;
        }
        return res;
    }

    DocEndView(WordPosition p, DocumentNumber d) : pos(p), doc_num(d) {}

  private:
    friend class DocEndISR;
    WordPosition pos;
    DocumentNumber doc_num;
    const Utf8 *title_start;
    const Utf8 *title_end;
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
