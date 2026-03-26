#include "index_views.h"
#include "leaf_ISR.h"
#include <optional>

std::optional<WordISR> DictionaryView::openISR(const char *token) const {
    auto view = readPostingList(token);
    if (!view) {
        return std::nullopt;
    }

    return WordISR(std::move(view.value()));
}

EndDocISR DictionaryView::openEndDocISR() const {
    const char endDocToken = static_cast<char>(TokenType::EndOfDoc);
    auto view = readPostingList(&endDocToken);
    assert(view.has_value());
    return EndDocISR(std::move(view.value()));
}

size_t DictionaryView::getNumTokens() { return header->num_tokens; }

size_t DictionaryView::getNumUniqueTokens() { return header->num_unique_tokens; }

std::optional<PostingListView> DictionaryView::readPostingList(const char *token) const {
    if (!inverted_index_blob) {
        return std::nullopt;
    }
    const Self::GenericSerialTuple *tuple = inverted_index_blob->Find(token);
    if (!tuple) {
        return std::nullopt;
    }
    return PostingListView(reinterpret_cast<const uint8_t *>(tuple->ValueDataPtr()));
}

// TODO: LinksView -> init from a given buffer

// TODO: IndexChunkView -> memory map from filepath, check MAGIC_NUM, init LinksView &
// DictionaryView