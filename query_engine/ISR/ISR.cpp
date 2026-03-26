#include "ISR.h"
#include "GenericHashBlob.h"

unsigned EndDocISR::getDocumentLength() {
    WordView *current = getCurrent();
    if (!current) {
        return 0;
    }

    WordPosition current_end = current->getStartLocation();
    WordView *previous = seek(current_end);
    if (previous && previous->getStartLocation() == current_end) {
        previous = seek(current_end == 0 ? 0 : current_end - 1);
    }

    if (!previous) {
        return static_cast<unsigned>(current_end + 1);
    }

    return static_cast<unsigned>(current_end - previous->getStartLocation());
}

WordPosition EndDocISR::getDocumentStart() {
    // TODO
    return 0;
}

unsigned EndDocISR::getTitleLength() { return 0; }

unsigned EndDocISR::getUrlLength() { return 0; }

/*
##########################################################
|                       OrISR                            |
##########################################################
*/

// TODO: De-dupe
PostView *OrISR::seek(WordPosition num) {
    PostView *match = nullptr;
    for (size_t i = 0; i < terms.size(); ++i) {
        PostView *option = terms[i]->seek(num);
        if (option && (!match || option->getStartLocation() < match->getStartLocation())) {
            match = option;
            nearestTermIndex = i;
            valid = true;
            nearestStartLocation = option->getStartLocation();
            nearestEndLocation = option->getEndLocation();
        }
    }

    if (!match) {
        valid = false;
        nearestStartLocation = 0;
        nearestEndLocation = 0;
    }

    return match;
}

PostView *OrISR::next() {
    if (!valid) {
        return nullptr;
    }

    PostView *match = terms[nearestTermIndex]->next();
    if (match) {
        nearestStartLocation = match->getStartLocation();
        nearestEndLocation = match->getEndLocation();
        valid = true;
    } else {
        valid = false;
    }

    for (size_t i = 0; i < terms.size(); ++i) {
        if (i == nearestTermIndex) {
            continue;
        }

        PostView *option = terms[i]->getCurrent();
        if (option && (!match || option->getStartLocation() < match->getStartLocation())) {
            match = option;
            nearestTermIndex = i;
            valid = true;
            nearestStartLocation = option->getStartLocation();
            nearestEndLocation = option->getEndLocation();
        }
    }
    return match;
}

PostView *OrISR::getCurrent() const {
    if (!valid) {
        return nullptr;
    }
    return terms[nearestTermIndex]->getCurrent();
}

OrISR::~OrISR() {
    for (ISR *isr : terms) {
        delete isr;
    }
}

/*
##########################################################
|                       PhraseISR                        |
##########################################################
*/

PhraseView *PhraseISR::seek(WordPosition num) {
    if (!terms.size()) {
        valid = false;
        return nullptr;
    }

    for (size_t i = 0; i < terms.size(); ++i) {
        if (!(terms[i]->seek(num))) {
            // If any ISR reaches end, there is no match
            valid = false;
            return nullptr;
        }
    }
    // Guaranteed that all terms[i] and endISR are not nullptr here

    while (true) {
        size_t furthestIndex = 0;
        for (size_t i = 0; i < terms.size(); ++i) {
            if (terms[i]->getStartLocation() > terms[furthestIndex]->getStartLocation()) {
                furthestIndex = i;
            }
        }

        bool correctPhrase = true;
        for (size_t i = 0; i < terms.size(); ++i) {
            ssize_t expectedPos = (ssize_t)terms[furthestIndex]->getStartLocation() + (ssize_t)i -
                                  (ssize_t)furthestIndex;
            if (expectedPos < 0 || !(terms[i]->seek(expectedPos))) {
                // If any ISR reaches end, there is no match
                valid = false;
                return nullptr;
            }
            if ((ssize_t)terms[i]->getStartLocation() != expectedPos) {
                correctPhrase = false;
                break;
            }
        }

        if (correctPhrase) {
            valid = true;
            if (currentPhraseView) {
                delete currentPhraseView;
            }
            currentPhraseView =
                new PhraseView(terms[0]->getStartLocation(), terms.back()->getEndLocation());
            nearestStartLocation = terms[0]->getStartLocation();
            nearestEndLocation = terms.back()->getEndLocation();
            return currentPhraseView;
        } else {
            // Avoids infinite loop
            terms[furthestIndex]->seek(terms[furthestIndex]->getStartLocation() + 1);
        }
    }

    return nullptr;
}

