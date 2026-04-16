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

const PostView *ContainerISR::seek(WordPosition num) {
    if (terms.empty()) {
        valid = false;
        return nullptr;
    }

    bool doStepOne = true;
    while (true) {
        // 1. Seek all the ISRs to the first occurrence beginning at the target location
        if (doStepOne) {
            for (size_t i = 0; i < terms.size(); ++i) {
                if (!terms[i]->seek(num)) {
                    // If any ISR reaches the end, there is no match
                    valid = false;
                    return nullptr;
                }
            }
        }
        doStepOne = false;

        // 2. Move the document end ISR to just past the furthest word, then calculate the document
        // begin location
        endLocation = terms[0]->getEndLocation();
        for (size_t i = 1; i < terms.size(); ++i) {
            if (terms[i]->getEndLocation() > endLocation) {
                endLocation = terms[i]->getEndLocation();
            }
        }
        if (!documentEndISR->seek(endLocation + 1)) {
            valid = false;
            return nullptr;
        }

        WordPosition docEnd = documentEndISR->getStartLocation();
        WordPosition docBegin = documentEndISR->getDocumentStart();

        // 3. Seek all the other terms to past the document begin
        bool anyPastEnd = false;
        for (size_t i = 0; i < terms.size(); ++i) {
            if (terms[i]->getStartLocation() < docBegin) {
                if (!terms[i]->seek(docBegin)) {
                    // If any ISR reaches the end, there is no match
                    valid = false;
                    return nullptr;
                }
                if (terms[i]->getEndLocation() > endLocation) {
                    endLocation = terms[i]->getEndLocation();
                }
            }
            // 4. If any term is past the document end, return to step 2
            if (terms[i]->getStartLocation() >= docEnd) {
                anyPastEnd = true;
                break;
            }
        }
        if (anyPastEnd)
            continue;

        // Seek all the excluded ISRs to the first occurrence beginning at the document begin
        // location.
        for (size_t i = 0; i < excluded.size(); ++i) {
            const PostView *excluded_post = excluded[i]->seek(docBegin);
            if (excluded_post && excluded_post->getStartLocation() < docEnd) {
                // If any excluded ISR falls within the document, reset the target to one past the
                // end of the document and return to step 1
                num = docEnd + 1;
                doStepOne = true;
                break;
            }
        }
        if (doStepOne)
            continue;

        valid = true;
        nearestTermIndex = 0;
        startLocation = terms[0]->getStartLocation();
        for (size_t i = 1; i < terms.size(); ++i) {
            if (terms[i]->getStartLocation() < startLocation) {
                startLocation = terms[i]->getStartLocation();
                nearestTermIndex = i;
            }
        }
        return terms[nearestTermIndex]->getCurrent();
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

        WordPosition anchorPos = terms[furthestIndex]->getStartLocation();

        bool correctPhrase = true;
        for (size_t i = 0; i < terms.size(); ++i) {
            ssize_t expectedPos = (ssize_t)anchorPos + (ssize_t)i - (ssize_t)furthestIndex;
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
        
        size_t advanceIndex = 0;
        for (size_t i = 1; i < terms.size(); ++i) {
            if (terms[i]->getStartLocation() > terms[advanceIndex]->getStartLocation()) {
                advanceIndex = i;
            }
        }
        if (!terms[advanceIndex]->next()) {
            valid = false;
            return nullptr;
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
