| Command | Arguments / Parameters | Description |
|---|---|---|
| `SET` | `<key> <value>` | Sets a key to a specific value with an optional time-to-live. For strings with spaces, wrap them in quotations "<value>" |
| `GET` | `<key>` | Retrieves the value associated with the specified key. |
| `PING` | — | Returns `PONG` to check server connectivity. |
| `EXISTS` | `<key>` | Returns `true` if an unexpired key exists, otherwise `false`. |
| `DBSIZE` | — | Returns estimated entry storage plus key and string/binary payload bytes; excludes allocator, bucket, expiration-index, and server overhead. |
| `LIST` | `[limit]` | Not implemented yet; use `SCAN` to list keys. |
| `SCAN` | `<cursor> [count]` | Incrementally lists keys. Start with cursor `0`; repeat with the returned cursor until it is `0`. Count is a bucket-work hint (default 10, range 1–1000), not a key limit. |
| `DEL` | `<key>` | Removes specified keys. |
| `EXPIRE` | `<key> <value>` | Expires key in value seconds. Returns -1 if key is non existent |
| `TTL` | `<key>` | Returns remaining seconds until expiration. Returns (nil) if non existent expiration or key |
| `SAVE` | `[location]` | Creates a Snapshot of memory. Standard to database.db file. Returns "ERR:..." if fails |
| `LOAD_SNAPSHOT` | `[location]` | Loads in memory snapshot. Standard from database.db file |

`SCAN` returns a string: the next cursor in decimal on the first line, followed
by keys quoted with `std::quoted` (double quotes and backslashes escaped).
Keys may contain embedded newlines; parse quoted strings rather than splitting
the response into lines. Empty pages can have a nonzero cursor. Expired keys are
excluded. Results are unordered and are not a snapshot: changes or table resizing
between calls can cause keys to be repeated or missed. Restart at `0` for a new scan.
