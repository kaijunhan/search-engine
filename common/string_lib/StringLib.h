#pragma once

#include "../vector_lib/VectorLib.h"
#include <cassert>
#include <cstddef>  // for size_t
#include <cstring>  // for memcpy
#include <iostream> // for ostream
#include <string>

#define INIT_CAPACITY 8;

namespace Self {
    class string_view;

    class string {
      public:
        static const size_t npos = -1;

        // Default Constructor
        // REQUIRES: Nothing
        // MODIFIES: *this
        // EFFECTS: Creates an empty string
        string() {
            _size = 0;
            _capacity = INIT_CAPACITY;
            arr = new char[_capacity];
            arr[0] = '\0';
        }

        // string Literal / C string Constructor
        // REQUIRES: cstr is a null terminated C style string
        // MODIFIES: *this
        // EFFECTS: Creates a string with equivalent contents to cstr
        string(const char *cstr) {
            _size = strlen(cstr);
            _capacity = _size + 1;
            arr = new char[_capacity];
            memcpy(arr, cstr, _capacity);
        }

        string(const char *cstr, size_t n) {
            _size = n;
            _capacity = n + 1;
            arr = new char[_capacity];
            memcpy(arr, cstr, n);
            arr[_size] = '\0';
        }

        string(const char *cstr, const char *end) {
            if (!cstr || !end || end < cstr) {
                _size = 0;
                _capacity = 1;
                arr = new char[1];
                arr[0] = '\0';
                return;
            }

            auto len = static_cast<size_t>(end - cstr);
            _size = len;
            _capacity = len + 1;
            arr = new char[_capacity];
            memcpy(arr, cstr, len);
            arr[_size] = '\0';
        }

        string(string_view other);

        string(const string &other) { initFrom(other); }

        string(string &&other) noexcept
            : _size(other._size), _capacity(other._capacity), arr(other.arr) {
            other._size = 0;
            other._capacity = 0;
            other.arr = nullptr;
        }

        string &operator=(string &&other) noexcept {
            if (this != &other) {
                // delete self and take over other
                delete[] arr;
                arr = other.arr;
                _size = other._size;
                _capacity = other._capacity;
                // reset other for safety
                other.arr = nullptr;
                other._size = 0;
                other._capacity = 0;
            }
            return *this;
        }

        string(const std::string &other) {
            _size = other.size();
            _capacity = _size + 1;
            arr = new char[_capacity];
            memcpy(arr, other.data(), _size);
            arr[_size] = '\0';
        }

        string(size_t n, char c = '\0') {
            _size = n;
            _capacity = n + 1;
            arr = new char[_capacity];
            for (int i = 0; i < n; ++i) {
                arr[i] = c;
            }
            arr[_size] = '\0';
        }

        ~string() { delete[] arr; }

        string &operator=(const string &other) {
            if (this == &other) {
                return *this;
            }
            delete[] arr;
            initFrom(other);
            return *this;
        }

        // Size
        // REQUIRES: Nothing
        // MODIFIES: Nothing
        // EFFECTS: Returns the number of characters in the string
        size_t size() const { return _size; }

        // C string Conversion
        // REQUIRES: Nothing
        // MODIFIES: Nothing
        // EFFECTS: Returns a pointer to a null terminated C string of *this
        const char *cstr() const { return arr; }

        const char *data() const { return arr; }
        char *data() { return arr; }

        // Iterator Begin
        // REQUIRES: Nothing
        // MODIFIES: Nothing
        // EFFECTS: Returns a random access iterator to the start of the string
        const char *begin() const { return arr; }

        char *begin() { return arr; }
        char *end() { return arr + _size; }

        // Iterator End
        // REQUIRES: Nothing
        // MODIFIES: Nothing
        // EFFECTS: Returns a random access iterator to the end of the string
        const char *end() const { return arr + _size; }

        // Element Access
        // REQUIRES: 0 <= i < _size()
        // MODIFIES: Allows modification of the i'th element
        // EFFECTS: Returns the i'th character of the string
        char &operator[](size_t i) { return arr[i]; }

        const char &operator[](size_t i) const { return arr[i]; }

        // string Append
        // REQUIRES: Nothing
        // MODIFIES: *this
        // EFFECTS: Appends the contents of other to *this, resizing any
        //      memory at most once
        void operator+=(const string &other) {
            auto new_size = _size + other._size;
            if (_capacity < new_size + 1) {
                grow(new_size + 1);
            }
            memcpy(arr + _size, other.arr, other._size);
            _size = new_size;
            arr[_size] = '\0';
        }

        void operator+=(char c) { pushBack(c); }

