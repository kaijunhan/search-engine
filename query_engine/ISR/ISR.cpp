#include "ISR.h"


PostView *WordPostingListView::seek(WordPosition num) {
    return nullptr; 
}

PostView *DocEndPostingListView::seek(WordPosition num) {
    return nullptr;
}

DictionaryView::DictionaryView(const uint8_t *ptr) {
    // TODO:
}

ISR *DictionaryView::openISR(const char *token) {
    // TODO: 
    return nullptr; 
}

size_t DictionaryView::getNumTokens() {
    return 0;
}