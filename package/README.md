# EterProto ReMIX

One tool for item_proto and mob_proto: txt, SQL and the client binaries, driven by a JSON schema you can edit.

Two programs: `eterproto-cli.exe` for the command line and scripts, `eterproto-gui.exe` to browse and edit the txt
files (see [GUI](#gui)). `eterproto-cli --version` prints the version, the author and the project page (`version --json`
adds `author` and `url`); in the GUI they are under Help > About, with Copy version for bug reports.

## Quick use

With no `eterproto.json` the built-in **r156** profile is used (item r156, mob r255, like Mysql2Proto). For other
proto structures (the r199 / r207 clients, your own) pick a profile, see [Profiles and workspaces](#profiles-and-workspaces).
Copy `eterproto.json.sample` to `eterproto.json` to set the profile, the SQL connection and the code page.

| You want | Run |
|---|---|
| txt -> client files | `pack_all.bat` (or `eterproto-cli pack all`) |
| client files -> txt | `unpack_all.bat` (or `eterproto-cli unpack all`) |
| SQL -> client files | `pack_from_sql.bat` |
| client files -> SQL script | `unpack_to_sql.bat` (add `--apply` to run it) |
| find mistakes in txt | `eterproto-cli check all` |
| what changed between two folders | `eterproto-cli diff all old new --as txt` |
| SQL table definitions | `eterproto-cli sql create all` (`eterproto-cli sql alter all` after adding a flag) |
| check an edited schema | `eterproto-cli lint` |
| reuse an old DumpProto.json | `eterproto-cli import dumpproto DumpProto.json` (prints a `tokens` section) |
| change many rows at once | `eterproto-cli update "UPDATE mob SET EXP = EXP * 1.3 WHERE LEVEL >= 50"` (`--dry-run` to preview) |
| see the profiles a folder can use | `eterproto-cli profiles` (`*` marks the active one, `[item r207, mob r292]` the struct sizes it writes) |
| convert txt to another profile | `eterproto-cli migrate all --to-profile r207` (`--dry-run` to preview) |
| write an older layout | `eterproto-cli pack mob --write-struct mob=r284` (`--compress lzo` for LZO) |
| one client per country (shared txt, translated names) | `eterproto-cli pack all --countries`, see [Countries](#countries) |

Files are read from and written to the current folder; use `--in` and `--out` for others.
A bad cell stops the run with file, row, column and value. `--lenient` turns that into warnings.
`pack`, `unpack` and `convert` refuse to write a file with no rows (exit 2, an existing file stays); `--allow-empty`
writes it. Duplicate vnums are a warning.
`--json` prints the result of `check`, `pack`, `unpack`, `convert`, `diff`, `update`, `lint`, `profiles` or `version` as one JSON
object (issues, written files, differences, every changed cell, errors), for scripts and AI agents; the fields are
listed in `eterproto.skill.md`.

txt, names files and SQL scripts are always written in ascending vnum order (some servers stop reading at a vnum
lower than the one before it): unpack, convert, Export SQL and every save, which also puts a file that was out of
order in order (each line keeps its bytes; a comment line moves with the row under it).

`update` edits the txt in place: only the changed cells are rewritten (rows kept in vnum order), and the old file is kept as
`<file>.bak-YYYYMMDD-HHMMSS` (`--no-backup` skips it). Conditions use columns of the same proto
(`=`, `!=`, `<`, `>`, `IN (...)`, `BETWEEN a AND b`, `AI_FLAG HAS AGGR`, `LIKE '%wolf%'`, `AND`, `OR`, `NOT`; on items
`LEVEL` is the LIMIT_VALUE whose LIMIT_TYPE is LEVEL);
flags take `AI_FLAG = AI_FLAG + AGGR`, `- AGGR`, or a list `AGGR | NOMOVE`. Integer results are rounded
and kept inside the range of their field in the struct `pack` writes. A type, subtype or rank must land on a name the schema knows:
`SET RANK = 300` stops with `RANK has no token for 300 at VNUM ...` and changes nothing.
LOCALE_NAME text uses `"codepage"` from `eterproto.json` (default 1252): a number, or the locale country (`de`, `ro`...).

## GUI

`eterproto-gui.exe` opens a folder with `item_proto.txt` / `mob_proto.txt` (and their names files) with the same settings
and profile as `eterproto-cli` run in that folder. You can also drop a folder on the exe or pass it as an argument.

- **Start screen** (nothing open): Open folder, Open file, New workspace and Unpack client locales as cards, with
  what each does; the recent folders and files with what each is (folder, packed, txt, names) and their profile.
  Click one to open it; its X removes it from the list (the files stay), Clear empties it. File > Recent has the same
  list. On the right, the themes in their own colours (one click switches) and how to edit cells (in the grid, or
  with the edit panel too).
- **Header** under the menu: the workspace (its path on hover), item_proto / mob_proto with their row counts (click to
  switch; Ctrl+PgUp / PgDn too), the unsaved edits and **Save**, which writes every changed file (Ctrl+Shift+S; Ctrl+S
  saves the open tab's).
- **File > New workspace...** (Ctrl+N): pick a folder, a profile and which protos; it writes their txt and names files
  with just the header, and an `eterproto.json` naming the profile, then opens them. Add rows with Edit > New
  row (Insert). Files already there are never overwritten; a folder whose `eterproto.json` names another profile is refused.
- **Tools > Pack** (Ctrl+P) writes `item_proto` / `mob_proto` into the folder from its txt files, and **Tools > Export
  SQL** writes `item_proto.sql` / `mob_proto.sql` (an upsert of every row): the same as `eterproto-cli pack all` and
  `convert all --to sql` there, write settings included. **Tools > Pack from database** packs from the database tables
  (like Mysql2Proto); it needs an `"sql"` section in `eterproto.json` (see [SQL setup](#sql-setup)). Each asks about
  unsaved edits first and reads the files on disk. They work on a folder opened as such (a country workspace has Pack all
  countries instead; packed files and a txt opened under another name have none of them).
- **Copy rows:** Edit > Copy rows as txt lines / names lines / SQL, or right-click a row: the selected rows (Ctrl or
  Shift click for more) as lines to paste into another `item_proto.txt` and names file, or as an SQL upsert of just
  those rows, for a tutorial or another server.

- The **Profile** list at the top right switches the folder to another profile: it writes `"schema"` into the folder's
  `eterproto.json` (other keys are kept) and reloads. It only switches when the txt headers fit the new profile, and
  asks about unsaved edits first.

- **Single files:** drop files on the window, or use File > Open file...:
  - a packed `item_proto` / `mob_proto` (any name) opens as a table with the folder's profile when it
    reads it, else the built-in profile with that record size. Save writes `item_proto.txt` + `item_names.txt` next
    to it (existing ones keep a `.bak`); the packed file is not touched. A packed file of the other proto from the
    same folder opens as a second tab, with another profile if it needs one; one of a proto already open replaces
    that tab (both would save to the same txt). File > Reload reads the packed files again;
  - a proto txt opens that proto alone and Save writes back into it, whatever its name (`item_proto (1).txt`
    included): it is recognised by its header. Its names file is `item_names.txt` of its folder, or
    `item_names (1).txt` when there is one;
  - a names file dropped next updates the names of the open tab (only the vnums it has). In a country workspace, a
    file inside a folder named like one of its countries fills that country, saved into that country's names file of
    the workspace; otherwise the names are saved into the tab's names file. The dropped file is never written.
- File > Close closes every open file (asking first about unsaved changes) and leaves the window empty, as at start.
- One tab per proto: sort by any column, search by vnum, range or name (Edit > Find, Ctrl+F), filter with a `Where` line
  (`LEVEL >= 20 AND AI_FLAG HAS AGGR`), and tick "changed only" to see your edits. The Where line (and Mass update's
  statement) is coloured as you type: keywords, columns, values, numbers, strings, and in red what can't be read.
- **Filter** at the end of the Where line opens the condition builder, for those who'd rather not type it: rows of
  column, operator (`=`, `<`, contains, begins with, is empty, is between, is in list, has...: only those the column
  can run) and value. The `...` after a value lists the column's tokens or the values its rows have, with a search
  (Enter takes the first); for "is in list" tick several. Rows join with AND or OR (click to switch), and an unticked
  row is left out; the + at the end of the last row adds one. The grid filters as you build: the Where line becomes
  what it said before the builder opened AND the built condition; Filter again closes the builder (typing in the
  Where line closes it too). Right-click a cell > Filter adds a condition on its value (`ITEM_TYPE = ITEM_WEAPON`,
  `AI_FLAG HAS AGGR`, `GOLD >= 100`...).
- **Sort by several columns:** Shift+click more headers, or Sort next to Filter: rows of column and ASC / DESC,
  moved up and down with the arrows, unticked to leave one out; + and Apply at the end of the last row add a column and
  sort the grid (the headers show the order).
- Items have no LEVEL column, but the builder and the Sort panel list **LEVEL** first (in the accent colour): the
  value of the item's LEVEL limit, 0 when it has none.
- Edit cells in the grid, as in a database tool: click a cell, then double-click it, press Enter or F2, or just type
  (typing replaces the value). Enter or a click elsewhere writes it, Tab writes it and edits the next cell, Escape
  puts the old value back. Arrow keys move between cells. Types, subtypes and flags are typed as their tokens
  (`ITEM_WEAPON`, `ANTI_DROP | ANTI_SELL`) or picked from the list under the arrow of the selected cell (type in its
  filter, Enter takes the first match; flags are ticked one by one; hover a flag to see what it does in game). A token the schema doesn't define (`FOO`, a flag
  from another server) is written as typed and shown red. A value the column can't hold at all (letters in a number
  column) turns the cell red, says why and is not written.
- The bar under the grid: **+** New row (Insert) opens a new row with the first free vnum after the current row,
  shown last and marked `*` while you fill it in; the **check mark** adds it (it takes its place in vnum order), the
  **cross** drops it; while it is open, +, - and reload wait. **-** deletes the selected rows (Ctrl+Delete, also on a
  row's right-click menu, which delete at once; the bar's minus asks first); the **arrow** reloads the files from disk (asking about unsaved edits first); the curved arrows undo and redo. Every change can be undone (Ctrl+Z / Ctrl+Y).
- **Ctrl+C / Ctrl+V** on the grid copy and paste tab-separated text, as spreadsheets and database tools do: Ctrl+C
  puts the selected rows on the clipboard, the shown columns in their order. Ctrl+V of lines with a cell for every
  shown column adds them as new rows (one undo step; when their vnums are taken they move together to the nearest
  free ones, refine links between them kept); anything else fills cells from the current one, right and down. A
  header line with the column names is skipped; a value a column can't hold is refused and named.
- Edit > Duplicate rows... (Ctrl+D) copies the selected rows (Ctrl or Shift click for more) under new vnums. It
  proposes the free vnums nearest to them, keeping the gaps between the rows; on items it moves by tens when the
  group starts on a ten (untick "In steps of 10" for any free vnum), so Sword+0..+9 lands on another +0..+9. Type
  another first vnum to choose; a vnum already taken is named and blocks it. A refined vnum that points at one of the
  copied rows moves with the copy (the copied +0..+9 chain refines into itself). One undo step; the copies stay selected.
- View > Edit panel (Ctrl+E) shows the selected row as a form on the right (names, numbers, types and subtypes as
  lists, flags as chips), for those who prefer it; its X hides it again. It starts hidden; the start screen has the same
  choice.
- View > Theme: Auto (the default: Neon Noir when Windows apps are dark, Porcelain Rose when they are light; it
  switches with Windows), Neon Noir (violet black, rose and cyan), Jade Night (ink teal and jade), Ember Forge
  (warm charcoal and orange), Porcelain Vermilion and Porcelain Rose (light) or Classic Blue (the earlier look). Each
  has its own font, bundled in the exe; Segoe UI draws what a font lacks (Cyrillic, Greek, Arabic) and Malgun Gothic
  the Korean names. Remembered.
- The grid shows the type as a coloured pill and each flag as a small chip; the selected rows have an accent bar.
- Tools > Mass update (Ctrl+M) is `eterproto-cli update` with a form and a live preview of every cell it changes.
  It works on the filtered or the selected rows, and Apply is one undo step. Where... next to the statement opens the
  same condition builder and adds what it builds to the statement's WHERE.
  Its Examples list has ready statements (weapon and armour VALUE0-VALUE5, item level requirement, prices, mob EXP
  and gold); pick one, edit it, check the preview, Apply.
- Tokens the schema doesn't know (a flag from another server, say) are shown red and kept as they are.
  Problems found while loading are listed under View > Issues; click one to jump to its row.
- Ctrl+S saves the current tab, Ctrl+Shift+S saves all. Only edited cells are rewritten. The old file is kept as
  `<file>.bak-YYYYMMDD-HHMMSS`. If a file changed on disk since you opened it, you're asked before it is overwritten.

- **Countries** (see [Countries](#countries)): a folder with country subfolders opens in country mode. The **Country**
  list at the top right picks whose names LOCALE_NAME shows and edits (`(root)` is the root names file); each row has
  the country's flag, language and code page, how many names it has translated (red when none, amber below 95%) and
  "base" on the default language (`"countries_base"`, first in the list). Names a
  country doesn't have are greyed (they come from the root names, else the Korean name) and "missing names" shows
  only those rows. A country field you edit gets its own name; "Use fallback" drops it again. A folder opens on the
  default language when it has a folder of its own (else on `(root)`, marked with that language's flag); then on the
  country you picked last. **All** next to the Country list (or View > All countries) shows every country as a
  column right after the root LOCALE_NAME, its flag in the header. A vnum with no name of its own shows, in grey,
  the name a pack would write: the root name, else the Korean NAME (read as Korean, not in LOCALE_NAME's code page).
  The Korean name column is called NAME in the grid on both protos (the item txt calls it ITEM_NAME(K); `NAME` works
  in conditions). **KR** at the end of the filter line reads and writes it as Korean (949); untick it for a server
  that keeps other text there, and NAME uses LOCALE_NAME's code page (remembered). Tools > Add language... (also at the bottom of the
  Country list) creates a country: pick a main language (the others are under More languages, search by code,
  language or full name) or type a folder name of your own; its names files start with just the header, so every
  name falls back to the root names until translated, and it is added to `"countries"` when that is a list. Save writes the txt and every changed names file. Tools > Pack all countries packs
  every country into its folder (asking about unsaved edits first). File > Unpack client locales... reads a client's
  `locale` folder, shows how the countries differ, and writes the shared layout into a folder of your choice (with an
  `eterproto.json` naming the profile when it has none; a folder whose `eterproto.json` names another profile is
  refused). Open folder on a client works too: a folder with packed item_proto / mob_proto and no txt opens them, and
  a client's locale (or pack) folder offers Unpack client locales for it, or to open one country's packed files.

NAME is shown as Korean (code page 949) and LOCALE_NAME in the code page picked at the top right (the list names the
countries of each code page; `1250 ro` also writes ș ț as ş ţ). Names you don't
edit are written back byte for byte, whatever encoding they really use. Text that the code page can't hold is
refused instead of saved.

## Profiles and workspaces

A **profile** is a schema: the proto structures, the txt columns and the token names. Built-in profiles, named by the
item struct they write:

| Profile | Writes | Also reads | txt columns |
|---|---|---|---|
| `r156` (standard, the default) | item r156, mob r255, LZO | item r152/r158, mob r235-r276 | classic (`ITEM_VNUM~RANGE`, `VNUM`...) |
| `r199` (2024) | item r199, mob r288, Snappy | item r207, mob r255-r292 | classic plus columns for every new field |
| `r207` (2026) | item r207, mob r292, Snappy | item r199, mob r255-r288 | classic plus columns for every new field |

Structs are named by their record size; the year (or region) is only a hint:

| item | | mob | |
|---|---|---|---|
| r152 | 2007 | r235 | 2007 |
| r156 | standard, 2012 | r255 | standard, 2011 |
| r158 | 2016 | r256 | 2014 |
| r199 | 2024 | r262 | 2015 |
| r207 | 2026 | r263 | 2016BR |
| | | r266 | 2016 |
| | | r275, r276 | 2017 |
| | | r284 | 2022 |
| | | r288 | 2024 |
| | | r292 | 2026 |

- Reading picks the layout by record size, so one profile reads every client its family knows; `pack` writes the
  profile's layout unless you choose another (below). `eterproto-cli profiles` lists them, `lint` shows the active one.
- Pick one with `"schema": "r207"` in `eterproto.json` or `--schema r207`. A path works too
  (`"schema": "schemas/mine.json"`), and `builtin:r156` always means the built-in copy. With neither, a folder uses
  `r156`, or the built-in whose headers its txt files have when r156's don't (r199 and r207 share theirs: the record
  size of a packed `item_proto` / `mob_proto` there picks one). So the txt saved next to a packed r207 file reopen as
  r207 in the GUI and the CLI.
- **Your own profile:** a small file that extends a built-in and states only the differences, in a `schemas` folder next
  to `eterproto.json` (or next to the exe):
  ```json
  { "eterproto": 1, "extends": "r207", "label": "my server", "description": "writes mob r284",
    "protos": { "mob": { "binary": { "struct": "r284" } } } }
  ```
  Objects merge key by key, lists (like `columns`) are replaced, and `null` removes an inherited entry. A file named like a
  built-in replaces it and may extend it. `"label"` is shown after the name (`mine (my server)`); a struct takes one too.
- **Which layout pack writes:** per profile and proto in `eterproto.json`, or for one run on the command line:
  ```json
  "write": { "r207": { "mob": { "struct": "r284", "compress": "snappy" } } }
  ```
  `eterproto-cli pack all --write-struct mob=r284 --compress lzo`. Writing a smaller layout warns for each
  column it can't hold (`RESIST_CLAW is not in r255; 12 rows lose their value`), and `r199` / `r207` warn when
  a binary has bytes no column holds.
- txt columns are read by position: a header with other names only warns, another column count stops (it is a txt
  of another profile).
- txt files differ between profiles (header and columns). `eterproto-cli migrate all --to-profile r207`
  rewrites them for another profile: columns are matched by field, types, subtypes and flags by name (so a renumbered
  table keeps the meaning). A name the target lacks stops it
  (`--lenient` keeps the number, or drops it when the target uses that number for another name); values that had
  no name stay numbers. Each replaced file keeps a `.bak` copy,
  `--dry-run` shows what would happen, `--out DIR` writes elsewhere. Then set `"schema"` to the new profile.
  In the GUI, picking a profile whose columns differ offers the same conversion, with a summary first.

**Workspaces.** Settings come from several `eterproto.json` files, each overriding the one before it key by key:
`%USERPROFILE%\eterproto.json`, the one next to the exe, the one in the current folder, the one in the `--in` folder, then
`--config FILE`. So shared settings (SQL, code page) can live in your user folder and each workspace only names its
profile. `null` clears an inherited value. `lint` and `--json` show the files that were read.

Changes from 1.1: the exe-folder and user-folder files now also apply under a working-folder file, `--config FILE` is the
top layer instead of the only file, and a relative `defaults_file` of a local SQL client is relative to the
`eterproto.json` that sets it.

Notes on `r199` and `r207`: token names follow the txt tables of the dumper those clients' files are made with, which
differ from the client source in a few places (item types 38/39, limit `DURATION`, the order of NOATTCHUNJO/NOATTJINNO);
the profile's `_notes` list them. Their names may use all 25 bytes of their field, and mob records keep their file order.

## Countries

Every country's `item_proto` / `mob_proto` hold the same data and differ only in the translated names. Keep the data
once and the names per country, like PackProtos.py does:

```
myproto/
  item_proto.txt, mob_proto.txt      shared by every country
  item_names.txt, mob_names.txt      root names: used where a country has none (optional)
  de/item_names.txt, de/mob_names.txt
  it/item_names.txt, ...
```

- `eterproto-cli pack all --countries` packs every country folder (a known code or full name, see below, that holds
  names files) to `<country>/item_proto` and `mob_proto`, next to the names. `--countries de,it` packs only
  those; other folder names (`kr`) work when listed. `--out DIR` writes `DIR/<country>/...` (PackProtos users:
  `--out _out`). Existing binaries are kept as `.bak-YYYYMMDD-HHMMSS` copies. Nothing is written when any proto or
  country has an error.
- A vnum with no line in a country's names file takes the root name, else the Korean name, and a warning counts them.
  A line with a vnum and no name (`3974<TAB>`) is a name on purpose and stays empty.
- `eterproto-cli unpack all --countries --in client\locale` turns a client's country folders into this layout: the
  shared txt gets every row of every country (values from the country with the most rows, or `--base de`), each
  country gets its full names file, and the root names are a copy of `en` (or `--names-base CC`; without either no
  root file is written). Every difference between the countries is listed (missing vnums, values that differ).
  Many clients keep the countries one level down, in `<pack>\locale\<country>`: `--in` can name the pack folder
  (a note says it read its `locale` folder). The GUI's Unpack client locales takes either folder too.
- `"countries_out": "..\client\mypack\locale"` in `eterproto.json` (relative to that file) is where `pack --countries`
  and the GUI's Pack all countries put `<country>/item_proto` when no `--out` is given, so a workspace packs straight
  into the client.
- `--country de` works on one country: `pack`, `check`, `update` (edits `de/item_names.txt`), `convert` and `unpack`
  (which writes only `de/item_names.txt` when the shared txt exists and lists how de differs from it).
- `eterproto-cli check all --countries` adds a translation report: missing names, names the same as the root names
  (likely untranslated), names for vnums that no longer exist, bad or repeated lines.
- Country folders are named by short code or by the full name the original client and server used: `de` or
  `germany`, `cn` / `newcibn` / `ugo`, `en` / `english` / `common`, `hk` / `hongkong`, `kr` / `korea`... The main
  languages are `ae br cn cz de en es fr gr hu it pl pt ro tr`; `bg ca dk hk hr jp kr mx nl ru sg th tw us vn` are
  known too. Codes follow Metin2 (country codes: `cz`, `dk`, `gr`, `ae`), not ISO 639.
- `"country_names": {"item": "item_names_orig.txt", "mob": "mob_names_orig.txt"}` in `eterproto.json`: the names file
  each country folder holds, when it is not `item_names.txt` (servers that keep only the translated lines there and
  append them to the root names before dumping). Every command and the GUI read and write that file; the root names
  stay the fallback. A profile can set it per proto too (`"country_names"` next to `"names"`).
- `"countries_base": "de"` names the default language (`en` when not set): the default of `unpack --countries
  --names-base` and the first country in the GUI list.
- Each country's names use its code page (`ru` 1251, `tr` 1254, `cn` 936, ...); other folder names use `"codepage"`. Packing
  copies the name bytes as they are.
- `"countries": true` (or `["de", "it"]`) in `eterproto.json` makes country mode the default for `pack`, `unpack` and
  `check`; `--no-countries` turns it off for one run. With `true` and no country folders, the folder is packed as
  usual with a note.

## AI agents

`eterproto.skill.md` tells AI coding agents how to use `eterproto-cli` safely (check first, `update --dry-run`, exit
codes, why the txt must not be re-saved by a text editor). `eterproto-cli install-skill` installs it as
`skills/eterproto/SKILL.md` in these folders under `%USERPROFILE%` (`install-skill local`: the current folder):

| Folder | Written | Agents |
|---|---|---|
| `.agents` | always | Codex CLI, Gemini CLI, GitHub Copilot (CLI and VS Code), Cursor, Windsurf / Devin Desktop, OpenCode, Amp, Goose, Zed, Augment |
| `.claude` | if the folder exists | Claude Code |
| `.cline` | if the folder exists | Cline |
| `.kiro` | if the folder exists | Kiro |
| `.junie` | if the folder exists | JetBrains Junie |

- Invoke it with `/eterproto` (Claude Code, Copilot, Cursor, Cline, Zed, Augment) or `$eterproto` (Codex); agents also
  load it on their own from its description. Claude Code may need `/reload-skills` after a first install, other agents a
  new session.
- A global install records the full path of `eterproto-cli.exe`, so agents can run it without PATH.
- `eterproto-cli uninstall-skill [local]` removes every copy.
- Aider has no skills: use `aider --read eterproto.skill.md`.
- The installer offers the same option (ticked when an AI agent folder is found), keeps the choice on upgrades and
  removes the skill on uninstall.

## SQL setup

**Remote database (recommended):** `"via": "ssh"`. eterproto runs the database client on the server through
Windows' built-in `ssh`, so nothing else is installed on your PC.
1. Use an ssh key: `ssh-keygen`, then add the public key to the server's `~/.ssh/authorized_keys`. Test with `ssh user@your-server`.
2. On the server, put the database login in `~/.my.cnf` and run `chmod 600 ~/.my.cnf`:
   ```
   [client]
   user=metin2
   password=your-password
   ```
3. Docker: set `"cli": "docker exec -i <container> mariadb"`.

**Local database:** `"via": "local"`. eterproto looks for `bin\mariadb\mariadb.exe` next to itself, then
`mariadb`/`mysql` on PATH, then the standard install folders. Put the login in an option file only you can read,
for example `C:\Users\you\eterproto-db.cnf`:
```
[client]
host=127.0.0.1
port=3306
user=metin2
password=your-password
```
and point `eterproto.json` at it with `"defaults_file": "C:/Users/you/eterproto-db.cnf"` (eterproto passes it to the
client as `--defaults-extra-file`). `"host"` is only for ssh mode; for a local client the host goes in the option file.
In ssh mode `"defaults_file"` is optional and names a file on the server (an absolute path), otherwise `~/.my.cnf` is used.

The password never goes in `eterproto.json`; eterproto refuses a config that contains one.

**SET/ENUM columns** (`"sql_set": true`) are read as numbers (`` `col`+0 ``), which only works when the table lists its
members in the same order as the schema's token list. After adding or reordering tokens, run `eterproto-cli sql alter all`
and apply it, or set `"sets_by_name": true` in `eterproto.json` to read them by name instead.

**What `--to sql --apply` writes:** one transaction of `INSERT ... ON DUPLICATE KEY UPDATE`. Rows are added or updated by
vnum; table columns the schema does not know keep their values; rows that are no longer in your files are **not** deleted.
The server's strict mode is left on, so a value a column cannot hold (for example EUC-KR text in a utf8mb4 column, or
255 in a signed `tinyint`) fails the whole transaction with the server's message instead of being silently cut.

## Customizing the schema

Everything lives in one JSON file (`schemas/r156.json` for the default profile). VS Code validates it through `eterproto.schema.json`.

- **New flag:** add the name at the end of its list, for example `"anti_flag": { "flags": [..., "ANTI_NEW"] }`.
  If your database uses SET columns, run `eterproto-cli sql alter all` and apply the output.
- **New subtype:** add the name at the end of its parent's list in `item_subtype`. A new type with subtypes is one more key.
- **New apply, item type or mob rank:** add the name at the end of its list.
- **New column:** add one column object at its position in the txt (`{ "txt": "NEW_COL", "field": "new_col" }`).
  If the client binary carries it, add the field to the client struct (and its `size`).
  The built-in profiles have no db server structs; the server kit (`integration/server/` in the source repository) adds
  them with their C++ member names, and `eterproto-cli gen` turns them into the server headers.
  A column whose `field` is in none of the proto's structs is an error (it catches typos). For a column that only lives
  in the txt or SQL, add `"unbound": true`.
- **New client struct layout:** add a struct and either write it (`"struct"`) or read it (`"read_also"`).
- **Different behaviour per tree:** edit `rules`. A rule with `"when": ["server"]` runs only in the db server kit.

Mistakes are reported with their place in the file, for example
`r156.json: protos.item.columns[12].tokens: unknown token table "anti_flg"`.

**Sample: a custom profile in a workspace.** `samples\custom-profile\` is a folder set up for a server whose protos
differ from r156, without touching the built-in profiles: its `eterproto.json` names `custom.profile.json`, which
`"extends": "r156"` and adds one mob column (`SCALE`, an `i16` after `LEVEL` in the client record, so the mob struct
is 257 bytes) and one item type with its own subtypes. Open the folder in the GUI or run `eterproto-cli check all`
inside it. Arrays replace the parent's (a token list or the column list is written out in full), objects merge key by
key, and `null` deletes an inherited key.

## License

MIT (`LICENSE`). The exes link lzokay (MIT), Snappy (BSD-3-Clause) and Dear ImGui (MIT); their notices are in
`THIRD-PARTY-NOTICES.txt`.