        void operator+=(const char *cstr) {
            assert(cstr);
            size_t len = strlen(cstr);
            if (len == 0) {
                return;
            }
            size_t new_size = _size + len;
            if (_capacity < new_size + 1) {
                grow(new_size + 1);
            }
            memcpy(arr + _size, cstr, len);
            _size = new_size;
            arr[_size] = '\0';
        }

        string &operator+=(const string_view &other);

        // Push Back
        // REQUIRES: Nothing
        // MODIFIES: *this
        // EFFECTS: Appends c to the string
        void pushBack(char c) {
            if (_capacity < _size + 2) { // 1 for <c>, 1 for '\0'
                grow(_capacity == 0 ? 2 : _capacity * 2);
            }
            arr[_size++] = c;
            arr[_size] = '\0';
        }

        // Pop Back
        // REQUIRES: string is not empty
        // MODIFIES: *this
        // EFFECTS: Removes the last charater of the string
        void popBack() {
            arr[_size - 1] = '\0';
            _size--;
        }

        // Equality Operator
        // REQUIRES: Nothing
        // MODIFIES: Nothing
        // EFFECTS: Returns whether all the contents of *this
        //    and other are equal
        bool operator==(const string &other) const {
            if (_size != other._size)
                return false;

            for (size_t i = 0; i < _size; ++i) {
                if (arr[i] != other.arr[i])
                    return false;
            }

            return true;
        }

        // Not-Equality Operator
        // REQUIRES: Nothing
        // MODIFIES: Nothing
        // EFFECTS: Returns whether at least one character differs between
        //    *this and other
        bool operator!=(const string &other) const { return !(*this == other); }

        // Less Than Operator
        // REQUIRES: Nothing
        // MODIFIES: Nothing
        // EFFECTS: Returns whether *this is lexigraphically less than other
        bool operator<(const string &other) const {
            if (*this == other)
                return false;
            int idx = _size;
            if (other._size < _size) {
                idx = other._size;
            }
            for (size_t i = 0; i < idx; ++i) {
                if (arr[i] < other.arr[i])
                    return true;
                else if (arr[i] > other.arr[i])
                    return false;
            }
            return _size < other._size;
        }

        // Greater Than Operator
        // REQUIRES: Nothing
        // MODIFIES: Nothing
        // EFFECTS: Returns whether *this is lexigraphically greater than other
        bool operator>(const string &other) const { return (other < *this); }

        // Less Than Or Equal Operator
        // REQUIRES: Nothing
        // MODIFIES: Nothing
        // EFFECTS: Returns whether *this is lexigraphically less or equal to other
        bool operator<=(const string &other) const { return (*this < other || other == *this); }

        // Greater Than Or Equal Operator
        // REQUIRES: Nothing
        // MODIFIES: Nothing
        // EFFECTS: Returns whether *this is lexigraphically less or equal to other
        bool operator>=(const string &other) const { return (other < *this || other == *this); }