PhraseView *PhraseISR::next() {
    if (!valid) {
        return nullptr;
    }
    return seek(nearestStartLocation + 1);
}

PhraseView *PhraseISR::getCurrent() const {
    if (!valid) {
        return nullptr;
    }
    return currentPhraseView;
}

PhraseISR::~PhraseISR() {
    for (ISR *isr : terms) {
        delete isr;
    }
    delete currentPhraseView;
}

/*
##########################################################
|                       AndISR                           |
##########################################################
*/

PostView *AndISR::seek(WordPosition num) {
    // 1. Seek all the ISRs to the first occurrence beginning at the target location
    Self::vector<PostView *> posts(terms.size());
    for (size_t i = 0; i < terms.size(); ++i) {
        posts[i] = terms[i]->seek(num);
        if (!posts[i]) {
            // If any ISR reaches the end, there is no match
            return nullptr;
        }
    }

    while (true) {
        // 2. Move the document end ISR to just past the furthest word, then calculate the document
        // begin location
        for (size_t i = 1; i < posts.size(); ++i) {
            if (posts[i]->getStartLocation() > farthestTerm) {
                farthestTerm = posts[i]->getStartLocation();
            }
        }
        PostView *docEndPost = documentEndISR->seek(farthestTerm + 1);
        if (!docEndPost)
            return nullptr;

        WordPosition docEnd = docEndPost->getStartLocation();
        WordPosition docBegin =
            docEnd -
            documentEndISR->getDocumentLength(); // Assuming GetDocumentLength() gives the length of
                                                 // the document in terms of word positions

        // 3. Seek all the other terms to past the document begin
        bool anyPastEnd = false;
        for (size_t i = 0; i < terms.size(); ++i) {
            if (posts[i]->getStartLocation() < docBegin) {
                posts[i] = terms[i]->seek(docBegin);
                if (!posts[i]) {
                    // If any ISR reaches the end, there is no match
                    return nullptr;
                }
            }
            // 4. If any term is past the document end, return to step 2
            if (posts[i]->getStartLocation() >= docEnd) {
                anyPastEnd = true;
            }
        }
        if (anyPastEnd)
            continue;

        return posts[0];
    }
}
// PostView* AndISR::seek(WordPosition num) {
//     if (!terms.size()){
//         valid = false;
//         return nullptr;
//     }
//     // 1. Seek all the ISRs to the first occurrence beginning at the target location
//     for (size_t i = 0; i < terms.size(); ++i) {
//         if (!terms[i]->seek(num)) {
//             // If any ISR reaches end, there is no match
//             valid = false;
//             return nullptr;
//         }
//     }

//     while (true) {
//         //2. Move the document end ISR to just past the furthest word, then calculate the
//         document begin location. WordPosition docBegin = documentEndISR->getStartLocation() + 1;
//         // document begin is one past the previous document end?
//         documentEndISR->seek(farthestTerm + 1);
//         WordPosition docEnd = documentEndISR->getStartLocation();

//         // 3. Seek all the other terms to past the document begin.
//         bool allAligned = true;
//         for (size_t i = 0; i < terms.size(); ++i) {
//             if (terms[i]->getStartLocation() < docBegin) {
//                 if (!terms[i]->seek(docBegin)) {
//                     // If any ISR reaches end, there is no match
//                     valid = false;
//                     return nullptr;
//                 }
//             }
//             // If any term is past the document end, return to step 2
//             if (terms[i]->getStartLocation() > docEnd) {
//                 allAligned = false;
//             }
//         }

//         if (allAligned) {
//             valid = true;
//             nearestTerm = docBegin;
//             farthestTerm = terms[0]->getEndLocation();
//             nearestTermIndex = 0;
//             return terms[0]->getCurrent();
//         }
//     }
// }

PostView *AndISR::getCurrent() const {
    if (!valid) {
        return nullptr;
    }
    return terms[nearestTermIndex]->getCurrent();
}

