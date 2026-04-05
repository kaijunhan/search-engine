<<<<<<< HEAD
// #include "disk_queue_viewer.h"
// #include "index_threads.h"
// #include "config.h"
// #include <csignal>
// #include <cstdint>
// #include <cstdlib>
// #include <ctime>
// #include <cxxopts.hpp>
// #include <dirent.h>
// #include <iostream>
// #include <netdb.h>
// #include <netinet/in.h>
// #include <poll.h>
// #include <spdlog/spdlog.h>
// #include <string>
// #include <sys/socket.h>
=======
#include "index_threads.h"
#include "config.h"

#include <cassert>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <iostream>
#include <string>

#include <cxxopts.hpp>
#include <pthread.h>
#include <spdlog/spdlog.h>
>>>>>>> 955350e189637d7167ef79940187f3bc98b5061d

// using namespace std;
// using namespace Self;

<<<<<<< HEAD
// /**
//  * REQUIRES: read folder path and write folder path are specified
//  * EFFECTS: builds the index and writes it out onto disk
//  * RETURNS: exit code 0 for success
//  */
=======
/**
 * REQUIRES: read folder path and write folder path are specified and these folder paths do not have trailing / 
 * EFFECTS: builds the index and writes it out onto disk 
 * RETURNS: exit code 0 for success 
 */
>>>>>>> 955350e189637d7167ef79940187f3bc98b5061d

// int main(int argc, char *argv[]) {
//     signal(SIGPIPE, SIG_IGN);
//     auto start = std::chrono::steady_clock::now();
//     std::srand(std::time(0));

//     cxxopts::Options options("IndexBuilder", "Builds the index for a search engine");
//     // clang-format off
//     options.add_options()
//         ("h,help", "Print help")
//         ("r,read", "Read folder storing documents", cxxopts::value<std::string>())
//         ("w,write", "Write folder to store index chunks", cxxopts::value<std::string>())
//         ("n,number", "Number of links per index chunk", cxxopts::value<uint32_t>())
//         ("c,chunks", "Number of index chunks to make", cxxopts::value<uint16_t>())
//     ;
//     // clang-format on
//     auto result = options.parse(argc, argv);
//     if (result["help"].as<bool>()) {
//         cout << options.help() << endl;
//         return 0;
//     }

<<<<<<< HEAD
//     const auto read_folder = result["read"].as<std::string>();
//     const auto write_folder = result["write"].as<std::string>();
//     const auto num_links_per_chunk = result["number"].as<uint32_t>();
//     const auto num_chunks = result["chunks"].as<uint16_t>();
=======
    const auto read_folder = result["read"].as<std::string>();
    const auto write_arg = result["write"].as<std::string>(); 
    
    // assert that the read and write folders do not 
    assert(!read_folder.empty() && read_folder.back() != '/');
    assert(!write_arg.empty() && write_arg.back() != '/');

    const auto write_folder = write_arg + index_subfolder;
    const auto num_links_per_chunk = result["number"].as<uint32_t>();
    const auto num_chunks = result["chunks"].as<uint16_t>();
>>>>>>> 955350e189637d7167ef79940187f3bc98b5061d

//     spdlog::set_pattern("[%H:%M:%S.%e] [%^%l%$] %v");
//     spdlog::set_level(spdlog::level::debug);

<<<<<<< HEAD
//     // Handle rare case when we want a small index to test, we might create too many otherwise
//     auto cfg = Config(num_links_per_chunk, num_chunks, read_folder, write_folder);
=======
    // Handle rare case when we want a small index to test, we might create too many otherwise
    auto cfg = IndexConfig(num_links_per_chunk, num_chunks, read_folder, write_folder);
>>>>>>> 955350e189637d7167ef79940187f3bc98b5061d

//     SharedState state = {
//         .checkpoint_manager = CheckpointManager(cfg),
//         .active_readers = {num_reader_threads},
//         .active_writers = {num_writer_threads},
//         .mutex = {},
//         .cv = {}
//     };

<<<<<<< HEAD
//     Self::LockGuard guard(state.mutex);

//     // Make reader threads for reading from disk queue and pushing into tiered_queues
//     pthread_t reader_threads[num_reader_threads];
//     for (int i = 0; i < num_reader_threads; ++i) {
//         auto *args = new ReaderThreadArgs(i, state);
//         pthread_create(reader_threads + i, NULL, readerThread, args);
//     }

//     // Make writer threads for pulling from tiered queues, building index chunk and then writing
//     it out to the a file in the correct tier folder pthread_t writer_threads[num_writer_threads];
//     for (int i = 0; i < num_writer_threads; ++i) {
//         auto *args = new WriterThreadArgs(i, state, state.checkpoint_manager.getChunkWriter(i));
//         pthread_create(writer_threads + i, NULL, writerThread, args);
//     }

