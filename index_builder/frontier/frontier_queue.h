#pragma once
#include "ra_disk_queue.h"
#include <filesystem>

/**
Class to manage the frontier queue in disk, uses RandomAccessDiskQueue, simple ranking and bloom filter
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
     * Return the highest tier link
     */
    LinkData get();

    // disable copying -> only allow single instance to read and write to this part of disk
    FrontierQueue(const FrontierQueue &other) = delete;
    FrontierQueue &operator=(const FrontierQueue &) = delete;

  private:
    static constexpr auto NUM_TIERS = 5;
    enum class TierList : int { S = 0, A, B, C, D, Count };
    static_assert(static_cast<int>(TierList::Count) == NUM_TIERS); // for compile time safety
    const fs::path subfolders[NUM_TIERS] = {
        "S_tier", "A_tier", "B_tier", "C_tier", "D_tier",
    };

    class StaticLinkRanker {
        /**
         * Assign a TierList based on how good a link is
         */
        TierList rank(const LinkData &data);
    } static_ranker;

    FrontierQueue(const fs::path &path); // private constructor
    fs::path folder;
    char *queues[NUM_TIERS];
};