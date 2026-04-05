#include "ConstraintSolver.h"

ConstraintSolver::ConstraintSolver(const Self::string &query, const Self::string &chunk_path, const Self::SharedPtr<QueryRanker>& ranker_in)
    : ranker(ranker_in), root(UniquePtr<ISR>()), docEndISR(UniquePtr<DocEndISR>()),
      index_view(Self::SharedPtr<IndexChunkView>::make(chunk_path)),
      local_match_count(0), time(0), doc_id(0), start_pos(0), stop_pos(0), valid(false) {

    auto start = std::chrono::high_resolution_clock::now();

    const DictionaryView &dict = index_view->getDictionaryView();
    if (!(docEndISR = UniquePtr<DocEndISR>::make(dict.openDocEndISR()))) {
        std::cerr << "Unable to create end doc isr." << std::endl;
        return;
    }

    Self::UniquePtr<ISR> isr = QueryCompiler::compileISR(query, dict); //FIXME: segfaults
    if (!isr) {
        std::cerr << "Unable to create root isr." << std::endl;
        return;
    }
    root = std::move(isr);
    root->seek(0);
    setCurrentDocument();

    while (Self::UniquePtr<PageObject> matching_document = getNextDocument()) {
        local_match_count++;
        ranker->push_page(std::move(matching_document));
    }

    auto end = std::chrono::high_resolution_clock::now();
    auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(end - start);
    time = (double)elapsed.count() * 1.0e-3;
}

Self::UniquePtr<PageObject> ConstraintSolver::getNextDocument() {
    if (!valid) {
        return Self::UniquePtr<PageObject>();
    }
    const DocumentNumber prev_id = doc_id;
    WordPosition prev_start = start_pos;
    WordPosition prev_end = stop_pos;

    // Shift internal state to next document
    if (!root->seek(stop_pos + 1)) {
        valid = false;
    } else {
        setCurrentDocument();
    }

    return std::move(UniquePtr<PageObject>::make(index_view, prev_id, prev_start, prev_end));
}

void ConstraintSolver::setCurrentDocument() {
    if (!root->getCurrent() || !docEndISR->seek(root->getStartLocation() + 1)) {
        valid = false;
        return;
    }
    valid = true;
    stop_pos = docEndISR->getStartLocation(); //"start location" meaning location of end doc token
    start_pos = docEndISR->getDocumentStart();
    doc_id = docEndISR->getDocumentNumber();
}