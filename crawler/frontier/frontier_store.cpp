#include "frontier_store.h"
#include "Common.h"
#include "HashTable.h"
#include "disk_queue.h"
#include "link_data.h"
#include "lock.h"
#include "smart_ptr/smart_ptr.h"
#include "types.h"
#include <cassert>
#include <optional>
#include <stdexcept>

FrontierStore &FrontierStore::make(const Self::string &folder) {
    static Self::Mutex make_mutex;
    Self::LockGuard guard(make_mutex);
    static struct stat st;
    if (stat(folder.cstr(), &st) == 0 && S_ISREG(st.st_mode)) {
        throw std::runtime_error("Frontier folder does not exist\n");
    }
    static Self::HashTable<Self::string, Self::UniquePtr<FrontierStore>> queue_list(
        [](const Self::string &a, const Self::string &b) { return a == b; },
        [](const Self::string &key) { return strHash(key); }, 32);
    if (queue_list.Find(folder) == nullptr) {
        queue_list[folder] = Self::UniquePtr<FrontierStore>(new FrontierStore(folder));
    }
    return *queue_list[folder];
}

FrontierStore::FrontierStore(const Self::string &path) : _size(0), folder(path) {
    // create subfolders if not present
    static struct stat st;
    for (const auto &subfolder_tier : subfolder_tiers) {
        const Self::string subfolder_path = path + "/" + toString(subfolder_tier);
        if (stat(subfolder_path.cstr(), &st) != 0) {
            // Does not exist
            if (mkdir(subfolder_path.cstr(), 0755) != 0) {
                throw std::runtime_error(("Failed to create directory: " + subfolder_path).cstr());
            }
        } else if (S_ISREG(st.st_mode)) { // is regular file
            if (unlink(subfolder_path.cstr()) != 0) {
                throw std::runtime_error(("Failed to remove file: " + subfolder_path).cstr());
            }
            if (mkdir(subfolder_path.cstr(), 0755) != 0) {
                throw std::runtime_error(("Failed to create directory: " + subfolder_path).cstr());
            }
        }
        queues[static_cast<int>(subfolder_tier)] =
            Self::UniquePtr<DiskQueue<DiscoveredLink>>::make(subfolder_path);
        _size += queues[static_cast<int>(subfolder_tier)]->size();
    }

    // Create remote subfolder and initialize remote_queue
    const Self::string remote_subfolder = path + "/remote";
    if (stat(remote_subfolder.cstr(), &st) != 0) {
        if (mkdir(remote_subfolder.cstr(), 0755) != 0) {
            throw std::runtime_error(("Failed to create directory: " + remote_subfolder).cstr());
        }
    } else if (S_ISREG(st.st_mode)) {
        if (unlink(remote_subfolder.cstr()) != 0) {
            throw std::runtime_error(("Failed to remove file: " + remote_subfolder).cstr());
        }
        if (mkdir(remote_subfolder.cstr(), 0755) != 0) {
            throw std::runtime_error(("Failed to create directory: " + remote_subfolder).cstr());
        }
    }
    remote_queue = Self::UniquePtr<DiskQueue<DiscoveredLink>>::make(remote_subfolder);
}

void FrontierStore::insert(const DiscoveredLink &data, LinkTierList tier) {
    if (data.link.size() > MAX_URL_LENGTH_ALLOWED) [[unlikely]] {
        return;
    }
    const auto index = static_cast<int>(tier);
    Self::LockGuard guard(mutexes[index]);
    queues[index]->push(data);
    _size++;
}

void FrontierStore::insert(const DiscoveredLink &data) {
    if (data.link.size() > MAX_URL_LENGTH_ALLOWED) [[unlikely]] {
        return;
    }
    const auto index = static_cast<int>(data.getLinkTier());
    Self::LockGuard guard(mutexes[index]);
    queues[index]->push(data);
    _size++;
}

std::optional<DiscoveredLink> FrontierStore::get(const LinkTierList tier) {
    const auto index = static_cast<int>(tier);
    Self::LockGuard guard(mutexes[index]);
    if (queues[index]->empty()) {
        return std::nullopt;
    }
    _size--;
    return queues[index]->pop();
}