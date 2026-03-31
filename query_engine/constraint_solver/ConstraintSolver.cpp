#include "ConstraintSolver.h"

ConstraintSolver::ConstraintSolver(const Self::string &query, const Self::string &chunk_path)
    : root(UniquePtr<ISR>()), docEndISR(UniquePtr<DocEndISR>()), valid(false), 
      index_view_path(chunk_path), index_view(Self::SharedPtr<IndexChunkView>::make(chunk_path)) {

    std::cout << index_view->getLinksView().getUrl(50) << std::endl;
    const DictionaryView &dict = index_view->getDictionaryView();
    if (!(docEndISR = UniquePtr<DocEndISR>::make(dict.openDocEndISR()))) {
        std::cerr << "Unable to create end doc isr." << std::endl;
        return;
    }

    std::optional<Self::UniquePtr<ISR>> isr = QueryCompiler::compileISR(query, dict);
    if (!isr) {
        std::cerr << "Unable to create root isr." << std::endl;
        return;
    }
    root = std::move(isr.value());
    root->seek(0);
    setCurrentDocument();
}

std::optional<Self::UniquePtr<PageObject>> ConstraintSolver::getNextDocument() {
    if (!valid) {
        return std::nullopt;
    }
    const DocumentNumber prev_id = doc_id;
    WordPosition prev_start = start_pos;
    WordPosition prev_end = stop_pos;

    // Shift internal state to next document
    if (!root->seek(stop_pos + 1)) {
        valid = false;
    }
    setCurrentDocument();

    return std::move(UniquePtr<PageObject>::make(
        index_view,
        doc_id,
        prev_start, 
        stop_pos
    ));
}

void ConstraintSolver::setCurrentDocument() {
    if (!root->getCurrent() || !docEndISR->seek(root->getStartLocation())) {
        valid = false;
        return;
    }
    valid = true;
    stop_pos = docEndISR->getStartLocation(); //"start location" meaning location of end doc token
    start_pos = docEndISR->getDocumentStart();
    doc_id = docEndISR->getDocumentNumber();
}