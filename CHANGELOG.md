# Changelog

## Unreleased

- **GUI: a new look.** Five themes, each with its own font: **Neon Noir** (violet black, rose and cyan),
  **Jade Night** (ink teal and jade), **Ember Forge** (warm charcoal and ember orange), and two light ones,
  **Porcelain Vermilion** and **Porcelain Rose**; **Classic Blue** keeps the look from before. Slate, Amber, Black and
  Light are gone: a saved Light opens as Porcelain Vermilion, the others as Auto. **Auto**, the default, follows
  Windows' light / dark setting for apps: Neon Noir when dark, Porcelain Rose when light, switching as Windows does.
- **GUI: fonts and icons in the exe:** Manrope, Plus Jakarta Sans, IBM Plex Sans (renamed EterProto Sans in its
  cut-down copy, as its licence asks), Space Grotesk and JetBrains Mono (SIL Open Font License) and Lucide icons (ISC).
  Segoe UI still draws what a theme's font lacks (Cyrillic, Greek, Arabic) and Malgun Gothic the Korean names.
- **GUI: start screen** with the four ways in as cards, the recent folders and files with what each is (folder,
  packed, txt, names, the profile), the themes in their own colours and the Edit cells switch.
- **GUI: header** under the menu: the workspace's name (its path on hover), item_proto / mob_proto as a switch with
  their row counts, the unsaved edits and **Save** (every changed file, like Ctrl+Shift+S, and the txt of packed files
  just opened). Profile, code page and
  Country are rounded pills; the status line has coloured dots for unsaved edits and the check.
- **GUI: grid** with the type as a coloured pill (weapons, armor, usable, materials; monsters, NPCs, stones) and each
  flag as a small chip; the selected rows have an accent bar. While a condition is in force (or the builder is open)
  Filter and the Where line light up in the accent, so a filtered grid shows it.
- **GUI: edit panel** headed by the vnum, the type and new / edited, then the name big and the Korean name.
- **GUI: syntax colours** in the Where line and in Mass update's statement as you type: keywords, columns, values,
  numbers, strings, and in red what the parser would refuse (an unknown character, an unclosed string).
- **GUI:** Mass update, Duplicate rows, the country counts and the issues use the theme's colours; Clear has an icon.

## 2.5.0

