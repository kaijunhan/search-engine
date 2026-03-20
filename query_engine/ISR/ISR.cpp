#include "ISR.h"
#include "GenericHashBlob.h"

PostView* OrISR::Seek(WordPosition num){
    PostView* match = nullptr;
    for (size_t i = 0; i < terms.size(); ++i){
        PostView* option = terms[i]->Seek(num);
        if (option && (!match || option->getStartLocation() < match->getStartLocation()) ){
            match = option;
            nearestTermIndex = i;
            valid = true;
            nearestStartLocation = option->getStartLocation();
            nearestEndLocation = option->getEndLocation();
        }
    }

    if (!match){
        valid = false;
        nearestStartLocation = 0;
        nearestEndLocation = 0;
    }

    return match;
}

PostView* OrISR::NextWordView(){
    if (!valid){
        return nullptr;
    }

    PostView* match = terms[nearestTermIndex]->NextWordView();
    if (match){
        nearestStartLocation = match->getStartLocation();
        nearestEndLocation = match->getEndLocation();
        valid = true;
    } else {
        valid = false;
    }

    for (size_t i = 0; i < terms.size(); ++i){
        if (i == nearestTermIndex){
            continue;
        }

        PostView* option = terms[i]->getCurrentWordView();
        if (option && (!match || option->getStartLocation() < match->getStartLocation()) ){
            match = option;
            nearestTermIndex = i;
            valid = true;
            nearestStartLocation = option->getStartLocation();
            nearestEndLocation = option->getEndLocation();
        }
    }
    return match;
}

PostView* OrISR::getCurrentWordView(){
    if (!valid){
        return nullptr;
    }
    return terms[nearestTermIndex]->getCurrentWordView();
}

PhraseView* PhraseISR::Seek(WordPosition num){
    if (!terms.size()){
        valid = false;
        return nullptr;
    }

    for (size_t i = 0; i < terms.size(); ++i){
        if (!(terms[i]->Seek(num))){
            // If any ISR reaches end, there is no match
            valid = false;
            return nullptr;
        }
    }
    // Guaranteed that all terms[i] and endISR are not nullptr here

    while (true){
        size_t furthestIndex = 0;
        for (size_t i = 0; i < terms.size(); ++i){
            if (terms[i]->getStartLocation() > terms[furthestIndex]->getStartLocation()){
                furthestIndex = i;
            }
        }

        bool correctPhrase = true;
        for (size_t i = 0; i < terms.size(); ++i){
            ssize_t shouldBeAt = (ssize_t)terms[furthestIndex]->getStartLocation() 
                                + (ssize_t)i 
                                - (ssize_t)furthestIndex;
            if (!(terms[i]->Seek(shouldBeAt))){
                // If any ISR reaches end, there is no match
                valid = false;
                return nullptr;
            }
            if ((ssize_t)terms[i]->getStartLocation() != shouldBeAt){
                correctPhrase = false;
                break;
            }
        }

        if (correctPhrase){
            valid = true;
            if (currentPhraseView){
                delete currentPhraseView;
            }
            currentPhraseView = new PhraseView(
                terms[0]->getStartLocation(), 
                terms.back()->getEndLocation()
            );
            nearestStartLocation = terms[0]->getStartLocation();
            return currentPhraseView;
        }
    }

    return nullptr;
}

PhraseView* PhraseISR::NextWordView(){
    if (!valid){
        return nullptr;
    }
    return Seek(nearestStartLocation + 1);
}

PhraseView* PhraseISR::getCurrentWordView(){
    if (!valid){
        return nullptr;
    }
    return currentPhraseView;
}

PhraseISR::~PhraseISR() {
    for (ISR * isr : terms){ 
        delete isr; 
    } 
    delete currentPhraseView;
}

PostView *WordPostingListView::seek(WordPosition num) {
    return nullptr; 
}

PostView *DocEndPostingListView::seek(WordPosition num) {
    return nullptr;
}

WordISR *DictionaryView::openISR(const char *token) const {
    PostingListView *view = PostingListView::ReadPostingList(token, *this);
    if (!view) {
        return nullptr;
    }

    return new WordISR(view);
}

