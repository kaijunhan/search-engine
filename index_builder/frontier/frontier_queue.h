#pragma once
#include <cstdint>
#include <string>

struct LinkData {
    uint32_t dist_from_seed;
    std::string link;
};

class FrontierQueue {
  public:
    /**
     * Factory function to provide single instance of class per folder
     * REQUIRES: folder is exclusive to an instance of this class
     */
    static FrontierQueue &make(const std::string &folder);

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
    enum class TierList : int { S = 0, A, B, C, D };

    class StaticLinkRanker {
        /**
         * Assign a TierList based on how good a link is
         */
        TierList rank(const LinkData &data);
    } static_ranker;

    FrontierQueue(const std::string &folder); // private constructor
    std::string folder;
    char *queues[NUM_TIERS];
};