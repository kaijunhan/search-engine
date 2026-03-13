#pragma once

#include <cstddef>

namespace Self {
    template <typename T>
    class vector {
      public:
        // Default Constructor
        // REQUIRES: Nothing
        // MODIFIES: *this
        // EFFECTS: Constructs an empty vector with _capacity 0
        vector();

        // Destructor
        // REQUIRES: Nothing
        // MODIFIES: Destroys *this
        // EFFECTS: Performs any neccessary clean up operations
        ~vector();

        // Resize Constructor
        // REQUIRES: Nothing
        // MODIFIES: *this
        // EFFECTS: Constructs a vector with _size num_elements,
        //    all default constructed
        vector(size_t num_elements);

        // Fill Constructor
        // REQUIRES: Capacity > 0
        // MODIFIES: *this
        // EFFECTS: Creates a vector with _size num_elements, all assigned to val
        vector(size_t num_elements, const T &val);

        // Copy Constructor
        // REQUIRES: Nothing
        // MODIFIES: *this
        // EFFECTS: Creates a clone of the vector other
        vector(const vector<T> &other);

        // Assignment operator
        // REQUIRES: Nothing
        // MODIFIES: *this
        // EFFECTS: Duplicates the state of other to *this
        vector operator=(const vector<T> &other);

        // Move Constructor
        // REQUIRES: Nothing
        // MODIFIES: *this, leaves other in a default constructed state
        // EFFECTS: Takes the data from other into a newly constructed vector
        vector(vector<T> &&other);

        // Move Assignment Operator
        // REQUIRES: Nothing
        // MODIFIES: *this, leaves otherin a default constructed state
        // EFFECTS: Takes the data from other in constant time
        vector operator=(vector<T> &&other);

        // REQUIRES: new_capacity > _capacity( )
        // MODIFIES: _capacity( )
        // EFFECTS: Ensures that the vector can contain _size( ) = new_capacity
        //    elements before having to reallocate
        void reserve(size_t newCapacity);

        // REQUIRES: Nothing
        // MODIFIES: Nothing
        // EFFECTS: Returns the number of elements in the vector
        size_t size() const;

        bool empty() const;

        T &back();

        // REQUIRES: Nothing
        // MODIFIES: Nothing
        // EFFECTS: Returns the maximum _size the vector can attain before resizing
        size_t capacity() const;

        // REQUIRES: 0 <= i < _size( )
        // MODIFIES: Allows modification of data[i]
        // EFFECTS: Returns a mutable reference to the i'th element
        T &operator[](size_t i);

        // REQUIRES: 0 <= i < _size( )
        // MODIFIES: Nothing
        // EFFECTS: Get a const reference to the ith element
        const T &operator[](size_t i) const;

        // REQUIRES: Nothing
        // MODIFIES: this, _size( ), _capacity( )
        // EFFECTS: Appends the element x to the vector, allocating
        //    additional space if neccesary
        void pushBack(const T &x);

        // REQUIRES: Nothing
        // MODIFIES: this, _size( )
        // EFFECTS: Removes the last element of the vector,
        //    leaving _capacity unchanged
        void popBack();

        // REQUIRES: Nothing
        // MODIFIES: Allows mutable access to the vector's contents
        // EFFECTS: Returns a mutable random access iterator to the
        //    first element of the vector
        T *begin();

        // REQUIRES: Nothing
        // MODIFIES: Allows mutable access to the vector's contents
        // EFFECTS: Returns a mutable random access iterator to
        //    one past the last valid element of the vector
        T *end();

        // REQUIRES: Nothing
        // MODIFIES: Nothing
        // EFFECTS: Returns a random access iterator to the first element of the vector
        const T *begin() const;

        // REQUIRES: Nothing
        // MODIFIES: Nothing
        // EFFECTS: Returns a random access iterator to
        //    one past the last valid element of the vector
        const T *end() const;

      private:
        size_t _size;
        size_t _capacity;
        T *_data;
    };

    // ------------------------------------------------------------------
    // Implementation
    // ------------------------------------------------------------------

    // Default Constructor
    template <typename T>
    vector<T>::vector() : _data(nullptr), _size(0), _capacity(0) {}

    // Destructor
    template <typename T>
    vector<T>::~vector() {
        // for (size_t i = 0; i < _size; ++i)
        // {
        //     _data[i].~T(); // we call the destructor explicitly because we used
        //     placement new
        // }

        _size = 0;
        _capacity = 0;
        delete[] _data;
    }