AndISR::~AndISR() {
    for (ISR *isr : terms) {
        delete isr;
    }
    delete documentEndISR;
}

/*
##########################################################
|                        WordISR                         |
##########################################################
*/

WordISR *DictionaryView::openISR(const char *token) const {
    PostingListView *view = PostingListView::readPostingList(token, *this);
    if (!view) {
        return nullptr;
    }

    return new WordISR(view);
}

EndDocISR *DictionaryView::openEndDocISR() const {
    const char endDocTok[1] = {static_cast<char>(TokenType::EndOfDoc)};
    PostingListView *view = PostingListView::readPostingList(endDocTok, *this);
    if (!view) {
        return nullptr;
    }
    return new EndDocISR(view);
}

// TODO: verify this
WordView *PostingListView::seek(WordPosition word_location) {
    uint32_t start_index = 0;
    uint32_t current_loc = 0;

    // Binary search to find the largest skip node with location <= target location
    size_t left = 0, right = header.num_skip_nodes;
    while (left < right) {
        size_t mid = left + (right - left) / 2;
        if (skip_nodes[mid].word_location <= word_location) {
            left = mid + 1;
        } else {
            right = mid;
        }
    }
    size_t idx = (left == 0) ? 0 : left - 1;
    start_index = skip_nodes[idx].offset / sizeof(uint32_t);
    current_loc = skip_nodes[idx].word_location;

    // From start_index add up deltas
    for (size_t i = start_index; i < header.num_posts; ++i) {
        if (current_loc >= word_location) {
            if (!word) {
                word = new WordView(current_loc);
            } else {
                word->updatePost(current_loc);
            }
            return word;
        }
        // This part is def wrong, TODO: fix
        current_loc += static_cast<uint32_t>(posts_start[i]);
    }

    delete word;
    word = nullptr;
    return nullptr;
}

size_t DictionaryView::getNumTokens() {
    if (!blob)
        return 0;
    // num_tokens is located 2 * sizeof(size_t) bytes before the blob
    const char *blob_start = reinterpret_cast<const char *>(blob);
    const size_t *num_tokens_ptr =
        reinterpret_cast<const size_t *>(blob_start - 2 * sizeof(size_t));
    return *num_tokens_ptr;
}

size_t DictionaryView::getNumUniqueTokens() {
    if (!blob)
        return 0;
    // num_tokens is located 1 * sizeof(size_t) bytes before the blob
    const char *blob_start = reinterpret_cast<const char *>(blob);
    const size_t *num_tokens_ptr =
        reinterpret_cast<const size_t *>(blob_start - 1 * sizeof(size_t));
    return *num_tokens_ptr;
}

size_t DictionaryView::getNumDocs() {
    if (!blob)
        return 0;
    // num_docs is located 3 * sizeof(size_t) bytes before the blob
    const char *blob_start = reinterpret_cast<const char *>(blob);
    const size_t *num_docs_ptr = reinterpret_cast<const size_t *>(blob_start - 3 * sizeof(size_t));
    return *num_docs_ptr;
}

PostingListView *PostingListView::readPostingList(const char *token, const DictionaryView &dict) {
    const Self::GenericHashBlob *blob = dict.getBlob();
    if (!blob)
        return nullptr;

    const Self::GenericSerialTuple *tuple = blob->Find(token);
    if (!tuple)
        return nullptr;

    const char *buffer = tuple->ValueDataPtr();

    // Initialize a WordPostingListView with zero-copy pointers
    PostingListView *view = new PostingListView();

    // Read Header
    std::memcpy(&view->header, buffer, sizeof(PostingList::DiskHeader));
    buffer += sizeof(PostingList::DiskHeader);

    // Points to SkipNodes
    if (view->header.num_skip_nodes > 0) {
        view->skip_nodes = reinterpret_cast<const PostingList::Index::SkipNode *>(buffer);
        buffer += view->header.num_skip_nodes * sizeof(PostingList::Index::SkipNode);
    }

    // Points to start of UTF-8 Posts
    // Posts follow the header and skip nodes immediately
    if (view->header.num_posts > 0) {
        view->posts_start = reinterpret_cast<const Utf8 *>(buffer);
    }

    return view;
}