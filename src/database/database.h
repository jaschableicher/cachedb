#ifndef DATABASE_H
#define DATABASE_H
#include <string>
#include <optional>
#include <mutex>
#include <cstdint>
#include <atomic>
#include <thread>
#include <queue>
#include <chrono>
#include <condition_variable>
#include <fstream>
#include <variant>
#include <vector>
#include <list>
#include <unordered_map>
#include "hashtable.h"
#include "../commands/value.h"
#include "expiration.h"
enum SnapshotReturn{
    ErrorCorruptedFile,
    ErrorInvalidFormat,
    ErrorMalformedHeader,
    ErrorNewerVersion,
    ErrorReadingBucketCount,
    Success
};

enum class SetResult {
    Success,
    MemoryLimitExceeded
};
class Database {
public:
    explicit Database(size_t memory_limit = 123455123);
    ~Database();
    SetResult set(std::string key, const Value& value);

    std::optional<Value> get(
        const std::string& key
    );

    bool erase(const std::string& key);
    std::pair<std::uint64_t, std::vector<std::string>> scan(std::uint64_t cursor, std::size_t count = 10) const;
    std::optional<int64_t> set_expiry(
        const std::string& key,
        int64_t expires_in_seconds
    );
    int64_t get_expiry(const std::string& key);
    // Estimated entry storage plus key/string/binary bytes, not process RAM.
    size_t get_accounted_memory() const;

    //Memory Dumps
    bool create_memory_snapshot(std::string& filename);
    SnapshotReturn read_memory_snapshot(std::string& filename);
private:
    struct Val{
        Value data;
        std::optional<std::int64_t> expiry;
        uint8_t version=0;
    };
    mutable std::mutex cache_mutex_;
    mutable HashTable<Val> cache_;

    ExpirationHeap expiration_heap_;
    std::unordered_map<std::string, ExpirationEntry> expiration_entries_;
    std::atomic_bool running_;
    std::thread expiration_thread;
    std::mutex expiration_mutex_;
    std::condition_variable expiration_condition_;
    
    std::atomic<size_t> accounted_memory=0;
    const size_t memory_limit_;

    static size_t entry_cost(const std::string& key, const Value& value);
    // Caller holds expiration_mutex_, as for all cache mutations.
    bool erase_cached_entry(const std::string& key);
    bool delete_if_expired(const Val* cache_value, const std::string& key);
    void active_expiration_check();

    
};

#endif
