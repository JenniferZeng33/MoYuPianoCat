"""Build the x64 preview with a portable LLVM-MinGW distribution; no downloads."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import zipfile


ROOT = Path(__file__).resolve().parent
OUT = ROOT / 'build'
APP = OUT / 'MoYuCat-Windows-x64'
SDK = ROOT / 'sdk'
NOTICES = ['WebView2-LICENSE.txt', 'WebView2-NOTICE.txt', 'LLVM-LICENSE.txt',
           'MinGW-runtime.txt', 'winpthreads.txt']
PROJECT_NOTICES = ['LICENSE', 'ART-LICENSE.md', 'THIRD-PARTY.md']


def verify_sdk():
    for name, digest in [
        ('WebView2.h', '87af22891022df025761b3b9d056c96770ef125854c90e748e2864b0196e4d1f'),
        ('WebView2Loader.dll', '8427b1fc58ec707813e5c0a51eb5d69397bb333250a7b891be4d3b123f1e0f1c')
    ]:
        if hashlib.sha256((SDK / name).read_bytes()).hexdigest() != digest:
            raise SystemExit('Unexpected WebView2 SDK file: ' + name)


def check_pe(exe):
    data = exe.read_bytes()
    pe = struct.unpack_from('<I', data, 60)[0]
    if (data[pe:pe+6] != b'PE\0\0\x64\x86' or
            struct.unpack_from('<H', data, pe + 24)[0] != 0x20b or
            struct.unpack_from('<H', data, pe + 24 + 68)[0] != 2):
        raise SystemExit('Expected Windows x64 GUI executable')
    for name in ('app.manifest', 'bridge.js'):
        if (ROOT / name).read_bytes() not in data:
            raise SystemExit('Missing native resource: ' + name)


def package(name, base, files):
    path = OUT / (name + '.zip')
    with zipfile.ZipFile(path, 'w', compression=zipfile.ZIP_DEFLATED) as archive:
        for f in sorted(files):
            info = zipfile.ZipInfo(name + '/' + f, (2026, 12, 24, 0, 0, 0))
            info.create_system = 3
            info.external_attr = 0o100644 << 16
            archive.writestr(info, (base / f).read_bytes(), compress_type=zipfile.ZIP_DEFLATED)
    print(name + '.zip', hashlib.sha256(path.read_bytes()).hexdigest())


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('toolchain', type=Path, help='LLVM-MinGW root containing bin/')
    args = parser.parse_args()
    prefix = args.toolchain.resolve() / 'bin'

    def run(tool, *arguments):
        name = 'x86_64-w64-mingw32-' + tool + ('.exe' if os.name == 'nt' else '')
        subprocess.run([str(prefix / name), *arguments], cwd=ROOT, check=True)

    verify_sdk()
    subprocess.run([sys.executable, str(ROOT.parent / 'build_scene.py')], check=True)
    (APP / 'art').mkdir(parents=True, exist_ok=True)
    (APP / 'licenses').mkdir(exist_ok=True)
    run('clang++', '-std=c++17', '-static', 'check-keys.cpp', '-o', str(OUT / 'check-keys.exe'))
    run('clang++', '-std=c++17', '-fms-extensions', '-DUNICODE', '-D_UNICODE',
        '-D_WIN32_WINNT=0x0a00', '-Wall', '-Wextra', '-Werror', '-Os', '-static',
        '-isystem', 'sdk', 'check-input.cpp', '-o', str(OUT / 'check-input.exe'),
        '-ldcomp', '-lgdi32', '-lole32', '-loleaut32', '-lshell32', '-lcrypt32', '-ladvapi32', '-luuid')
    if os.name == 'nt':
        for test in ('check-keys.exe', 'check-input.exe'):
            subprocess.run([str(OUT / test)], cwd=ROOT, check=True, timeout=20)
    else:
        print('Cross-build: native Windows tests compiled but not run.')
    run('windres', '-i', 'app.rc', '-o', 'build/app.o')
    run('clang++', '-std=c++17', '-fms-extensions', '-DUNICODE', '-D_UNICODE',
        '-D_WIN32_WINNT=0x0a00', '-Wall', '-Wextra', '-Werror', '-Os',
        '-isystem', 'sdk', '-static', '-mwindows', '-municode', 'main.cpp', 'build/app.o',
        '-o', str(APP / 'MoYuCat.exe'), '-ldcomp', '-lgdi32', '-lole32', '-loleaut32', '-lshell32', '-lcrypt32', '-ladvapi32', '-luuid',
        '-Wl,--no-insert-timestamp', '-s')
    check_pe(APP / 'MoYuCat.exe')
    shutil.copyfile(ROOT.parent / 'build/Desktop.html', APP / 'art/Desktop.html')
    shutil.copyfile(SDK / 'WebView2Loader.dll', APP / 'WebView2Loader.dll')
    shutil.copyfile(ROOT / '使用说明.txt', APP / '使用说明.txt')
    for f in NOTICES:
        shutil.copyfile(SDK / f, APP / 'licenses' / f)
    for f in PROJECT_NOTICES:
        shutil.copyfile(ROOT.parent / f, APP / 'licenses' / f)
    package(APP.name, APP, ['MoYuCat.exe', 'WebView2Loader.dll', 'art/Desktop.html',
                            '使用说明.txt', *['licenses/' + f for f in NOTICES + PROJECT_NOTICES]])


if __name__ == '__main__':
    main()
