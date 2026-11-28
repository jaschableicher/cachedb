#include <gtest/gtest.h>
#include "database/database.h"
#include "commands/executor.h"
#include "commands/command.h"
#include "protocol/protocol.h"
#include <iomanip>
#include <set>
#include <sstream>

namespace {
void ensure_commands_registered() {
    static const int initialized = (register_commands(), 0);
    (void)initialized;
}
}

TEST(ExecutorTest, SetThenGet) {
    ensure_commands_registered();
    Database db;

    EXPECT_EQ(
        std::get<std::string>(execute_command(db, Command{.name = "SET", .args = {std::string("language"), std::string("cpp")}})),
        "OK"
    );

    EXPECT_EQ(
        std::get<std::string>(execute_command(db, Command{.name = "GET", .args = {std::string("language")}})),
        "cpp"
    );
}

TEST(ExecutorTest, ScanPaginatesAndRoundTripsQuotedKeys) {
    ensure_commands_registered();
    Database db;
    const std::set<std::string> expected = {"plain", "two words", "quote\"slash\\", "line\nbreak", ""};
    for (const auto& key : expected) db.set(key, int64_t{1});
    std::set<std::string> found;
    int64_t cursor = 0;
    std::size_t pages = 0;
    do {
        const auto reply = execute_command(db, Command{.name = "SCAN", .args = {cursor, int64_t{100}}});
        // Exercise the same response encoding/decoding used by TCP and the CLI.
        const auto encoded = protocol::encode_value(reply);
        const auto object = msgpack::unpack(encoded.data(), encoded.size());
        std::istringstream page(std::get<std::string>(protocol::decode_value(object.get())));
        ASSERT_TRUE(page >> cursor);
        std::string key;
        while (page >> std::quoted(key)) EXPECT_TRUE(found.insert(key).second);
        ASSERT_LE(++pages, 82u);
    } while (cursor != 0);
    EXPECT_GT(pages, 1u);
    EXPECT_EQ(found, expected);
}

TEST(ExecutorTest, ScanValidatesArgumentsAndDefaultsCount) {
    ensure_commands_registered();
    Database db;
    EXPECT_EQ(std::get<std::string>(execute_command(db, Command{.name = "SCAN", .args = {int64_t{0}}})), "10");
    for (const auto& args : std::vector<std::vector<Value>>{
        {}, {int64_t{-1}}, {int64_t{0}, int64_t{0}},
        {int64_t{0}, int64_t{1001}}, {std::string("bad")},
        {int64_t{0}, int64_t{1}, int64_t{2}}}) {
        const auto reply = execute_command(db, Command{.name = "SCAN", .args = args});
        EXPECT_TRUE(std::get<std::string>(reply).starts_with("ERR"));
    }
    EXPECT_EQ(std::get<std::string>(execute_command(db, Command{.name = "SCAN", .args = {int64_t{999999}}})), "0");
}

TEST(ExecutorTest, ScanExcludesExpiredKeys) {
    ensure_commands_registered();
    Database db;
    db.set("expired", int64_t{1});
    db.set_expiry("expired", -1);
    uint64_t cursor = 0;
    do {
        auto [next, keys] = db.scan(cursor, 1000);
        EXPECT_TRUE(keys.empty());
        cursor = next;
    } while (cursor != 0);
}

TEST(ExecutorTest, ExpireAcceptsIntegerText) {
    ensure_commands_registered();
    Database db;

    ASSERT_EQ(std::get<std::string>(execute_command(db, Command{.name = "SET", .args = {std::string("temporary"), std::string("value")}})), "OK");
    EXPECT_EQ(std::get<int64_t>(execute_command(db, Command{.name = "EXPIRE", .args = {std::string("temporary"), int64_t{10}}})), 10);
    EXPECT_EQ(std::get<std::string>(execute_command(db, Command{.name = "GET", .args = {std::string("temporary")}})), "value");
}

TEST(ExecutorTest, ExpireRejectsNonIntegerText) {
    ensure_commands_registered();
    Database db;

    ASSERT_EQ(std::get<std::string>(execute_command(db, Command{.name = "SET", .args = {std::string("temporary"), std::string("value")}})), "OK");
    EXPECT_EQ(
        std::get<std::string>(execute_command(db, Command{.name = "EXPIRE", .args = {std::string("temporary"), std::string("10seconds")}})),
        "ERR invalid argument type at index 1"
    );
}