        size_t find_first_not_of(const string &str, size_t pos = 0) const {
            for (size_t i = pos; i < _size; ++i) {
                bool found = false;
                for (size_t j = 0; j < str._size; ++j) {
                    if (arr[i] == str.arr[j]) {
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    return i;
                }
            }

            return npos;
        }

        size_t find_first_not_of(const char *s, size_t pos = 0) const {
            assert(s);
            for (size_t i = pos; i < _size; ++i) {
                bool found = false;
                for (size_t curr = 0; s[curr] != '\0'; ++curr) {
                    if (arr[i] == s[curr]) {
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    return i;
                }
            }

            return npos;
        }

      private:
        size_t find(const char *s, size_t len, size_t pos) const {
            if (pos > _size || len > _size - pos) {
                return npos;
            }
            if (len == 0) {
                return pos;
            }

            const char c = s[0];
            // search for the first hit c, then search the rest
            const char *curr = arr + pos;
            const char *end = arr + (_size - len + 1);
            const size_t tail_len = len - 1;

            while (curr < end) {
                const void *hit = memchr(curr, c, static_cast<size_t>(end - curr));
                if (hit == nullptr) {
                    return npos;
                }

                const char *potential = static_cast<const char *>(hit);
                if (tail_len == 0 || memcmp(potential + 1, s + 1, tail_len) == 0) {
                    return static_cast<size_t>(potential - arr);
                }
                curr = potential + 1;
            }
            return npos;
        }

      public:
        // Searches the string for the first occurrence of the sequence specified by its arguments.
        // REQUIRES:
        // MODIFIES:
        // EFFECTS:
        size_t find(const string &str, size_t pos = 0) const {
            return find(str.arr, str._size, pos);
        }

        size_t find(const char *s, size_t pos = 0) const { return find(s, strlen(s), pos); }

        size_t find(char c, size_t pos = 0) const {
            const void *hit = memchr(arr + pos, c, static_cast<size_t>(_size - pos));
            if (hit == nullptr) {
                return npos;
            }
            return static_cast<const char *>(hit) - arr;
        }

        // Searches the string for the last occurrence of the sequence specified by its arguments.
        // REQUIRES:
        // MODIFIES:
        // EFFECTS:
        size_t rfind(const string &str, size_t pos = npos) const {
            if (str._size > _size)
                return npos;
            if (str._size == 0)
                return pos;

            for (size_t i = std::min(_size - str._size, pos); i != npos; --i) {
                size_t curr = 0;
                while (curr < str._size && arr[i + curr] == str.arr[curr]) {
                    curr++;
                }
                if (curr == str._size) {
                    return i;
                }
            }

            return npos;
        }

        size_t rfind(const char *s, size_t pos = npos) const {
            if (s == nullptr)
                return npos;

            // get length of s
            size_t s_len = 0;
            while (s[s_len] != '\0')
                ++s_len;

            if (s_len == 0)
                return pos;
            if (s_len > _size)
                return npos;

            for (size_t i = std::min(_size - s_len, pos); i != npos; --i) {
                size_t curr = 0;
                while (curr < s_len && arr[i + curr] == s[curr]) {
                    ++curr;
                }
                if (curr == s_len)
                    return i;
            }

            return npos;
        }

        size_t rfind(char c, size_t pos = npos) const {
            for (size_t i = std::min(_size - 1, pos); i != npos; --i) {
                if (arr[i] == c) {
                    return i;
                }
            }

            return npos;
        }

        // Searches the string for the first character that matches any of the characters specified
        // in its arguments. REQUIRES: MODIFIES: EFFECTS:

        size_t find_first_of(const string &str, size_t pos = 0) const {
            for (size_t i = pos; i < _size; ++i) {
                for (size_t j = 0; j < str._size; ++j) {
                    if (arr[i] == str.arr[j]) {
                        return i;
                    }
                }
            }

            return npos;
        }

        size_t find_first_of(const char *s, size_t pos = 0) const {
            for (size_t i = pos; i < _size; ++i) {
                size_t curr = 0;
                while (s[curr] != 0) {
                    if (arr[i] == s[curr]) {
                        return i;
                    }
                    curr++;
                }
            }

            return npos;
        }

        // Returns a newly constructed string object with its value initialized to a copy of a
        // substring of this object.
        string substr(size_t pos, size_t len = npos) const {
            if (pos >= _size) {
                return string();
            }
            size_t max_len = _size - pos;
            if (len == npos || len > max_len) {
                len = max_len;
            }
            return string(arr + pos, len);
        }

        void append(const char *buf, const char *end) {
            assert(buf && end && buf <= end);
            const size_t len = end - buf;
            const size_t new_size = _size + len;
            if (new_size + 1 > _capacity) {
                size_t new_capacity = (_capacity == 0) ? 1 : _capacity;
                while (new_size + 1 > new_capacity) {
                    new_capacity *= 2;
                }
                grow(new_capacity);
            }
            memcpy(arr + _size, buf, len);
            _size = new_size;
            arr[_size] = '\0';
        }

        void append(const char *buf, size_t n) {
            assert(buf);
            append(buf, buf + n);
        }

        bool empty() { return _size == 0; }

        bool empty() const { return _size == 0; }

        void reserve(size_t new_capacity) {
            if (new_capacity > _capacity) {
                grow(new_capacity);
            }
        }

        void resize(size_t new_size, char c = '\0') {
            if (new_size + 1 > _capacity) {
                size_t new_capacity = (_capacity == 0) ? 1 : _capacity;
                while (new_capacity < new_size + 1) {
                    new_capacity *= 2;
                }
                grow(new_capacity);
            }
            if (new_size > _size) {
                memset(arr + _size, c, new_size - _size);
            }
            _size = new_size;
            arr[_size] = '\0';
        }

        Self::vector<Self::string> split(char c) const {
            Self::vector<Self::string> items;

            size_t start = 0;
            size_t idx = this->find(c);
            while (idx != Self::string::npos) {
                items.emplaceBack(this->substr(start, idx - start));
                start = idx + 1;
                idx = this->find(c, start);
            }

            items.emplaceBack(this->substr(start));

            return items;
        }

        void clear() { resize(0); }

        bool startsWith(const Self::string &str) const {
            if (_size < str.size()) {
                return false;
            }
            return memcmp(arr, str.arr, str.size()) == 0;
        }

      private:
        size_t _size;
        size_t _capacity;
        char *arr;

        void grow(size_t new_capacity) {
            _capacity = new_capacity;
            char *new_arr = new char[_capacity];
            memcpy(new_arr, arr, _size);
            new_arr[_size] = '\0';
            delete[] arr;
            arr = new_arr;
        }

        // assumes that arr == nullptr
        void initFrom(const string &other) {
            _size = other._size;
            _capacity = _size + 1;
            arr = new char[_capacity];
            memcpy(arr, other.arr, _capacity);
        }
    };

    inline std::ostream &operator<<(std::ostream &os, const string &s) { return os << s.cstr(); }

    inline string operator+(const string &lhs, const string &rhs) {
        string result(lhs);
        result += rhs;
        return result;
    }

    inline string operator+(const string &lhs, char c) {
        string result(lhs);
        result.pushBack(c);
        return result;
    }

    template <typename T>
    inline string to_string(T n) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%lld", (long long)n);
        return string(buf);
    }

