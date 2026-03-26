#include "ConstraintSolver.h"

ConstraintSolver::ConstraintSolver(const Constraint *ast_node, const DictionaryView &dict) {
    if (!(root = ast_node->genISR(dict))) {
        return;
    }
    if (!(endDocISR = dict.openEndDocISR())) {
        delete root;
        root = nullptr;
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

ConstraintSolver::~ConstraintSolver() {
    delete root;
    delete endDocISR;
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