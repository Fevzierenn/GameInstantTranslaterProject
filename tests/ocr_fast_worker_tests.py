"""Protocol and geometry tests for the fast OCR worker; no model is loaded."""
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / 'tools'))
import ocr_fast_worker as worker  # noqa: E402


class FakeRecognizer:
    def __init__(self, _config):
        pass

    def read(self, pixels, width, height):
        if width == 13:
            raise RuntimeError('model failure')
        if width == 14:
            return 'x' * (worker.MAX_TEXT + 1)
        return f'{width}x{height}\nşğ' if any(pixels) else ''


def request(number, width, height, value=1):
    return f'{number} {width} {height} {width * height}\n'.encode() + bytes([value]) * (width * height)


def replies(raw):
    stream, result = io.BytesIO(raw), []
    assert stream.readline() == b'READY 1\n'
    while header := stream.readline():
        number, status, size = map(int, header.split())
        result.append((number, status, stream.read(size).decode('utf-8')))
    return result


class WorkerTests(unittest.TestCase):
    def serve(self, data):
        sink = io.BytesIO()
        with mock.patch.object(worker, 'Recognizer', FakeRecognizer), mock.patch.object(sys, 'stderr', io.StringIO()):
            worker.serve(REPO / 'config/ocr-fast.json', io.BytesIO(data), sink)
        return replies(sink.getvalue())

    def test_one_failed_frame_does_not_stop_the_stream(self):
        data = request(1, 4, 2) + request(2, 13, 2) + request(3, 14, 1) + request(4, 5, 5, 0)
        self.assertEqual(self.serve(data), [(1, 0, '4x2\nşğ'), (2, 2, ''), (3, 4, ''), (4, 0, '')])

    def test_malformed_requests_are_rejected(self):
        for data in (b'1 2 3\n', b'1 4 2 9\n' + bytes(9), b'0 1 1 1\n\0', b'1 1921 1 1921\n', b'1 4 2 8\nabc', b'x' * 200):
            with self.subTest(data=data[:12]), self.assertRaises(ValueError):
                worker.read_request(io.BytesIO(data))

    def test_crop_is_clipped_to_the_image(self):
        self.assertEqual(worker.crop_box([(-5, -5), (50, 0), (50, 9), (0, 9)], 40, 10, 2), (0, 0, 40, 10))
        self.assertIsNone(worker.crop_box([(60, 1), (70, 1), (70, 3), (60, 3)], 40, 10, 2))

    def test_reading_order_is_rows_then_columns(self):
        boxes = [(200, 8, 300, 30), (0, 50, 90, 70), (10, 10, 100, 32), (100, 49, 200, 71)]
        self.assertEqual(worker.reading_order(boxes), [[2, 0], [1, 3]])

    def test_foreign_configuration_is_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'config.json'
            path.write_text(json.dumps({'schema_version': 1, 'engine': 'other'}), encoding='utf-8')
            with self.assertRaises(ValueError):
                worker.load_config(path)


if __name__ == '__main__':
    unittest.main()
