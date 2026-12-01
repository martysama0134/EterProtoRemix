# EterProto ReMIX

One tool for Metin2 `item_proto` and `mob_proto`: txt (+ names files), SQL and the client binaries (structs named by
size: r156, r199, r207 and the older ones, LZO and Snappy blocks), driven by a JSON schema you can edit.

- `eterproto-cli.exe`: `check`, `pack`, `unpack`, `convert`, `diff`, `update` (SQL-like edits of the txt), `migrate`,
  `lint`, `profiles`, `gen`, `sql`, `import`, `install-skill`.
- `eterproto-gui.exe`: editor with tabs, filters, an edit panel, mass update and per-country names.

Windows only. [Releases](../../releases) has a setup and a portable zip for 64-bit (`x64`) and 32-bit (`x86`)
Windows. The manual is [package/README.md](package/README.md), the changes are in
[CHANGELOG.md](CHANGELOG.md).

## Screenshots

![Editing in the grid: a flags cell's list, with what each flag does in game](.github/previews/02-grid-flags.webp)

| | |
|---|---|
| ![Start screen](.github/previews/01-start.webp) | ![Condition builder for the Where line](.github/previews/03-filter-builder.webp) |
| Start screen | Filter: the condition builder, live |
| ![Sort panel](.github/previews/04-sort.webp) | ![Mass update with preview](.github/previews/05-mass-update.webp) |
| Sort by several columns | Mass update with a preview |
| ![mob_proto with a Where condition and the edit panel](.github/previews/06-mob-edit-panel.webp) | ![Country list with flags, languages and translated names](.github/previews/07-countries.webp) |
| mob_proto: Where line and edit panel | Countries: flags, code pages, translated names |
| ![Every country as a column](.github/previews/08-all-countries.webp) | ![Add language dialog](.github/previews/09-add-language.webp) |
| All countries side by side | Add a language |
| ![Duplicate rows onto the nearest free vnums](.github/previews/10-duplicate.webp) | |
| Duplicate rows: the nearest free vnums, refine chain kept | |

## Build

Needs Visual Studio 2022 or later with the C++ tools (CMake and Ninja come with its CMake component), Python 3 and
[vcpkg](https://github.com/microsoft/vcpkg) (`VCPKG_ROOT` set). The scripts find Visual Studio on their own:

```bat
python tools\build.py --test                  :: x64 Debug build + tests (--arch x86, --config Release)
python package\package.py --arch x64          :: dist\eterproto-remix-<version>-x64-portable.zip
make-installer.bat --arch x64                 :: portable zip + dist\eterproto-remix-<version>-x64-setup.exe (Inno Setup 6)
```

For a shell with the toolchain on PATH (`cmake --preset x64`, `cmake --build --preset x64-debug`...), run
`tools\dev.bat [x64|x86]` in cmd.

Pushing a `vX.Y.Z` tag (matching `VERSION`) runs `.github/workflows/release.yml`: it builds and tests both
architectures and creates a draft release with a setup and a portable zip for each.

## License

MIT, see [LICENSE](LICENSE). Third-party libraries: lzokay (MIT), Snappy (BSD-3-Clause), Dear ImGui (MIT), doctest
(MIT, tests only). Fonts in the GUI: Manrope, Plus Jakarta Sans, IBM Plex Sans (renamed EterProto Sans), Space
Grotesk and JetBrains Mono (SIL Open Font License 1.1), Lucide icons (ISC); their licences are in `gui/fonts/`.
