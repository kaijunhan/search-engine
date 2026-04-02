// #include "workers.h"
// #include "HtmlParser.h"
// #include "crawler.h"
// #include "signals.h"
// #include <cassert>
// #include <netdb.h>
// #include <pthread.h>
// #include <spdlog/spdlog.h>
// #include <sys/socket.h>
// #include <unistd.h>

// void *crawlerThread(void *arg) {
//     auto *state = reinterpret_cast<CrawlerThreadArgs *>(arg);
//     auto tid = state->tid;
//     auto config = state->config;
//     auto &shared = state->shared_state;

//     delete state;
//     Crawler crawler;

//     SPDLOG_INFO("[thread {}] started", tid);

//     while (true) {
//         auto [q_num, data] = shared.selection_queues.getNext(tid);
//         if (!data.has_value()) {
//             Self::LockGuard signal_guard(shared.signal_mutex);
//             if (shared.signal == MainThreadSignal::None) {
//                 shared.signal = MainThreadSignal::Refill;
//                 shared.signal_cv.signal();
//             }
//             while (shared.signal == MainThreadSignal::Refill) {
//                 shared.refill_done_cv.wait(shared.signal_mutex);
//             }
//             if (shared.signal == MainThreadSignal::Empty ||
//                 shared.signal == MainThreadSignal::Done) {
//                 break;
//             }
//             continue;
//         }

//         {
//             auto &dist = data->data.dist_from_seed;
//             auto &link = data->link;
//             SPDLOG_INFO("[thread {}] crawling: [{}] dist={}", tid, link.cstr(), (int)dist);

//             auto [type, crawl_result] = crawler.crawl(link);
//             if (type == CrawlResult::Type::Error) {
//                 SPDLOG_WARN("[thread {}] crawl failed on [{}]: {}", tid, link.cstr(),
//                             crawl_result.cstr());
//                 continue;
//             }

//             SPDLOG_INFO("[thread {}] crawl ok: [{}] response_size={}", tid, link.cstr(),
//                         crawl_result.size());

//             HtmlParser parser(crawl_result.cstr(), crawl_result.size());
//             if (!parser.valid) [[unlikely]] {
//                 continue;
//             }

//             SPDLOG_INFO("[thread {}] parsed {} links from [{}]", tid, parser.links.size(),
//                         link.cstr());

//             if (dist < max_seed_dist_depth) {
//                 int new_links = 0;
//                 int bloom_hits = 0;
//                 int remote_links = 0;
//                 for (const auto &link_to_explore : parser.links) {
//                     auto link_data =
//                         DiscoveredLink{{static_cast<uint8_t>(dist + 1)}, link_to_explore.URL};
//                     if (!shared.selection_queues.isLocal(link_data.getHostname())) {
//                         shared.selection_queues.insertRemote(std::move(link_data));
//                         remote_links++;
//                         continue;
//                     }
//                     {
//                         Self::LockGuard guard(shared.frontier_bloom_mutex);
//                         if (shared.frontier_bloom_filter.contains(link_to_explore.URL)) {
//                             bloom_hits++;
//                             continue;
//                         }
//                         shared.frontier_bloom_filter.insert(link_to_explore.URL);
//                     }
//                     shared.frontier_store.insert(link_data, link_data.getLinkTier());
//                     new_links++;
//                 }
//                 SPDLOG_INFO("[thread {}] potential new_links={} bloom_hits={} remote={}", tid,
//                             new_links, bloom_hits, remote_links);
//             } else {
//                 SPDLOG_INFO("[thread {}] max seed distance depth reached, ignoring outgoing
//                 links",
//                             tid);
//             }

//             auto action =
//                 shared.checkpoint_manager.addParsedPage(std::move(parser),
//                 std::move(data.value()));
//             bool should_exit = false;
//             switch (action) {
//             case WorkerAction::ExitAndSignalDone: {
//                 Self::LockGuard signal_guard(shared.signal_mutex);
//                 if (shared.signal != MainThreadSignal::Done) {
//                     shared.signal = MainThreadSignal::Done;
//                     shared.signal_cv.signal();
//                 }
//                 [[fallthrough]];
//             }
//             case WorkerAction::Exit:
//                 should_exit = true;
//                 [[fallthrough]];
//             case WorkerAction::Continue:
//                 break;
//             }
//             if (should_exit) {
//                 break;
//             }
//         }
//     }

//     SPDLOG_INFO("[thread {}] exiting", tid);
//     return nullptr;
// }

// bool recvAll(int fd, char *buf, size_t len) {
//     size_t size = 0;
//     while (size < len) {
//         ssize_t n = recv(fd, buf + size, len - size, 0);
//         if (n <= 0) {
//             return false;
//         }
//         size += n;
//     }
//     return true;
// }

// void *peerHandlerThread(void *arg) {
//     auto *args = reinterpret_cast<PeerHandlerArgs *>(arg);
//     int peer_fd = args->peer_fd;
//     FrontierStore &frontier_store = args->frontier_store;
//     delete args;

//     char buf[2048];
//     uint16_t count;
//     if (!recvAll(peer_fd, reinterpret_cast<char *>(&count), sizeof(count))) {
//         close(peer_fd);
//         return nullptr;
//     }
//     SPDLOG_INFO("[peer_handler] expecting {} links", count);
//     uint16_t received = 0;
//     for (uint16_t i = 0; i < count; ++i) {
//         uint16_t sz;
//         if (!recvAll(peer_fd, reinterpret_cast<char *>(&sz), sizeof(sz))) {
//             break;
//         }
//         assert(sz <= sizeof(buf));
//         if (!recvAll(peer_fd, buf, sz)) {
//             break;
//         }
//         auto link = DiscoveredLink::read(buf, buf + sz);
//         frontier_store.insert(link, link.getLinkTier());
//         ++received;
//     }
//     SPDLOG_INFO("[peer_handler] done: inserted {}/{} links", received, count);
//     close(peer_fd);
//     return nullptr;
// }

