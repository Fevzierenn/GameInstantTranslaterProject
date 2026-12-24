"""Checks an installed copy with its own Python: setup status and real OCR."""
import os
from pathlib import Path
import subprocess
import sys
import time

APP = Path(sys.argv[1])
SITE = APP / 'build/ocr-candidates/ppocrv5/venv/Lib/site-packages'
TEXT = 'Get down before they see us'


def picture():
    sys.path.append(str(SITE))
    import cv2
    import numpy
    image = numpy.full((120, 900), 40, numpy.uint8)
    cv2.putText(image, TEXT, (30, 75), cv2.FONT_HERSHEY_SIMPLEX, 1.6, 255, 3, cv2.LINE_AA)
    return image.tobytes()


def main():
    python = APP / 'python/python.exe'
    config = (SITE.parents[1] / 'pyvenv.cfg').read_text(encoding='utf-8')
    if config.strip() != f'home = {python.parent}':
        sys.exit('pyvenv.cfg does not name the installed Python')
    status = subprocess.run([python, '-I', APP / 'tools/app_setup.py', 'status'], capture_output=True, timeout=30)
    if status.stdout.decode().split() != ['key=missing']:
        sys.exit(f'unexpected setup status: {status.stdout!r}')
    # The same command line the viewer uses.
    settings = APP / 'config/ocr-fast.json'
    started = time.monotonic()
    worker = subprocess.Popen(
        [python, '-I', '-S', '-B', '-X', f'pycache_prefix={APP / "tools/.local-ocr-unused-bytecode"}',
         APP / 'tools/ocr_fast_worker.py', '--config', settings, 'worker', '--config', settings,
         '--index', '0', '--deadline', '0', '--serve'], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
    ready = worker.stdout.readline()
    seconds = time.monotonic() - started
    if ready != b'READY 1\n':
        sys.exit('the OCR worker did not start')
    worker.stdin.write(b'1 900 120 108000\n' + picture())
    worker.stdin.flush()
    _, code, length = worker.stdout.readline().split()
    text = worker.stdout.read(int(length)).decode('utf-8')
    worker.stdin.close()
    if code != b'0' or text != TEXT or worker.wait(10):
        sys.exit(f'wrong OCR result: {code!r} {text!r}')
    print(f'status=missing_key ocr=exact ready_seconds={seconds:.1f} path={os.environ["PATH"]}')


main()
