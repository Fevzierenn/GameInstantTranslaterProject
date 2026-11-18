"""Synthetic scoring contracts; no inference, reference media or network."""
import copy
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from ocr_fidelity_audit import (RULES_VERSION, duration_summary, matched_items, score,
                                combine_passes, tile_regions, validate_reference_set)
from ocr_region_freeze import (CLIPPED_REASON, derive_region_case, native_blank_case,
                               native_boundary_case, native_written_case, outside_roi,
                               require_new, translate_box, validate_plan)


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


class UnjudgedRuleTests(unittest.TestCase):
    def item(self,text='Hello!',box=None,judged=None):
        value={'text':text,'box':box or [0,0,100,30],'kind':'subtitle'}
        if judged is not None:value['judged']=judged
        if judged is False:value['unjudged_reason']=CLIPPED_REASON
        return value

    def test_unjudged_item_never_counts_as_hit_or_miss(self):
        reference={'cases':{'x':{'complete':False,'items':[self.item(judged=False)],
                                 'uncertainty':['clipped area'],'split':'development',
                                 'category':'selected_region','image_sha256':'0'*64}}}
        matched=score(reference,{'x':{'status':'ok','lines':['Hello!'],'boxes':[[0,0,100,30]]}})
        missed=score(reference,{'x':{'status':'ok','lines':[],'boxes':[]}})
        for result in (matched,missed):
            totals=result['totals']
            self.assertEqual(totals['judged_items'],0)
            self.assertEqual(totals['unjudged_items'],1)
            self.assertEqual(totals['known_items'],0)
            self.assertEqual(totals['exact_items'],0)
            self.assertEqual(totals['missing_items'],0)
            self.assertEqual(totals['char_errors'],0)
            self.assertEqual(totals['reference_chars'],0)
        self.assertEqual(matched['cases'][0]['items'][0]['difference_kind'],'unjudged')
        self.assertFalse(matched['cases'][0]['items'][0]['exact'])
        self.assertFalse(missed['cases'][0]['items'][0]['missing_detection'])

    def test_prediction_over_unjudged_case_is_retained_not_scored(self):
        reference={'cases':{'x':{'complete':False,'items':[],'uncertainty':['boundary-clipped text'],
                                 'split':'development','category':'clipped_boundary','image_sha256':'0'*64}}}
        result=score(reference,{'x':{'status':'ok','lines':['anything'],'boxes':[[0,0,100,30]]}})
        totals=result['totals']
        self.assertEqual(totals['unjudged_cases'],1)
        self.assertEqual(totals['known_items'],0)
        self.assertEqual(totals['unmatched_predictions'],1)
        self.assertEqual(totals['blank_false_positive_lines'],0)
        self.assertEqual(result['cases'][0]['unmatched_prediction_indices'],[0])
        self.assertIsNone(result['cases'][0]['full_region'])

    def test_verified_blank_scores_extras_as_false_positives(self):
        def blank_case():
            return {'cases':{'x':{'complete':True,'items':[],'uncertainty':[],'split':'development',
                                  'category':'verified_blank','image_sha256':'0'*64}}}
        empty=score(blank_case(),{'x':{'status':'ok','lines':[],'boxes':[]}})
        self.assertEqual(empty['totals']['blank_regions'],1)
        self.assertEqual(empty['totals']['blank_false_positive_lines'],0)
        self.assertEqual(empty['totals']['exact_complete_regions'],1)
        extra=score(blank_case(),{'x':{'status':'ok','lines':['ghost'],'boxes':[[0,0,100,30]]}})
        self.assertEqual(extra['totals']['blank_false_positive_lines'],1)
        self.assertEqual(extra['totals']['exact_complete_regions'],0)

    def test_complete_region_with_clipped_item_is_not_scored(self):
        reference={'cases':{'x':{'complete':True,'items':[self.item(),self.item('Cut',judged=False)],
                                 'uncertainty':[],'split':'development',
                                 'category':'selected_region','image_sha256':'0'*64}}}
        result=score(reference,{'x':{'status':'ok','lines':['Hello!'],'boxes':[[0,0,100,30]]}})
        self.assertEqual(result['totals']['complete_regions'],0)
        self.assertIsNone(result['cases'][0]['full_region'])
        self.assertEqual(result['totals']['unjudged_items'],1)

    def test_categories_carry_explicit_denominators(self):
        reference={'cases':{'x':{'complete':False,'uncertainty':['partial'],
                                 'split':'development','category':'selected_region','image_sha256':'0'*64,
                                 'items':[self.item('Hello!'),
                                          {'text':'$11257 40','box':[0,200,100,30],'kind':'HUD_number'}]}}}
        result=score(reference,{'x':{'status':'ok','lines':['Hello!'],'boxes':[[0,0,100,30]]}})
        categories=result['totals']['categories']
        self.assertEqual(categories['subtitle'],{'judged_items':1,'exact_items':1,'missing_items':0,
                                                  'char_errors':0,'reference_chars':6,
                                                  'word_errors':0,'reference_words':1,'unjudged_items':0})
        self.assertEqual(categories['HUD_number']['judged_items'],1)
        self.assertEqual(categories['HUD_number']['exact_items'],0)
        self.assertEqual(categories['HUD_number']['missing_items'],1)
        self.assertEqual(categories['HUD_number']['char_errors'],9)
        self.assertEqual(categories['HUD_number']['reference_chars'],9)

    def test_strip_references_match_by_center_when_geometry_is_absent(self):
        strip={'text':'My job.','box':[0,0,1460,77],'kind':'subtitle','judged':True,
               'match_rule':'center_inside'}
        values,unused=matched_items([strip],['My job.'],[[671,34,118,43]])
        self.assertTrue(values[0]['exact'])
        self.assertEqual(unused,[])
        values,unused=matched_items([strip],['My job.','extra'],[[671,34,118,43],[900,34,118,43]])
        self.assertTrue(values[0]['exact'])
        self.assertEqual(unused,[1])
        precise={'text':'My job.','box':[0,0,1460,77],'kind':'subtitle','judged':True}
        values,unused=matched_items([precise],['My job.'],[[671,34,118,43]])
        self.assertEqual(values[0]['difference_kind'],'missing_detection')
        self.assertEqual(unused,[0])

    def test_request_durations_are_offline_wall_times_only(self):
        self.assertEqual(duration_summary([300,100,200]),
                         {'count':3,'min':100,'p50':200,'max':300})
        self.assertEqual(duration_summary([100,102]),{'count':2,'min':100,'p50':101,'max':102})
        self.assertEqual(duration_summary([None,'x',-5,50]),{'count':1,'min':50,'p50':50,'max':50})
        self.assertEqual(duration_summary([]),{'count':0})
        reference={'cases':{'x':{'complete':False,'items':[self.item()],'uncertainty':['partial'],
                                 'split':'development','category':'selected_region','image_sha256':'0'*64}}}
        result=score(reference,{'x':{'status':'ok','lines':['Hello!'],'boxes':[[0,0,100,30]],'elapsed_ms':150}})
        self.assertEqual(result['totals']['request_duration_ms'],
                         {'count':1,'min':150,'p50':150,'max':150})
        self.assertEqual(result['cases'][0]['duration_ms'],150)

    def test_scoring_never_mutates_frozen_references(self):
        reference={'cases':{'x':{'complete':True,'items':[self.item()],'uncertainty':[],
                                 'split':'development','category':'selected_region','image_sha256':'0'*64}}}
        snapshot=copy.deepcopy(reference)
        score(reference,{'x':{'status':'ok','lines':['Hello!','extra'],
                              'boxes':[[0,0,100,30],[200,0,100,30]]}})
        self.assertEqual(reference,snapshot)


