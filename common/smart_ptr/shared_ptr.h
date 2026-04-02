#pragma once

#include <atomic>
#include <utility>

namespace Self {

    template <class T>
    struct DefaultDeleter {
        void operator()(T *ptr) const { delete ptr; }
    };

    template <class T, class Deleter = DefaultDeleter<T>>
    class SharedPtr {
      public:
        T &operator*() const { return *(container->data); }

        T *operator->() const {
            if (!container) {
                return nullptr;
            }
            return container->data;
        }

        T *get() const {
            if (!container) {
                return nullptr;
            }
            return container->data;
        }

        void release() {
            if (!container) {
                return;
            }
            // fetch_sub atomically replaces ref_count with ref_count-1 and returns the old value of
            // ref_count
            if (container->ref_count.fetch_sub(1, std::memory_order_acq_rel) == 1) {
                container->deleter(container->data);
                delete container;
            }
            container = nullptr;
        }

        SharedPtr() : container(nullptr) {}
        ~SharedPtr() { release(); }

        SharedPtr(const SharedPtr &other) : container(other.container) {
            if (container) {
                container->ref_count.fetch_add(1, std::memory_order_relaxed);
            }
        }

        SharedPtr &operator=(const SharedPtr &other) {
            if (this != &other) {
                release();
                container = other.container;
                if (container) {
                    container->ref_count.fetch_add(1, std::memory_order_relaxed);
                }
            }
            return *this;
        }

        SharedPtr(SharedPtr &&other) noexcept : container(other.container) {
            other.container = nullptr;
        }

        SharedPtr &operator=(SharedPtr &&other) noexcept {
            if (this != &other) {
                release();
                container = other.container;
                other.container = nullptr;
            }
            return *this;
        }

        template <class... Args>
        static SharedPtr<T, Deleter> make(Args &&...args) {
            return SharedPtr<T, Deleter>(new T(std::forward<Args>(args)...), Deleter{});
        }

        // construct with custom deleter
        SharedPtr(T *ptr, Deleter d) : container(nullptr) {
            if (ptr) {
                container = new SharedPtrContainer(ptr, std::move(d));
            }
        }

        // construct with default deleter
        explicit SharedPtr(T *ptr) : container(nullptr) {
            if (ptr) {
                container = new SharedPtrContainer(ptr, Deleter{});
            }
        }

        operator bool() const { return container != nullptr && container->data != nullptr; }
        bool operator==(std::nullptr_t) const { return !container || !container->data; }

      private:
        struct SharedPtrContainer {
            T *data;
            std::atomic<size_t> ref_count;
            Deleter deleter;
            SharedPtrContainer(T *data_in, Deleter d)
                : data(data_in), ref_count(1), deleter(std::move(d)) {}
        };

        SharedPtrContainer *container;
    };

} // namespace Self