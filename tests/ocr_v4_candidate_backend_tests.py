"""Behavioral non-inference tests for the isolated axis candidate binding."""
from pathlib import Path
import io
import json
import sys
import time
import tempfile
import unittest
from unittest.mock import patch
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import ocr_v4_candidate_backend as backend
import ocr_v4_candidate_bootstrap as bootstrap
import ocr_context_crop as context


class V4CandidateTests(unittest.TestCase):
    def test_exact_source_set(self):
        self.assertEqual(set(backend.source_inventory()), {
            'tools/ocr_v4_candidate_backend.py', 'tools/ocr_v4_candidate_bootstrap.py',
            'tools/ocr_candidate_supervisor.py', 'tools/subtitle_quality.py',
            'tools/text_detector_probe.py', 'tools/ocr_axis_crop.py', 'tools/ocr_context_crop.py'})

    def test_helper_origin_acceptance_and_rejection(self):
        module = type('Module', (), {})()
        module.__spec__ = type('Spec', (), {'origin': str(ROOT / 'tools/ocr_context_crop.py')})()
        sources = backend.source_inventory()
        with patch.object(sys, 'modules', {'fixture': module}):
            bootstrap.verify_modules({}, sources, ROOT)
            sources['tools/ocr_context_crop.py'] = '0' * 64
            with self.assertRaises(bootstrap.OriginFailure):
                bootstrap.verify_modules({}, sources, ROOT)
            del sources['tools/ocr_context_crop.py']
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
            return 'fixture', None
        def tesseract(value, deadline):
            seen.append(value)
            return 'fixture'
        row = backend.assemble(0, [[[1, 1], [5, 1], [5, 5], [1, 5]]], [.9], 8, 8, [],
                               recognize, lambda polygon: (image, {'pixel_sha256': 'a' * 64}),
                               tesseract, time.monotonic() + 1)
        self.assertEqual(seen, [image, image])
        self.assertEqual(row['oracle_recognizer'], [])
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

    def test_split_model_paths_and_identity(self):
        self.assertEqual(set(backend.MODEL_HASHES), {'ch_PP-OCRv5_det_mobile.onnx', 'en_PP-OCRv4_rec_mobile.onnx'})
        self.assertEqual(backend.model_path('en_PP-OCRv4_rec_mobile.onnx'), backend.RECOGNIZER)
        self.assertEqual(backend.model_path('ch_PP-OCRv5_det_mobile.onnx'), backend.SUPPLY/'models/ch_PP-OCRv5_det_mobile.onnx')
        with self.assertRaises(backend.q.QualityError):
            backend.model_path('en_PP-OCRv5_rec_mobile.onnx')

    def test_strict_schema(self):
        self.assertTrue(backend.valid_rec_input(['batch', 3, 48, 'width']))
        self.assertTrue(backend.valid_rec_input(['batch', 3, '?', 'width']))
        for shape in (None, [1, 3, 'height', 'width'], [1, 3, 48, 320], [1, 1, 48, 'width'], [2, 3, 48, 'width']):
            self.assertFalse(backend.valid_rec_input(shape))

    def test_discovery_cannot_reach_imports_or_images(self):
        with patch.object(backend, 'verify_config', return_value={'setup_only': True}), patch.object(backend, 'configure_thread_environment') as configure:
            for bundle, index, setup in [('build/fake.json', 0, False), ('build/fake.json', 0, True), (None, 1, True), (None, 0, False)]:
                with self.assertRaises(backend.q.QualityError):
                    backend.worker(bundle, index, 'build/fake-config.json', time.monotonic()+1, setup_only=setup)
            configure.assert_not_called()

    def test_recognition_only_assembly_has_no_tesseract_call(self):
        class Image:
            shape = (5, 5, 3)
        row = backend.assemble(0, [[[1,1],[5,1],[5,5],[1,5]]], [.9], 8, 8, [],
                               lambda value: ('fixture', None), lambda polygon: (Image(), {}), None,
                               time.monotonic()+1)
        self.assertEqual(row['detected_tesseract'], [])
        self.assertEqual(row['detected_recognizer'], ['fixture'])

    def test_child_config_does_not_open_saved_baselines(self):
        cfg = json.loads((ROOT/'build/context-candidate-20261109/config.json').read_text(encoding='utf8'))
        cfg.update(source_hashes=backend.source_inventory(), model_hashes=backend.MODEL_HASHES,
                   recognizer_character_sha256=None, recognizer_evidence_path=None,
                   recognizer_evidence_sha256=None, setup_only=True, baseline_bundles={})
        with tempfile.TemporaryDirectory(dir=ROOT/'build/v4-candidate-20261109') as folder:
            path=Path(folder)/'config.json'; path.write_text(json.dumps(cfg),encoding='utf8')
            with patch.object(backend, 'baseline_inventory', side_effect=AssertionError('must not read baseline in child')) as reader:
                backend.verify_config(path, verify_baselines=False)
                reader.assert_not_called()
                with self.assertRaises(AssertionError):
                    backend.verify_config(path)

    def test_nonpositive_and_boolean_output_dimensions_rejected(self):
        self.assertTrue(backend.valid_rec_output(['batch', 'time', 97]))
        for shape in ([-3,0,3], [True,4,97], [1,False,97], [1,4,True], [1,'',97], [1,3,2]):
            self.assertFalse(backend.valid_rec_output(shape))

    def test_unfrozen_bundle_stops_before_dependency_setup(self):
        with patch.object(backend, 'verify_config', return_value={'setup_only': False, 'baseline_bundles': {}}), \
                patch.object(backend.q, 'bounded_bytes', return_value=b'{"jobs":[]}'), \
                patch.object(backend, 'configure_thread_environment') as configure:
            with self.assertRaises(backend.q.QualityError):
                backend.worker('build/fake-jobs.json', 0, 'build/fake-config.json', time.monotonic()+1)
            configure.assert_not_called()

    def test_actual_feed_guard_preserves_identity_and_forwards_once(self):
        class Array:
            dtype='f32'; ndim=4; shape=(1,3,48,320); flags={'C_CONTIGUOUS':True}
            def tobytes(self, order):
                self.order=order; return b'fixture'
        class NP:
            ndarray=Array;float32='f32'
        seen=[]; output=object(); feed=Array()
        def original(value):
            seen.append(value); return output
        guard=backend.RecognitionSessionGuard(original, NP)
        self.assertIs(guard(feed), output)
        self.assertEqual(seen,[feed]);self.assertEqual(feed.order,'C')
        self.assertEqual(guard.records[0]['shape'],[1,3,48,320])
        for shape in ((2,3,48,320),(1,1,48,320),(1,3,47,320),(1,3,48,1921),(1,3,48,319)):
            bad=Array();bad.shape=shape
            with self.assertRaises(backend.q.QualityError):guard(bad)
        self.assertEqual(seen,[feed])
        self.assertEqual(len(guard.records),1)

    def test_baseline_sources_unchanged(self):
        config = json.loads((ROOT / 'build/ocr-candidates/ppocrv5/runs/final-20261031/config.json').read_text())
        for path, digest in config['source_hashes'].items():
            self.assertEqual(backend.q.sha256(ROOT / path), digest)
        config = json.loads((ROOT / 'build/axis-candidate-20261108/config.json').read_text())
        for path, digest in config['source_hashes'].items():
            self.assertEqual(backend.q.sha256(ROOT / path), digest)


if __name__ == '__main__':
    unittest.main()
