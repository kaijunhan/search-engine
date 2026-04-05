#pragma once

#include "HashTable.h"
#include "spdlog/spdlog.h"
#include <atomic>
#include <cstdint>
#include <sys/epoll.h>
#include <sys/eventfd.h>

template <typename T>
concept EpollFdType = std::is_enum_v<T> && requires { T::Wakeup; };

enum class DefaultFdType : bool { Wakeup, Default };

template <EpollFdType FdType>
class EpollLoop {
  public:
    EpollLoop(int max_inflight);

    ~EpollLoop();

    // add an fd and event to listen to
    void add(int fd, uint32_t events, FdType type);

    // modify an existing fd's event
    void mod(int fd, uint32_t events);

    // stop listening to this fd
    void remove(int fd);

    // handle up to MAX_EVENTS number of fds
    bool poll(int timeout_ms = 100);

    // stop this thread
    virtual void stop();

    // start this thread
    virtual void run();

    // wake this thread up
    void wake();

    virtual void onReadable(int fd) = 0;
    virtual void onWritable(int fd) = 0;
    virtual void onError(int fd) = 0;
    virtual void onIdle() = 0;

  private:
    static constexpr int MAX_EVENTS = 128;

    int wakeup_fd;
    int epoll_fd;

    Self::HashTable<int, FdType> tags;
    epoll_event events[MAX_EVENTS];
    std::atomic<bool> running;
};

template <EpollFdType FdType>
EpollLoop<FdType>::EpollLoop(int max_inflight)
    : tags([](const int a, const int b) { return a == b; },
           [](const int key) { return static_cast<uint64_t>(std::hash<int>{}(key)); },
           max_inflight * 1.5),
      running(true) {
    epoll_fd = epoll_create1(EPOLL_CLOEXEC);
    if (epoll_fd < 0) {
        throw std::runtime_error("epoll_create1 failed");
    }

    wakeup_fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (wakeup_fd < 0) {
        throw std::runtime_error("eventfd failed");
    }

    add(wakeup_fd, EPOLLIN, FdType::Wakeup);
}

template <EpollFdType FdType>
EpollLoop<FdType>::~EpollLoop() {
    ::close(wakeup_fd);
    ::close(epoll_fd);
}

template <EpollFdType FdType>
void EpollLoop<FdType>::add(int fd, uint32_t events, FdType type) {
    tags[fd] = type;
    SPDLOG_DEBUG("[EpollLoop] add fd={} events={} type={}", fd, events, static_cast<int>(type));
    epoll_event ev{};
    ev.events = events;
    ev.data.fd = fd;
    epoll_ctl(epoll_fd, EPOLL_CTL_ADD, fd, &ev);
}

template <EpollFdType FdType>
void EpollLoop<FdType>::mod(int fd, uint32_t events) {
    SPDLOG_DEBUG("[EpollLoop] mod fd={} events={}", fd, events);
    epoll_event ev{};
    ev.events = events;
    ev.data.fd = fd;
    epoll_ctl(epoll_fd, EPOLL_CTL_MOD, fd, &ev);
}

template <EpollFdType FdType>
void EpollLoop<FdType>::remove(int fd) {
    SPDLOG_DEBUG("[EpollLoop] remove fd={}", fd);
    epoll_ctl(epoll_fd, EPOLL_CTL_DEL, fd, nullptr);
    tags.erase(fd);
}

template <EpollFdType FdType>
bool EpollLoop<FdType>::poll(int timeout_ms) {
    int n = epoll_wait(epoll_fd, events, MAX_EVENTS, timeout_ms);
    if (n < 0 && errno != EINTR) {
        return false;
    }
    for (int i = 0; i < n; ++i) {
        int fd = events[i].data.fd;
        uint32_t ev = events[i].events;
        auto *tag_entry = tags.Find(fd);
        if (!tag_entry) {
            continue;
        }
        FdType type = tag_entry->value;
        if (type == FdType::Wakeup) {
            uint64_t val;
            read(wakeup_fd, &val, sizeof(val));
            continue;
        }
        if (ev & (EPOLLERR | EPOLLHUP | EPOLLRDHUP)) {
            // errors that are fine -> normally just terminate, but up to child to decide
            onError(fd);
            continue;
        }
        if (ev & EPOLLOUT) {
            onWritable(fd);
        } else if (ev & EPOLLIN) {
            onReadable(fd);
        } else {
            SPDLOG_WARN("[EpollLoop] unexpected event={} fd={}", ev, fd);
            onError(fd);
        }
    }
    return true;
}

template <EpollFdType FdType>
void EpollLoop<FdType>::stop() {
    running.store(false, std::memory_order_release);
}

template <EpollFdType FdType>
void EpollLoop<FdType>::run() {
    while (running.load(std::memory_order_acquire) && poll()) {
        onIdle();
    }
}

template <EpollFdType FdType>
void EpollLoop<FdType>::wake() {
    uint64_t val = 1;
    write(wakeup_fd, &val, sizeof(val));
}