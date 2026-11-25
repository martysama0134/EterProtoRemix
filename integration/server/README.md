# eterproto server kit

Replaces the db server's `ProtoReader.cpp` (item_proto.txt / mob_proto.txt reader) with the eterproto engine,
driven by the same JSON schema as `eterproto-cli.exe`. The signatures stay the same, so `ClientManagerBoot.cpp` is untouched.

The built-in profiles describe the client only. `server-kit.json` here is the r156 profile plus what the db server needs:
the `TItemTable` / `TMobTable` structs with their C++ member names (`ItemServer`, `MobServer`), the two limit-index
columns the server fills and the `"when": ["server"]` rules. For another tree copy it, change `extends` and the structs.

## Apply to a game tree

1. Copy the engine headers: `include/eterproto/*.h` -> `server/Srcs/Server/common/eterproto/`.
2. Generate the two headers into `server/Srcs/Server/db/src/`:
   ```
   eterproto-cli gen item --schema integration/server/server-kit.json --struct ItemServer --bind TItemTable --include ../../common/eterproto/Server.h --out server/Srcs/Server/db/src/ItemProto.gen.h
   eterproto-cli gen mob  --schema integration/server/server-kit.json --struct MobServer  --bind TMobTable  --include ../../common/eterproto/Server.h --out server/Srcs/Server/db/src/MobProto.gen.h
   ```
3. Replace `server/Srcs/Server/db/src/ProtoReader.cpp` with `integration/server/ProtoReader.cpp`.
4. Build the db server. No new .cpp files are added; C++20 is already required by the current reader.
   The engine headers the kit uses never throw, so the existing `-fno-exceptions -fno-rtti` flags stay as they are.
   On FreeBSD the generated `static_assert`s only check "at least as wide", so LP64 `long` is fine.

Rerun step 2 whenever the schema changes. The generated header holds the token tables, columns and rules as C++ data
(validated by `eterproto-cli gen`), so the server neither parses JSON nor needs the schema file at runtime.

## What the server does with the schema

- Reads every txt column through the schema's codecs; unknown flags and mob enums are skipped and logged with `sys_err`,
  once per column and token (as the legacy reader did), with the vnum of the first row that has them.
- Required item columns (type, subtype, limit and apply types) stay fatal (`exit(1)`), as before.
- A bad item vnum range skips the row, as before.
- Rules with `"when": ["server"]` run after each row: size clamp, limit indexes, sell-price check (`ENABLE_CHECK_SELL_PRICE`).
  Remove the rule from the schema if your tree does not define that feature.
- Struct fields without a C++ path in the schema (MOUNT_CAPACITY, MOB_COLOR in `server-kit.json`) are not stored.

## Differences from the legacy reader

On the r156 reference data the kit fills `TItemTable` / `TMobTable` byte-identically to the old `ProtoReader.cpp`. These inputs,
absent from that data, are read differently (none is worse than before):

| Input | Legacy reader | Kit |
|---|---|---|
| A flag token written twice (`AGGR,AGGR`) | adds the bit twice (`1 << bit` summed), corrupting higher bits | sets the bit once |
| Item SUB_TYPE written as the number `-1` | `exit(1)` ("Invalid value") | accepted, stored as 255 |
| Vnum range with an empty or zero end (`100~0`, `100~`) | range wraps to `0 - 100` as DWORD (4294967196) | range 0 |
| A non-numeric vnum (`abc`) | stored as vnum 0 | row skipped and logged; for mobs the reader returns false |
