"""Profile configuration ownership and binding; no private models or capture."""
import copy
import json
from pathlib import Path
import sys
import subprocess
import tempfile
import unittest
from unittest.mock import patch

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import ocr_local_profile as profile


class ProfileTests(unittest.TestCase):
    def test_launcher_rejects_a_profile_for_another_engine_without_capture(self):
        result=subprocess.run(['powershell','-NoProfile','-ExecutionPolicy','Bypass','-File',
            str(ROOT/'tools/start-live-ocr.ps1'),'-OcrEngine','tesseract','-LocalProfile','sensitive','-ValidateOnly'],
            capture_output=True,text=True,timeout=10)
        self.assertNotEqual(result.returncode,0)
        self.assertIn('LocalProfile requires OcrEngine local',result.stderr)

    def test_launcher_rejects_ambiguous_custom_profile_without_reading_it(self):
        result=subprocess.run(['powershell','-NoProfile','-ExecutionPolicy','Bypass','-File',
            str(ROOT/'tools/start-live-ocr.ps1'),'-OcrEngine','local','-LocalProfile','sensitive',
            '-LocalConfig',str(ROOT/'build/nonexistent-profile-fixture.json'),'-ValidateOnly'],
            capture_output=True,text=True,timeout=10)
        self.assertNotEqual(result.returncode,0)
        self.assertIn('Choose LocalProfile or LocalConfig explicitly',result.stderr)

    def baseline(self):
        return {'schema_version':1,'bootstrap':'tools/ocr_stream_candidate_bootstrap.py',
                'policy':{'execution_mode':'bounded_stream_v1','network':False,'cpu_only':True},
                'recognizer':{'shape':[3,48,320]},'detector':copy.deepcopy(profile.BASE_DETECTOR)}

    def test_only_threshold_changes_without_mutating_input(self):
        baseline=self.baseline();snapshot=copy.deepcopy(baseline)
        result=profile.derive_profile(baseline,'sensitive')
        self.assertEqual(baseline,snapshot)
        self.assertEqual(result['detector']['thresh'],.2)
        result['detector']['thresh']=.3
        self.assertEqual(result,baseline)

    def test_rejects_unreviewed_parameter_combinations(self):
        for field,value in [('box_thresh',.35),('limit_side_len',1280),('unclip_ratio',2.0)]:
            with self.subTest(field=field):
                baseline=self.baseline();baseline['detector'][field]=value
                with self.assertRaises(ValueError):profile.derive_profile(baseline,'sensitive')
        with self.assertRaises(ValueError):profile.derive_profile(self.baseline(),'unknown')

    def test_rejects_wrong_worker_or_network_policy(self):
        for key,value in [('execution_mode','offline_video_report_v1'),('network',True),('cpu_only',False)]:
            baseline=self.baseline();baseline['policy'][key]=value
            with self.assertRaises(ValueError):profile.derive_profile(baseline,'sensitive')
        baseline=self.baseline();baseline['bootstrap']='other.py'
        with self.assertRaises(ValueError):profile.derive_profile(baseline,'sensitive')
        baseline=self.baseline();baseline['schema_version']=True
        with self.assertRaises(ValueError):profile.derive_profile(baseline,'sensitive')

    def test_file_creation_preserves_baseline_and_refuses_overwrite(self):
        with tempfile.TemporaryDirectory(dir=ROOT/'build') as temporary:
            folder=Path(temporary);source=folder/'base.json';output=folder/'sensitive.json'
            raw=json.dumps(self.baseline()).encode();source.write_bytes(raw)
            def verify(path):return json.loads(path.read_bytes())
            with patch.object(profile,'validate_frozen',side_effect=verify) as validator:
                result=profile.prepare(source,output,'sensitive')
                self.assertEqual(validator.call_count,2)
                self.assertFalse(result['live_quality_accepted'])
                self.assertEqual(source.read_bytes(),raw)
                self.assertEqual(json.loads(output.read_bytes())['detector']['thresh'],.2)
                with self.assertRaises(ValueError):profile.prepare(source,output,'sensitive')
                with self.assertRaises(ValueError):profile.prepare(source,source,'sensitive')

    def test_binding_failure_never_creates_a_profile(self):
        with tempfile.TemporaryDirectory(dir=ROOT/'build') as temporary:
            folder=Path(temporary);source=folder/'base.json';output=folder/'sensitive.json'
            source.write_text(json.dumps(self.baseline()))
            with patch.object(profile,'validate_frozen',side_effect=ValueError('source_changed')):
                with self.assertRaises(ValueError):profile.prepare(source,output,'sensitive')
            self.assertFalse(output.exists())


if __name__=='__main__':unittest.main()
