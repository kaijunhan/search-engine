#pragma once

// GenericHashBlob, a serialization of a HashTable<const char*, Value>
// into one contiguous block of memory, supporting arbitrary value types
// via caller-injected serialization functions (strategy pattern).
//
// This is a generic extension of HashBlob.h that leaves the original
// intact. The caller provides three functions:
//   - bytesRequired(const Value&) -> how many bytes the value needs
//   - write(char* buf, char* end, const Value&) -> serialize, return ptr past end
//   - read(const char* buf) -> deserialize value from buffer

#include <cassert>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include "Common.h"
#include "HashTable.h"
#include "StringLib.h"

namespace Self {

    // Alignment helper (same as hashblob.h)
    inline size_t GenericRoundUp(size_t length, size_t boundary) {
        size_t oneless = boundary - 1;
        size_t mask = ~oneless;
        return (length + oneless) & mask;
    }

    // ============================================================
    // ValueSerializer: defines how our hashblob will write the value out to memory
    // ============================================================

    template <typename Value>
    struct ValueSerializer {
        size_t (*bytesRequired)(const Value &v);
        char *(*write)(char *buffer, char *bufferEnd, const Value &v);

        ValueSerializer(size_t (*br)(const Value &), char *(*wr)(char *, char *, const Value &))
            : bytesRequired(br), write(wr) {}
    };

    // ============================================================
    // GenericSerialTuple
    // ============================================================
    //
    // Disk layout of one entry:
    //   size_t   Length      (total bytes of this entry, 0 = sentinel)
    //   uint64_t HashValue
    //   char     Key[]       (null-terminated C-string, then padding to size_t alignment)
    //   char     ValueData[] (written by the injected write function)
    //
    // The value bytes follow immediately after the key (aligned).

    struct GenericSerialTuple {
        // Serial tuple is always of variable size so having constructors for it does not make
        // sense, consequently a serial tuple is always initialized with
        // reinterpret_cast<SerialTuple *>

        size_t Length;
        uint64_t HashValue;
        char Key[0]; // Key will be a C-string of whatever length

        // ---- Helpers for locating value data within a tuple ----

        // Offset (from start of struct) to where the value data begins.
        // Serialized tuple: Length + HashValue + key string (null-terminated) + Value
        // this returns the offset to the start of Value
        static size_t ValueDataOffset(const char *key) {
            size_t headerBytes = sizeof(size_t) + sizeof(uint64_t); // Length + HashValue
            size_t keyBytes = strlen(key) + 1;                      // null-terminated
            return headerBytes + keyBytes;
        }

        // Pointer to the value data within this tuple.
        const char *ValueDataPtr() const {
            return reinterpret_cast<const char *>(this) + ValueDataOffset(Key);
        }

        char *ValueDataPtr() { return reinterpret_cast<char *>(this) + ValueDataOffset(Key); }

        // ---- BytesRequired ----

        template <typename Value>
        static size_t BytesRequired(const Bucket<Self::string, Value> *b,
                                    const ValueSerializer<Value> &ser) {
            size_t base = ValueDataOffset(b->tuple.key.cstr());
            size_t valBytes = ser.bytesRequired(b->tuple.value);
            return GenericRoundUp(base + valBytes, sizeof(size_t));
        }

        // ---- Sentinel ----

        static size_t SentinelBytes() {
            // Minimal tuple with Length=0: Length + HashValue + one null byte for Key
            size_t headerBytes = sizeof(size_t) + sizeof(uint64_t);
            return GenericRoundUp(headerBytes + 1, sizeof(size_t));
        }

        static char *WriteSentinel(char *buffer, char *bufferEnd) {
            auto numBytes = SentinelBytes();
            assert(buffer + numBytes <= bufferEnd);
            GenericSerialTuple *st = reinterpret_cast<GenericSerialTuple *>(buffer);
            st->Length = 0;
            st->HashValue = 0;
            st->Key[0] = '\0';
            return buffer + numBytes; // returns a pointer to one past the sentinel
        }

