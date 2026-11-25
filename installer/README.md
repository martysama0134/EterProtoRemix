# Installer

One command builds the release exes, the package zip and a Windows installer:

```bat
make-installer.bat
```

or `python installer\make_installer.py`.

Needs [Inno Setup 6](https://jrsoftware.org/isinfo.php) (`winget install JRSoftware.InnoSetup`) besides the usual build tools.

Options:
- `--arch x64|x86`: defaults to x64. The x86 setup installs the 32-bit exes and runs on any Windows; both setups share
  the app identity, so either one upgrades the other.
- `--version 1.2.3`: defaults to the `VERSION` file.
- `--mariadb-zip <zip>`: passed to `package\package.py` to bundle the MariaDB client.
- `--skip-package`: reuse the existing `dist\stage-<arch>` instead of rebuilding.

Output: `dist\eterproto-remix-<version>-<arch>-setup.exe` plus `dist\eterproto-remix-<version>-<arch>-portable.zip`
from the package step.

The installer:
- installs per user by default (no admin prompt), into `%LOCALAPPDATA%\Programs\EterProto ReMIX` (an upgrade keeps the
  folder of the earlier install), and offers an all-users install;
- adds a Start menu shortcut to `eterproto-gui.exe`, plus an optional desktop icon;
- can add the install folder to PATH (unchecked by default); uninstalling removes that entry again;
- can install the AI agent skill (`eterproto-cli install-skill`). The option is ticked when an AI agent folder
  (`.claude`, `.codex`, `.agents`, `.cursor`...) exists in the user profile and no earlier install recorded a choice.
  Upgrades keep the choice (a silent upgrade refreshes the skill) and uninstalling runs `uninstall-skill`.
