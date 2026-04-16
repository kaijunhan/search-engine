#include "ConstraintSolver.h"

uint64_t docHash(DocumentNumber a) {
    a = (a ^ 61) ^ (a >> 16);
    a = a + (a << 3);
    a = a ^ (a >> 4);
    a = a * 0x27d4eb2d;
    a = a ^ (a >> 15);
    return a;
}

void ConstraintSolver::collectMatches(const MatchType mt) {
    match_type = mt;

    Self::UniquePtr<ISR> isr;
    switch (match_type) {
    case MatchType::ANCHOR: {
        const AnchorView &dict = index_view->getAnchorView();
        isr = ast->genISR(dict, static_cast<char>(TokenType::AnchorText));
        break;
    }
    case MatchType::TITLE: {
        const DictionaryView &dict = index_view->getDictionaryView();
        isr = ast->genISR(dict, static_cast<char>(TokenType::Title));
        break;
    }
    case MatchType::BODY: {
        const DictionaryView &dict = index_view->getDictionaryView();
        isr = ast->genISR(dict);
        break;
    }
    case MatchType::URL: {
        const DictionaryView &dict = index_view->getDictionaryView();
        isr = ast->genISR(dict, static_cast<char>(TokenType::Url));
        break;
    }
    }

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
}

ConstraintSolver::ConstraintSolver(const Self::string &query, Self::SharedPtr<IndexChunkView> chunk,
                                   const Self::SharedPtr<QueryRanker> &ranker_in)
    : ranker(ranker_in), root(UniquePtr<ISR>()), docEndISR(UniquePtr<DocEndISR>()),
      index_view(chunk),
      ast(QueryCompiler::compileAST(query)), local_match_count(0), time(0), doc_id(0), start_pos(0),
      stop_pos(0), valid(false), match_type(MatchType::BODY), anchor_start_pos(0),
      anchor_stop_pos(0), found_docs(Self::UniquePtr<Self::HashSet<DocumentNumber>>::make(
                              basicEqual<DocumentNumber>, docHash, 10000)){
    auto start = std::chrono::high_resolution_clock::now();

    if (!ast) {
        std::cerr << "Unable to create syntax tree for `" << query << "`." << std::endl;
        ranker->dec_num_solvers();
        return;
    }

    const DictionaryView &dict = index_view->getDictionaryView();
    if (!(docEndISR = dict.openDocEndISR())) {
        std::cerr << "Unable to create end doc isr." << std::endl;
        ranker->dec_num_solvers();
        return;
    }

    const AnchorView &anchor_dict = index_view->getAnchorView();
    if (!(docEndISR_anchor = anchor_dict.openDocEndISR())) {
        std::cerr << "Unable to create anchor end doc isr." << std::endl;
        ranker->dec_num_solvers();
        return;
    }

    collectMatches(MatchType::ANCHOR);
    collectMatches(MatchType::TITLE);
    // collectMatches(MatchType::URL); //Maybe TODO
    collectMatches(MatchType::BODY);

    ranker->dec_num_solvers();

    auto end = std::chrono::high_resolution_clock::now();
    auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(end - start);
    time = (double)elapsed.count() * 1.0e-3;
}

ConstraintSolver::ConstraintSolver(const Self::string &query, const Self::string &chunk_path,
                                   const Self::SharedPtr<QueryRanker> &ranker_in)
    : ConstraintSolver(query, Self::SharedPtr<IndexChunkView>::make(chunk_path), ranker_in) {}

Self::UniquePtr<PageObject> ConstraintSolver::getNextDocument() {
    while (true) {
        if (!valid || !ranker->alive()) {
            return Self::UniquePtr<PageObject>();
        }

        const DocumentNumber prev_id = doc_id;
        WordPosition prev_start = start_pos;
        WordPosition prev_end = stop_pos;
        WordPosition anchor_prev_start = anchor_start_pos;
        WordPosition anchor_prev_end = anchor_stop_pos;

        // Shift internal state to next document
        if (!root->seek(stop_pos + 1)) {
            valid = false;
        } else {
            setCurrentDocument();
        }

        if (!found_docs->contains(prev_id)) {
            found_docs->insert(prev_id);
            return std::move(UniquePtr<PageObject>::make(index_view, prev_id, prev_start, prev_end,
                                                         anchor_prev_start, anchor_prev_end,
                                                         match_type));
        }
        // Otherwise, already found from anchor text, title, etc so we should skip it here
    }
}

void ConstraintSolver::setCurrentDocument() {
    if (match_type == MatchType::ANCHOR) {
        if (!root->getCurrent() || !docEndISR_anchor->seek(root->getStartLocation() + 1)) {
            valid = false;
            return;
        }
        valid = true;
        doc_id = docEndISR_anchor->getDocumentNumber();

        anchor_start_pos = docEndISR_anchor->getStartLocation();
        anchor_stop_pos = docEndISR_anchor->getDocumentStart();

        // Position enddoc ISR to correct position in regular dictionary so we can extra doc
        // start/end pos
        docEndISR->seek(reinterpret_cast<AnchorDocEndISR *>(docEndISR_anchor.get())
                            ->getCurrent()
                            ->getCorrespondingDocEnd());
        stop_pos = docEndISR->getStartLocation();
        start_pos = docEndISR->getDocumentStart();
    } else {
        if (!root->getCurrent() || !docEndISR->seek(root->getStartLocation() + 1)) {
            valid = false;
            return;
        }
        valid = true;

        stop_pos = docEndISR->getStartLocation();
        start_pos = docEndISR->getDocumentStart();
        doc_id = docEndISR->getDocumentNumber();
    }
}