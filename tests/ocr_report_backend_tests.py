"""Current-runtime candidate binding and finite host policy checks."""
from pathlib import Path
import io
import json
import sys
import time
import unittest
from unittest.mock import patch
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import ocr_report_backend as backend
import ocr_report_bootstrap as bootstrap
import ocr_report_context_crop as context


class WarmCandidateTests(unittest.TestCase):
    def test_exact_source_set(self):
        self.assertEqual(set(backend.source_inventory()), {
            'tools/ocr_report_backend.py', 'tools/ocr_report_bootstrap.py',
            'tools/ocr_candidate_supervisor.py', 'tools/subtitle_quality.py',
            'tools/text_detector_probe.py', 'tools/ocr_report_axis_crop.py', 'tools/ocr_report_context_crop.py'})

    def test_helper_origin_acceptance_and_rejection(self):
        module = type('Module', (), {})()
        module.__spec__ = type('Spec', (), {'origin': str(ROOT / 'tools/ocr_report_context_crop.py')})()
        sources = backend.source_inventory()
        with patch.object(sys, 'modules', {'fixture': module}):
            bootstrap.verify_modules({}, sources, ROOT)
            sources['tools/ocr_report_context_crop.py'] = '0' * 64
            with self.assertRaises(bootstrap.OriginFailure):
                bootstrap.verify_modules({}, sources, ROOT)
            del sources['tools/ocr_report_context_crop.py']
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

    def test_baseline_sources_unchanged(self):
        if not all((ROOT / name).is_file() for name in (
                'build/ocr-candidates/ppocrv5/runs/final-20261031/config.json',
                'build/axis-candidate-20261108/config.json')):
            self.skipTest('private historical freezes absent')
        config = json.loads((ROOT / 'build/ocr-candidates/ppocrv5/runs/final-20261031/config.json').read_text())
        for path, digest in config['source_hashes'].items():
            self.assertEqual(backend.q.sha256(ROOT / path), digest)
        config = json.loads((ROOT / 'build/axis-candidate-20261108/config.json').read_text())
        for path, digest in config['source_hashes'].items():
            self.assertEqual(backend.q.sha256(ROOT / path), digest)


class CurrentHostPolicyTests(unittest.TestCase):
    def records(self):
        from pathlib import Path
        result = []
        for name, company, category in (
                ('MpOAV.dll','Microsoft Corporation','existing_windows_defender'),
                ('com_antivirus.dll','Kaspersky','existing_third_party_kaspersky'),
                ('product_info.dll','Kaspersky','existing_third_party_kaspersky')):
            result.append({'path': str((ROOT/'build/fake-host'/name).resolve()).replace('\\','/'),
                           'company':company,'trust_category':category,'product':'fixture',
                           'description':'fixture','file_version':'1','signature_status':'Valid',
                           'signature_type':'Authenticode','signer_subject':'fixture',
                           'signer_issuer':'fixture','signer_thumbprint':'fixture',
                           'signature_verified_utc':'fixture','sha256':'a'*64})
        return result

    def test_exact_current_three_component_set(self):
        host={'schema_version':4,'files':self.records()}
        with patch.object(bootstrap,'digest',return_value='a'*64):
            self.assertEqual(len(bootstrap.checked_host_records(host)),3)
            for changed in ({'schema_version':3,'files':self.records()},
                            {'schema_version':4,'files':self.records()[:1]},
                            {'schema_version':4,'files':self.records()+[self.records()[0]]}):
                with self.assertRaises(bootstrap.OriginFailure):
                    bootstrap.checked_host_records(changed)

    def test_changed_bytes_and_unreviewed_component_reject(self):
        host={'schema_version':4,'files':self.records()}
        with patch.object(bootstrap,'digest',return_value='b'*64):
            with self.assertRaises(bootstrap.OriginFailure):
                bootstrap.checked_host_records(host)
        host['files'][0]['path']=str((ROOT/'build/fake-host/unknown.dll').resolve()).replace('\\','/')
        with self.assertRaises(bootstrap.OriginFailure):
            bootstrap.checked_host_records(host)

    def test_signature_metadata_cannot_be_skipped(self):
        host={'schema_version':4,'files':self.records()}
        host['files'][0]['signature_status']='UnknownError'
        with patch.object(bootstrap,'digest',return_value='a'*64):
            with self.assertRaises(bootstrap.OriginFailure):
                bootstrap.checked_host_records(host)


class WarmBatchTests(unittest.TestCase):
    def test_batch_reuses_one_deadline_and_preserves_job_order(self):
        deadline=time.monotonic()+10
        with patch.object(backend.q,'local_path',return_value=Path('fixture')), \
             patch.object(backend.probe,'read_json',return_value={'jobs':[{}, {}, {}]}), \
             patch.object(backend,'worker',side_effect=lambda bundle,index,config,limit: {'index':index,'status':'ok'}) as mock:
            result=backend.batch_worker(Path('fixture'),'config',deadline)
        self.assertEqual([r['index'] for r in result['cases']],[0,1,2])
        self.assertEqual(len(result['request_elapsed_seconds']),3)
        self.assertTrue(all(call.args[3]==deadline for call in mock.call_args_list))

    def test_batch_bound_is_not_silent_truncation(self):
        for count in (0,backend.MAX_BATCH_JOBS+1):
            with patch.object(backend.q,'local_path',return_value=Path('fixture')), \
                 patch.object(backend.probe,'read_json',return_value={'jobs':[{}]*count}), \
                 patch.object(backend,'worker') as mock:
                with self.assertRaises(backend.q.QualityError):
                    backend.batch_worker(Path('fixture'),'config',time.monotonic()+10)
                mock.assert_not_called()

    def test_expired_batch_does_not_start_a_request(self):
        with patch.object(backend.q,'local_path',return_value=Path('fixture')), \
             patch.object(backend.probe,'read_json',return_value={'jobs':[{}]}), \
             patch.object(backend,'worker') as mock:
            with self.assertRaises(backend.CandidateFailure):
                backend.batch_worker(Path('fixture'),'config',time.monotonic()-1)
            mock.assert_not_called()


class StreamProtocolTests(unittest.TestCase):
    def test_framed_binary_requests_preserve_bytes_and_boundaries(self):
        stream=io.BytesIO(b'7 2 1 2\n\x00\xff8 1 1 1\nx')
        self.assertEqual(backend.read_request(stream),(7,2,1,b'\x00\xff'))
        self.assertEqual(backend.read_request(stream),(8,1,1,b'x'))
        self.assertIsNone(backend.read_request(stream))

    def test_bad_or_truncated_frame_rejects_without_word_repair(self):
        for payload in (b'0 1 1 1\nx',b'1 2000 1 2000\n',b'1 2 1 3\nxxx',
                        b'1 1 1 1\n',b'x'*97,b'1 -1 1 1\nx'):
            with self.assertRaises(ValueError):
                backend.read_request(io.BytesIO(payload))


if __name__ == '__main__':
    unittest.main()
