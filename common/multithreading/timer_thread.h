#pragma once
#include <atomic>
#include <concepts>

template <typename T>
    requires std::invocable<T>
struct TimerThreadArgs {
    int retry_delay_ms;
    std::atomic<bool> shutdown_signal;
    T *callback;
};

template <typename T>
    requires std::invocable<T>
void *timerThread(void *arg) {
    auto *args = reinterpret_cast<TimerThreadArgs<T> *>(arg);
    while (!args->shutdown_signal.load(std::memory_order_acquire)) {
        (*args->callback)();
        usleep(args->retry_delay_ms * 1000);
    }
    return nullptr;
}