class ReferenceSetValidationTests(unittest.TestCase):
    def case(self,**overrides):
        value={'split':'development','category':'subtitle_strip','complete':True,
               'items':[{'text':'Hello!','box':[0,0,100,30],'kind':'subtitle'}],
               'uncertainty':[],'image_sha256':'0'*64}
        value.update(overrides);return value

    def references(self,case=None):
        return {'rules_version':RULES_VERSION,'frozen_at':'2026-11-18T00:00:00',
                'cases':{'x':case or self.case()}}

    def test_valid_frozen_reference_set_passes(self):
        validate_reference_set(self.references())

    def test_frozen_rule_violations_are_rejected(self):
        def check(references,code):
            with self.assertRaises(ValueError) as context:validate_reference_set(references)
            self.assertEqual(str(context.exception),code)
        check({'cases':{'x':self.case()}},'rules_version')
        check({'rules_version':RULES_VERSION,'cases':{'x':self.case()}},'freeze_time')
        check(self.references(self.case(uncertainty=['note'])),'complete_case_uncertainty')
        partial=self.case(complete=False)
        check(self.references(partial),'partial_case_without_uncertainty')
        partial['uncertainty']=['note'];validate_reference_set(self.references(partial))
        check(self.references(self.case(category='verified_blank')),'blank_case_shape')
        check(self.references(self.case(category='clipped_boundary')),'clipped_case_complete')
        clipped=self.case(category='clipped_boundary',complete=False,uncertainty=['boundary']);clipped['items']=[]
        validate_reference_set(self.references(clipped))
        check(self.references(self.case(split='heldout')),'case_split')
        check(self.references(self.case(category='quarter')),'case_category')
        check(self.references(self.case(image_sha256='zz')),'case_image_hash')
        check(self.references(self.case(items=[{'text':'Hello!','box':[0,0,100,30],'kind':'price'}])),
              'item_kind')
        check(self.references(self.case(items=[{'text':'Hello!','box':[0,0,0,30],'kind':'subtitle'}])),
              'item_box')
        check(self.references(self.case(items=[{'text':'Hello!','box':[0,0,100,30],'kind':'subtitle',
                                                'judged':False}])),
              'unjudged_reason')
        check(self.references(self.case(items=[{'text':'Hello!','box':[0,0,100,30],'kind':'subtitle',
                                                'match_rule':'nearest'}])),
              'item_match_rule')


