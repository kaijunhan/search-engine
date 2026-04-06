#pragma once

#include <cstddef>
#include <utility>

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

        // Initializer Constructor
        // REQUIRES: Nothing
        // MODIFIES: *this
        // EFFECTS: Constructs a vector from given initializer list
        vector(std::initializer_list<T> list);

        // Assignment operator
        // REQUIRES: Nothing
        // MODIFIES: *this
        // EFFECTS: Duplicates the state of other to *this
        vector &operator=(const vector<T> &other);

        // Move Constructor
        // REQUIRES: Nothing
        // MODIFIES: *this, leaves other in a default constructed state
        // EFFECTS: Takes the data from other into a newly constructed vector
        vector(vector<T> &&other);

        // Move Assignment Operator
        // REQUIRES: Nothing
        // MODIFIES: *this, leaves otherin a default constructed state
        // EFFECTS: Takes the data from other in constant time
        vector &operator=(vector<T> &&other);

        // REQUIRES: new_capacity > _capacity( )
        // MODIFIES: _capacity( )
        // EFFECTS: Ensures that the vector can contain _size( ) = new_capacity
        //    elements before having to reallocate
        void reserve(size_t newCapacity);

        void resize(size_t size, const T &val);
        void resize(size_t size);

        void clear();

        // REQUIRES: Nothing
        // MODIFIES: Nothing
        // EFFECTS: Returns the number of elements in the vector
        size_t size() const;

        bool empty() const;

        T &back();

        T *data();

        const T *data() const;

        T *insert(T *pos, const T &value);
        T *insert(T *pos, T &&value);
        T *insert(T *pos, const T *start, const T *end);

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
        void pushBack(T &&x);

        template <class... Args>
        void emplaceBack(Args &&...args);

        // REQUIRES: Nothing
        // MODIFIES: this, _size( )
        // EFFECTS: Removes the last element of the vector,
        //    leaving _capacity unchanged
        T popBack();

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

        void freeData();
    };

    // ------------------------------------------------------------------
    // Implementation
    // ------------------------------------------------------------------

    // Default Constructor
    template <typename T>
    vector<T>::vector() : _data(nullptr), _size(0), _capacity(0) {}

    template <typename T>
    void vector<T>::freeData() {
        if (_data == nullptr) {
            return;
        }
        for (size_t i = 0; i < _size; ++i) {
            _data[i].~T();
        }
        operator delete[](_data);
    }

    // Destructor
    template <typename T>
    vector<T>::~vector() {
        freeData();
        _size = 0;
        _capacity = 0;
    }

    // Resize Constructor
    template <typename T>
    vector<T>::vector(size_t num_elements) {
        _size = num_elements;
        _capacity = num_elements;
        _data = static_cast<T *>(operator new[](num_elements * sizeof(T)));
        // default construct elems
        for (size_t i = 0; i < num_elements; ++i) {
            new (&_data[i]) T();
        }
    }

    // Fill Constructor
    template <typename T>
    vector<T>::vector(size_t num_elements, const T &val) {
        _size = num_elements;
        _capacity = num_elements;
        _data = static_cast<T *>(operator new[](num_elements * sizeof(T)));
        for (size_t i = 0; i < num_elements; ++i) {
            new (&_data[i]) T(val);
        }
    }

    // Copy Constructor
    template <typename T>
    vector<T>::vector(const vector<T> &other) {
        _size = other._size;
        _capacity = other._capacity;
        _data = static_cast<T *>(operator new[](other._capacity * sizeof(T)));
        for (size_t i = 0; i < other._size; i++) {
            new (&_data[i]) T(other[i]);
        }
    }

    // Initializer List Construction
    template <typename T>
    vector<T>::vector(std::initializer_list<T> list) {
        _size = list.size();
        _capacity = list.size();
        _data = static_cast<T *>(operator new[](list.size() * sizeof(T)));
        for (const T *ptr = list.begin(); ptr != list.end(); ptr++) {
            new (&_data[ptr - list.begin()]) T(*ptr);
        }
    }

    // Assignment operator
    template <typename T>
    vector<T> &vector<T>::operator=(const vector<T> &other) {
        if (this == &other) {
            return *this;
        }
        freeData();

        _data = static_cast<T *>(operator new[](other._capacity * sizeof(T)));
        _size = other._size;
        _capacity = other._capacity;

        for (size_t i = 0; i < other._size; i++) {
            new (&_data[i]) T(other._data[i]);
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
    vector<T> &vector<T>::operator=(vector<T> &&other) {
        if (this == &other) {
            return *this;
        }
        freeData();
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
        T *newData = static_cast<T *>(operator new[](_capacity * sizeof(T)));
        for (size_t i = 0; i < _size; ++i) {
            new (&newData[i]) T(std::move(_data[i]));
            _data[i].~T(); // clean up any resources after moving them
        }

        operator delete[](_data);
        _data = newData;
    }

    template <typename T>
    void vector<T>::resize(size_t size, const T &val) {
        if (size <= _size) {
            for (size_t i = size; i < _size; ++i) {
                _data[i].~T();
            }
            _size = size;
            return;
        }
        if (size > _capacity) {
            // regrow needed
            reserve(size);
        }
        for (; _size < size; ++_size) {
            new (&_data[_size]) T(val);
        }
    }

    template <typename T>
    void vector<T>::resize(size_t size) {
        if (size <= _size) {
            for (size_t i = size; i < _size; ++i) {
                _data[i].~T();
            }
            _size = size;
            return;
        }
        if (size > _capacity) {
            reserve(size);
        }
        for (; _size < size; ++_size) {
            new (&_data[_size]) T();
        }
    }

    template <typename T>
    void vector<T>::clear() {
        for (size_t i = 0; i < _size; ++i) {
            _data[i].~T();
        }
        _size = 0;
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

    template <typename T>
    T *vector<T>::data() {
        return _data;
    }

    template <typename T>
    const T *vector<T>::data() const {
        return _data;
    }
    template <typename T>
    T *vector<T>::insert(T *pos, const T &value) {
        return insert(pos, T(value));
    }

    template <typename T>
    T *vector<T>::insert(T *pos, T &&value) {
        size_t index = pos - _data;
        if (_size == _capacity) {
            reserve((_capacity == 0) ? 1 : _capacity * 2);
        }
        for (size_t i = _size; i > index; --i) {
            new (_data + i) T(std::move(_data[i - 1]));
            _data[i - 1].~T();
        }
        new (_data + index) T(std::move(value));
        ++_size;
        return _data + index;
    }

    template <typename T>
    T *vector<T>::insert(T *pos, const T *start, const T *end) {
        if (start == end) {
            return pos;
        }

        const size_t insert_count = end - start;
        const size_t insert_idx = pos - _data;

        if (_size + insert_count > _capacity) {
            size_t new_capacity = (_capacity == 0) ? insert_count : _capacity * 2;
            while (new_capacity < _size + insert_count) {
                new_capacity *= 2;
            }
            _capacity = new_capacity;
            T *new_data = static_cast<T *>(operator new[](_capacity * sizeof(T)));
            // move old elems up to insert_idx
            for (size_t i = 0; i < insert_idx; ++i) {
                new (&new_data[i]) T(std::move(_data[i]));
                _data[i].~T();
            }
            // copy new elems
            for (size_t i = 0; i < insert_count; ++i) {
                new (&new_data[insert_idx + i]) T(start[i]);
            }
            // move remaining old elems to the end
            for (size_t i = insert_idx; i < _size; ++i) {
                new (&new_data[i + insert_count]) T(std::move(_data[i]));
                _data[i].~T();
            }
            operator delete[](_data);
            _data = new_data;
            _size += insert_count;
            return _data + insert_idx;
        }
        // shift existing elements right to make room
        for (size_t i = _size; i > insert_idx; --i) {
            new (&_data[i + insert_count - 1]) T(std::move(_data[i - 1]));
            _data[i - 1].~T();
        }

        // copy insert elements into gap
        for (size_t i = 0; i < insert_count; ++i) {
            new (&_data[insert_idx + i]) T(start[i]);
        }

        _size += insert_count;
        return _data + insert_idx;
    }

    // Capacity
    template <typename T>
    size_t vector<T>::capacity() const {
        return _capacity;
    }

    // Mutable Access
    template <typename T>
    T &vector<T>::operator[](size_t i) {
        return _data[i];
    }

    // Const Access
    template <typename T>
    const T &vector<T>::operator[](size_t i) const {
        return _data[i];
    }

    // PushBack
    template <typename T>
    void vector<T>::pushBack(const T &x) {
        if (_size == _capacity) {
            T copy = x; // to solve self reference case v[n] = v[0], v[0] is invalidated otherwise
            reserve((_capacity == 0) ? 1 : _capacity * 2);
            new (&_data[_size++]) T(std::move(copy));
        } else {
            new (&_data[_size++]) T(x);
        }
    }

    template <typename T>
    void vector<T>::pushBack(T &&x) {
        if (_size == _capacity) {
            T copy = std::move(x);
            reserve((_capacity == 0) ? 1 : _capacity * 2);
            new (&_data[_size++]) T(std::move(copy));
        } else {
            new (&_data[_size++]) T(std::move(x));
        }
    }

    template <typename T>
    template <class... Args>
    void vector<T>::emplaceBack(Args &&...args) {
        if (_size == _capacity) {
            reserve((_capacity == 0) ? 1 : _capacity * 2);
        }
        new (&_data[_size]) T(std::forward<Args>(args)...);
        ++_size;
    }

    // PopBack
    template <typename T>
    T vector<T>::popBack() {
        --_size;
        T tmp = std::move(_data[_size]);
        _data[_size].~T();
        return tmp;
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