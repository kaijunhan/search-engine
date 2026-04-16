#pragma once

#include "../vector_lib/VectorLib.h"
#include <cstddef>
#include <stdexcept>

namespace Self {
    template <typename T, typename Compare>
    class priority_queue {
      public:
        priority_queue();

        priority_queue(const Compare &comp);

        priority_queue(const Compare &comp, size_t initial_capacity);

        priority_queue(size_t initial_capacity);

        ~priority_queue() = default;

        // // Copy Constructor
        // // REQUIRES: Nothing
        // // MODIFIES: *this
        // // EFFECTS: Creates a clone of the priority_queue other
        // priority_queue(const priority_queue<T, Compare> &other);

        // // Assignment operator
        // // REQUIRES: Nothing
        // // MODIFIES: *this
        // // EFFECTS: Duplicates the state of other to *this
        // priority_queue operator=(const priority_queue<T, Compare> &other);

        // // Move Constructor
        // // REQUIRES: Nothing
        // // MODIFIES: *this, leaves other in a default constructed state
        // // EFFECTS: Takes the data from other into a newly constructed priority_queue
        // priority_queue(priority_queue<T, Compare> &&other);

        // // Move Assignment Operator
        // // REQUIRES: Nothing
        // // MODIFIES: *this, leaves otherin a default constructed state
        // // EFFECTS: Takes the data from other in constant time
        // priority_queue operator=(priority_queue<T, Compare> &&other);

        // REQUIRES: Nothing
        // MODIFIES: Nothing
        // EFFECTS: Returns the number of elements in the priority_queue
        size_t size() const;

        bool empty() const;

        // REQUIRES: Nothing
        // MODIFIES: this, _size( ), _capacity( )
        // EFFECTS: Inserts the element x into the priority_queue
        void push(const T &x);
        void push(T &&x);

        // REQUIRES: Nothing
        // MODIFIES: this, _size( )
        // EFFECTS: Removes the highest element of the priority_queue,
        //    leaving _capacity unchanged, and returns that element
        T pop();

        // REQUIRES: Priority_queue is nonempty
        // MODIFIES: Nothing
        // EFFECTS: Returns top element in priority_queue
        const T &top() const;

      private:
        Self::vector<T> heap;
        Compare comp;

        void shiftUp(size_t i) {
            while (i > 0) {
                size_t parent = (i - 1) / 2;
                if (comp(heap[i], heap[parent])) {
                    std::swap(heap[i], heap[parent]);
                    i = parent;
                } else {
                    break;
                }
            }
        }

        void shiftDown(size_t i) {
            size_t n = heap.size();

            while (true) {
                size_t left = 2 * i + 1;
                size_t right = 2 * i + 2;
                size_t best = i;

                if (left < n && comp(heap[left], heap[best])) {
                    best = left;
                }
                if (right < n && comp(heap[right], heap[best])) {
                    best = right;
                }
                if (best == i) {
                    break;
                }

                std::swap(heap[i], heap[best]);
                i = best;
            }
        }
    };

    // ------------------------------------------------------------------
    // Implementation
    // ------------------------------------------------------------------

    template <typename T, typename Compare>
    Self::priority_queue<T, Compare>::priority_queue() : heap(), comp() {}

    template <typename T, typename Compare>
    Self::priority_queue<T, Compare>::priority_queue(const Compare &comp) : heap(), comp(comp) {}

    template <typename T, typename Compare>
    Self::priority_queue<T, Compare>::priority_queue(const Compare &comp, size_t initial_capacity)
        : heap(), comp(comp) {
        heap.reserve(initial_capacity);
    }

    template <typename T, typename Compare>
    Self::priority_queue<T, Compare>::priority_queue(size_t initial_capacity) : heap(), comp() {
        heap.reserve(initial_capacity);
    }

    template <typename T, typename Compare>
    size_t Self::priority_queue<T, Compare>::size() const {
        return heap.size();
    }

    template <typename T, typename Compare>
    bool Self::priority_queue<T, Compare>::empty() const {
        return heap.empty();
    }

    template <typename T, typename Compare>
    void Self::priority_queue<T, Compare>::push(T &&x) {
        heap.pushBack(std::move(x));
        shiftUp(heap.size() - 1);
    }

    template <typename T, typename Compare>
    void Self::priority_queue<T, Compare>::push(const T &x) {
        heap.pushBack(x);
        shiftUp(heap.size() - 1);
    }

    template <typename T, typename Compare>
    T Self::priority_queue<T, Compare>::pop() {
        if (empty()) {
            throw std::out_of_range("Priority queue is empty");
        }
        T top_elem = std::move(heap[0]);

        if (size() == 1) {
            heap.popBack();
            return std::move(top_elem);
        }

        heap[0] = std::move(heap.back());
        heap.popBack();
        shiftDown(0);

        return std::move(top_elem);
    }

    template <typename T, typename Compare>
    const T &Self::priority_queue<T, Compare>::top() const {
        if (empty()) {
            throw std::out_of_range("Priority queue is empty");
        }
        return heap[0];
    }
} // namespace Self