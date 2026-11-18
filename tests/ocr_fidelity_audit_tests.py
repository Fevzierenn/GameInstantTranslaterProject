"""Synthetic scoring contracts; no inference, reference media or network."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from ocr_fidelity_audit import matched_items, score, combine_passes, tile_regions


class FidelityTests(unittest.TestCase):
    def test_case_and_layout_diagnostics_do_not_repair_or_pass_output(self):
        values,_=matched_items([self.item('DR. EXAMPLE')],['Dr. Example'],[[0,0,100,30]])
        self.assertEqual(values[0]['difference_kind'],'case_only')
        self.assertFalse(values[0]['exact'])
        self.assertEqual(values[0]['actual'],'Dr. Example')
        values,_=matched_items([self.item('$123 45')],['$12345'],[[0,0,100,30]])
        self.assertEqual(values[0]['difference_kind'],'layout_whitespace_only')
        self.assertFalse(values[0]['exact'])
        self.assertEqual(values[0]['char_errors'],1)

    def test_tiles_keep_outer_edges_and_overlap(self):
        regions=tile_regions(3840,2160)
        self.assertEqual(regions[0][:2],(0,0))
        self.assertEqual(regions[-1][2:],(3840,2160))
        self.assertGreater(regions[0][2],regions[1][0])
        self.assertGreater(regions[0][3],regions[2][1])

    def test_combination_retains_conflicts_and_spatial_repetitions(self):
        def prediction(lines,boxes):return {'status':'ok','lines':lines,'boxes':boxes}
        first=prediction(['go','go'],[[0,0,40,20],[100,0,40,20]])
        second=prediction(['go','Go'],[[1,0,40,20],[0,0,40,20]])
        result=combine_passes([first,second])
        self.assertEqual(result['lines'],['go','Go','go'])
        self.assertEqual(len(result['passes'][1]['lines']),2)
        second['status']='timeout'
        self.assertEqual(combine_passes([first,second])['status'],'partial_pass_error')

    def item(self,text='Hello!',box=None):
        return {'text':text,'box':box or [0,0,100,30],'kind':'any_visible_text'}

    def test_matching_uses_geometry_not_the_expected_word(self):
        items=[self.item('A',[0,0,100,30]),self.item('B',[200,0,100,30])]
        values,unused=matched_items(items,['B','A'],[[0,0,100,30],[200,0,100,30]])
        self.assertEqual([value['actual'] for value in values],['B','A'])
        self.assertEqual(sum(value['exact'] for value in values),0)
        self.assertEqual(unused,[])

    def test_one_prediction_cannot_satisfy_two_items(self):
        values,_=matched_items([self.item(),self.item()],['Hello!'],[[0,0,100,30]])
        self.assertEqual(sum(value['exact'] for value in values),1)
        self.assertEqual(sum(value['missing_detection'] for value in values),1)

    def test_full_region_includes_unmatched_output(self):
        reference={'cases':{'x':{'complete':True,'items':[self.item()],'uncertainty':[]}}}
        prediction={'x':{'status':'ok','lines':['Hello!','extra'],'boxes':[[0,0,100,30],[200,0,100,30]]}}
        result=score(reference,prediction)
        self.assertEqual(result['totals']['exact_items'],1)
        self.assertEqual(result['totals']['exact_complete_regions'],0)
        self.assertEqual(result['cases'][0]['unmatched_prediction_indices'],[1])

    def test_partial_reference_never_establishes_full_region_exactness(self):
        reference={'cases':{'x':{'complete':False,'items':[self.item()],'uncertainty':['unreadable sign']}}}
        prediction={'x':{'status':'ok','lines':['Hello!'],'boxes':[[0,0,100,30]]}}
        result=score(reference,prediction)
        self.assertEqual(result['totals']['complete_regions'],0)
        self.assertIsNone(result['cases'][0]['full_region'])

    def test_punctuation_missing_detection_and_failed_status_remain_visible(self):
        values,_=matched_items([self.item()],['Hello'],[[0,0,100,30]])
        self.assertEqual(values[0]['char_errors'],1)
        values,_=matched_items([self.item()],[],[])
        self.assertEqual(values[0]['char_errors'],6)
        reference={'cases':{'x':{'complete':True,'items':[self.item()],'uncertainty':[]}}}
        result=score(reference,{'x':{'status':'timeout','lines':['Hello!'],'boxes':[[0,0,100,30]]}})
        self.assertEqual(result['totals']['operation_errors'],1)
        self.assertEqual(result['totals']['exact_items'],0)
        self.assertEqual(result['totals']['exact_complete_regions'],0)


if __name__=='__main__':unittest.main()
