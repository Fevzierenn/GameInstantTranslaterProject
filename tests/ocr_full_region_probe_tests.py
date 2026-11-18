"""Full-region preservation/scoring tests; no OCR engine, model or images."""
from pathlib import Path
import sys
import unittest
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from ocr_full_region_probe import FIELDS, parse_tsv, score_lines, summarize_rows


def tsv(rows):
    return ('\t'.join(FIELDS) + '\n' + '\n'.join('\t'.join(str(v) for v in row) for row in rows) + '\n').encode()


class FullRegionTests(unittest.TestCase):
    def test_low_confidence_edge_text_and_punctuation_are_retained(self):
        rows = [[5,1,1,1,1,1,0,0,10,8,0,'HUD'],
                [5,1,1,1,1,2,12,0,10,8,-1,'name!'],
                [5,1,2,1,1,1,90,12,10,8,99,'42']]
        result = parse_tsv(tsv(rows), 100, 20)
        self.assertEqual(result['lines'], ['HUD name!', '42'])
        self.assertEqual(len(result['words']), 3)
        self.assertTrue(result['words'][0]['touches_boundary'])
        self.assertTrue(result['words'][2]['touches_boundary'])

    def test_repeated_words_and_identical_lines_are_not_deduplicated(self):
        rows = [[5,1,1,1,1,1,1,1,5,5,90,'go'],
                [5,1,1,1,1,2,10,1,5,5,90,'go'],
                [5,1,2,1,1,1,1,10,5,5,90,'go']]
        self.assertEqual(parse_tsv(tsv(rows), 100, 20)['lines'], ['go go', 'go'])

    def test_duplicate_word_identity_and_bad_bounds_reject(self):
        row = [5,1,1,1,1,1,1,1,5,5,90,'name']
        with self.assertRaises(ValueError):
            parse_tsv(tsv([row,row]),100,20)
        row[6] = 99
        with self.assertRaises(ValueError):
            parse_tsv(tsv([row]),100,20)

    def test_missing_or_malformed_tsv_is_not_blank_success(self):
        for raw in (b'', b'bad header', tsv([[5,1,1]])):
            with self.assertRaises(ValueError):
                parse_tsv(raw,100,20)
        self.assertEqual(parse_tsv(tsv([]),100,20)['words'], [])

    def test_recall_requires_each_word_and_does_not_reuse_tokens(self):
        self.assertEqual(score_lines(['go go!'], ['go!']),0)
        self.assertEqual(score_lines(['name','name'], ['name']),1)
        self.assertEqual(score_lines(['do not'], ['do','not']),1)
        self.assertEqual(score_lines(['do not'], ['do']),0)

    def test_partial_region_with_visible_text_is_not_counted_as_blank(self):
        partial = {'case_index': 0, 'profile': 'block_native', 'status': 'ok',
                   'full_reference_known': False, 'boundary_partial': True,
                   'complete_line_count': 0, 'complete_line_matches': 0,
                   'words': [{'text': 'HUD'}], 'metrics': None,
                   'assigned_before_resume': True, 'cleanup_verified': True}
        result = summarize_rows([partial])['block_native']
        self.assertEqual(result['partial_unscored_cases'], 1)
        self.assertEqual(result['true_negative_count'], 0)
        self.assertEqual(result['true_negative_nonempty'], 0)
        self.assertEqual(result['reference_chars'], 0)
        self.assertEqual(result['known_full_region_cases'], 0)

    def test_recall_preserves_reference_order(self):
        self.assertEqual(score_lines(['first','second'], ['second','first']),1)
        self.assertEqual(score_lines(['first','second'], ['first','second']),2)


if __name__ == '__main__':
    unittest.main()
