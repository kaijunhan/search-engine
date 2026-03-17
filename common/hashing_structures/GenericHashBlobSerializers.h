#pragma once

// pre-built ValueSerializer instances for common primitive types.

// include this header when you need a GenericHashBlob with a *primitive* value type (int, size_t,
// double, etc.).

// for *custom* struct types (e.g., PostingList), define the three serializer functions
// (bytesRequired, write, read) next to the struct definition in its own header.

#include "GenericHashBlob.h"
#include <cassert>
#include <cstring>

namespace Self {

namespace serializers {

    template <typename T>
    size_t FixedBytesRequired(const T &) {
        return sizeof(T);
    }

    template <typename T>
    char *FixedWrite(char *buffer, char *bufferEnd, const T &v) {
        assert(buffer + sizeof(T) <= bufferEnd);
        memcpy(buffer, &v, sizeof(T));
        return buffer + sizeof(T);
    }

    template <typename T>
    T FixedRead(const char *buffer) {
        T v;
        memcpy(&v, buffer, sizeof(T));
        return v;
    }

    // build a ValueSerializer for any fixed-size type.
    template <typename T>
    ValueSerializer<T> MakeFixedSerializer() {
        return {FixedBytesRequired<T>, FixedWrite<T>};
    }

} // namespace serializers

// ================================================================
// Pre-built serializers for common primitive types.
//
// Usage:
//   #include "GenericHashBlobSerializers.h"
//   GenericHashBlob::Create(&table, IntSerializer);
//   int val = serializers::FixedRead<int>(tuple->ValueDataPtr());
// ================================================================

inline const ValueSerializer<int> IntSerializer = serializers::MakeFixedSerializer<int>();

inline const ValueSerializer<unsigned int> UIntSerializer =
    serializers::MakeFixedSerializer<unsigned int>();

inline const ValueSerializer<size_t> SizeTSerializer = serializers::MakeFixedSerializer<size_t>();

inline const ValueSerializer<int64_t> Int64Serializer = serializers::MakeFixedSerializer<int64_t>();

inline const ValueSerializer<uint64_t> UInt64Serializer =
    serializers::MakeFixedSerializer<uint64_t>();

inline const ValueSerializer<float> FloatSerializer = serializers::MakeFixedSerializer<float>();

inline const ValueSerializer<double> DoubleSerializer = serializers::MakeFixedSerializer<double>();

} // namespace Self