        // ---- Write one entry ----

        template <typename Value>
        static char *Write(char *buffer, char *bufferEnd, const Bucket<Self::string, Value> *b,
                           const ValueSerializer<Value> &ser) {
            auto numBytes = BytesRequired<Value>(b, ser);
            assert(buffer + numBytes <= bufferEnd);

            GenericSerialTuple *st = reinterpret_cast<GenericSerialTuple *>(buffer);
            st->Length = numBytes;
            st->HashValue = b->hashValue;
            strcpy(st->Key, b->tuple.key.cstr());

            // Write the value data after the key
            char *valueDst = buffer + ValueDataOffset(b->tuple.key.cstr());
            char *valueDstEnd = buffer + numBytes;
            ser.write(valueDst, valueDstEnd, b->tuple.value);

            return buffer + numBytes;
        }
    };

    // ============================================================
    // GenericHashBlob
    // ============================================================
    //   size_t MagicNumber
    //   size_t Version
    //   size_t BlobSize
    //   size_t NumberOfBuckets
    //   size_t Buckets[NumberOfBuckets]   (offsets to chain data)
    //   ... chain data (GenericSerialTuples) ...

    static const size_t GENERIC_HASH_BLOB_MAGIC_NUMBER =
        0xBADDAE; // different from hashblob.h which is BADDAD
    static const size_t GENERIC_HASH_BLOB_VERSION = 1;

    class GenericHashBlob {
      public:
        size_t MagicNumber, Version, BlobSize, NumberOfBuckets,
            Buckets[0]; // flexible array of offsets

        // ---- Find ----
        // Returns a pointer to the GenericSerialTuple if found, nullptr otherwise.
        // The caller then uses their own read function on tuple->ValueDataPtr().

        const GenericSerialTuple *Find(const char *key) const {
            auto hashValue = strHash(key);
            auto bucketIdx = hashValue % NumberOfBuckets;
            auto offset = Buckets[bucketIdx];

            const char *base = reinterpret_cast<const char *>(this);
            auto tupleItr = reinterpret_cast<const GenericSerialTuple *>(base + offset);

            while (tupleItr->Length != 0) {
                if (CompareEqual(tupleItr->Key, key)) {
                    return tupleItr;
                }
                tupleItr = reinterpret_cast<const GenericSerialTuple *>(
                    reinterpret_cast<const char *>(tupleItr) + tupleItr->Length);
            }
            return nullptr;
        }

        const GenericSerialTuple *Find(const Self::string &key) const { return Find(key.cstr()); }

        // ---- BytesRequired for the entire HashBlob ----

        template <typename Value>
        static size_t BytesRequired(const HashTable<Self::string, Value> *hashTable,
                                    const ValueSerializer<Value> &ser) {

            size_t total = 4 * sizeof(size_t); // header
            auto numberOfBuckets = hashTable->numberOfBuckets;
            total += numberOfBuckets * sizeof(size_t); // offsets array

            // add up size of each serial tuple across all buckets
            for (size_t i = 0; i < numberOfBuckets; i++) {
                auto curr = hashTable->buckets[i];
                while (curr != nullptr) {
                    total += GenericSerialTuple::BytesRequired<Value>(curr, ser);
                    curr = curr->next;
                }
            }

            // add up size of all sentinel bytes (one per bucket)
            total += numberOfBuckets * GenericSerialTuple::SentinelBytes();
            return total;
        }

        // ---- Write ----

