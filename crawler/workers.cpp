#include "workers.h"
#include "LinuxGet.h"
#include "XMLParser.h"
#include "epoll_crawler.h"
#include "lock.h"
#include "parsers/HtmlParser.h"
#include "signals.h"
#include "types.h"
#include <cassert>
#include <netdb.h>
#include <pthread.h>
#include <spdlog/spdlog.h>
#include <sys/socket.h>
#include <unistd.h>

Self::Mutex mut;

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
                for (const auto &link_to_explore : links) {
                    bool has_robots = false;
                    bool has_sitemaps = false;
                    {
                        Self::LockGuard guard(robots_cache.mutex);
                        const auto entry = robots_cache.find(link_to_explore.URL);
                        if (entry != nullptr) {
                            has_robots = true;
                            has_sitemaps = entry->robots->sitemap.size() > 0;
                        }
                    }
                    auto link_data = DiscoveredLink{
                        {static_cast<uint8_t>(dist_from_seed + 1), has_robots, has_sitemaps},
                        link_to_explore.URL};
                    const auto hostname = link_data.getHostname();
                    if (shared.banned_domain_list.contains(hostname)) {
                        SPDLOG_DEBUG("[thread {}] banned domain: [{}]", tid, link_data.link.cstr());
                        discarded++;
                        continue;
                    }
                    const auto tier = link_data.getLinkTier();
                    if (tier == LinkTierList::Discard) {
                        SPDLOG_DEBUG("[thread {}] discarded [{}]", tid, link_data.link.cstr());
                        discarded++;
                        continue;
                    }
                    SPDLOG_DEBUG("[thread {}] [{}]: tier={} score={}", tid, link_data.link.cstr(),
                                 toString(tier).cstr(), link_data.score());
                    if (!shared.selection_queues.isLocal(hostname)) {
                        shared.selection_queues.insertRemote(std::move(link_data));
                        remote_links++;
                        continue;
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
                SPDLOG_INFO(
                    "[thread {}] potential new_links={} discarded={} bloom_hits={} remote={}", tid,
                    new_links, discarded, bloom_hits, remote_links);
            };

            if (curr.con_type == ContentType::XML) {
                XMLParser parser(curr.content);
                if (!parser.valid) [[unlikely]] {
                    continue;
                }
                if (curr.link.link.find("site")) {
                    processLinksToFrontier(parser.links, 0);
                } else {
                    processLinksToFrontier(parser.links, curr.link.data.dist_from_seed());
                }
                continue;
            }
            // regular HTML file here
            assert(curr.con_type == ContentType::HTML);
            HtmlParser parser(curr.content);
            if (!parser.valid) [[unlikely]] {
                continue;
            }
            mut.lock();
            std::cout << curr.content << '\n';
            std::cout << curr.link << '\n';
            std::cout << "HTMLParser data:\n" << parser << '\n';
            mut.unlock();

            SPDLOG_INFO("[thread {}] parsed {} links from html [{}]", tid, parser.links.size(),
                        curr.link.link.cstr());

            processLinksToFrontier(parser.links, curr.link.data.dist_from_seed());

            auto action =
                shared.checkpoint_manager.addParsedPage(std::move(parser), std::move(curr.link));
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
