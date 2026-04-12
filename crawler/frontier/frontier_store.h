#pragma once
#include "disk_queue.h"
#include "link_data.h"
#include "lock.h"
#include "smart_ptr.h"
#include "types.h"
#include <atomic>
#include <optional>

/**
Thread-safe tiered disk queues to store the frontier
*/
class FrontierStore {
  public:
    /**
     * Factory function to provide single instance of class per folder
     * REQUIRES: folder is exclusive to an instance of this class
     */
    static FrontierStore &make(const Self::string &folder);

    /**
     * Insert DiscoveredLink into its tier
     * REQUIRES: tier is valid
     */
    void insert(const DiscoveredLink &data);
    void insert(const DiscoveredLink &data, LinkTierList tier);

    // to manually control remote queues
    Self::Mutex remote_mutex;
    Self::UniquePtr<DiskQueue<DiscoveredLink>> remote_queue;

    /**
     * Returns a DiscoveredLink if present, else nullopt
     * REQUIRES: tier is valid
     */
    std::optional<DiscoveredLink> get(const LinkTierList tier);

    inline size_t size(const LinkTierList tier) { return queues[static_cast<int>(tier)]->size(); }
    inline size_t size() { return _size.load(std::memory_order_relaxed); } //

    // disable copying -> only allow single instance to read and write to this part of disk
    FrontierStore(const FrontierStore &other) = delete;
    FrontierStore &operator=(const FrontierStore &) = delete;

    static constexpr auto NUM_TIERS = 5; // 5 tiers
    static_assert(static_cast<int>(LinkTierList::Valid_Count) ==
                  NUM_TIERS); // for compile time safety
    static inline const LinkTierList subfolder_tiers[NUM_TIERS] = {
        LinkTierList::S_tier, LinkTierList::A_tier, LinkTierList::B_tier, LinkTierList::C_tier,
        LinkTierList::D_tier};

    static inline const Self::string remote_subfolder = "remote";

  private:
    FrontierStore(const Self::string &path); // private constructor
    std::atomic<size_t> _size;
    const Self::string folder;
    Self::Mutex mutexes[NUM_TIERS];
    Self::UniquePtr<DiskQueue<DiscoveredLink>> queues[NUM_TIERS];
};