#pragma once

// HashBlob, a serialization of a HashTable into one contiguous
// block of memory, possibly memory-mapped to a HashFile.

// Nicole Hamilton  nham@umich.edu

#include <cassert>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/types.h>

// #include <malloc.h>
#include <sys/mman.h>
#include <unistd.h>

#include "Common.h"
#include "HashTable.h"

namespace Self {

    using Hash = Self::HashTable<const char *, size_t>;
    using Pair = Self::Tuple<const char *, size_t>;
    using HashBucket = Self::Bucket<const char *, size_t>;

    static const size_t Unknown = 0;
    static const size_t HASH_BLOB_MAGIC_NUMBER = 0xBADDAD;
    static const size_t HASH_BLOB_VERSION = 1;

    size_t RoundUp(size_t length, size_t boundary) {
        // Round up to the next multiple of the boundary, which
        // must be a power of 2.

        static const size_t oneless = boundary - 1, mask = ~(oneless);
        return (length + oneless) & mask;
    }

    struct SerialTuple {
        // This is a serialization of a HashTable< char *, size_t >::Bucket.
        // One is packed up against the next in a HashBlob.

        // Since this struct includes size_t and uint64_t members, we'll
        // require that it be sizeof( size_t ) aligned to avoid unaligned
        // accesses.

        // Alternatives might be to use #pragma pack() and pay the perf
        // penalty or use a Utf8-style variable-length encoding that
        // does not need to be aligned.

      public:
        // Serial tuple is always of variable size so having constructors for it does not make
        // sense, consequently a serial tuple is always initialized with
        // reinterpret_cast<SerialTuple *>

        // SerialTupleLength = 0 is a sentinel indicating
        // this is the last SerialTuple chained in this list.
        // (Actual length is not given but not needed.)

        size_t Length, Value;
        uint64_t HashValue;

        // The Key will be a C-string of whatever length.
        char Key[Unknown];

        // Calculate the bytes required to encode a HashBucket as a
        // SerialTuple.

        static size_t BytesRequired(const HashBucket *b) {
            // YOUR CODE HERE
            size_t total = 0;
            total += sizeof(size_t);           // Length
            total += sizeof(size_t);           // Value
            total += sizeof(uint64_t);         // HashValue
            total += strlen(b->tuple.key) + 1; // Key

            // size_t total = sizeof(SerialTuple);
            // total += strlen(b->tuple.key) + 1; // Key

            return RoundUp(total, sizeof(size_t));
        }

        static size_t SentinelBytes() {
            size_t total = 0;
            total += sizeof(size_t);   // Length
            total += sizeof(size_t);   // Value
            total += sizeof(uint64_t); // HashValue
            total += 1;                // Key

            return RoundUp(total, sizeof(size_t));
        }

        static char *WriteSentinel(char *buffer, char *bufferEnd) {
            auto numBytes = SentinelBytes();
            assert(buffer + numBytes <= bufferEnd);
            SerialTuple *st = reinterpret_cast<SerialTuple *>(buffer);
            st->Length = 0;
            st->Value = 0;
            st->HashValue = 0;
            st->Key[0] = '\0';
            return buffer + numBytes;
        }

        // Write the HashBucket out as a SerialTuple in the buffer,
        // returning a pointer to one past the last character written.

        static char *Write(char *buffer, char *bufferEnd, const HashBucket *b) {
            auto numBytes = BytesRequired(b);
            assert(buffer + numBytes <= bufferEnd);
            SerialTuple *st = reinterpret_cast<SerialTuple *>(buffer);
            st->Length = numBytes;
            st->Value = b->tuple.value;
            st->HashValue = b->hashValue;
            strcpy(st->Key, b->tuple.key);

            return buffer + numBytes;
        }
    };

    class HashBlob {
        // This will be a hash specifically designed to hold an
        // entire hash table as a single contiguous blob of bytes.
        // Pointers are disallowed so that the blob can be
        // relocated to anywhere in memory

        // The basic structure should consist of some header
        // information including the number of buckets and other
        // details followed by a concatenated list of all the
        // individual lists of tuples within each bucket.

      public:
        // Define a MagicNumber and Version so you can validate
        // a HashBlob really is one of your HashBlobs.

        size_t MagicNumber, Version,
            BlobSize,         // the size of the entire blob
            NumberOfBuckets,  // this is the number of chains
            Buckets[Unknown]; // this is a list of offsets to each chain

        // The SerialTuples will follow immediately after.

        const SerialTuple *Find(const char *key) const {
            // Search for the key k and return a pointer to the
            // ( key, value ) entry.  If the key is not found,
            // return nullptr.

            // YOUR CODE HERE
            auto hashValue = strHash(key);
            auto bucketIdx = hashValue % NumberOfBuckets;
            auto offsetToChain = Buckets[bucketIdx];

            auto startBucket = reinterpret_cast<const char *>(this) + offsetToChain;
            auto tupleItr = reinterpret_cast<const SerialTuple *>(startBucket);
            while (tupleItr->Length != 0) { // a length of 0 implies sentinel
                if (tupleItr->HashValue == hashValue && CompareEqual(tupleItr->Key, key)) {
                    return tupleItr;
                }
                tupleItr = reinterpret_cast<const SerialTuple *>(
                    reinterpret_cast<const char *>(tupleItr) + tupleItr->Length);
            }
            return nullptr;
        }