- **Sample custom profile:** `samples\custom-profile\` (in the zip and the setup) is a workspace whose
  `eterproto.json` uses a profile that extends r156 with one more mob column and client field (mob record 257 bytes)
  and one more item type with subtypes; see Customizing the schema in the README.
- **Author in the exe properties:** both exes carry the copyright (Properties > Details) and the project page.
  `eterproto-cli --version` adds a second line with the author and the page (the first line is unchanged);
  `version --json` adds `author` and `url`.
- **GUI: Help > About** shows the version (with x64 / x86), the author, the project link, the licence, and Copy
  version for bug reports.
- **Clients with the countries in `<pack>/locale/<country>`:** `unpack --countries --in <pack>` and the GUI's Unpack
  client locales read the `locale` subfolder when the folder itself has no country folders (a note says so).
  `"countries_out"` in `eterproto.json` (relative to that file) is where `pack --countries` and Pack all countries
  write when there is no `--out`, e.g. straight into `<pack>/locale`.
- **Locale table:** a country folder is known by its short code or by the full name the original client and server
  used for it (`germany`, `hongkong`, `newcibn`, `common`...), each with its language and code page. The main
  languages (`ae br cn cz de en es fr gr hu it pl pt ro tr`) come first everywhere; `bg ca dk hk hr jp kr mx nl ru sg
  th tw us vn` are known too. Folders named `cn`, `hk`, `jp`, `kr`, `tw`... are now detected as countries.
- **`"countries_base"`** in `eterproto.json` names the default language (`en` when not set): it comes first in the
  GUI country list and is the default of `unpack --countries --names-base`.
- **GUI: flags.** The Country list shows each country's flag, code, language and code page, how many names it has
  translated (red when none, amber below 95%) and which one is the base; View > All countries has the flag in each
  country's column header. A name the table doesn't know gets a grey badge with its letters.
- **GUI: Add language...** (Tools, and the bottom of the Country list): search by code, language or full name, pick
  one of the main languages (the others under More languages) or type a folder name of your own; it creates the
  folder with names files holding just the header (every name falls back to the root names until translated), adds
  it to `"countries"` when `eterproto.json` lists them, and reopens on it.
- **GUI: two more themes**, colours only: Black (neutral greys) and Neon Noir (dark violet and pink).
  A swatch whose name is too long for its field sample keeps just the accent, so the name shows whole.
- **txt, names files and SQL are always written in ascending vnum order** (equal vnums keep their order): unpack,
  convert, Export SQL and Copy rows as SQL, Pack all countries / unpack --countries, and every save of a txt (GUI
  and `update`). A save puts added and renumbered rows in their place and a file that was out of order in order;
  each line keeps its bytes and a comment line moves with the row under it. A file with a key that is not a number
  is left in its order. Binaries are unchanged (a profile's `"sort"` still decides them).
- **GUI: Duplicate rows...** (Ctrl+D) copies every selected row, not only the current one, and no longer copies the
  vnum: a dialog proposes the nearest free vnums for the whole group (gaps kept; items by tens when the group starts
  on a ten, so a +0..+9 chain lands on another), shows old -> new and refuses a vnum already taken. Refined vnums
  that point inside the group follow the copy. One undo step.
- **GUI: a bar under the grid** with new row, delete rows, add / drop the new row and reload. New row (also Insert)
  now opens a draft row with the first free vnum after the current row: it stays last, marked `*`, while you fill it
  in, and the check mark adds it in vnum order (the cross drops it); meanwhile new row, delete and reload wait. The
  bar's delete asks first (Ctrl+Delete still deletes at once).
- **`"country_names"`** in `eterproto.json` (or per proto in a profile): the names file each country folder holds
  when it is not `item_names.txt`, e.g. `{"item": "item_names_orig.txt", "mob": "mob_names_orig.txt"}` for servers
  that keep only the translated lines there. Pack, unpack, check, update and the GUI read and write that file.
- **`"countries_base"`** now refuses a backslash as it says it does.
- **GUI: Open folder on a client** is no longer an error: a folder with packed item_proto / mob_proto and no txt opens
  them, and a client's locale folder (or the pack folder with one) shows its countries with their flags and offers
  Unpack client locales for it, or to open one country's packed files.
- **GUI: the condition builder filters live:** the grid's Where line is what it said before AND the built condition,
  as you change it; Set as Where / Add to Where are gone (Mass update keeps Add to WHERE). The + that adds a
  condition sits at the end of the last row, like the Sort panel's + and Apply.
- **GUI: country mode opens on the default language** when it has a folder (else `(root)`, marked with its flag in
  the Country list and the LOCALE_NAME header); **All** next to the Country list switches the all-countries columns.
- **GUI: undo and redo** buttons on the bar under the grid.
- **GUI: All puts the country columns right after LOCALE_NAME**, not at the end of the grid; without a root names
  file the root column, which would only repeat NAME, is left out. In country mode it is headed `locale_name (root)`.
- **GUI: a missing root name shows the Korean NAME readable and in grey** (it is what a pack writes), instead of its
  bytes read in LOCALE_NAME's code page; hovering says so. **KR** on the filter line reads NAME as Korean (949);
  untick it when a server keeps other text there and NAME uses LOCALE_NAME's code page. The column is headed NAME on
  items too.
- **GUI: the scrollbar shows at a glance** in every theme: light grey at rest, brighter under the mouse, the accent
  while dragged.
- **GUI: Ctrl+C / Ctrl+V on the grid** as tab-separated text: whole rows (pasted as new rows, moved to the nearest
  free vnums when theirs are taken) or a block of cells from the current one. Works with spreadsheets.

## 2.4.0

- **GUI: sort by several columns.** Shift+click more headers, or Sort on the Where line: ORDER BY / THEN BY rows
  with ASC / DESC, up / down arrows and a tick each; Apply sorts the grid and the headers show the order.
- **GUI: LEVEL for items** in the condition builder and the Sort panel (first in the column list, in the accent
  colour): the item's level, the value of its LEVEL limit, as `LEVEL` in a Where line already was.

- **GUI: condition builder.** Filter at the end of the Where line (and Where... in Mass update) builds the condition
  from lists: column, an operator that column can run (contains, begins with, is empty, is between, is in list,
  has...) and values picked from the column's tokens or the values its rows have. Each row can be unticked or joined
  with OR, and the builder shows how many rows match before you set or add it.
- **GUI:** right-click a cell > Filter adds a condition on its value to the Where line (`ITEM_TYPE = ITEM_WEAPON`,
  `NOT AI_FLAG HAS AGGR`, `GOLD >= 100`...).

- **GUI: themes.** View > Theme and a row of swatches on the start screen switch at once between Dark (the default),
  Slate, Amber and Light; the choice is remembered. Selected rows and red cells follow the theme.
- **GUI:** the grey hints in empty fields (Search, Where, from / to) are lighter, so they read easily and still look
  unlike typed text.

- **A txt header with other column names no longer stops anything:** columns are read by position, so only another
  column count (a txt of another profile) stops `check`, `pack` and Export SQL; other names give one
  warning (`ITEM_VNUM~RANGE: read by position; the file's header calls it "Vnum"`). The count error reads
  `the file has 48 columns, the profile 35: a txt of another profile?`.

