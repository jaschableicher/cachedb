#include "registry.h"
#include "../database/database.h"
#include <iomanip>
#include <sstream>

void register_commands() {
    Registry* registry = Registry::get_instance();

    registry->register_command({
        .id = 1,
        .name = "SET",
        .arguments = {
            { ValueType::String, false },
            { ValueType::Any, false }
        },
        .changes_data= true,
        .handler = [](CommandContext& ctx, std::span<const Value> args) -> Value {
            const auto& key = std::get<std::string>(args[0]);
            auto result = ctx.db.set(key, args[1]);
            return result == SetResult::MemoryLimitExceeded ? std::string("Error: Memory Limit Exceeded") : std::string("OK");
        }
    });

    registry->register_command({
        .id = 2,
        .name = "GET",
        .arguments = {
            { ValueType::String, false }
        },
        .handler = [](CommandContext& ctx, std::span<const Value> args) -> Value {
            const auto& key = std::get<std::string>(args[0]);
            auto value = ctx.db.get(key);

            if (!value) return Null{};
            return *value;
        }
    });

    registry->register_command({
        .id = 3,
        .name = "DEL",
        .arguments = {
            { ValueType::String, false }
        },
        .changes_data= true,
        .handler = [](CommandContext& ctx, std::span<const Value> args) -> Value {
            const auto& key = std::get<std::string>(args[0]);
            return int64_t{ctx.db.erase(key) ? 1 : 0};
        }
    });

    registry->register_command({
        .id=4,
        .name="EXPIRE",
        .arguments = {
            { ValueType::String, false },
            { ValueType::Int64, false }
        },
        .changes_data=true,
        .handler=[](CommandContext& ctx, std::span<const Value> args) -> Value{
            const auto& key = std::get<std::string>(args[0]);
            const auto& expires_in_seconds = std::get<int64_t>(args[1]);
            if(ctx.db.set_expiry(key, expires_in_seconds).has_value()){
                return expires_in_seconds;
            }
            return -1;
        }
    });

    registry->register_command({
        .id=5,
        .name="TTL",
        .arguments = {
            { ValueType::String, false }
        },
        .handler=[](CommandContext& ctx, std::span<const Value> args) -> Value{
            const auto& key = std::get<std::string>(args[0]);
            
            auto value = ctx.db.get_expiry(key);

            if (value==-1) return Null{};
            //calculate sedconds from now
            const auto epoch_now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch());
            const std::int64_t expires_in_seconds = value- epoch_now.count() ;
            return expires_in_seconds;
        }
    });

    registry->register_command({
        .id=6,
        .name="SAVE",
        .arguments = {
            { ValueType::String, true } // Can provide a custom .db location , must include filename with .db!
        },
        .handler=[](CommandContext& ctx, std::span<const Value> args) -> Value{
            //Calls logger saving and dumps the memory into a .db file
            std::string filename = "dump.db";

            if(!args.empty()){
                //check if it is a valid location to dump to
                //If a file of that .db name exists simply overwrite it
                const auto& dump_location = std::get<std::string>(args[0]);
                if(!dump_location.ends_with(".db")){
                    return "ERR: dump file must be a .db file";
                }
                filename = dump_location;
                
            }
            //Dump simply in dump.db for now to test
            return ctx.db.create_memory_snapshot(filename) ? "Successfully dumped memory" : "ERR: Dumping memory boom";
            
        }
    });

    registry->register_command({
        .id=7,
        .name="LOAD_SNAPSHOT",
        .arguments = {
            { ValueType::String, true } // optional file to load in, if file is selected, wal log will not be checked to load back newer values into cache!
        },
        .handler = [](CommandContext& ctx, std::span<const Value> args) -> Value{
            std::string filename = "dump.db";

            if(!args.empty()){
                const auto& dump_location = std::get<std::string>(args[0]);
                if(!dump_location.ends_with(".db")){
                    return "ERR: dump file must be a .db file";
                }
                filename=dump_location;
            }
            //Simply read in dump.db for now to test!
            switch(ctx.db.read_memory_snapshot(filename)){
                case SnapshotReturn::Success:
                    return "Success";
                default:
                    return "ERR: Corrupted Snapshot File";
            };
        }
    });

    registry->register_command({
        .id=8,
        .name="LIST",
        .arguments={
            { ValueType::UInt64 , true} // limit
        },
        .handler=[](CommandContext& ctx, std::span<const Value> args) -> Value{

        }
    });
    registry->register_command({
        .id=9,
        .name="PING",
        .arguments{},
        .handler=[](CommandContext& ctx, std::span<const Value> args) -> Value{
            return "PONG";
        }
    });
    registry->register_command({
        .id=10,
        .name="EXISTS",
        .arguments={
            { ValueType::String , false} // limit
        },
        .handler=[](CommandContext& ctx, std::span<const Value> args) -> Value{
            const auto& key = std::get<std::string>(args[0]);
            auto value = ctx.db.get(key);

            if (!value) return false;
            return true;
        }
    });

    registry->register_command({
        .id=12,
        .name="SCAN",
        .arguments={
            { ValueType::Int64, false },
            { ValueType::Int64, true }
        },
        .handler=[](CommandContext& ctx, std::span<const Value> args) -> Value{
            const auto cursor = std::get<int64_t>(args[0]);
            const auto count = args.size() > 1 ? std::get<int64_t>(args[1]) : 10;
            if (cursor < 0 || count < 1 || count > 1000) {
                return "ERR: SCAN requires a nonnegative cursor and count between 1 and 1000";
            }
            const auto [next, keys] = ctx.db.scan(static_cast<uint64_t>(cursor), static_cast<size_t>(count));
            std::ostringstream reply;
            reply << next;
            for (const auto& key : keys) reply << '\n' << std::quoted(key);
            return reply.str();
        }
    });

    registry->register_command({
        .id=11,
        .name="DBSIZE",
        .arguments{},
        .handler=[](CommandContext& ctx, std::span<const Value> args) -> Value{
            return ctx.db.get_accounted_memory();
        }
    });

}
