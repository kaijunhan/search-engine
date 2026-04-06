#include "workers.h"
#include "LinuxGet.h"
#include "epoll_crawler.h"
#include "html-parser/HtmlParser.h"
#include "lock.h"
#include "signals.h"
#include "types.h"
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

            switch (curr.type) {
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

            HtmlParser parser(curr.content.cstr(), curr.content.size());
            if (!parser.valid) [[unlikely]] {
                continue;
            }

            SPDLOG_INFO("[thread {}] parsed {} links from [{}]", tid, parser.links.size(),
                        curr.link.link.cstr());

            int new_links = 0;
            int bloom_hits = 0;
            int remote_links = 0;
            int discarded = 0;
            for (const auto &link_to_explore : parser.links) {
                auto link_data =
                    DiscoveredLink{{static_cast<uint8_t>(curr.link.data.dist_from_seed + 1)},
                                   std::move(link_to_explore.URL)};
                const auto hostname = link_data.getHostname();
                if (shared.banned_domain_list.Find(hostname) != nullptr) {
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
                SPDLOG_DEBUG("[thread {}] [{}]: tier {}", tid, link_data.link.cstr(),
                             toString(tier).cstr());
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
            SPDLOG_INFO("[thread {}] potential new_links={} discarded={} bloom_hits={} remote={}",
                        tid, new_links, discarded, bloom_hits, remote_links);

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
