#include "workers.h"
#include "LinuxGet.h"
#include "XMLParser.h"
#include "gzip.h"
#include "link_data.h"
#include "link_payload.h"
#include "lock.h"
#include "parsers/HtmlParser.h"
#include "robots_cache.h"
#include "signals.h"
#include "types.h"
#include <atomic>
#include <cassert>
#include <netdb.h>
#include <pthread.h>
#include <spdlog/spdlog.h>
#include <sys/socket.h>
#include <unistd.h>

void *workerThread(void *arg) {
    auto *state = reinterpret_cast<ThreadArgs *>(arg);
    auto tid = state->tid;
    auto &config = state->config;
    auto &shared = state->shared_state;
    auto &robots_cache = state->robots;
    int shutdown_fd = state->shutdown_fd;
    auto &result_queue = shared.result_queues.queues[tid];

    delete state;
    SPDLOG_INFO("[thread {}] started", tid);

    EPollCrawlResult curr;
    GzipSignal gzipper;

    while (true) {
        {
            {
                Self::LockGuard guard(result_queue.mutex);
                while (result_queue.results.size() == 0 && !result_queue.stopped) {
                    result_queue.cv.wait(result_queue.mutex);
                }
                if (result_queue.stopped) {
                    break;
                }

                curr = std::move(result_queue.results.pull());
                result_queue.approx_size.fetch_sub(1, std::memory_order_relaxed);
            }

            switch (curr.enc_type) {
            case EncodingType::Chunked:
                if (!chunkedDecode(curr.content)) {
                    continue;
                }
                break;
            case EncodingType::ChunkedGzip:
                if (!chunkedDecode(curr.content)) {
                    continue;
                }
                curr.content = std::move(gzip_decompress(curr.content));
                break;
            case EncodingType::Gzip:
                curr.content = std::move(gzip_decompress(curr.content));
                break;
            case EncodingType::None:
                break;
            }
            if (curr.content.empty()) {
                continue;
            }

            const auto processLinksToFrontier = [&](const Self::vector<Link> &links,
                                                    const uint8_t dist_from_seed) {
                int new_links = 0;
                int bloom_hits = 0;
                int remote_links = 0;
                int discarded = 0;
                int dropped = 0;
                for (const auto &link_to_explore : links) {
                    auto link_data = DiscoveredLink{{static_cast<uint8_t>(dist_from_seed + 1)},
                                                    link_to_explore.URL};
                    const auto tier = link_data.getLinkTier();
                    // check this first in-case its a discard link
                    if (tier == LinkTierList::Discard) {
                        SPDLOG_DEBUG("[thread {}] discarded [{}]", tid, link_data.link.cstr());
                        discarded++;
                        continue;
                    }
                    const auto hostname = link_data.getHostname();
                    if (hostname.empty()) {
                        SPDLOG_DEBUG("[thread {}] discarded invalid host [{}]", tid,
                                     link_data.link.cstr());
                        discarded++;
                        continue;
                    }
                    if (shared.banned_domain_list.contains(hostname)) {
                        SPDLOG_DEBUG("[thread {}] banned domain: [{}]", tid, link_data.link.cstr());
                        discarded++;
                        continue;
                    }
                    if (!shared.selection_queues.isLocal(hostname)) {
                        shared.selection_queues.insertRemote(std::move(link_data));
                        remote_links++;
                        continue;
                    }
                    { // check if overwhelemd by links first, ensures we start dropping a specific
                      // domain until more domains have been explored
                        Self::LockGuard guard(shared.host_penalty_cache.mutex);
                        if (!shared.host_penalty_cache.insertAndCheckAllowed(hostname)) {
                            SPDLOG_DEBUG("[thread {}] dropping link [{}] for now", tid,
                                         link_data.link.cstr());
                            dropped++;
                            continue;
                        }
                    }
                    {
                        Self::LockGuard guard(shared.frontier_bloom_mutex);
                        if (shared.frontier_bloom_filter.contains(link_data.link)) {
                            bloom_hits++;
                            continue;
                        }
                        shared.frontier_bloom_filter.insert(link_data.link);
                    }
                    shared.frontier_store.insert(link_data, tier);
                    new_links++;
                }
                static thread_local size_t potential_links_count = 0;
                potential_links_count++;
                if (potential_links_count % 1000 == 0) {
                    potential_links_count = 0;
                    SPDLOG_INFO("[thread {}] potential new_links={} discarded={} dropped={} "
                                "bloom_hits={} remote={}",
                                tid, new_links, discarded, dropped, bloom_hits, remote_links);
                }
            };

            if (curr.con_type == ContentType::XML) {
                XMLParser parser(curr.content);
                if (!parser.valid) [[unlikely]] {
                    continue;
                }
                if (curr.link.link.find("site")) {
                    processLinksToFrontier(parser.links, 0);
                } else {
                    processLinksToFrontier(parser.links, curr.link.data.dist_from_seed);
                }
                continue;
            }
            // regular HTML file here
            assert(curr.con_type == ContentType::HTML);
            HtmlParser parser(curr.content);
            if (!parser.valid || parser.min_shingles_hash == 0) [[unlikely]] {
                static thread_local size_t rejected_html_count = 0;
                rejected_html_count++;
                if (rejected_html_count % 1000 == 0) {
                    rejected_html_count = 0;
                    SPDLOG_INFO("[thread {}] rejected html [{}]", tid, curr.link.link.cstr());
                }
                continue;
            }

            static thread_local size_t parsed_links_count = 0;
            parsed_links_count++;
            if (parsed_links_count % 1000 == 0) {
                parsed_links_count = 0;
                SPDLOG_INFO("[thread {}] parsed {} links from html [{}]", tid, parser.links.size(),
                            curr.link.link.cstr());
            }
            processLinksToFrontier(parser.links, curr.link.data.dist_from_seed);
            bool has_robots = false;
            bool has_sitemaps = false;
            {
                Self::LockGuard guard(robots_cache.mutex);
                const auto entry = robots_cache.find(curr.link.getHostname());
                if (entry != nullptr) {
                    has_robots = entry->robots != nullptr;
                    has_sitemaps = has_robots ? entry->robots->sitemap.size() > 0 : false;
                }
                // otherwise assume no robots
            }
            auto action = shared.checkpoint_manager.addParsedPage(
                std::move(parser),
                StoredLink{PostCrawlData{curr.link.data.dist_from_seed, has_robots, has_sitemaps},
                           std::move(curr.link.link)},
                gzipper.compress_size(curr.content.data(), curr.content.size()));
            bool should_exit = false;
            switch (action) {
            case WorkerAction::ExitAndSignal: {
                uint64_t val = 1;
                write(shutdown_fd, &val, sizeof(val));
                [[fallthrough]];
            }
            case WorkerAction::Exit:
                should_exit = true;
                [[fallthrough]];
            case WorkerAction::Continue:
                break;
            }
            if (should_exit) {
                break;
            }
        }
    }

    SPDLOG_INFO("[thread {}] exiting", tid);
    return nullptr;
}

