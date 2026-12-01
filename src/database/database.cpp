#include "database.h"


Database::Database(size_t memory_limit): running_(true), memory_limit_(memory_limit){
    //start the expiration thread
    expiration_thread=std::thread(&Database::active_expiration_check,this);        
};

Database::~Database(){
    {
        std::scoped_lock lock(expiration_mutex_);
        running_.store(false);
    }
    expiration_condition_.notify_one();
    expiration_thread.join();
}

size_t Database::entry_cost(const std::string& key, const Value& value) {
    const size_t payload = std::visit([](const auto& data) -> size_t {
        using T = std::decay_t<decltype(data)>;
        if constexpr (std::is_same_v<T, std::string> || std::is_same_v<T, Bytes>) {
            return data.size();
        }
        return 0;
    }, value);
    return sizeof(std::string) + sizeof(Val) + key.size() + payload;
}

bool Database::erase_cached_entry(const std::string& key) {
    size_t cost = 0;
    cache_.with_read(key, [&](const Val& entry) { cost = entry_cost(key, entry.data); });
    if (!cache_.erase(key)) return false;
    accounted_memory -= cost;
    return true;
}

std::pair<std::uint64_t, std::vector<std::string>> Database::scan(std::uint64_t cursor, std::size_t count) const {
    std::vector<std::string> keys;
    const auto now = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    const auto next = cache_.scan(cursor, std::clamp<std::size_t>(count, 1, 1000),
        [&](const std::string& key, const Val& value) {
            if (!value.expiry || *value.expiry > now) keys.push_back(key);
        });
    return {next, std::move(keys)};
}


SetResult Database::set(std::string key, const Value& value) {
    std::scoped_lock lock(expiration_mutex_);
    const size_t new_cost = entry_cost(key, value);
    size_t old_cost = 0;
    cache_.with_read(key, [&](const Val& entry) { old_cost = entry_cost(key, entry.data); });
    const size_t remaining = accounted_memory.load() - old_cost;
    if (new_cost > memory_limit_ || remaining > memory_limit_ - new_cost) {
        return SetResult::MemoryLimitExceeded;
    }
    cache_.insert(key, Val{value, std::nullopt});
    accounted_memory = remaining + new_cost;
    if (auto it = expiration_entries_.find(key); it != expiration_entries_.end()) {
        expiration_heap_.remove(it->second);
        expiration_entries_.erase(it);
    }
    return SetResult::Success;
}

std::optional<Value> Database::get(const std::string& key){
    Val cache_val;
    auto getter = [&](Val entry_data){
        cache_val=entry_data;
    };
    if (!cache_.with_read(key, getter)) return std::nullopt;
    if (!cache_val.expiry.has_value()) return cache_val.data;

    std::scoped_lock lock(expiration_mutex_);
    if (!cache_.with_read(key, getter)) return std::nullopt;
    if(delete_if_expired(&cache_val, key)) return std::nullopt;
    return cache_val.data;
}

bool Database::erase(const std::string& key){
    std::scoped_lock lock(expiration_mutex_);
    if (auto it = expiration_entries_.find(key); it != expiration_entries_.end()) {
        expiration_heap_.remove(it->second);
        expiration_entries_.erase(it);
    }
    return erase_cached_entry(key);
}

size_t Database::get_accounted_memory() const{
    return accounted_memory;
}