//     /**
//      * main loop spawns writer threads and waits for them to finish -> only join writers when all
//      readers done (atomic int hits zero) and this writer has nothing to pull from its queue -
//      atomic<int> for writers
//      */
//     SPDLOG_INFO("[main] all threads spawned, entering wait loop");
=======
    Self::LockGuard guard(state.mutex); // acquire mutex before initializing r/w threads

    // Make reader threads for reading from disk queue and pushing into tiered_queues
    pthread_t reader_threads[num_reader_threads];
    for (int i = 0; i < num_reader_threads; ++i) {
        auto *args = new ReaderThreadArgs(i, state);
        pthread_create(reader_threads + i, NULL, CheckpointManager::readerThread, args);
    }

    // Make writer threads for pulling from tiered queues, building index chunk and then writing it out to the a file in the correct tier folder
    pthread_t writer_threads[num_writer_threads];
    for (int i = 0; i < num_writer_threads; ++i) {
        auto *args = new WriterThreadArgs(i, state);
        pthread_create(writer_threads + i, NULL, CheckpointManager::writerThread, args);
    }

    /**
     * main loop spawns writer threads and waits for them to finish -> only join writers when all readers done (atomic int hits zero) and this writer has nothing to pull from its queue - atomic<int> for writers
     */
    SPDLOG_INFO("[main] all threads spawned, entering wait loop");
    
    // atomically release lock and go to sleep on cv 
    while(state.active_readers  > 0 || state.active_writers > 0){
        state.cv.wait(state.mutex); // last writer will be the one to wake this up 
    }
    
    //////// graceful shutdown /////////
>>>>>>> 955350e189637d7167ef79940187f3bc98b5061d

//     while(state.active_readers  > 0 || state.active_writers > 0){
//         state.cv.wait(state.mutex); // last writer will be the one to wake this up
//     }

//     //////// graceful shutdown /////////

<<<<<<< HEAD
//     // Shutdown reader and writer threads
//     assert(state.active_readers == 0 && state.active_writers == 0);
=======
    // // save whatever extra work has been done so far
    state.checkpoint_manager.forceSave(force_save_percentage);
>>>>>>> 955350e189637d7167ef79940187f3bc98b5061d

//     for (int i = 0; i < num_reader_threads; ++i) {
//         pthread_join(reader_threads[i], NULL);
//         SPDLOG_INFO("[main] reader thread {} joined", i);
//     }

//     for (int i = 0; i < num_writer_threads; ++i) {
//         pthread_join(writer_threads[i], NULL);
//         SPDLOG_INFO("[main] writer thread {} joined", i);
//     }

//     // // save whatever extra work has been done so far
//     // state.checkpoint_manager.forceSave(force_save_percentage);

<<<<<<< HEAD
//     auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
//                         std::chrono::steady_clock::now() - start)
//                         .count();

//     SPDLOG_INFO("[main] done, took: {}s", elapsed / 1000.0);
//     state.checkpoint_manager.printStats();

//     return 0;
// }

// /**
//  *  thread: get a page from the file to index (reading disk_queue_viewer) - building the data
//  structures that it needs to keep track for the index
//  *  per bucket (x4-5):
//  *  std::atomic<uint32_t> next_filenum = 0; auto index = next_filenum.fetch_add(1,
// std::m_o_release)
// *    DiskQueueViewer<ParsedHTMLDataView> viewer(getfilename(index));
// * auto next_page = viewer.next();
// * cm.insert(next_page); // this is thread-safe
//  *  when there is a write to disk for any index chunk, you record file numbers that you've read?
//  *  crash
//  * thread 1,3,5,7,8 -> does a write
//  * thread 2,4,6,9,12
// *
// tierS: 5 6 3 2
// tierA: 6 6 4 3
//    5 6 3 2
=======
/**
read_folder
    num buckets x folders
        file1
        file2 - represents a collection of n pages
        file3
        ...

write_folder
    S_tier/
        - metadata
            - bloom0x.dat
            - read_indices0x.dat
            - bloom0x+1.dat
            -read_indices0x+1.dat
        0/
            - anchor_text.dat
            - dict.dat
            - links.dat
        1/
        2/
        3/
    A_tier/
>>>>>>> 955350e189637d7167ef79940187f3bc98b5061d

// file no. inside a bucket - 1   2   3   4   5   6
// thread 1 has read and built the index (by build = write finished) 2,3,5
// crash
// restart from 1?
// // txn - thread 1 would not be able to write
// fecth_add(next_filenum) -> we
// // have a set of file nums that we've written
// // each thread can check the set before you read

// read_folder
//     num buckets x folders
//         file1
//         file2 - represents a collection of n pages
//         file3
//         ...

// write_folder
//     S_tier/
//         0/ - represent an index chunk
//             anchor, regular_dict, links
//         1/
//         2/
//         3/
//     A_tier/

// data.getTier();
// reader thread - reading from a bucket - this is a mix of tiers - sending a parsedHtmlDataView
// 8 readers -> send to respective tier queue -> 5 writers
//                 ^ go to correct tier

// [S] <- ParsedHtmlDataView Object?
// [A] <-
// [B]
// [C]
// [D]

// mmap is thread-safe but theres races

// checkpoint manager is receiving this view
// you will have to send the link to its appropriate tier -
// writer thread
//  */