// void *receiverThread(void *arg) {
//     auto *args = reinterpret_cast<ReceiverArgs *>(arg);
//     SPDLOG_INFO("[receiver] started");
//     constexpr int timeout_duration_ms = 500;
//     while (!args->receiver_done.load(std::memory_order_relaxed)) {
//         struct pollfd pfd = {args->listen_fd, POLLIN, 0};
//         if (poll(&pfd, 1, timeout_duration_ms) <= 0 || !(pfd.revents & POLLIN)) {
//             continue;
//         }

//         int peer_fd = accept(args->listen_fd, nullptr, nullptr);
//         if (peer_fd < 0) {
//             continue;
//         }

//         auto *handler_args = new PeerHandlerArgs{peer_fd, args->frontier_store};
//         pthread_t tid;
//         pthread_attr_t attr;
//         pthread_attr_init(&attr);
//         pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
//         if (pthread_create(&tid, &attr, peerHandlerThread, handler_args) != 0) {
//             SPDLOG_ERROR("[receiver] failed to spawn handler thread");
//             close(peer_fd);
//             delete handler_args;
//         }
//         pthread_attr_destroy(&attr);
//     }
//     SPDLOG_INFO("[receiver] exiting");
//     return nullptr;
// }

// SenderBackoffTimer::SenderBackoffTimer() : delay_ms(100), next_send_ms(0) {};

// void SenderBackoffTimer::success() {
//     delay_ms = 100;
//     next_send_ms = 0;
// }

// void SenderBackoffTimer::failure() {
//     // use exponential backoff here, and we next send when ready
//     delay_ms = std::min(delay_ms * 2, max_delay_ms);
//     next_send_ms = now() + delay_ms;
// }

// bool SenderBackoffTimer::ready() { return now() >= next_send_ms; }

// uint64_t SenderBackoffTimer::now() {
//     return std::chrono::duration_cast<std::chrono::milliseconds>(
//                std::chrono::steady_clock::now().time_since_epoch())
//         .count();
// }

// bool tryDrainRemoteBucket(SelectionQueues &queues, int target, const PeerHost &peer) {
//     if (queues.remoteBucketSize(target) == 0) {
//         return false;
//     }
//     addrinfo hints{};
//     hints.ai_family = AF_INET;
//     hints.ai_socktype = SOCK_STREAM;
//     addrinfo *res = nullptr;
//     if (getaddrinfo(peer.host.cstr(), Self::to_string(peer.port).cstr(), &hints, &res) != 0 ||
//         res == nullptr) {
//         return false;
//     }
//     int fd = socket(AF_INET, SOCK_STREAM, 0);
//     if (fd < 0) {
//         freeaddrinfo(res);
//         return false;
//     }
//     int flags = fcntl(fd, F_GETFL, 0);
//     fcntl(fd, F_SETFL, flags | O_NONBLOCK); // set non-blocking connect flag

//     int ret = connect(fd, res->ai_addr, res->ai_addrlen);
//     if (ret < 0 && errno != EINPROGRESS) {
//         SPDLOG_WARN("[sender {}] connect failed: {}", target, strerror(errno));
//         close(fd);
//         freeaddrinfo(res);
//         return false;
//     }

//     static constexpr auto timeout_limit_ms = 3000;

//     if (ret != 0) {
//         struct pollfd pfd{fd, POLLOUT, 0};
//         if (poll(&pfd, 1, timeout_limit_ms) <= 0 || !(pfd.revents & POLLOUT)) {
//             SPDLOG_WARN("[sender {}] connect timed out to {}:{}", target, peer.host.cstr(),
//                         peer.port);
//             close(fd);
//             freeaddrinfo(res);
//             return false;
//         }
//         int err = 0;
//         socklen_t errlen = sizeof(err);
//         getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &errlen);
//         if (err != 0) {
//             SPDLOG_WARN("[sender {}] connect error: {}", target, strerror(err));
//             close(fd);
//             freeaddrinfo(res);
//             return false;
//         }
//     }

//     fcntl(fd, F_SETFL, flags);
//     struct timeval tv{.tv_sec = 3, .tv_usec = 0};
//     setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

//     queues.drainAndSend(target, fd);
//     close(fd);
//     freeaddrinfo(res);
//     return true;
// }

// void *senderThread(void *arg) {
//     auto *args = reinterpret_cast<SenderArgs *>(arg);
//     const auto target = args->target;
//     const auto peer = args->peer;
//     auto &selection_queues = args->shared_state.selection_queues;
//     auto &sync_entry = args->shared_state.sender_sync[target];
//     delete args;

//     SPDLOG_INFO("[sender {}] started", target);
//     Self::LockGuard guard(sync_entry.mutex);
//     while (sync_entry.action != SenderAction::Exit) {
//         while (sync_entry.action == SenderAction::Wait) {
//             sync_entry.cv.wait(sync_entry.mutex);
//         }
//         if (sync_entry.action == SenderAction::Exit) {
//             break;
//         }
//         sync_entry.action = SenderAction::Wait;
//         guard.unlock();
//         bool success = tryDrainRemoteBucket(selection_queues, target, peer);
//         guard.lock();
//         if (success) {
//             sync_entry.timer.success();
//         } else {
//             // this allows exponential backoff
//             sync_entry.timer.failure();
//         }
//     }

//     SPDLOG_INFO("[sender {}] exiting", target);
//     return nullptr;
// }
