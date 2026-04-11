#include "disk_queue_viewer.h"
#include "parsed_html_data.h"
#include <iostream>

int main(int argc, char* argv[]) {
    if (argc != 2) {
        std::cerr << "Usage: " << argv[0] << " <chunk_file>\n";
        return 1;
    }
    try {
        DiskQueueViewer<ParsedHTMLDataView, uint32_t> viewer(argv[1]);
        while (auto entry = viewer.getNext()) {
            std::cout << entry.value() << std::endl;
        }
    } catch (const std::exception& ex) {
        std::cerr << "Error: " << ex.what() << std::endl;
        return 1;
    }
    return 0;
}