    // Resize Constructor
    template <typename T>
    vector<T>::vector(size_t num_elements) {
        _size = num_elements;
        _capacity = num_elements;
        _data = new T[num_elements];
    }

    // Fill Constructor
    template <typename T>
    vector<T>::vector(size_t num_elements, const T &val) {
        _size = num_elements;
        _capacity = num_elements;
        _data = new T[num_elements];

        for (size_t i = 0; i < num_elements; ++i) {
            _data[i] = val;
        }
    }

    // Copy Constructor
    template <typename T>
    vector<T>::vector(const vector<T> &other) {
        if (this == &other) {
            return;
        }

        _size = other._size;
        _capacity = other._capacity;
        _data = new T[other._capacity];
        for (auto i = 0; i < other._size; i++) {
            _data[i] = other[i];
        }
    }

    // Assignment operator
    template <typename T>
    vector<T> vector<T>::operator=(const vector<T> &other) {
        if (this == &other)
            return *this;

        delete[] _data;

        _data = new T[other._capacity];
        _size = other._size;
        _capacity = other._capacity;

        for (auto i = 0; i < other._size; i++) {
            _data[i] = other._data[i];
        }
        return *this;
    }

    // Move Constructor
    template <typename T>
    vector<T>::vector(vector<T> &&other) {
        _data = other._data;
        _size = other._size;
        _capacity = other._capacity;

        other._data = nullptr;
        other._size = 0;
        other._capacity = 0;
    }

    // Move Assignment Operator
    template <typename T>
    vector<T> vector<T>::operator=(vector<T> &&other) {
        if (this == &other) {
            return *this;
        }
        delete[] _data;
        _data = other._data;
        _size = other._size;
        _capacity = other._capacity;

        other._data = nullptr;
        other._size = 0;
        other._capacity = 0;
        return *this;
    }

    // Reserve
    template <typename T>
    void vector<T>::reserve(size_t newCapacity) {
        if (newCapacity <= _capacity) {
            return;
        }
        _capacity = newCapacity;
        T *newData = new T[newCapacity];
        for (size_t i = 0; i < _size; ++i) {
            newData[i] = _data[i];
        }

        delete[] _data;
        _data = newData;
    }

    // Size
    template <typename T>
    size_t vector<T>::size() const {
        return _size;
    }

    template <typename T>
    bool vector<T>::empty() const {
        return _size == 0;
    }

    template <typename T>
    T &vector<T>::back() {
        return _data[_size - 1];
    }

    // Capacity
    template <typename T>
    size_t vector<T>::capacity() const {
        return _capacity;
    }

    // Mutable Access
    template <typename T>
    T &vector<T>::operator[](size_t i) {
        // if (i > _size)
        // {
        //     throw std::runtime_error("index out of bounds access");
        // }
        return _data[i];
    }

    // Const Access
    template <typename T>
    const T &vector<T>::operator[](size_t i) const {
        // if (i > _size)
        // {
        //     throw std::runtime_error("index out of bounds access");
        // }
        return _data[i];
    }

    // PushBack
    template <typename T>
    void vector<T>::pushBack(const T &x) {
        if (_size == _capacity) {
            // _capacity *= 2;
            _capacity = (_capacity == 0) ? 1 : _capacity * 2;
            T *new_data = new T[_capacity];
            for (auto i = 0; i < _size; i++) {
                new_data[i] = _data[i];
            }
            delete[] _data;
            _data = new_data;
        }
        // new (&_data[_size++]) T(x);
        _data[_size++] = x;
    }

    // PopBack
    template <typename T>
    void vector<T>::popBack() {
        // if (_size == 0)
        // {
        //     throw std::runtime_error("popping empty vector");
        // }
        // _data[_size - 1].~T();
        --_size;
    }

    // Begin (Mutable)
    template <typename T>
    T *vector<T>::begin() {
        return _data;
    }

    // End (Mutable)
    template <typename T>
    T *vector<T>::end() {
        return _data + _size;
    }

    // Begin (Const)
    template <typename T>
    const T *vector<T>::begin() const {
        return _data;
    }

    // End (Const)
    template <typename T>
    const T *vector<T>::end() const {
        return _data + _size;
    }

} // namespace Self