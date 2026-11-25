"""Configure, build and optionally test with the Visual Studio toolchain; no developer shell needed.

    python tools/build.py [--arch x64|x86] [--config Debug|Release] [--test] [target ...]

The build output is long: redirect it to a file and read only the errors.
"""
import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
TARGETS = ['eterproto_tests', 'eterproto_cli', 'eterproto_gui']


def vs_env(arch):
    """The environment of a VS developer prompt for arch (x64 or x86), with cmake and ninja on PATH."""
    vswhere = Path(os.environ.get('ProgramFiles(x86)', r'C:\Program Files (x86)'), r'Microsoft Visual Studio\Installer\vswhere.exe')
    query = [str(vswhere), '-prerelease', '-products', '*', '-property', 'installationPath']
    installs = subprocess.run(query + ['-all'], capture_output=True, text=True, check=True).stdout.splitlines()
    vs = subprocess.run(query + ['-latest', '-requires', 'Microsoft.VisualStudio.Component.VC.Tools.x86.x64'],
                        capture_output=True, text=True, check=True).stdout.strip()
    if not vs:
        sys.exit('no Visual Studio with the C++ tools found')
    vcvars = Path(vs, r'VC\Auxiliary\Build\vcvarsall.bat')
    # x86 is a cross build from the x64 host tools; vcvarsall runs vswhere from PATH.
    parent = dict(os.environ, PATH=f'{vswhere.parent};{os.environ.get("PATH", "")}')
    dump = subprocess.run(f'"{vcvars}" {"x64" if arch == "x64" else "x64_x86"} >nul && set', shell=True, env=parent,
                          capture_output=True, text=True, encoding='mbcs', errors='replace', check=True).stdout
    env = dict(line.split('=', 1) for line in dump.splitlines() if '=' in line and not line.startswith('='))
    # A VS install without the CMake component: borrow CMake + Ninja from another one.
    if not shutil.which('cmake', path=env.get('Path', env.get('PATH'))):
        for install in installs:
            ext = Path(install, r'Common7\IDE\CommonExtensions\Microsoft\CMake')
            if (ext / r'CMake\bin\cmake.exe').exists():
                key = 'Path' if 'Path' in env else 'PATH'
                env[key] = f'{ext / "CMake" / "bin"};{ext / "Ninja"};{env[key]}'
                break
    if not env.get('VCPKG_ROOT'):
        sys.exit('set VCPKG_ROOT to your vcpkg clone')
    return env


def which(program, env):
    """program as found on env's PATH: subprocess looks it up on the parent's PATH."""
    return shutil.which(program, path=env.get('Path', env.get('PATH'))) or program


def run(args, env):
    args = [which(args[0], env) if isinstance(args[0], str) else args[0], *args[1:]]
    if subprocess.run(args, cwd=REPO, env=env).returncode:
        sys.exit(f'failed: {" ".join(map(str, args))}')


def build(arch, config, targets, env=None):
    env = env or vs_env(arch)
    run(['cmake', '--preset', arch], env)
    run(['cmake', '--build', '--preset', f'{arch}-{config.lower()}', '--target', *targets], env)
    return env


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--arch', choices=['x64', 'x86'], default='x64')
    parser.add_argument('--config', choices=['Debug', 'Release'], default='Debug')
    parser.add_argument('--test', action='store_true', help='run eterproto_tests after the build')
    parser.add_argument('targets', nargs='*', default=TARGETS)
    args = parser.parse_args()
    env = build(args.arch, args.config, args.targets)
    if args.test:
        run([REPO / 'build' / args.arch / args.config / 'eterproto_tests.exe'], env)


if __name__ == '__main__':
    main()
