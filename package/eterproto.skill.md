---
name: eterproto
description: Read, check, convert and bulk-edit Metin2 item_proto / mob_proto with eterproto-cli (txt, client binary and SQL; SQL-like UPDATE on the txt files with a preview and a backup). Use when the user mentions item_proto, mob_proto, item_names.txt, mob_names.txt, proto txt files or EterProto.
---

You have access to `eterproto-cli` for Metin2 `item_proto` and `mob_proto` files.

## Key concepts
- One proto exists in three formats:
  - txt: `item_proto.txt` + `item_names.txt`, `mob_proto.txt` + `mob_names.txt` (tab separated, first line is the header; columns are read by position, so other header names only warn and another column count is an error);
  - client binary: `item_proto`, `mob_proto` (no extension);
  - SQL: the `item_proto` / `mob_proto` tables.
- A **profile** (a JSON schema) defines the columns, flag/type tokens and binary layouts. Built-in: `r156` (standard, the default; item r156 / mob r255, LZO), `r199` (2024; item r199 / mob r288, Snappy) and `r207` (2026; item r207 / mob r292, Snappy), named by the item struct they write; all use the classic txt columns, r199 / r207 with extra columns for the new fields. Structs are named by record size (`r284`). `eterproto-cli profiles --json` lists what a folder can use and which one is active. With no `"schema"` in `eterproto.json` and no `--schema`, a folder whose txt headers are not r156's uses the built-in they belong to (r199 vs r207 by the record size of a packed file there); stderr says which.
- Settings come from `eterproto.json` files layered key by key: `%USERPROFILE%`, next to the exe, the current folder, the `--in` folder, then `--config FILE`. `"schema"` names the profile (or `--schema NAME`); `lint --json` shows the profile chain and the files read.
- A profile reads every layout of its family by record size; `pack` writes the profile's layout unless `--write-struct PROTO=STRUCT` / `--compress lzo|snappy` (or `"write"` in `eterproto.json`) says otherwise. Warnings name columns a smaller layout can't hold.
- txt files are specific to their profile's columns. To move them to another profile run `eterproto-cli migrate all --to-profile NAME --dry-run --json` first, show the result, then run it without `--dry-run` (it keeps `.bak` copies) and set `"schema"` to that profile.
- **Countries:** a shared `item_proto.txt` / `mob_proto.txt` with names per country in `<cc>/item_names.txt` / `<cc>/mob_names.txt` (root `item_names.txt` is the fallback, then the Korean name). `pack all --countries [de,it]` writes `<cc>/item_proto`; `unpack all --countries` builds that layout from a client's `<cc>/` binaries and lists how the countries differ (`--base CC`, `--names-base CC`; `--in` may also be a pack folder with the countries in its `locale/` subfolder); `"countries_out"` in `eterproto.json` is where `pack --countries` writes when there is no `--out` (e.g. a client's `<pack>/locale`); `check all --countries` reports missing or untranslated names; `--country CC` makes `check`, `update`, `convert`, `pack` and `unpack` work on one country. `"countries": true` or a list in `eterproto.json` makes it the default (`--no-countries` for one run); `"countries_base"` names the default language (`en`); `"country_names"` (`{"item": "item_names_orig.txt", "mob": "mob_names_orig.txt"}`) is the names file in each country folder when it is not `item_names.txt`. Country folders are short codes (`de`, `cz`, `gr`, `ae`: Metin2 country codes, not ISO 639) or full names (`germany`, `hongkong`, `newcibn`, `common`). A names line with only a vnum is an empty name on purpose.
- Commands take a target: `item`, `mob` or `all`. Files are read from and written to the current folder; `--in DIR` / `--out DIR` change that.
- The txt files are **not UTF-8**: NAME / ITEM_NAME(K) are CP949 (Korean) bytes and LOCALE_NAME uses the `codepage` from `eterproto.json` (default 1252). Do not rewrite these files with a text-editing tool: it re-encodes them and breaks the names. Change cells with `eterproto-cli update`.

## Commands
```bash
eterproto-cli check all                    # parse txt and report problems (--from sql|bin to check those)
eterproto-cli pack all                     # txt -> client binary (--from sql to read the database)
eterproto-cli unpack all                   # client binary -> txt (--to sql writes a .sql script)
eterproto-cli convert mob --from bin --to sql
eterproto-cli diff all oldDir newDir --as txt   # compare two folders (--as bin is the default)
eterproto-cli update "UPDATE mob SET EXP = EXP * 1.3 WHERE LEVEL >= 50" --dry-run
eterproto-cli sql create all               # print CREATE TABLE; "sql alter all" after adding flags
eterproto-cli lint                         # check the profile and print a summary (profile chain, config files)
eterproto-cli profiles --json              # the profiles this folder can use; active = true for the one in use, structs = sizes written
eterproto-cli migrate all --to-profile r207 --dry-run   # convert the txt files to another profile
eterproto-cli pack mob --write-struct mob=r284 --compress lzo   # write another readable layout
eterproto-cli pack all --countries         # one binary per country folder (de/, it/, ...) from the shared txt
eterproto-cli unpack all --countries --in client/locale --out work   # client country folders -> shared txt + names
eterproto-cli update "UPDATE item SET locale_name = 'Spada' WHERE locale_name = 'Sword'" --country it --dry-run
eterproto-cli --help                       # full usage
```