        static size_t BytesRequired(const Hash *hashTable) {
            // Calculate how much space it will take to
            // represent a HashTable as a HashBlob.

            // Need space for the header + buckets +
            // all the serialized tuples.

            size_t total = 4 * sizeof(size_t);
            auto numberOfBuckets = hashTable->numberOfBuckets;
            total += numberOfBuckets * sizeof(size_t);

            for (int bucketIdx = 0; bucketIdx < numberOfBuckets; bucketIdx++) {
                auto curr = hashTable->buckets[bucketIdx];
                while (curr != nullptr) {
                    total += SerialTuple::BytesRequired(curr);
                    curr = curr->next;
                }
            }

            total += numberOfBuckets * SerialTuple::SentinelBytes();

            return total;
        }

        // Write a HashBlob into a buffer, returning a
        // pointer to the blob.

        static HashBlob *Write(HashBlob *hb, size_t bytes, const Hash *hashTable) {
            // YOUR CODE HERE
            auto numBuckets = hashTable->numberOfBuckets;
            hb->MagicNumber = HASH_BLOB_MAGIC_NUMBER;
            hb->Version = HASH_BLOB_VERSION;
            hb->BlobSize = bytes;
            hb->NumberOfBuckets = numBuckets;

            auto numSentinelBytes = SerialTuple::SentinelBytes();
            auto sizeOfHeader = 4 * sizeof(size_t) + numBuckets * sizeof(size_t);
            auto offset = sizeOfHeader;

            char *end = reinterpret_cast<char *>(hb) + hb->BlobSize;
            char *writePtr = reinterpret_cast<char *>(hb) + sizeOfHeader;

            for (auto bucketIdx = 0; bucketIdx < numBuckets; bucketIdx++) {
                hb->Buckets[bucketIdx] = offset;

                auto curr = hashTable->buckets[bucketIdx];
                auto totalBytesInChain = 0;
                while (curr != nullptr) {
                    writePtr = SerialTuple::Write(writePtr, end, curr);
                    totalBytesInChain += SerialTuple::BytesRequired(curr);
                    curr = curr->next;
                }
                writePtr = SerialTuple::WriteSentinel(writePtr, end);
                offset += totalBytesInChain;
                offset += numSentinelBytes;
            }

            return hb;
        }

        // Create allocates memory for a HashBlob of required size
        // and then converts the HashTable into a HashBlob.
        // Caller is responsible for discarding when done.

        // (No easy way to override the new operator to create a
        // variable sized object.)

        // WE CANNOT USE new BECAUSE HashBlob ONLYHAS 5 MEMBER VARIABLES AND SO new WILL ONLY
        // ALLOCATE ENOUGH MEMORY FOR THOSE 5 MEMBER VARIABLES

        static HashBlob *Create(const Hash *hashTable) {
            // YOUR CODE HERE
            auto bytes = BytesRequired(hashTable);
            // HashBlob* hb = new HashBlob;
            HashBlob *hb = reinterpret_cast<HashBlob *>(malloc(bytes));
            Write(hb, bytes, hashTable);
            return hb;
        }

        // Discard

        static void Discard(HashBlob *blob) {
            // YOUR CODE HERE
            free(blob);
        }
    };

    class HashFile {
      private:
        HashBlob *blob;

        size_t FileSize(int f) {
            struct stat fileInfo; // holds metadata about the file
            fstat(f, &fileInfo); // write into the fileInfo struct after opening the file descriptor
            return fileInfo.st_size; // return the file size in bytes
        }

      public:
        const HashBlob *Blob() { return blob; }

        HashFile(const char *filename) {
            // Open the file for reading, map it and check the header.
            // new a HashFile, fill in the filehandle and blob address.

            // YOUR CODE HERE
            int fd = open(filename, O_RDONLY);
            assert(fd >= 0);
            size_t fileSize = FileSize(fd);
            char *map = (char *)mmap(nullptr, fileSize, PROT_READ, MAP_PRIVATE, fd, 0);
            assert(map != MAP_FAILED);

            blob = reinterpret_cast<HashBlob *>(map);
            assert(blob->MagicNumber == HASH_BLOB_MAGIC_NUMBER);
            assert(blob->Version == HASH_BLOB_VERSION);
            assert(blob->BlobSize == fileSize);
            close(fd);
        }

        HashFile(const char *filename, const Hash *hashtable) {
            // Open the file for write, map it, write
            // the hashtable out as a HashBlob, and note
            // the blob address.

            // YOUR CODE HERE
            auto bytes = HashBlob::BytesRequired(hashtable);
            int fd = open(filename, O_RDWR | O_CREAT | O_TRUNC, 0644);
            assert(fd >= 0);
            // Set the file size
            int result = ftruncate(fd, bytes);
            assert(result == 0);

            // Memory map the file
            char *map = (char *)mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
            assert(map != MAP_FAILED);

            // blob = HashBlob::Create(hashtable);
            blob = HashBlob::Write(reinterpret_cast<HashBlob *>(map), bytes, hashtable);
            close(fd);
        }

        ~HashFile() {
            // YOUR CODE HERE
            if (blob != nullptr) {
                munmap(blob, blob->BlobSize);
                blob = nullptr;
            }
        }
    };

} // namespace Self