class FreezeDerivationTests(unittest.TestCase):
    def test_translate_box_marks_inside_straddle_and_outside(self):
        self.assertEqual(translate_box([10,10,20,5],[5,5,100,100]),([5,5,20,5],True))
        self.assertEqual(translate_box([0,10,20,5],[5,5,100,100]),([-5,5,20,5],False))
        self.assertFalse(outside_roi([-5,5,20,5],[5,5,100,100]))
        self.assertTrue(outside_roi([-30,5,20,5],[5,5,100,100]))
        self.assertTrue(outside_roi([5,150,20,5],[5,5,100,100]))

    def frame_case(self,complete):
        return {'complete':complete,'uncertainty':[] if complete else ['unreadable sign'],
                'items':[{'text':'A','box':[10,10,20,5],'kind':'subtitle'},
                         {'text':'B','box':[200,10,20,5],'kind':'watermark'}]}

    def test_complete_frame_region_stays_complete_and_judged(self):
        case=derive_region_case(self.frame_case(True),[5,5,300,100],'development')
        self.assertTrue(case['complete']);self.assertEqual(case['uncertainty'],[])
        self.assertEqual([item.get('judged') for item in case['items']],[True,True])
        self.assertEqual(case['items'][0]['box'],[5,5,20,5])

    def test_partial_frame_region_inherits_uncertainty_and_note(self):
        case=derive_region_case(self.frame_case(False),[5,5,300,100],'reserved')
        self.assertFalse(case['complete'])
        self.assertEqual(len(case['uncertainty']),2)
        self.assertTrue(any('sub-rectangle' in note for note in case['uncertainty']))

    def test_straddling_item_becomes_unjudged_and_outside_item_is_excluded(self):
        case=derive_region_case(self.frame_case(True),[15,5,100,100],'development')
        self.assertFalse(case['items'][0]['judged'])
        self.assertEqual(case['items'][0]['unjudged_reason'],CLIPPED_REASON)
        self.assertEqual(case['excluded_outside_kinds'],['watermark'])
        with self.assertRaises(ValueError):derive_region_case(self.frame_case(True),[5],'development')
        with self.assertRaises(ValueError):derive_region_case(self.frame_case(True),[5,5,300,100],'heldout')

    def test_native_case_builders_match_the_frozen_shapes(self):
        written=native_written_case('  Hello!\r\n ',1460,77)
        self.assertTrue(written['complete']);self.assertEqual(written['uncertainty'],[])
        self.assertEqual(written['items'][0]['text'],'Hello!')
        self.assertEqual(written['items'][0]['box'],[0,0,1460,77])
        self.assertTrue(written['items'][0]['judged'])
        self.assertEqual(written['items'][0]['match_rule'],'center_inside')
        with self.assertRaises(ValueError):native_written_case(' \n',1460,77)
        blank=native_blank_case(1460,77)
        self.assertEqual((blank['category'],blank['complete'],blank['items']),('verified_blank',True,[]))
        boundary=native_boundary_case(1460,77)
        self.assertEqual(boundary['category'],'clipped_boundary')
        self.assertFalse(boundary['complete']);self.assertEqual(boundary['items'],[])
        self.assertTrue(boundary['uncertainty'])

    def test_plan_validation_and_freeze_once_guard(self):
        validate_plan({'plan_version':'region_reference_plan_v1','frame_regions':[],'native_corpus':{}})
        with self.assertRaises(ValueError):validate_plan({'frame_regions':[],'native_corpus':{}})
        with self.assertRaises(ValueError):validate_plan(
            {'plan_version':'region_reference_plan_v1','frame_regions':[
                {'case_id':'a','roi':[0,0,10,10],'split':'development','category':'selected_region'},
                {'case_id':'a','roi':[0,0,10,10],'split':'development','category':'selected_region'}],
             'native_corpus':{}})
        with tempfile.TemporaryDirectory() as folder:
            missing=Path(folder)/'missing.json'
            require_new(missing)
            present=Path(folder)/'present.json';present.write_text('x',encoding='ascii')
            with self.assertRaises(ValueError) as context:require_new(present)
            self.assertEqual(str(context.exception),'output_exists')


if __name__=='__main__':unittest.main()