## JSON output
Add `--json` to `check`, `pack`, `unpack`, `convert`, `diff`, `update`, `migrate`, `lint`, `profiles` or `version` to get one JSON object on stdout instead of text, errors included (`"error": {"message": ...}`, plus `"position"` for UPDATE statement errors). Every result has `"command"` and `"exit"` (the process exit code), except a command line that cannot be parsed, which gives only `"exit": 1` and `"error"`. Commands that load a profile add `"profile"` (`name`, `source`, `chain`, `default`) and `"config_sources"`; per proto, `"layout"` is the layout a binary was read with and `written[]` has `layout` and `compress`.
- `check` / `pack` / `unpack` / `convert` / `diff`: `"protos"`, one entry per proto with `"proto"`, `"exit"`, `"rows"`, `"issues"` (`severity`, `file`, `row`, `column`, `token`, `message`; `row` is the txt line, or the record number for bin and SQL), `"written"` (`file`, `rows`), `"messages"` (the text lines). `diff` gives `"differences"` instead (`key`, `kind`: `changed` with `column`/`a`/`b`, `only_in_a`, `only_in_b`, `duplicate_in_a`/`duplicate_in_b` with `count`).
- `version`: `"version"`, `"author"`, `"url"`.
- Country mode (`--countries` / `--country`): each proto entry adds `"countries"` (`country`, `written` files; pack: `fallback` with `root` and `korean` counts; unpack: `missing`, `extra`, `duplicates`, `changed` per column), `"backups"`, and for unpack `"base"` and `"overlaps"`. `lint --json` shows `"countries"` (`value`, `source`) when `eterproto.json` sets it.
- `update`: `"proto"`, `"dry_run"`, `"rows_matched"`, `"clamped"`, `"changes"` (every changed cell: `key`, `column`, `before`, `after`, `clamped`), `"saved"` (`file`, `backup`), `"issues"`, `"messages"`.
- Text that is not valid UTF-8 (raw CP949 bytes in a token) is written byte by byte as `\u00XX` escapes (U+0080 to U+00FF).

## update
`update` edits the txt in place. Only the changed cells are rewritten and rows are kept in ascending vnum order (txt, names files and SQL are always written that way); the old file is kept as `<file>.bak-YYYYMMDD-HHMMSS` (`--no-backup` skips it).
- `UPDATE <proto> SET <column> = <expr> [, ...] [WHERE <condition>]`. Columns are the txt header names (`EXP`, `LEVEL`, `AI_FLAG`, `ITEM_TYPE` ...). The key column (`VNUM`, `ITEM_VNUM~RANGE`) can't be changed.
- Expressions: numbers, columns, `+ - * /` and parentheses; text columns (`NAME`, `LOCALE_NAME`) take `'text'`.
- On item_proto, `LEVEL` in a condition is the value of the first LIMIT_TYPE/LIMIT_VALUE pair whose type is LEVEL (0 when none is); it can't be assigned.
- Conditions: `= != <> < <= > >=`, `IN (...)`, `BETWEEN a AND b`, `LIKE '%wolf%'` (each also with `NOT`: `NOT IN`), `<flags column> HAS <token>` (`AI_FLAG HAS AGGR`), `AND`, `OR`, `NOT`.
- Flags: `AI_FLAG = AI_FLAG + AGGR`, `AI_FLAG = AI_FLAG - AGGR`, or a list `AGGR | NOMOVE`.
- Integer results are rounded and clamped to the range of their field in the client struct `pack` writes (reported as "clamped"). A type, subtype or rank must land on a name the schema knows: `SET RANK = 300` stops with exit 2 (`RANK has no token for 300 at VNUM ...`) and nothing is written.
- The preview lists the first 20 changed cells as `VNUM 101  EXP 100 -> 130`.

## Exit codes
| Code | Meaning |
|---|---|
| 0 | success |
| 1 | usage or config error (bad option, unknown proto, missing config) |
| 2 | data error: a bad cell, a schema mistake or an UPDATE that cannot run |
| 3 | file or system error (cannot read/write, SQL client failed) |
| 4 | `diff` found differences |

Problems are printed as `error: item_proto.txt:12 ITEM_TYPE: unknown token "ITEM_FOO"` (file:line column: message). The first error stops the run; `--lenient` reports bad cells and keeps going (unknown tokens are kept as they are).

`pack`, `unpack` and `convert` exit 2 and write nothing when there are no rows; pass `--allow-empty` only when the user really wants an empty file. A vnum outside 0-4294967295 is an error. Duplicate vnums are a warning: report them to the user.

## Workflow
1. Run `eterproto-cli check all --json` before changing anything and report the problems it finds.
2. For bulk edits, run `update "..." --dry-run --json`, show the changes to the user, then run it without `--dry-run`.
3. After editing the txt, run `check all`, then `pack all` if the user wants the client files.
4. `--apply` (with `--to sql`) writes to the database: only use it when the user asks for it.
5. Never put a database password in `eterproto.json`; the tool refuses one.

`eterproto-gui.exe` is the editor for people (tabs, filters, mass update with preview); use `eterproto-cli` instead.
