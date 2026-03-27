#pragma once

#include <utility>
namespace Self {
    template <class T>
    class UniquePtr {
      public:
        T &operator*() const { return *data; }

        T *operator->() const { return data; }

        T *get() const { return data; }

        T *release() {
            T *tmp = data;
            data = nullptr;
            return tmp;
        }

        UniquePtr() : data(nullptr) {}
        ~UniquePtr() { delete data; }
        // delete copy constructor and copy assignment
        UniquePtr(const UniquePtr &) = delete;
        UniquePtr &operator=(const UniquePtr &) = delete;

        UniquePtr(UniquePtr<T> &&other) noexcept : data(other.data) { other.data = nullptr; }
        UniquePtr<T> &operator=(UniquePtr<T> &&other) noexcept {
            if (this != &other) {
                if (data != nullptr) {
                    delete data;
                }
                data = other.data;
                other.data = nullptr;
            }
            return *this;
        }

        // Converting move constructor: allows UniquePtr<Derived> -> UniquePtr<Base>
        template <class U>
        UniquePtr(UniquePtr<U> &&other) noexcept : data(other.release()) {}

        template <class U>
        UniquePtr<T> &operator=(UniquePtr<U> &&other) noexcept {
            if (data != nullptr)
                delete data;
            data = other.release();
            return *this;
        }

        template <class... Args>
        static UniquePtr<T> make(Args &&...args) {
            return UniquePtr<T>(new T(std::forward<Args>(args)...));
        }

        operator bool() const { return data != nullptr; }

        explicit UniquePtr(T *ptr) : data(ptr) {}

      private:
        T *data;
    };
} // namespace Self