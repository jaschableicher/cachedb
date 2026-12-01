#include <gtest/gtest.h>
#include "database/database.h"

TEST(DatabaseTest, MemoryAccountingTracksPayloadsAndOverwrites) {
    Database db;
    ASSERT_EQ(db.set("key", std::string(1000, 'x')), SetResult::Success);
    const auto initial = db.get_accounted_memory();
    EXPECT_GE(initial, 1003u);
    ASSERT_EQ(db.set("key", std::string(1000, 'x')), SetResult::Success);
    EXPECT_EQ(db.get_accounted_memory(), initial);
    ASSERT_EQ(db.set("key", Bytes(2000)), SetResult::Success);
    EXPECT_EQ(db.get_accounted_memory(), initial + 1000);
    ASSERT_EQ(db.set("key", int64_t{42}), SetResult::Success);
    EXPECT_EQ(db.get_accounted_memory(), initial - 1000);
    ASSERT_EQ(db.set("longer-key", int64_t{42}), SetResult::Success);
    EXPECT_EQ(db.get_accounted_memory(), 2 * (initial - 1000) + 7);
    EXPECT_TRUE(db.erase("key"));
    EXPECT_TRUE(db.erase("longer-key"));
    EXPECT_EQ(db.get_accounted_memory(), 0u);
    EXPECT_FALSE(db.erase("missing"));
    EXPECT_EQ(db.get_accounted_memory(), 0u);
}

TEST(DatabaseTest, MemoryLimitRejectionPreservesValueExpiryAndAccounting) {
    Database db(1024);
    ASSERT_EQ(db.set("key", std::string(100, 'x')), SetResult::Success);
    ASSERT_EQ(db.set_expiry("key", 3600), 3600);
    const auto initial = db.get_accounted_memory();
    const auto expiry = db.get_expiry("key");
    EXPECT_EQ(db.set("key", Bytes(1024)), SetResult::MemoryLimitExceeded);
    EXPECT_EQ(db.set("other", Bytes(1024)), SetResult::MemoryLimitExceeded);
    EXPECT_EQ(db.get_accounted_memory(), initial);
    EXPECT_EQ(db.get_expiry("key"), expiry);
    ASSERT_TRUE(db.get("key").has_value());
    EXPECT_EQ(std::get<std::string>(*db.get("key")), std::string(100, 'x'));
    EXPECT_FALSE(db.get("other").has_value());
    // Replacement must reuse the old entry's budget, even at the exact limit.
    Database full(initial);
    ASSERT_EQ(full.set("key", std::string(100, 'x')), SetResult::Success);
    EXPECT_EQ(full.set("key", std::string(10, 'z')), SetResult::Success);
    EXPECT_EQ(full.get_accounted_memory(), initial - 90);
}

TEST(DatabaseTest, MemoryAccountingReclaimsExpiredEntries) {
    Database db;
    ASSERT_EQ(db.set("key", std::string(1000, 'x')), SetResult::Success);
    ASSERT_EQ(db.set_expiry("key", 0), 0);
    EXPECT_FALSE(db.get("key").has_value());
    EXPECT_EQ(db.get_accounted_memory(), 0u);
    EXPECT_FALSE(db.erase("key"));
    EXPECT_EQ(db.get_accounted_memory(), 0u);
}

