#include "ISR.h"
#include "GenericHashBlob.h"


PostView *WordPostingListView::seek(WordPosition num) {
    return nullptr; 
}

PostView *DocEndPostingListView::seek(WordPosition num) {
    return nullptr;
}

ISR *DictionaryView::openISR(const char *token) {
    PostingListView *view = PostingListView::ReadPostingList(token, *this);
    if (!view) {
        return nullptr;
    }

    return new WordISR(view);
}

size_t DictionaryView::getNumTokens() {
    return 0;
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