        template <typename Value>
        static GenericHashBlob *Write(GenericHashBlob *hb, size_t bytes,
                                      const HashTable<Self::string, Value> *hashTable,
                                      const ValueSerializer<Value> &ser) {
            auto numBuckets = hashTable->numberOfBuckets;
            hb->MagicNumber = GENERIC_HASH_BLOB_MAGIC_NUMBER;
            hb->Version = GENERIC_HASH_BLOB_VERSION;
            hb->BlobSize = bytes;
            hb->NumberOfBuckets = numBuckets;

            auto sentinelBytes = GenericSerialTuple::SentinelBytes();
            auto headerSize = 4 * sizeof(size_t) + numBuckets * sizeof(size_t);
            auto offset = headerSize;

            char *end = reinterpret_cast<char *>(hb) + bytes;
            char *writePtr = reinterpret_cast<char *>(hb) + headerSize;

            for (size_t i = 0; i < numBuckets; i++) {
                hb->Buckets[i] = offset;

                auto curr = hashTable->buckets[i];
                size_t chainBytes = 0;
                while (curr != nullptr) {
                    auto entryBytes = GenericSerialTuple::BytesRequired<Value>(curr, ser);
                    writePtr = GenericSerialTuple::Write<Value>(writePtr, end, curr, ser);
                    chainBytes += entryBytes;
                    curr = curr->next;
                }
                writePtr = GenericSerialTuple::WriteSentinel(writePtr, end);
                offset += chainBytes + sentinelBytes;
            }

            return hb;
        }

        // ---- Create (malloc-based) ----

        template <typename Value>
        static GenericHashBlob *Create(const HashTable<Self::string, Value> *hashTable,
                                       const ValueSerializer<Value> &ser) {
            auto bytes = BytesRequired(hashTable, ser);
            GenericHashBlob *hb = reinterpret_cast<GenericHashBlob *>(malloc(bytes));
            Write(hb, bytes, hashTable, ser);
            return hb;
        }

        static void Discard(GenericHashBlob *blob) { free(blob); }
    };

    // ============================================================
    // GenericHashFile
    // ============================================================

    class GenericHashFile {
      private:
        GenericHashBlob *blob;
        void *basePtr;     // The start of the mmap
        size_t mappedSize; // Total size of the mmap

        static size_t FileSize(int f) {
            struct stat fileInfo;
            fstat(f, &fileInfo);
            return fileInfo.st_size;
        }

      public:
        const GenericHashBlob *Blob() const { return blob; }

        // Read-only: open existing blob file, optionally at an offset
        GenericHashFile(const char *filename, size_t offset = 0) {
            int fd = open(filename, O_RDONLY);
            assert(fd >= 0);
            mappedSize = FileSize(fd);
            basePtr = mmap(nullptr, mappedSize, PROT_READ, MAP_PRIVATE, fd, 0);
            assert(basePtr != MAP_FAILED);

            blob = reinterpret_cast<GenericHashBlob *>(reinterpret_cast<char *>(basePtr) + offset);
            assert(blob->MagicNumber == GENERIC_HASH_BLOB_MAGIC_NUMBER);
            assert(blob->Version == GENERIC_HASH_BLOB_VERSION);
            // Note: blob->BlobSize is the size of the blob itself, not the whole file
            close(fd);
        }

        // Write: serialize a hash table into a new blob file, optionally at an offset
        template <typename Value>
        GenericHashFile(const char *filename, const HashTable<Self::string, Value> *hashTable,
                        const ValueSerializer<Value> &ser, size_t offset = 0) {
            auto bytes = GenericHashBlob::BytesRequired(hashTable, ser);
            int flags = O_RDWR | O_CREAT;
            if (offset == 0) {
                flags |= O_TRUNC;
            }
            int fd = open(filename, flags, 0644);
            assert(fd >= 0);
            int result = ftruncate(fd, offset + bytes);
            assert(result == 0);

            basePtr = mmap(nullptr, offset + bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
            assert(basePtr != MAP_FAILED);

            blob = GenericHashBlob::Write(
                reinterpret_cast<GenericHashBlob *>(reinterpret_cast<char *>(basePtr) + offset),
                bytes, hashTable, ser);
            mappedSize = offset + bytes;
            close(fd);
        }

        ~GenericHashFile() {
            if (basePtr != nullptr) {
                munmap(basePtr, mappedSize);
                basePtr = nullptr;
                blob = nullptr;
            }
        }
    };

} // namespace Self