TEST(DatabaseTest, MemoryAccountingReclaimsBackgroundExpirationWithoutReads) {
    Database db;
    ASSERT_EQ(db.set("key", Bytes(1000)), SetResult::Success);
    ASSERT_EQ(db.set_expiry("key", 0), 0);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (db.get_accounted_memory() != 0 && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    EXPECT_EQ(db.get_accounted_memory(), 0u);
}

TEST(DatabaseTest, ConcurrentWritersRespectMemoryLimit) {
    Database db(1024);
    std::atomic<int> succeeded{0};
    std::atomic<bool> start{false};
    std::vector<std::thread> writers;
    for (int i = 0; i < 8; ++i) {
        writers.emplace_back([&, i] {
            while (!start.load()) std::this_thread::yield();
            if (db.set(std::to_string(i), Bytes(600)) == SetResult::Success) ++succeeded;
        });
    }
    start = true;
    for (auto& writer : writers) writer.join();
    EXPECT_EQ(succeeded.load(), 1);
    EXPECT_LE(db.get_accounted_memory(), 1024u);
    for (int i = 0; i < 8; ++i) db.erase(std::to_string(i));
    EXPECT_EQ(db.get_accounted_memory(), 0u);
}

TEST(DatabaseTest, RepeatedShutdownWithNoExpirations) {
    for (int i = 0; i < 1000; ++i) {
        Database db;
        std::this_thread::yield();
    }
}

TEST(DatabaseTest, RepeatedShutdownWithPendingExpiration) {
    for (int i = 0; i < 1000; ++i) {
        Database db;
        db.set("key", "value");
        ASSERT_EQ(db.set_expiry("key", 3600), 3600);
        std::this_thread::yield();
    }
}

TEST(DatabaseTest, SetAndGet) {
    Database db;

    db.set("name", "alice");

    const auto value = db.get("name");
    ASSERT_TRUE(value.has_value());
    ASSERT_TRUE(std::holds_alternative<std::string>(*value));
    EXPECT_EQ(std::get<std::string>(*value), "alice");
}

TEST(DatabaseTest, SetOverwritesValue) {
    Database db;
    db.set("x", "1");
    db.set("x", "2");

    const auto value = db.get("x");
    ASSERT_TRUE(value.has_value());
    ASSERT_TRUE(std::holds_alternative<std::string>(*value));
    EXPECT_EQ(std::get<std::string>(*value), "2");
}

TEST(DatabaseTest, MissingKeyReturnsNullopt) {
    Database db;

    EXPECT_FALSE(db.get("missing").has_value());
}

TEST(DatabaseTest, UnexpiredKeyRemainsAvailable) {
    Database db;
    db.set("key", "value");

    EXPECT_EQ(db.set_expiry("key", 60), 60);
    EXPECT_TRUE(db.get("key").has_value());
}

TEST(DatabaseTest, ExpiredKeyIsNotReturned) {
    Database db;
    db.set("key", "value");

    EXPECT_EQ(db.set_expiry("key", 0), 0);
    EXPECT_FALSE(db.get("key").has_value());
}

TEST(DatabaseTest, OverwriteAndEraseRemoveExpiration) {
    Database db;
        ASSERT_EQ(db.set("overwritten", "old"), SetResult::Success);
    ASSERT_EQ(db.set_expiry("overwritten", 3600), 3600);
        ASSERT_EQ(db.set("overwritten", "new"), SetResult::Success);
    EXPECT_EQ(db.get_expiry("overwritten"), -1);
    const auto overwritten = db.get("overwritten");
    ASSERT_TRUE(overwritten.has_value());
    EXPECT_EQ(std::get<std::string>(*overwritten), "new");

    ASSERT_EQ(db.set("deleted", "value"), SetResult::Success);
    ASSERT_EQ(db.set_expiry("deleted", 3600), 3600);
    EXPECT_TRUE(db.erase("deleted"));
    EXPECT_FALSE(db.get("deleted").has_value());
    ASSERT_EQ(db.set("deleted", "replacement"), SetResult::Success);
    EXPECT_EQ(db.get_expiry("deleted"), -1);
}

TEST(DatabaseTest, RepeatedExpiryUpdateUsesLatestDeadline) {
    Database db;
    db.set("key", "value");
    ASSERT_EQ(db.set_expiry("key", 3600), 3600);
    ASSERT_EQ(db.set_expiry("key", 0), 0);
    EXPECT_FALSE(db.get("key").has_value());
}

TEST(DatabaseTest, UpdatingExpirationReordersHeap) {
    ExpirationHeap heap;
    ExpirationEntry first{"first", 10};
    ExpirationEntry second{"second", 20};
    ExpirationEntry third{"third", 30};
    heap.insert(first);
    heap.insert(second);
    heap.insert(third);

    heap.update(third, 5);
    EXPECT_EQ(heap.top(), &third);
    heap.update(third, 40);
    EXPECT_EQ(heap.top(), &first);
    heap.remove(first);
    EXPECT_EQ(heap.top(), &second);
    heap.pop();
    EXPECT_EQ(heap.top(), &third);
    heap.pop();
    EXPECT_TRUE(heap.empty());
}
/*
TEST(DatabaseTest, HandlesBinaryData) {
    Database db;

    std::vector<std::byte> binary_data = {
        std::byte{0x00}, std::byte{0x01}, std::byte{0x7f}, std::byte{0xff}
    };

    std::string binary_value;
    binary_value.reserve(binary_data.size());
    for (const auto byte : binary_data) {
        binary_value.push_back(static_cast<char>(byte));
    }

    db.set("binary", binary_value);

    const auto value = db.get("binary");
    ASSERT_TRUE(value.has_value());
    ASSERT_TRUE(std::holds_alternative<std::string>(*value));
    EXPECT_EQ(std::get<std::string>(*value), binary_value);
}*/
