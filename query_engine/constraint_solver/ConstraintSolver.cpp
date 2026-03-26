#include "ConstraintSolver.h"
#include "leaf_ISR.h"
#include "smart_ptr.h"

ConstraintSolver::ConstraintSolver(const Constraint *ast_node, IndexChunkView&& index_chunk)
        : root(UniquePtr<ISR>()), endDocISR(UniquePtr<EndDocISR>()), valid(false), index_view(index_chunk) {
    const DictionaryView &dict = index_view.getDictionaryView();
    if (!(root = ast_node->genISR(dict)) ||
        !(endDocISR = UniquePtr<EndDocISR>::make(dict.openEndDocISR()))) {
        return;
    }
    root->seek(0);
    setCurrentDocument();
}

std::optional<IndexedLinkView> ConstraintSolver::getNextDocument() {
    if (!valid) {
        return std::nullopt;
    }
    const DocumentNumber prev_id = doc_id;
    const WordPosition prev_start = start_pos;
    const DocumentNumber prev_end = stop_pos;

    // Shift internal state to next document
    if (!root->seek(stop_pos + 1)) {
        valid = false;
    }
    setCurrentDocument();

    // Probably temporary solution until PageObject is ironed out
    IndexedLinkView res = index_view.getLinksView().getUrl(prev_id);
    res.first_word_pos = prev_start;
    res.end_doc_pos = stop_pos;
    return res;
}

void ConstraintSolver::setCurrentDocument() {
    if (!root->getCurrent() || !endDocISR->seek(root->getStartLocation())) {
        valid = false;
        return;
    }
    valid = true;
    stop_pos =
        endDocISR->getStartLocation(); //"start location" meaning location of end doc token
    start_pos = endDocISR->getDocumentStart();
    doc_id = endDocISR->getDocumentNumber();
}