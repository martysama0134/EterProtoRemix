"""Build the release exes, the portable zip and dist/eterproto-remix-<version>-<arch>-setup.exe (Inno Setup 6).

    python installer/make_installer.py [--arch x64|x86] [--version X.Y.Z] [--mariadb-zip ZIP] [--skip-package]
"""
import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'package'))
from package import REPO, package  # noqa: E402


def find_iscc():
    # PATH first, then the default per-machine and per-user install folders.
    candidates = [shutil.which('iscc.exe')] + [
        Path(os.environ.get(base, ''), 'Inno Setup 6', 'ISCC.exe')
        for base in ('ProgramFiles(x86)', 'ProgramFiles')
    ] + [Path(os.environ.get('LOCALAPPDATA', ''), 'Programs', 'Inno Setup 6', 'ISCC.exe')]
    for candidate in candidates:
        if candidate and Path(candidate).is_file():
            return str(candidate)
    sys.exit('Inno Setup 6 not found (ISCC.exe). Install it with: winget install JRSoftware.InnoSetup')


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--arch', choices=['x64', 'x86'], default='x64')
    parser.add_argument('--version', help='defaults to the VERSION file')
    parser.add_argument('--mariadb-zip', help='passed to package.py to bundle the MariaDB client')
    parser.add_argument('--skip-package', action='store_true', help='reuse dist/stage-<arch> instead of rebuilding')
    args = parser.parse_args()
    version = args.version or (REPO / 'VERSION').read_text().strip()
    iscc = find_iscc()

    stage = REPO / 'dist' / f'stage-{args.arch}'
    if not args.skip_package:
        package(args.arch, args.mariadb_zip)
    for exe in ('eterproto-cli.exe', 'eterproto-gui.exe'):
        if not (stage / exe).exists():
            sys.exit(f'{exe} missing from {stage}; run without --skip-package')

    out = REPO / 'dist'
    result = subprocess.run([iscc, '/Q', f'/DAppVersion={version}', f'/DArch={args.arch}', f'/DStageDir={stage}',
                             f'/DOutputDir={out}', str(REPO / 'installer' / 'eterproto.iss')])
    if result.returncode:
        sys.exit(f'ISCC failed ({result.returncode})')
    print(f'installer: {out / f"eterproto-remix-{version}-{args.arch}-setup.exe"}')


if __name__ == '__main__':
    main()
