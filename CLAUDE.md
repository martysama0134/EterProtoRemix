# EterProto ReMIX

C++20 tool for Metin2 `item_proto` / `mob_proto`: txt (+ names files), client binary and SQL. Windows only.

- `eterproto-cli.exe`: `check`, `pack`, `unpack`, `convert`, `diff`, `update` (SQL-like edits of the txt), `migrate`,
  `lint`, `profiles`, `gen`, `sql`, `import`, `install-skill`. Usage in `package/README.md` and `eterproto-cli --help`.
- `eterproto-gui.exe`: Dear ImGui editor (tabs, filters, Where line, edit panel, mass update, countries).

## Layout

| path | what |
|---|---|
| `include/eterproto/` | header-only core: schema, binary layouts, LZO/Snappy/XTEA, txt/names parsing, SQL |
| `app/` | `eterproto_app_core` static lib shared by both exes (commands, config/workspaces, profiles, countries, `TextSource`/`EditTable` for editing, `Statement` engine for `update` and GUI conditions) + `main.cpp` (CLI) |
| `gui/` | GUI (`App` = tabs and menus, `GridView`, `EditPanel`, `MassUpdate`, `Automation` = hidden test mode) |
| `schemas/` | built-in profiles `r156` (default), `r199`, `r207` (named by the item struct they write; structs are `rXXX` by size), compiled into both exes |
| `tests/` | doctest unit tests (`eterproto_tests`); `SampleFilesTests.cpp` is opt-in on real client files |
| `tools/` | `build.py` (VS env via vswhere, configure, build, `--test`), `dev.bat` (interactive cmd shell), `gui-test.ps1` + `gui-tests/*.ps1` (GUI scenarios), `golden.ps1` |
| `package/` | README (the manual), `eterproto.skill.md` (agent skill shipped with the exe), `package.py --arch x64\|x86` (zip + licence notices) |
| `installer/` | Inno Setup script (`/DArch=x64\|x86`), `make_installer.py`; `make-installer.bat [--arch x86]` builds release exes, portable zip and setup into `dist/` |
| `.github/workflows/` | `release.yml`: on a `v*` tag, builds and tests x64 + x86 and creates a draft release with a setup + portable zip per arch |
| `legacy/`, `integration/` | DumpDiff / ProtoDump comparison tools against the original dump tools |

## Build and test

```powershell
python tools\build.py --test            # x64 Debug: configure (Ninja Multi-Config, vcpkg x64-windows-static), build, all tests
python tools\build.py --config Release --arch x86 eterproto_cli   # other config / arch / targets
.\build\x64\Debug\eterproto_tests.exe -tc="name*"                 # one test case
```

`build.py` needs no developer shell (it reads vcvarsall's environment); `tools\dev.bat` gives one in cmd for direct
`cmake --preset` / `cmake --build --preset` calls. Build scripts stay Python or batch: Bitdefender quarantines
PowerShell build scripts.

LZO goes through lzokay (MIT), never liblzo (GPL): the exes ship under MIT.

Redirect the build output to a file and read only its errors: it is long.

## GUI testing

Never drive the GUI with real mouse or keyboard. Use the hidden automation mode:
`tools\gui-test.ps1 -Script steps.txt [-Folder dir]`. Step syntax is at the top of `gui/Automation.cpp` (`click`,
`dclick`, `click shift X Y` / `click ctrl X Y`, `key`, `type`, `size W H` (resize the window), `clip` (the run's own clipboard), `shot`, `pick` for the next folder/file dialog, `drop`,
`close`...). A grid row needs a `move` (and a few frames) onto it before the `click`. Coordinates are for the
default 1400x860 window; `tools/gui-tests/*.ps1` are the regression scenarios and the reference for menu coordinates.
Adding a menu item shifts the items below it: update the coordinates in those scenarios.
Run them after GUI changes: `start.ps1`, `files.ps1`, `profiles.ps1`, `countries.ps1`, `grid.ps1`.

## Conventions

- Match the surrounding code: naming, comment density, idiom. Comments say why, briefly.
- Every behaviour change gets a test first (doctest in `tests/`, GUI scenario when it is GUI-only).
- User-facing changes go in `CHANGELOG.md` under `## Unreleased`, and in `package/README.md` (and in
  `package/eterproto.skill.md` when the CLI behaviour changes). Docs are terse, plain English.
- The txt files are not UTF-8 (NAME is CP949, LOCALE_NAME uses the workspace code page). Never rewrite sample or test
  txt files with a text tool; `.gitattributes` keeps them byte-exact.
- Commit subjects: plain sentence of what changed (`GUI: hide the edit panel ...`), no type prefixes.
- Release: bump `VERSION`, move `Unreleased` in `CHANGELOG.md` to the version, commit `Release X.Y.Z`, tag `vX.Y.Z`,
  push the tag: CI creates the draft release with `eterproto-remix-X.Y.Z-{x64,x86}-{setup.exe,portable.zip}`.
  `make-installer.bat [--arch x86]` builds the same files locally.
- `docs/`, `golden/`, `.superpowers/` are local working files (git-ignored); never commit them.
