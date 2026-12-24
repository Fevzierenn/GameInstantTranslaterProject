"""Collects the installed file tree from an allowlist and checks it.

Run by build-installer.ps1 with the bundled Python runtime. Nothing outside the
listed sources is copied, and a private file in the result fails the build.
"""
import argparse
import ast
import compileall
import fnmatch
from pathlib import Path
import py_compile
import re
import shutil
import sys
import time

SUPPLY = Path('build/ocr-candidates/ppocrv5')
SITE = SUPPLY / 'venv/Lib/site-packages'
# Exactly what the OCR worker imports; check_install.py proves it is enough.
PACKAGES = {
    'PIL': 'pillow', 'certifi': 'certifi', 'charset_normalizer': 'charset-normalizer', 'colorama': 'colorama',
    'colorlog': 'colorlog', 'cv2': 'opencv-python-headless', 'idna': 'idna', 'numpy': 'numpy',
    'numpy.libs': 'numpy', 'omegaconf': 'omegaconf', 'onnxruntime': 'onnxruntime', 'pyclipper': 'pyclipper',
    'rapidocr': 'rapidocr', 'requests': 'requests', 'shapely': 'shapely', 'shapely.libs': 'shapely',
    'tqdm': 'tqdm', 'urllib3': 'urllib3', 'yaml': 'pyyaml', '_yaml': 'pyyaml'}
# Large parts the worker never loads: video decoding, bundled v6 models, AVIF.
SKIPPED = ['__pycache__', 'tests', '*.lib', '*.pyi', 'opencv_videoio_ffmpeg*.dll', 'PP-OCRv6*.onnx', '_avif.*.pyd']
SKIPPED_PATHS = {'onnxruntime/transformers', 'onnxruntime/quantization', 'onnxruntime/tools', 'numpy/_core/include'}
PRIVATE_NAMES = ['*.local.*', '.env*', 'deepl.json', 'app.ini', '*.log', '*.tsv', '*.mp4', '*.mkv', '*.pgm', '*.key', '*.pem']
PUBLIC_CERTIFICATES = SITE / 'certifi/cacert.pem'
PRIVATE_PARTS = {'credentials', 'profiles', 'logs', 'captures', 'runs'}


def copy(source, target):
    target.parent.mkdir(parents=True, exist_ok=True)
    for attempt in range(20):
        try:
            shutil.copy2(source, target)
            return
        except PermissionError:  # A running build may hold the file briefly.
            if attempt == 19:
                raise
            time.sleep(1)


def tool_closure(root):
    """Python tools named by the home screen, plus the sibling tools they import."""
    tools = root / 'tools'
    home = (root / 'apps/companion_home/main.cpp').read_text(encoding='utf-8')
    pending = set(re.findall(r'L"(\w+)\.py"', home)) | {'app_setup', 'ocr_fast_worker'}
    found = set()
    while pending:
        name = pending.pop()
        path = tools / f'{name}.py'
        if name in found or not path.is_file():
            continue
        found.add(name)
        for node in ast.walk(ast.parse(path.read_text(encoding='utf-8'))):
            if isinstance(node, ast.Import):
                pending.update(item.name.split('.')[0] for item in node.names)
            elif isinstance(node, ast.ImportFrom) and node.module:
                pending.add(node.module.split('.')[0])
    return sorted(found)


def stage_packages(root, stage):
    site = root / SITE

    def ignore(directory, names):
        relative = Path(directory).relative_to(site).as_posix()
        return [name for name in names if any(fnmatch.fnmatch(name, pattern) for pattern in SKIPPED)
                or f'{relative}/{name}' in SKIPPED_PATHS]
    for package in PACKAGES:
        shutil.copytree(site / package, stage / SITE / package, ignore=ignore)
    notices = root / SUPPLY / 'notices'
    for project in sorted(set(PACKAGES.values())):
        shutil.copytree(notices / 'wheels' / project, stage / 'licenses/python-packages' / project)
    shutil.copytree(notices / 'models', stage / 'licenses/ocr-models')


def check(root, stage):
    """Refuse private files by name and by the bytes of the saved keys."""
    credentials = root / 'build/translation-context/credentials'
    keys = [path.read_bytes().strip() for path in credentials.iterdir()] if credentials.is_dir() else []
    keys = [key for key in keys if len(key) >= 8]
    count = size = 0
    for path in stage.rglob('*'):
        if not path.is_file():
            continue
        relative = path.relative_to(stage)
        private = any(fnmatch.fnmatch(path.name.lower(), pattern) for pattern in PRIVATE_NAMES) or \
            PRIVATE_PARTS & {part.lower() for part in relative.parts}
        if private and relative != PUBLIC_CERTIFICATES:
            sys.exit(f'private file name in the package: {relative}')
        data = path.read_bytes()
        if any(key in data for key in keys):
            sys.exit(f'private key content in the package: {relative}')
        count, size = count + 1, size + len(data)
    print(f'staged_files={count} megabytes={size / 1e6:.0f} keys_compared={len(keys)}')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--root', type=Path, required=True)
    parser.add_argument('--stage', type=Path, required=True)
    options = parser.parse_args()
    root, stage = options.root, options.stage
    for name in ('oyun_ceviri.exe', 'regions_debug.exe'):
        copy(root / 'build/release' / name, stage / 'build/release' / name)
    tools = tool_closure(root)
    for name in tools:
        copy(root / 'tools' / f'{name}.py', stage / 'tools' / f'{name}.py')
    print('tools=' + ','.join(tools))
    copy(root / 'config/ocr-fast.json', stage / 'config/ocr-fast.json')
    for path in (root / SUPPLY / 'models').glob('*.onnx'):
        copy(path, stage / SUPPLY / 'models' / path.name)
    stage_packages(root, stage)
    copy(root / 'THIRD_PARTY_NOTICES.md', stage / 'licenses/THIRD_PARTY_NOTICES.md')
    copy(root / 'packaging/BUNDLED_SOFTWARE.md', stage / 'licenses/BUNDLED_SOFTWARE.md')
    # Hash-free bytecode stays valid whatever timestamps the installer sets.
    if not compileall.compile_dir(stage / SITE, quiet=2, workers=1,
                                  invalidation_mode=py_compile.PycInvalidationMode.UNCHECKED_HASH):
        print('some package files could not be precompiled')
    check(root, stage)


if __name__ == '__main__':
    main()