void *ipcWorkerThread(void *arg) {
    auto *state = reinterpret_cast<IPCThreadArgs *>(arg);
    auto tid = state->tid;
    auto &config = state->config;
    auto &shared = state->shared_state;
    int shutdown_fd = state->shutdown_fd;
    auto &ipc_results = shared.ipc_results_queues.queues[tid];

    delete state;
    SPDLOG_INFO("[IPC worker thread {}] started", tid);

    SerializeableDiscoveredLinkBatch curr;
    while (true) {
        {
            {
                Self::LockGuard guard(ipc_results.mutex);
                while (ipc_results.results->size() == 0 && !ipc_results.stopped) {
                    ipc_results.cv.wait(ipc_results.mutex);
                }
                if (ipc_results.stopped) {
                    break;
                }

                curr = std::move(ipc_results.results->pop());
                ipc_results.size.fetch_sub(1, std::memory_order_relaxed);
            }

            const char *start = curr.buffer.data();
            const char *end = curr.buffer.data() + curr.buffer.size();
            while (start < end) {
                uint8_t size = *start++;
                auto link = DiscoveredLink::read(start, start + size);
                start += size;
                assert(link.link.startsWith("https://"));
                if (link.getLinkTier() != LinkTierList::Discard) {

                    Self::LockGuard guard(shared.frontier_bloom_mutex);
                    if (shared.frontier_bloom_filter.contains(link.link)) {
                        continue;
                    }
                    shared.frontier_bloom_filter.insert(link.link);
                }
                static thread_local size_t ipc_insert_count = 0;
                ipc_insert_count++;
                if (ipc_insert_count % 1000 == 0) {
                    ipc_insert_count = 0;
                    SPDLOG_INFO("[IPC worker thread {}] inserting link [{}] into frontier_store", tid,
                                link.link.data());
                }
                shared.frontier_store.insert(link);
            }
        }
    }

    SPDLOG_INFO("[IPC worker thread {}] exiting", tid);
    return nullptr;
}