TEST(ExecutorTest, SetThenGetPreservesBinaryData) {
    ensure_commands_registered();
    Database db;
    CommandContext context{db};
    Bytes payload{
        std::byte{0x00},
        std::byte{0x01},
        std::byte{0x7F},
        std::byte{0x80},
        std::byte{0xFF}
    };

    ExecuteReturn set_result = Registry::get_instance()->execute(
        context,
        Command{.name = "SET", .args = {std::string("binary"), payload}}
    );

    ASSERT_TRUE(std::holds_alternative<std::string>(set_result.value));
    EXPECT_EQ(std::get<std::string>(set_result.value), "OK");

    ExecuteReturn get_result = Registry::get_instance()->execute(
        context,
        Command{.name = "GET", .args = {std::string("binary")}}
    );

    ASSERT_TRUE(std::holds_alternative<Bytes>(get_result.value));
    EXPECT_EQ(std::get<Bytes>(get_result.value), payload);
}

TEST(ExecutorTest, LargeData) {
    ensure_commands_registered();
    Database db;
    const std::string value = "Lorem ipsum dolor sit amet, consetetur sadipscing elitr, sed diam nonumy eirmod tempor invidunt ut labore et dolore magna aliquyam erat, sed diam voluptua. At vero eos et accusam et justo duo dolores et ea rebum. Stet clita kasd gubergren, no sea takimata sanctus est Lorem ipsum dolor sit amet. Lorem ipsum dolor sit amet, consetetur sadipscing elitr, sed diam nonumy eirmod tempor invidunt ut labore et dolore magna aliquyam erat, sed diam voluptua. At vero eos et accusam et justo duo dolores et ea rebum. Stet clita kasd gubergren, no sea takimata sanctus est Lorem ipsum dolor sit amet. Lorem ipsum dolor sit amet, consetetur sadipscing elitr, sed diam nonumy eirmod tempor invidunt ut labore et dolore magna aliquyam erat, sed diam voluptua. At vero eos et accusam et justo duo dolores et ea rebum. Stet clita kasd gubergren, no sea takimata sanctus est Lorem ipsum dolor sit amet. Lorem ipsum dolor sit amet, consetetur sadipscing elitr, sed diam nonumy eirmod tempor invidunt ut labore et dolore magna aliquyam erat, sed diam voluptua. At vero eos et accusam et justo duo dolores et ea rebum. Stet clita kasd gubergren, no sea takimata sanctus est Lorem ipsum dolor sit amet. Lorem ipsum dolor sit amet, consetetur sadipscing elitr, sed diam nonumy eirmod tempor invidunt ut labore et dolore magna aliquyam erat, sed diam voluptua. At vero eos et accusam et justo duo dolores et ea rebum. Stet clita kasd gubergren, no sea takimata sanctus est Lorem ipsum dolor sit amet. Lorem ipsum dolor sit amet, consetetur sadipscing elitr, sed diam nonumy eirmod tempor invidunt ut labore et dolore magna aliquyam erat, sed diam voluptua. At vero eos et accusam et justo duo dolores et ea rebum. Stet clita kasd gubergren, no sea takimata sanctus est Lorem ipsum dolor sit amet.  Lorem ipsum dolor sit amet, consetetur sadipscing elitr, sed diam nonumy eirmod tempor invidunt ut labore et dolore magna aliquyam erat, sed diam voluptua. At vero eos et accusam et justo duo dolores et ea rebum. Stet clita kasd gubergren, no sea takimata sanctus est Lorem ipsum dolor sit amet. Lorem ipsum dolor sit amet, consetetur sadipscing elitr, sed diam nonumy eirmod tempor invidunt ut labore et dolore magna aliquyam erat, sed diam voluptua. At vero eos et accusam et justo duo dolores et ea rebum. Stet clita kasd gubergren, no sea takimata sanctus est Lorem ipsum dolor sit amet. Lorem ipsum dolor sit amet, consetetur sadipscing elitr, sed diam nonumy eirmod tempor invidunt ut labore et dolore magna aliquyam erat, sed diam voluptua. At vero eos et accusam et justo duo dolores et ea rebum. Stet clita kasd gubergren, no sea takimata sanctus est Lorem ipsum dolor sit amet.";

    EXPECT_EQ(
        std::get<std::string>(execute_command(db, Command{.name = "SET", .args = {std::string("test"), value}})),
        "OK"
    );

    EXPECT_EQ(
        std::get<std::string>(execute_command(db, Command{.name = "GET", .args = {std::string("test")}})),
        value
    );
}
