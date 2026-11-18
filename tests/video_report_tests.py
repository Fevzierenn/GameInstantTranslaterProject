"""Synthetic report/protocol checks; no media, OCR model or network access."""
import json
import hashlib
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
import video_report_render as render
import video_translation_worker as worker
import video_report_merge as merger
from video_report_segment import first_sample_quarter


class ReportTests(unittest.TestCase):
    def test_fractional_fps_boundary_keeps_first_visible_sample(self):
        fps=59.94006309148265
        self.assertEqual(first_sample_quarter(5785,fps),386)
        self.assertEqual(first_sample_quarter(5786,fps),387)
        self.assertEqual(first_sample_quarter(8482,fps),566)
        self.assertEqual(first_sample_quarter(16486,60),1100)

    def test_merge_rejects_frame_gap(self):
        with tempfile.TemporaryDirectory() as temporary:
            folder=Path(temporary);video=folder/'video-1';video.mkdir()
            part=folder/'segment';part.mkdir()
            def row(index):
                return {'sample_index':index,'frame_index':index,'time_seconds':index/4,
                        'status':'ok','source_text':'same','thumbnail':'frame.jpg'}
            raw=''.join(json.dumps(row(i))+'\n' for i in range(2)).encode()
            (video/'samples.local.jsonl').write_bytes(raw)
            plan={'videos':[{'path':'example.mkv','fps':4,'frames':4}]}
            (folder/'plan-v3.local.json').write_text(json.dumps(plan))
            task=part/'task.local.json';task.write_text(json.dumps({'video_index':0,'start_frame':2,'end_frame':4}))
            (folder/'segment-plan.local.json').write_text(json.dumps({'prefixes':[{'end_frame':2,'retained_samples':2,'archive_sha256':hashlib.sha256(raw).hexdigest()}],'tasks':[str(task)]}))
            result={'status':'complete','decoded_frames':2,'final_integrity_verified':True,'cleanup_verified':True}
            (part/'result.local.json').write_text(json.dumps(result))
            (part/'samples.local.jsonl').write_text(''.join(json.dumps(row(i))+'\n' for i in range(2,4)))
            merged=merger.merge(folder)
            self.assertEqual(merged[0]['samples'],4)
            self.assertFalse(merged[0]['final_integrity_verified'])
            data=json.loads((video/'events.local.json').read_bytes())
            self.assertEqual(data['events'][0]['sample_count'],4)
            self.assertEqual(data['events'][0]['end_seconds'],1)
            task.write_text(json.dumps({'video_index':0,'start_frame':3,'end_frame':4}))
            result['decoded_frames']=1;(part/'result.local.json').write_text(json.dumps(result))
            with self.assertRaisesRegex(ValueError,'coverage_gap'):merger.merge(folder)

    def test_preserves_translation_whitespace(self):
        value=worker.output_record({'text':' \r\n Türkçe \t','model_type_used':'quality_optimized'})
        self.assertEqual(value['status'],'ok')
        self.assertEqual(value['text'],' \r\n Türkçe \t')

    def test_empty_and_invalid_are_explicit(self):
        self.assertEqual(worker.output_record({'text':' ','model_type_used':'quality_optimized'})['status'],'empty_output')
        self.assertEqual(worker.output_record({'text':'a\x00b','model_type_used':'quality_optimized'})['status'],'invalid_output')

    def test_unapproved_request_never_reads_key(self):
        with patch.object(worker.api,'read_key',side_effect=AssertionError('credential access')):
            self.assertEqual(worker.handle({}, {'texts':['hello']})['status'],'invalid_argument')

    def test_batch_bound_and_no_context(self):
        value=worker.body(['one','two'],'quality_optimized')
        self.assertEqual(value['text'],['one','two'])
        self.assertNotIn('context',value)
        with self.assertRaises(ValueError):worker.body(['x'*4000],'quality_optimized')

    def test_render_exact_text_escaping_and_blanks(self):
        with tempfile.TemporaryDirectory() as temporary:
            folder=Path(temporary)
            video=folder/'video-1';video.mkdir()
            source='<script>bad & punctuation!</script>'
            event={'start_seconds':0,'end_seconds':.25,'source_text':source,'ocr_status':'ok',
                   'sample_count':1,'thumbnail':'frames/00000.jpg','translation_status':'pending'}
            data={'video_name':'example.mkv','status':'complete','decoded_frames':30,'expected_frames':30,
                  'samples':2,'ocr_errors':0,'cleanup_verified':True,'final_integrity_verified':True,
                  'events':[event,{**event,'start_seconds':.25,'end_seconds':.5,'source_text':''}]}
            (video/'events.local.json').write_text(json.dumps(data),encoding='utf-8')
            (folder/'translation-cache.local.json').write_text(json.dumps({source:{'status':'ok','translation_text':' Türkçe '}}),encoding='utf-8')
            summary=render.render(folder)
            document=(folder/'rapor.html').read_text(encoding='utf-8')
            self.assertIn('&lt;script&gt;bad &amp; punctuation!',document)
            self.assertNotIn('<script>bad',document)
            self.assertIn(' Türkçe ',document)
            self.assertIn('data-kind="blank"',document)
            self.assertEqual(summary[0]['translated_events'],1)
            self.assertIn(source,(folder/'rapor.txt').read_text(encoding='utf-8'))


if __name__=='__main__':unittest.main()
