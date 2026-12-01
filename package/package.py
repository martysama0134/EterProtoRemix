"""Build the release exes and write dist/eterproto-remix-<version>-<arch>-portable.zip (staged in dist/stage-<arch>).

    python package/package.py [--arch x64|x86] [--mariadb-zip ZIP]
"""
import argparse
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'tools'))
from build import REPO, build, which  # noqa: E402

HERE = REPO / 'package'
LINKED = ['lzokay', 'snappy', 'imgui']  # libraries linked into the exes, for THIRD-PARTY-NOTICES.txt


def add_mariadb(zip_path, stage, env):
    with tempfile.TemporaryDirectory() as unz:
        with zipfile.ZipFile(zip_path) as archive:
            archive.extractall(unz)
        client = next(Path(unz).rglob('mariadb.exe'), None)
        if not client:
            sys.exit(f'mariadb.exe not found in {zip_path}')
        dest = stage / 'bin' / 'mariadb'
        dest.mkdir(parents=True)
        shutil.copy2(client, dest)
        deps = subprocess.run([which('dumpbin', env), '/nologo', '/dependents', str(client)], env=env,
                              capture_output=True, text=True, check=True).stdout
        for dll in re.findall(r'^\s+(\S+\.dll)\s*$', deps, re.MULTILINE | re.IGNORECASE):
            if (client.parent / dll).exists():
                shutil.copy2(client.parent / dll, dest)
        license = next((p for p in Path(unz).rglob('COPYING*') if p.is_file()), None)
        if not license:
            sys.exit(f'no COPYING file in {zip_path}: the GPL notice must ship with the client')
        shutil.copy2(license, dest / 'COPYING')


def package(arch='x64', mariadb_zip=None):
    version = (REPO / 'VERSION').read_text().strip()
    env = build(arch, 'Release', ['eterproto_cli', 'eterproto_gui'])
    out = REPO / 'build' / arch / 'Release'
    exe = out / 'eterproto-cli.exe'

    stage = REPO / 'dist' / f'stage-{arch}'
    shutil.rmtree(stage, ignore_errors=True)
    (stage / 'sql').mkdir(parents=True)
    (stage / 'schemas').mkdir()
    for file in [exe, out / 'eterproto-gui.exe', HERE / 'README.md', HERE / 'eterproto.json.sample',
                 HERE / 'eterproto.skill.md', REPO / 'CHANGELOG.md', REPO / 'LICENSE', *HERE.glob('bat/*.bat')]:
        shutil.copy2(file, stage)
    for schema in (REPO / 'schemas').glob('*.json'):
        shutil.copy2(schema, stage / 'schemas')
    shutil.copytree(HERE / 'samples', stage / 'samples')

    # The licences come from the vcpkg tree the build used, so they match what was linked.
    share = REPO / 'build' / arch / 'vcpkg_installed' / f'{arch}-windows-static' / 'share'
    notices = ['EterProto ReMIX links these libraries into eterproto-cli.exe and eterproto-gui.exe.', '']
    for port in LINKED:
        copyright = share / port / 'copyright'
        if not copyright.exists():
            sys.exit(f'no licence file for {port} at {copyright}')
        notices += ['=' * 78, port, '=' * 78, '', copyright.read_text(encoding='utf-8').rstrip(), '']
    # The fonts and icons compiled into eterproto-gui.exe (gui/fonts, made by tools/fonts.py).
    notices += ['eterproto-gui.exe also contains these fonts.', '']
    for licence in sorted((REPO / 'gui' / 'fonts').glob('*.txt')):
        name = licence.stem.split('-', 1)[1]
        notices += ['=' * 78, name, '=' * 78, '', licence.read_text(encoding='utf-8').rstrip(), '']
    (stage / 'THIRD-PARTY-NOTICES.txt').write_text('\n'.join(notices) + '\n', encoding='utf-8')

    schema = REPO / 'schemas' / 'r156.json'
    for proto in ('item', 'mob'):
        sql = subprocess.run([exe, 'sql', 'create', proto, '--schema', schema], capture_output=True, check=True).stdout
        (stage / 'sql' / f'{proto}_proto.sql').write_bytes(sql)

    if mariadb_zip:
        add_mariadb(mariadb_zip, stage, env)

    zip_path = REPO / 'dist' / f'eterproto-remix-{version}-{arch}-portable.zip'
    zip_path.unlink(missing_ok=True)
    with zipfile.ZipFile(zip_path, 'w', zipfile.ZIP_DEFLATED) as archive:
        for file in sorted(stage.rglob('*')):
            if file.is_file():
                archive.write(file, file.relative_to(stage))
    print(f'package: {zip_path}')
    return stage


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--arch', choices=['x64', 'x86'], default='x64')
    parser.add_argument('--mariadb-zip', help='bundle the MariaDB client from this zip')
    args = parser.parse_args()
    package(args.arch, args.mariadb_zip)


if __name__ == '__main__':
    main()
