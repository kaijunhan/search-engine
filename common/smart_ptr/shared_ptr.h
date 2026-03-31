#pragma once

#include <utility>
#include <atomic>

namespace Self {
    template <class T>
    class SharedPtr {
      public:
        T &operator*() const { 
            return *(container->data); 
        }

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
            if (!container){
                return;
            }
            // fetch_sub atomically replaces ref_count with ref_count-1 and returns the old value of ref_count
            if (container->ref_count.fetch_sub(1, std::memory_order_acq_rel) == 1) {
                delete container->data;
                delete container;
            }
            container = nullptr;
        }

        SharedPtr() : container(nullptr) {}
        ~SharedPtr() { 
            release();
        }

        SharedPtr(const SharedPtr & other){
            this->container = other.container;
            if (container){
                container->ref_count.fetch_add(1, std::memory_order_relaxed);
            }
        }

        SharedPtr &operator=(const SharedPtr & other) {
            if (this != &other) {
                release();
                container = other.container;
                if (container) {
                    container->ref_count.fetch_add(1, std::memory_order_relaxed);
                }
            }
            return *this;
        }

        SharedPtr(SharedPtr<T> &&other) noexcept : container(other.container) { other.container = nullptr; }
        SharedPtr<T> &operator=(SharedPtr<T> &&other) noexcept {
            if (this != &other) {
                release();
                container = other.container;
                other.container = nullptr;
            }
            return *this;
        }

        template <class... Args>
        static SharedPtr<T> make(Args &&...args) {
            return SharedPtr<T>(new T(std::forward<Args>(args)...));
        }

        operator bool() const { return container != nullptr && container->data != nullptr; }

        explicit SharedPtr(T *ptr): container(nullptr) {
            if (ptr){
                container = new SharedPtrContainer(ptr);
            }
        }

      private:
        struct SharedPtrContainer {
            T* data;
            std::atomic<size_t> ref_count;
            SharedPtrContainer(T* data_in): data(data_in), ref_count(1) {}
        };

        SharedPtrContainer *container;
    };
} // namespace Self