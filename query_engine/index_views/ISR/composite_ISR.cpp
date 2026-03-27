#include "composite_ISR.h"

/*
##########################################################
|                       OrISR                            |
##########################################################
*/

const PostView *OrISR::seek(WordPosition num) {
    const PostView *match = nullptr;
    for (size_t i = 0; i < terms.size(); ++i) {
        const PostView *option = terms[i]->seek(num);
        if (option && (!match || option->getStartLocation() < match->getStartLocation())) {
            match = option;
            nearestTermIndex = i;
            valid = true;
            startLocation = option->getStartLocation();
            endLocation = option->getEndLocation();
        }
    }

    if (!match) {
        valid = false;
        startLocation = 0;
        endLocation = 0;
    }

    return match;
}

const PostView *OrISR::next() {
    if (!valid) {
        return nullptr;
    }

    const PostView *match = terms[nearestTermIndex]->next();
    if (match) {
        startLocation = match->getStartLocation();
        endLocation = match->getEndLocation();
        valid = true;
    } else {
        valid = false;
    }

    for (size_t i = 0; i < terms.size(); ++i) {
        if (i == nearestTermIndex) {
            continue;
        }

        const PostView *option = terms[i]->getCurrent();
        if (option && (!match || option->getStartLocation() < match->getStartLocation())) {
            match = option;
            nearestTermIndex = i;
            valid = true;
            startLocation = option->getStartLocation();
            endLocation = option->getEndLocation();
        }
    }
    return match;
}

const PostView *OrISR::getCurrent() const {
    if (!valid) {
        return nullptr;
    }
    return terms[nearestTermIndex]->getCurrent();
}

/*
##########################################################
|                   ContainerISR                         |
##########################################################
*/

// TODO: Update container ISR to consider excluded terms as well
const PostView *ContainerISR::seek(WordPosition num) {
    // 1. Seek all the ISRs to the first occurrence beginning at the target location
    Self::vector<const PostView *> posts(terms.size());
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
            if (posts[i]->getStartLocation() > endLocation) {
                endLocation = posts[i]->getStartLocation();
            }
        }
        const PostView *docEndPost = documentEndISR.seek(endLocation + 1);
        if (!docEndPost)
            return nullptr;

        WordPosition docEnd = docEndPost->getStartLocation();

        // Assuming getCurrentDocumentLength() gives the
        // length of the document in terms of word positions
        WordPosition docBegin = docEnd - documentEndISR.getCurrentDocumentLength();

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

const PostView *ContainerISR::getCurrent() const {
    if (!valid) {
        return nullptr;
    }
    return terms[nearestTermIndex]->getCurrent();
}

const PostView *ContainerISR::next() {
    if (!valid) {
        return nullptr;
    }
    return seek(startLocation + 1);
}



/*
##########################################################
|                       PhraseISR                        |
##########################################################
*/

const PhraseView *PhraseISR::seek(WordPosition num) {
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
            currentPhraseView =
                PhraseView(terms[0]->getStartLocation(), terms.back()->getEndLocation());
            startLocation = terms[0]->getStartLocation();
            endLocation = terms.back()->getEndLocation();
            return &currentPhraseView;
        }
    }

    return nullptr;
}

const PhraseView *PhraseISR::next() {
    if (!valid) {
        return nullptr;
    }
    return seek(startLocation + 1);
}

const PhraseView *PhraseISR::getCurrent() const {
    if (!valid) {
        return nullptr;
    }
    return &currentPhraseView;
}
