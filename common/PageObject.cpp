#include "PageObject.h"
#include "index_views.h"


uint32_t PageObject::calculate_score(Self::string &query) {
    Self::vector<Self::string> words = query.split(' ');
    Self::vector<uint32_t> occurrence_map(words.size(), 0);
    Self::vector<Self::vector<WordPosition>> posting_lists (words.size(), Self::vector<WordPosition>());

    
    IndexChunkView index(chunk_path);
    
    //TODO: Add decoration for the title words
    for (size_t i = 0; i < words.size(); ++i) {
        
        auto isr_result = index.getDictionaryView().openISR(words[i].data());
        if(isr_result.has_value()) {

            WordISR word_isr = isr_result.value();
            const WordView* view = word_isr.seek(doc_start);
            while(view->getStartLocation() < doc_end) {
                occurrence_map[i]++;
                view = word_isr.next();
            }
            
        }
    }
}

uint32_t PageObject::calculate_static_score(IndexedLink &static_information) {
    // TODO: Calculate dynamic score here
}

uint32_t PageObject::calculate_score(Self::string &query) {
    if (!dynamic_score) {
        dynamic_score = calculate_dynamic_score(query);
    }

    // TODO: Can make this a linear combination
    return static_score + dynamic_score;
}

uint32_t PageObject::get_score() const {

}