## 2.3.0

- **A folder without `"schema"` uses the built-in profile its txt headers belong to** when they are not r156's (r199 or
  r207, told apart by the record size of a packed file there). Before, the txt the GUI saves next to a packed r199 /
  r207 file reopened as r156 with thousands of errors, and Export SQL / Pack refused. The CLI says which it picked.

- **GUI:** type, subtype and flags columns are wide enough for the list arrow, so it no longer covers the value
  (columns saved narrower are widened once).
- **GUI:** hovering a flag in a cell's list or in the edit panel says what it does in game (anti flags, item flags,
  wear flags, immunities, mob AI and race flags).
- A txt header that doesn't match the profile now reads `ITEM_VNUM~RANGE: the profile expects this column here; the
  file has "Vnum"` instead of `header differs from the schema "Vnum"`, which named the file's header as the schema's.

## 2.2.0

- **GUI: edit in the grid.** Cells are edited in place, like in a database tool: double-click, Enter, F2 or typing
  on the selected cell; Tab goes to the next one, Escape puts the old value back, arrow keys move. The selected type,
  subtype or flags cell has an arrow with its tokens (with a filter; flags are ticked). A token the schema doesn't
  define is written as typed and shown red; a value the column can't hold (letters in a number) stays red with the
  reason.
- **GUI rows:** Edit > New row (Insert), Duplicate row (Ctrl+D) and Delete rows (Ctrl+Delete, the selected rows in
  one undo step), also on a row's right-click menu.
- **GUI:** the edit panel starts hidden (the start screen asks: in the grid, or in the grid + edit panel; View > Edit
  panel or Ctrl+E switches it; the choice is remembered). Double-click edits a cell now instead of opening it. A new
  workspace opens without it: Insert adds the first row. Unknown tokens are red instead of grey. The row under the
  mouse is only faintly lit, so it no longer looks like the selected one.

## 2.1.0

- **GUI start screen:** with nothing open the window shows Open folder, Open file, New workspace and Unpack client
  locales with what each does, and the recent folders and files (each with its profile, an X to remove it, Clear
  recent). Single files opened by themselves are remembered too.
- **GUI New workspace** (File menu, Ctrl+N): empty txt and names files of the picked profile and an `eterproto.json`
  naming it, in a folder of your choice, opened for adding rows. Nothing already there is overwritten.
- **GUI Pack, Export SQL, Pack from database** (Tools menu): what `eterproto-cli pack all`, `convert all --to sql` and
  `convert all --from sql --to bin` do in the open folder, with the result in a window. Ctrl+P packs.
- **GUI Copy rows:** Edit > Copy rows as txt lines / names lines / SQL, also on a row's right-click menu: the selected
  rows to paste into another workspace or a tutorial.
- **GUI:** Edit > Find works (it focuses the Search field, like Ctrl+F). The File menu has New workspace at the top, so
  the items below it moved down one place.

## 2.0.0

- **Profiles:** the built-in profiles are `r156` (standard, the default), `r199` (2024) and `r207` (2026), named by
  the item struct they write; `profiles` and the GUI's Profile list show them with their label (`r207 (2026)`).
  Structs are named by their size (`r292`) and carry a year label, shown in the `--write-struct` errors
  (`readable: r292 (2026), r255 (standard, 2011), ...`). `r199` / `r207` use the classic txt columns; the other txt
  layout of those clients is gone. Old profile and struct names are unknown names now: set `"schema"` to the new one
  (`r156`, `r199` or `r207`); a packed file opened in the GUI from a folder that still names an old one says so in the
  status line. Mob r276 files read their resists in the r284 order (RESIST_FIST first). A profile file and its structs
  can carry a `"label"`.
- **Client structs only:** the built-in profiles describe the client. The GUI's cell check and `update` limit a value
  to its field in the struct the profile writes, so `r199` and `r207` check them too (before, only the standard
  profile did). `sql create item` gives `addon_type` an `int` instead of a `smallint`. The db server structs, the two
  limit-index columns and the `"when": ["server"]` rules moved to `integration/server/server-kit.json`, the profile the
  server kit's `gen` commands use.
- **LZO:** blocks are compressed and read with lzokay (MIT) instead of liblzo (GPL). The clients and files packed by
  earlier versions read the same; new LZO blocks can differ byte-wise and be a few percent bigger.
- **Name:** the project is now EterProto ReMIX (window title, exe version info, installer, zips). The exe names, the
  GUI settings folder and the installer's upgrade identity stay the same.
- **32-bit build:** each release has a setup and a portable zip for x64 and for x86:
  `eterproto-remix-<version>-<arch>-setup.exe` and `eterproto-remix-<version>-<arch>-portable.zip`.
- **License:** MIT. The package has `LICENSE` and `THIRD-PARTY-NOTICES.txt` (lzokay, Snappy, Dear ImGui).

## 1.5.6

- **Package:** the zip and the installer no longer ship `integration/server/`: it could not be built without the engine
  headers, which they don't include.

## 1.5.5

- **No rows:** `pack`, `unpack` and `convert` refuse to write a file with no rows, so an emptied txt can't replace a good
  binary (exit 2, the file stays); `--allow-empty` writes it. A txt without even a header is an error, also for `check`,
  and `check` warns about a header with no rows. Country mode and the GUI's pack refuse too.
- **Vnums:** a vnum below 0 or above 4294967295 is an invalid vnum in the txt, in SQL and in the GUI, instead of wrapping
  to another vnum in the binary. `--lenient` and the GUI skip that row.
- **Duplicate vnums:** `check`, `pack`, `unpack` and `convert` warn about them; before, only `diff` did.
- **check:** it also reports what `pack` would: names cut to fit (warning) and values too wide for their field (error).
- **Backups:** a save that can't replace a file (read-only, locked) no longer leaves a `.bak` of it behind.

## 1.5.4

- **Profiles:** the GUI profile list and `eterproto-cli profiles` show the struct sizes each profile writes
  (`item r207, mob r292`); `profiles --json` has them as `structs`.

## 1.5.3

- **GUI mass update:** an Examples list next to History, with ready statements for items (weapon and armour
  VALUE0-VALUE5, level requirement, prices, quest flags) and mobs (EXP, gold, HP, AGGR); only those the profile's
  columns can run are listed. On item_proto the form starts on GOLD instead of SIZE.

## 1.5.2

- **GUI:** File > Close closes every open file without leaving the program (unsaved changes are asked about first);
  what opens next starts from scratch, with nothing kept from the closed folder.

## 1.5.1

- **GUI single files:** a proto txt is recognised by its header, so `item_proto (1).txt` opens (and saves) itself
  with `item_names (1).txt` when there is one; a text file that only has "item" in its name is refused. A packed file
  of the other proto from the same folder becomes a second tab even when it needs another profile; one of a proto
  already open replaces only that tab. File > Reload re-reads packed files. File > Open file lists all files. Files
  dropped together while the unsaved-changes prompt is up wait for it.
- **Fixes:** a partial country names file dropped on a tab no longer loses, on save, the country names it lacks; a
  country file from another folder is merged into the workspace's own file instead of becoming the file saved. A
  name ending in a space is quoted at the end of a names line, so it survives binary -> txt -> binary.

## 1.5.0

- **GUI single files:** drop files on the window or use File > Open file...: a packed item_proto / mob_proto (any
  name) opens as a table with a profile that reads its record size, and Save writes its txt and names files next to
  it; item_proto.txt / mob_proto.txt open one tab; a names file dropped on an open tab updates its names (into the
  matching country of a country workspace). The exe also takes a file as its argument.
- **GUI:** View > Edit panel (Ctrl+E, or its X) hides the row editor; a double-click on a row opens it again.
- **Item LEVEL:** in conditions (GUI Where line and Level filter, `update ... WHERE`, Mass update) `LEVEL` on items
  is the LIMIT_VALUE of the first limit pair whose LIMIT_TYPE is LEVEL.

## 1.4.0

- **Countries:** one shared `item_proto.txt` / `mob_proto.txt` and names per country in `<country>/item_names.txt` /
  `mob_names.txt`, like PackProtos.py. `pack all --countries [LIST]` writes one binary per country (missing names
  come from the root names file, then the Korean name, with a count); `unpack all --countries` turns a client's
  country folders into that layout and lists how the countries differ (`--base`, `--names-base`); `check all
  --countries` reports missing, untranslated and orphan names; `--country CC` makes `check`, `update`, `convert`,
  `pack` and `unpack` work on one country. `"countries"` in `eterproto.json` makes it the default (`--no-countries`
  for one run). Each country's names use its code page; `br` is a known country code (1252). Country-mode writes
  are all or nothing and keep `.bak` copies of what they replace.
- **GUI countries:** a Country picker (remembered per folder), greyed fallback names with a "missing names" filter,
  "Use fallback", View > All countries, Save for every changed names file, Tools > Pack all countries and File >
  Unpack client locales...
- **Fixes:** a names line with a vnum and no name (`3974<TAB>`) is an empty name on purpose; it no longer falls back to
  the Korean name. Clearing a name in `update` or the GUI writes such a line.

## 1.3.0

- **Convert txt between profiles:** `eterproto-cli migrate <proto|all> --to-profile NAME` rewrites the txt files for
  another profile (columns by field; types, subtypes and flags by name; a 64-bit AI_FLAG splits into AiFlags0/1 and
  back). A name the target lacks stops it unless `--lenient` (which keeps the number, or drops it when the target
  uses that number for another name); each replaced file keeps a `.bak` copy; `--dry-run`,
  `--out` and `--json` work as usual. The GUI offers the conversion when the picked profile's columns differ.
- `pack`, `unpack`, `convert`, `migrate` and `gen` create the `--out` folder when it does not exist.

## 1.2.0

- **Profiles.** Several proto structures side by side, each a schema file: the standard one (default; item 156 /
  mob 255), the V26 one (item 207 / mob 292, Snappy), the v24 one (item 199 / mob 288), and variants of the last two
  with the classic txt column names (today `r156`, `r207` and `r199`). They are built into both exes. A profile reads every layout of
  its family by record size. A custom profile `extends` a built-in and states only the differences.
  `eterproto-cli profiles` lists them; `--schema` takes a name or a path.
- **Workspaces.** `eterproto.json` files are layered: `%USERPROFILE%`, the exe folder, the current folder, the `--in`
  folder and `--config`, key by key (`null` clears). `lint` and `--json` show the files read and the profile chain.
  With no `"schema"` anywhere the built-in standard profile is used (a note on stderr).
- **Write layout and compression:** `--write-struct PROTO=STRUCT`, `--compress lzo|snappy`, or `"write"` per profile in
  `eterproto.json`. Writing a layout that can't hold a column's values warns with the number of rows affected.
- **Snappy (MCSP)** proto blocks are read and written; the compression is detected when reading.
- **Code page by country:** `"codepage": "de"`, `"ro"`, ... (`ro` writes ș ț as the 1250 letters ş ţ). The GUI's
  picker names the countries.
- **GUI:** a Profile picker that switches only when the txt headers fit (it writes `"schema"` into the folder's
  `eterproto.json`, asks about unsaved edits first and keeps the other keys); Recent shows each folder's profile; no
  more "choose the schema JSON" dialog.
- **Fixes:** the standard profile's r262/r263/r275/r276 read layouts put the claw resist into RESIST_FIRE (fire and the
  following resists were shifted, as in Mysql2Proto); resists are now read by name. Flag values above bit 31 print and
  parse as unsigned numbers (bit 63 no longer turns negative). Apply type 255 (APPLY_ENCHANT_PER_EARTH) is no longer
  shown as NONE in tables with more than 255 names.
- **Behaviour changes:** eterproto.json in the exe folder and the user folder now also apply when the working folder has
  one; the `--in` folder's file applies too. `--config FILE` is now the top layer over those files instead of the only
  one (a `--config` without `sql` inherits it; `null` clears an inherited key). A relative `defaults_file` of a
  local SQL client is relative to its eterproto.json. `lint --json` reports `profile` instead of `schema`.

## 1.1.0

- **AI agent skill.** `eterproto.skill.md` tells coding agents how to use `eterproto-cli` safely: check first,
  `update --dry-run`, exit codes, and why the txt files must not be re-saved by a text editor.
  - `eterproto-cli install-skill` installs it as `skills/eterproto/SKILL.md` in `%USERPROFILE%\.agents` (Codex,
    Gemini CLI, Copilot, Cursor, Windsurf, OpenCode, Amp, Goose, Zed, Augment) and in `.claude`, `.cline`, `.kiro`,
    `.junie` when those folders exist. `install-skill local` writes to the current folder instead.
  - `eterproto-cli uninstall-skill [local]` removes it again; it only deletes copies it wrote.
  - `eterproto-cli` and `eterproto-cli --help` now say where `eterproto.skill.md` is.
- **`--json`** for `check`, `pack`, `unpack`, `convert`, `diff`, `update`, `lint` and `version`: one JSON object per
  run with issues, written files, differences, every changed cell and errors. Text output is unchanged.
- **Installer:** new option to install the AI agent skill, ticked when an AI agent folder is found and no earlier
  install recorded a choice. Upgrades keep the choice; uninstalling removes the skill.
- The package and installer ship `eterproto.skill.md` and this changelog.

## 1.0.0

First release.

- `eterproto-cli`: item_proto / mob_proto between txt, client binary and SQL (`pack`, `unpack`, `convert`), `check`,
  `diff`, `sql create|alter`, `lint`, `import dumpproto`, `gen` for the db server headers, and `update` (SQL-like
  bulk edits of the txt with a preview and a backup). Everything is driven by an editable JSON schema.
- `eterproto-gui`: browse and edit the txt files with sorting, filters, an edit panel, mass update with preview,
  undo/redo, and saves that rewrite only edited cells.
- Windows installer (per user by default, optional PATH entry) and a zip package with bat wrappers.
