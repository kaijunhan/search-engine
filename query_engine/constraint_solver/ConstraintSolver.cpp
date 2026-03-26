#include "ConstraintSolver.h"
#include "leaf_ISR.h"
#include "smart_ptr.h"

ConstraintSolver::ConstraintSolver(const Constraint *ast_node, const DictionaryView &dict)
    : root(UniquePtr<ISR>()), endDocISR(UniquePtr<EndDocISR>()), current_doc(), valid(false) {
    if (!(root = ast_node->genISR(dict)) ||
        !(endDocISR = UniquePtr<EndDocISR>::make(dict.openEndDocISR()))) {
        return;
    }
    root->seek(0);
    setCurrentDocument();
}

bool ConstraintSolver::getCurrentDocument(DocBoundaries &doc) {
    if (!valid) {
        return false;
    }
    doc.start = current_doc.start;
    doc.stop = current_doc.stop;
    return true;
}

bool ConstraintSolver::getNextDocument(DocBoundaries &doc) {
    if (!valid) {
        return false;
    }
    if (!root->seek(current_doc.stop + 1)) {
        valid = false;
        return false;
    }
    setCurrentDocument();
    if (!valid) {
        return false;
    }
    doc.start = current_doc.start;
    doc.stop = current_doc.stop;
    return true;
}

void ConstraintSolver::setCurrentDocument() {
    if (!root->getCurrent() || !endDocISR->seek(root->getStartLocation())) {
        valid = false;
        return;
    }
    valid = true;
    current_doc.stop =
        endDocISR->getStartLocation(); //"start location" meaning location of end doc token
    current_doc.start = endDocISR->getDocumentStart();
}