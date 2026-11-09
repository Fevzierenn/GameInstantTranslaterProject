"""Behavioral non-inference tests for the isolated axis candidate binding."""
from pathlib import Path
import io
import json
import sys
import time
import unittest
from unittest.mock import patch
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import ocr_minify_candidate_backend as backend
import ocr_minify_candidate_bootstrap as bootstrap
import ocr_context_crop as context


class ContextCandidateTests(unittest.TestCase):
    def test_exact_source_set(self):
        self.assertEqual(set(backend.source_inventory()), {
            'tools/ocr_minify_candidate_backend.py', 'tools/ocr_minify_candidate_bootstrap.py',
            'tools/ocr_candidate_supervisor.py', 'tools/subtitle_quality.py',
            'tools/text_detector_probe.py', 'tools/ocr_axis_crop.py', 'tools/ocr_context_crop.py', 'tools/ocr_recognizer_preprocess.py'})

    def test_helper_origin_acceptance_and_rejection(self):
        module = type('Module', (), {})()
        module.__spec__ = type('Spec', (), {'origin': str(ROOT / 'tools/ocr_recognizer_preprocess.py')})()
        sources = backend.source_inventory()
        with patch.object(sys, 'modules', {'fixture': module}):
            bootstrap.verify_modules({}, sources, ROOT)
            sources['tools/ocr_recognizer_preprocess.py'] = '0' * 64
            with self.assertRaises(bootstrap.OriginFailure):
                bootstrap.verify_modules({}, sources, ROOT)
            del sources['tools/ocr_recognizer_preprocess.py']
            with self.assertRaises(bootstrap.OriginFailure):
                bootstrap.verify_modules({}, sources, ROOT)

    def test_same_limits(self):
        self.assertEqual(backend.MAX_CANDIDATES, 16)
        self.assertEqual(backend.RESULT_BYTES, 65536)
        self.assertEqual(set(backend.THREAD_ENVIRONMENT.values()), {'2'})

    def test_crop_metadata_owned(self):
        source = bytearray(range(64))
        crop = context.crop_gray(source, 8, 8, [[1, 1], [5, 1], [5, 5], [1, 5]])
        source[:] = bytes(64)
        self.assertEqual(crop.pixels, bytes(range(64)))
        self.assertEqual(crop.bounds, (0, 0, 8, 8))
        self.assertEqual(crop.base_bounds, (1, 1, 6, 6))
        self.assertEqual(crop.requested_margin, 2)
        self.assertEqual(crop.effective_margins_ltrb, (1, 1, 2, 2))
        self.assertEqual(crop.boundary_limited_ltrb, (True, True, False, False))
        self.assertEqual(crop.original_to_crop, ((1, 0, 0), (0, 1, 0), (0, 0, 1)))

    def test_assemble_same_image_both_arms(self):
        class Image:
            shape = (5, 5, 3)
        image, seen = Image(), []
        def recognize(value):
            seen.append(value)
            return 'fixture', None, {'fixture': True}
        def tesseract(value, deadline):
            seen.append(value)
            return 'fixture'
        row = backend.assemble(0, [[[1, 1], [5, 1], [5, 5], [1, 5]]], [.9], 8, 8, [],
                               recognize, lambda polygon: (image, {'pixel_sha256': 'a' * 64}),
                               tesseract, time.monotonic() + 1)
        self.assertEqual(seen, [image, image])
        self.assertEqual(row['oracle_recognizer'], [])
        self.assertEqual(row['detected_preprocess'], [{'fixture': True}])
        self.assertEqual(row['crop_transforms'][0]['pixel_sha256'], 'a' * 64)

    def test_main_worker_and_setup_routing(self):
        for command, setup in [('worker', False), ('diagnostic', True)]:
            argv = ['candidate', command, '--config', 'build/fake.json', '--index', '0',
                    '--deadline', str(time.monotonic() + 1)]
            if not setup:
                argv += ['--bundle', 'build/fake-jobs.json']
            class Output:
                buffer = io.BytesIO()
            with patch.object(sys, 'argv', argv), patch.object(sys, 'stdout', Output()), \
                    patch.object(backend, 'worker', return_value={'index': 0, 'status': 'ok'}) as worker:
                self.assertEqual(backend.main(), 0)
                self.assertEqual(worker.call_args.kwargs['setup_only'], setup)

    def test_baseline_sources_unchanged(self):
        config = json.loads((ROOT / 'build/ocr-candidates/ppocrv5/runs/final-20261031/config.json').read_text())
        for path, digest in config['source_hashes'].items():
            self.assertEqual(backend.q.sha256(ROOT / path), digest)
        config = json.loads((ROOT / 'build/context-candidate-20261109/config.json').read_text())
        for path, digest in config['source_hashes'].items():
            self.assertEqual(backend.q.sha256(ROOT / path), digest)
        config = json.loads((ROOT / 'build/axis-candidate-20261108/config.json').read_text())
        for path, digest in config['source_hashes'].items():
            self.assertEqual(backend.q.sha256(ROOT / path), digest)


if __name__ == '__main__':
    unittest.main()
