#pragma once
#include <cassert>
#include <cstdint>
#include <new>
#include <stdexcept>
#include <utility>

template <class T>
class CircularBuffer {
  public:
    CircularBuffer(uint32_t initial_capacity = 0)
        : front(0), back(0), capacity(initial_capacity), _size(0), buffer(nullptr) {
        if (initial_capacity > 0) {
            buffer = static_cast<T *>(operator new[](capacity * sizeof(T)));
        }
    }

    CircularBuffer(const CircularBuffer &) = delete;
    CircularBuffer &operator=(const CircularBuffer &) = delete;

    CircularBuffer(CircularBuffer &&other) noexcept
        : front(other.front), back(other.back), capacity(other.capacity), _size(other._size),
          buffer(other.buffer) {
        other.front = 0;
        other.back = 0;
        other.capacity = 0;
        other._size = 0;
        other.buffer = nullptr;
    }

    CircularBuffer &operator=(CircularBuffer &&other) noexcept {
        if (this == &other) {
            return *this;
        }

        for (uint32_t i = 0; i < _size; ++i) {
            buffer[(front + i) % capacity].~T();
        }
        operator delete[](buffer);

        front = other.front;
        back = other.back;
        capacity = other.capacity;
        _size = other._size;
        buffer = other.buffer;

        other.front = 0;
        other.back = 0;
        other.capacity = 0;
        other._size = 0;
        other.buffer = nullptr;
        return *this;
    }

    ~CircularBuffer() {
        for (uint32_t i = 0; i < _size; ++i) {
            buffer[(front + i) % capacity].~T();
        }
        operator delete[](buffer);
    }

    inline size_t size() const { return _size; }

    T &operator[](uint32_t index) {
        assert(index < _size);
        return buffer[(front + index) % capacity];
    }

    void reserve(uint32_t new_capacity) {
        if (new_capacity > capacity) {
            reallocate(new_capacity);
        }
    }

    void resize(uint32_t new_size) {
        static_assert(std::is_default_constructible_v<T>,
                      "resize requires T to be default constructible");
        if (new_size == _size) {
            return;
        }
        if (new_size < _size) {
            for (uint32_t i = new_size; i < _size; ++i) {
                buffer[(front + i) % capacity].~T();
            }
            _size = new_size;
            back = (front + _size) % capacity;
        } else {
            if (new_size > capacity) {
                growCapacity(new_size);
            }
            for (uint32_t i = _size; i < new_size; ++i) {
                new (&buffer[(front + i) % capacity]) T();
            }
            _size = new_size;
            back = (front + _size) % capacity;
        }
    }

    template <typename... Args>
    void emplace(Args &&...args) {
        if (_size == capacity) {
            doubleBufferCapacity();
        }
        new (&buffer[back]) T(std::forward<Args>(args)...);
        back = (back + 1) % capacity;
        ++_size;
    }

    template <typename U>
    void push(U &&val) {
        emplace(std::forward<U>(val));
    }

    void pop() {
        if (_size == 0) {
            throw std::runtime_error("Cannot pop from an empty buffer");
        }
        buffer[front].~T();
        front = (front + 1) % capacity;
        --_size;
    }

    T pull() {
        if (_size == 0) {
            throw std::runtime_error("Cannot pop from an empty buffer");
        }
        T res = std::move(buffer[front]);
        buffer[front].~T();
        front = (front + 1) % capacity;
        --_size;
        return res;
    }

  private:
    uint32_t front, back;
    uint32_t capacity, _size;
    T *buffer;

    void growCapacity(uint32_t min_capacity) {
        uint32_t new_capacity = capacity == 0 ? 1 : capacity;
        while (new_capacity < min_capacity) {
            new_capacity *= 2;
        }
        reallocate(new_capacity);
    }

    void doubleBufferCapacity() { growCapacity(capacity * 2); }

    void reallocate(uint32_t new_capacity) {
        T *new_buffer = static_cast<T *>(operator new[](new_capacity * sizeof(T)));
        for (uint32_t i = 0; i < _size; ++i) {
            new (&new_buffer[i]) T(std::move(buffer[(front + i) % capacity]));
            buffer[(front + i) % capacity].~T();
        }
        operator delete[](buffer);
        buffer = new_buffer;
        capacity = new_capacity;
        front = 0;
        back = _size;
    }
};