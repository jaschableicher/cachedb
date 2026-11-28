#include "database.h"
# define MAX_MEMORY_ALLOWED 123455123//Test value


Database::Database(): running_(true){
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

constexpr size_t overhead=sizeof(uint64_t)+sizeof(uint8_t);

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
    //check memory first!
    size_t estimated_cost = sizeof(value)+sizeof(key)+overhead;
    
    if(accounted_memory+estimated_cost>MAX_MEMORY_ALLOWED) return SetResult::MemoryLimitExceeded;
    accounted_memory+=estimated_cost;
    std::scoped_lock lock(expiration_mutex_);
    if (auto it = expiration_entries_.find(key); it != expiration_entries_.end()) {
        expiration_heap_.remove(it->second);
        expiration_entries_.erase(it);
    }
    cache_.insert(key, Val{value, std::nullopt});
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
    std::optional<Value> val;
    cache_.with_read(key, [&](const Val& entry) {
        val = entry.data;
    });
    accounted_memory-=overhead+sizeof(val.has_value()?val.value():0);
    return cache_.erase(key);
}

const size_t Database::get_accounted_memory() const{
    return accounted_memory;
}