    template <>
    inline string to_string(double n) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%f", n);
        return string(buf);
    }

    inline std::istream &operator>>(std::istream &is, Self::string &s) {
        s.clear();
        char c;
        // skip leading whitespace
        while (is.get(c) && std::isspace(c)) {
        }
        if (is.fail()) {
            return is;
        }
        s.pushBack(c);
        while (is.get(c) && !std::isspace(c)) {
            s.pushBack(c);
        }
        return is;
    }

    class string_view {
      public:
        static const size_t npos = -1;

        string_view() : _data(nullptr), _size(0) {}
        string_view(const char *data, size_t size) : _data(data), _size(size) {
            if (size == 0) {
                _data = nullptr;
            }
        }
        string_view(const char *cstr) : _data(nullptr), _size(strlen(cstr)) {
            if (_size == 0) {
                return;
            }
            _data = cstr;
        }
        string_view(const string &s) : _data(s.cstr()), _size(s.size()) {}

        string_view(const string_view &other) : string_view(other._data, other._size) {}

        string_view &operator=(string_view &other) {
            if (this == &other) {
                return *this;
            }
            _data = other._data;
            _size = other._size;
            return *this;
        }

        string_view(string_view &&other) noexcept : string_view(other._data, other._size) {
            other._data = nullptr;
            other._size = 0;
        }

        string_view &operator=(string_view &&other) noexcept {
            if (this == &other) {
                return *this;
            }
            _data = other._data;
            _size = other._size;
            other._data = nullptr;
            other._size = 0;
            return *this;
        }

        const char *data() const { return _data; }
        size_t size() const { return _size; }
        bool empty() const { return _size == 0; }

        const char *begin() const { return _data; }
        const char *end() const { return _data + _size; }

        char operator[](size_t i) const { return _data[i]; }

        bool operator==(const string_view &other) const {
            if (_size != other._size) {
                return false;
            }
            for (size_t i = 0; i < _size; ++i) {
                if (_data[i] != other._data[i]) {
                    return false;
                }
            }
            return true;
        }
        bool operator!=(const string_view &other) const { return !(*this == other); }

        size_t find(char c, size_t pos = 0) const {
            for (size_t i = pos; i < _size; ++i) {
                if (_data[i] == c)
                    return i;
            }
            return npos;
        }

        size_t rfind(char c, size_t pos = npos) const {
            if (_size == 0) {
                return npos;
            }
            size_t i = pos >= _size ? _size - 1 : pos;
            for (; i > 0; --i) {
                if (_data[i] == c) {
                    return i;
                }
            }
            return _data[0] == c ? 0 : npos;
        }

        bool startsWith(string_view other) const {
            if (other.size() > _size) {
                return false;
            }
            if (other.size() == 0) {
                return true;
            }
            return memcmp(_data, other.data(), other.size()) == 0;
        }

      private:
        const char *_data;
        size_t _size;
    };

    inline std::ostream &operator<<(std::ostream &os, const string_view &s) {
        return os.write(s.data(), static_cast<std::streamsize>(s.size()));
    }

    inline std::istream &getline(std::istream &is, Self::string &s, char delim = '\n') {
        s.clear();
        char c;
        while (is.get(c) && c != delim) {
            s.pushBack(c);
        }
        return is;
    }

    inline string &string::operator+=(const string_view &other) {
        append(other.data(), other.size());
        return *this;
    }

    inline string::string(string_view other) : string(other.data(), other.size()) {};

} // namespace Self