#pragma once
#include "disk_queue.h"
#include "types.h"
#include <filesystem>
#include <vector>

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
    static FrontierQueue &make(const fs::path &folder);

    /**
     * Insert into the best tier
     */
    void insert(const LinkData &data);

    /**
     * Return the highest tier link in the queue
     */
    LinkData get();

    inline size_t size() { return _size; }

    // disable copying -> only allow single instance to read and write to this part of disk
    FrontierQueue(const FrontierQueue &other) = delete;
    FrontierQueue &operator=(const FrontierQueue &) = delete;

  private:
    static constexpr auto NUM_TIERS = 5;
    static_assert(static_cast<int>(LinkTierList::Count) == NUM_TIERS); // for compile time safety
    static inline const LinkTierList subfolder_tiers[NUM_TIERS] = {
        LinkTierList::S_tier, LinkTierList::A_tier, LinkTierList::B_tier, LinkTierList::C_tier,
        LinkTierList::D_tier};

    FrontierQueue(const fs::path &path); // private constructor
    size_t _size;
    const fs::path folder;
    std::unique_ptr<DiskQueue> queues[NUM_TIERS];
};