size_t DictionaryView::getNumTokens() {
    if (!blob) return 0;
    // num_tokens is located 2 * sizeof(size_t) bytes before the blob
    const char* blob_start = reinterpret_cast<const char*>(blob);
    const size_t* num_tokens_ptr = reinterpret_cast<const size_t*>(blob_start - 2 * sizeof(size_t));
    return *num_tokens_ptr;
}

size_t DictionaryView::getNumUniqueTokens() {
    if (!blob) return 0;
    // num_tokens is located 1 * sizeof(size_t) bytes before the blob
    const char* blob_start = reinterpret_cast<const char*>(blob);
    const size_t* num_tokens_ptr = reinterpret_cast<const size_t*>(blob_start - 1 * sizeof(size_t));
    return *num_tokens_ptr;
}

size_t DictionaryView::getNumDocs() {
    if (!blob) return 0;
    // num_docs is located 3 * sizeof(size_t) bytes before the blob
    const char* blob_start = reinterpret_cast<const char*>(blob);
    const size_t* num_docs_ptr = reinterpret_cast<const size_t*>(blob_start - 3 * sizeof(size_t));
    return *num_docs_ptr;
}

PostingListView* PostingListView::ReadPostingList(const char* token, const DictionaryView& dict) {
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

PostView* AndISR::Seek(WordPosition num) {
    // 1. Seek all the ISRs to the first occurrence beginning at the target location
    std::vector<PostView*> posts(terms.size());
    for (size_t i = 0; i < terms.size(); ++i) {
        posts[i] = terms[i]->Seek(num);
        if (!posts[i]) {
            // If any ISR reaches the end, there is no match
            return nullptr;
        }
    }

    while (true) {
        // 2. Move the document end ISR to just past the furthest word, then calculate the document begin location
        for (size_t i = 1; i < posts.size(); ++i) {
            if (posts[i]->getStartLocation() > farthestTerm) {
                farthestTerm = posts[i]->getStartLocation();
            }
        }
        PostView* docEndPost = documentEndISR->Seek(farthestTerm + 1);
        if (!docEndPost) return nullptr;

        WordPosition docEnd = docEndPost->getStartLocation();
        WordPosition docBegin = docEnd - documentEndISR->GetDocumentLength(); // Assuming GetDocumentLength() gives the length of the document in terms of word positions

        // 3. Seek all the other terms to past the document begin
        bool anyPastEnd = false;
        for (size_t i = 0; i < terms.size(); ++i) {
            if (posts[i]->getStartLocation() < docBegin) {
                posts[i] = terms[i]->Seek(docBegin);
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
        if (anyPastEnd) continue;

        return posts[0];
    }
}

PostView* ISR::getCurrentWordView() {
    return nullptr;
}

PostView* ISR::NextWordView() {
    return nullptr;
}

PostView* ISR::Seek(WordPosition num) {
    return nullptr;
}

PostView* ISR::NextWordView() {
    return nullptr;
}

PostView* ISR::getCurrentWordView() {
    return nullptr;
}


PostView* AndISR::Seek(WordPosition num) {
    if (!terms.size()){
        valid = false;
        return nullptr;
    }
    // 1. Seek all the ISRs to the first occurrence beginning at the target location
    for (size_t i = 0; i < terms.size(); ++i) {
        if (!terms[i]->Seek(num)) {
            // If any ISR reaches end, there is no match
            valid = false;
            return nullptr;
        }
    }

    while (true) {
        //2. Move the document end ISR to just past the furthest word, then calculate the document begin location.
        WordPosition docBegin = documentEndISR->getStartLocation(); + 1; // document begin is one past the previous document end?
        documentEndISR->Seek(farthestTerm + 1);
        WordPosition docEnd = documentEndISR->getStartLocation();
        

        // 3. Seek all the other terms to past the document begin.
        bool allAligned = true;
        for (size_t i = 0; i < terms.size(); ++i) {
            if (terms[i]->getStartLocation() < docBegin) {
                if (!terms[i]->Seek(docBegin)) {
                    // If any ISR reaches end, there is no match
                    valid = false;
                    return nullptr;
                }
            }
            // If any term is past the document end, return to step 2
            if (terms[i]->getStartLocation() > docEnd) {
                allAligned = false;
            }
        }

        if (allAligned) {
            valid = true;
            nearestTerm = docBegin;
            farthestTerm = terms[0]->getEndLocation(); 
            nearestTermIndex = 0; 
            return terms[0]->getCurrentWordView();
        }
    }
}