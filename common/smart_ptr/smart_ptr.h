#pragma once

#include <utility>
namespace Self {
    template <class T>
    struct SharedDefaultDeleter {
        void operator()(T *ptr) const { delete ptr; }
    };

    template <class T>
    struct SharedDefaultDeleter<T[]> {
        void operator()(T *ptr) const { delete[] ptr; }
    };

    template <class T, class Deleter = SharedDefaultDeleter<T>>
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
        ~UniquePtr() {
            if (data)
                Deleter{}(data);
        }

        // delete copy constructor and copy assignment
        UniquePtr(const UniquePtr &) = delete;
        UniquePtr &operator=(const UniquePtr &) = delete;

        UniquePtr(UniquePtr<T> &&other) noexcept : data(other.data) { other.data = nullptr; }
        UniquePtr<T> &operator=(UniquePtr<T> &&other) noexcept {
            if (this != &other) {
                if (data != nullptr) {
                    Deleter{}(data);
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
                Deleter{}(data);
            ;
            data = other.release();
            return *this;
        }

        template <class... Args>
        static UniquePtr<T> make(Args &&...args) {
            return UniquePtr<T>(new T(std::forward<Args>(args)...));
        }

        operator bool() const { return data != nullptr; }
        bool operator==(std::nullptr_t) const { return data == nullptr; }
        bool operator!=(std::nullptr_t) const { return data != nullptr; }

        explicit UniquePtr(T *ptr) : data(ptr) {}

      private:
        T *data;
    };

    template <class T>
    class UniquePtr<T[]> {
      public:
        T &operator[](std::size_t i) const { return data[i]; }
        T *get() const { return data; }

        UniquePtr() : data(nullptr) {}
        ~UniquePtr() { delete[] data; }

        UniquePtr(const UniquePtr &) = delete;
        UniquePtr &operator=(const UniquePtr &) = delete;

        UniquePtr(UniquePtr &&other) noexcept : data(other.data) { other.data = nullptr; }
        UniquePtr &operator=(UniquePtr &&other) noexcept {
            if (this != &other) {
                delete[] data;
                data = other.data;
                other.data = nullptr;
            }
            return *this;
        }

        static UniquePtr<T[]> make(std::size_t size) { return UniquePtr<T[]>(new T[size]); }

        operator bool() const { return data != nullptr; }

      private:
        explicit UniquePtr(T *ptr) : data(ptr) {}
        T *data;
    };

} // namespace Self