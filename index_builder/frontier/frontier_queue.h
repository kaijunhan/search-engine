#pragma once
#include "disk_queue.h"
#include "smart_ptr/smart_ptr.h"
#include "types.h"

/**
Class to manage the frontier queue in disk, uses DiskQueue, simple ranking and bloom
filter
*/
class FrontierQueue {
  public:
    /**
     * Factory function to provide single instance of class per folder
     * REQUIRES: folder is exclusive to an instance of this class
     */
    static FrontierQueue &make(const Self::string &folder);

    /**
     * Insert into tier
     * REQUIRES: tier is valid
     */
    void insert(const LinkData &data, const LinkTierList tier);

    /**
     * Return the highest tier link in the queue
     * REQUIRES: tier is valid
     */
    LinkData get(const LinkTierList tier);

    inline size_t size(const LinkTierList tier) { return queues[static_cast<int>(tier)]->size(); }
    inline size_t size() { return _size; }

    // disable copying -> only allow single instance to read and write to this part of disk
    FrontierQueue(const FrontierQueue &other) = delete;
    FrontierQueue &operator=(const FrontierQueue &) = delete;

    static constexpr auto NUM_TIERS = 5; // 5 tiers
    static_assert(static_cast<int>(LinkTierList::Valid_Count) ==
                  NUM_TIERS); // for compile time safety
    static inline const LinkTierList subfolder_tiers[NUM_TIERS] = {
        LinkTierList::S_tier, LinkTierList::A_tier, LinkTierList::B_tier, LinkTierList::C_tier,
        LinkTierList::D_tier};

  private:
    FrontierQueue(const Self::string &path); // private constructor
    template <typename T>
    friend class Self::UniquePtr;
    size_t _size;
    const Self::string folder;
    Self::UniquePtr<DiskQueue> queues[NUM_TIERS];
};