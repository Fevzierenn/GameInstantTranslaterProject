"""Offline selected-region reference freeze; no model, capture or network.

Builds one frozen reference set from already retained saved-video material:
the native 18-case ROI corpus (gray PGM strips plus assistant references) and
user-selection-like rectangles over the exposed nine-frame audit images. Only
frozen frame annotations are reused; predictions are never consulted, clipped
straddling items become unjudged instead of guessed, and the freeze refuses to
overwrite an existing output. See docs/ocr-region-reference-audit.md.
"""
import argparse
import json
from pathlib import Path
import re
import time

from subtitle_quality import ROOT, local_path, normalize, sha256
from ocr_fidelity_audit import (CASE_CATEGORIES, RULES_VERSION,
                                validate_reference_set)

PLAN_VERSION = 'region_reference_plan_v1'
CLIPPED_REASON = 'boundary_clipped_visible_text'


def require_new(path):
    """Freeze-once guard: an existing output is never overwritten."""
    if Path(path).exists(): raise ValueError('output_exists')


def translate_box(box, roi):
    """Return the ROI-local box and whether the source box lies fully inside."""
    x, y, w, h = box; rx, ry, rw, rh = roi
    left, top, right, bottom = x - rx, y - ry, x + w - rx, y + h - ry
    inside = left >= 0 and top >= 0 and right <= rw and bottom <= rh
    return [left, top, w, h], inside


def outside_roi(local_box, roi):
    left, top, w, h = local_box
    return (left + w <= 0 or top + h <= 0 or left >= roi[2] or top >= roi[3])


def derive_region_case(frame_case, roi, split, category='selected_region'):
    """Translate one frozen frame annotation into one selected-region case.

    Items fully inside stay judged; items straddling the selection edge become
    unjudged with a fixed reason; items fully outside the selection are
    excluded and only their kinds are recorded. No text is completed from game
    knowledge and no prediction is read."""
    if category not in CASE_CATEGORIES: raise ValueError('case_category')
    if split not in ('development', 'reserved'): raise ValueError('case_split')
    if not (isinstance(roi, list) and len(roi) == 4 and all(type(v) is int and v >= 0 for v in roi)
            and roi[2] > 0 and roi[3] > 0): raise ValueError('roi')
    items, excluded = [], []
    for item in frame_case.get('items', []):
        box, inside = translate_box(item['box'], roi)
        if outside_roi(box, roi):
            excluded.append(item['kind']); continue
        record = {'text': item['text'], 'box': box, 'kind': item['kind']}
        if inside: record['judged'] = True
        else: record['judged'] = False; record['unjudged_reason'] = CLIPPED_REASON
        items.append(record)
    complete = frame_case.get('complete', False)
    uncertainty = list(frame_case.get('uncertainty', []))
    if not complete and not any('sub-rectangle' in note for note in uncertainty):
        uncertainty.append('selected region is a sub-rectangle of a partially annotated frame')
    return {'split': split, 'category': category, 'complete': complete, 'items': items,
            'uncertainty': uncertainty if not complete else [],
            'excluded_outside_kinds': sorted(excluded)}


def native_written_case(text, width, height):
    """One complete subtitle-strip observation; the whole strip is the item box.

    The frozen strip references carry no line geometry, so their item freezes
    center_inside matching instead of the IoU floor used for precise boxes."""
    value = normalize(text)
    if not value: raise ValueError('native_reference_text')
    return {'split': 'development', 'category': 'subtitle_strip', 'complete': True,
            'items': [{'text': value, 'box': [0, 0, width, height], 'kind': 'subtitle',
                       'judged': True, 'match_rule': 'center_inside'}],
            'uncertainty': []}


def native_blank_case(width, height):
    """A verified true-blank strip; any predicted line over it is a false positive."""
    return {'split': 'development', 'category': 'verified_blank', 'complete': True,
            'items': [], 'uncertainty': []}


def native_boundary_case(width, height):
    """A boundary-clipped strip with visible content; unjudged by rule, never a miss."""
    return {'split': 'development', 'category': 'clipped_boundary', 'complete': False,
            'items': [], 'uncertainty': ['boundary-clipped text at the selection edge; '
                                        'visible content exists but exactness is unjudged']}


def validate_plan(plan):
    if plan.get('plan_version') != PLAN_VERSION: raise ValueError('plan_version')
    regions = plan.get('frame_regions')
    if not isinstance(regions, list): raise ValueError('plan_regions')
    identifiers = set()
    for region in regions:
        if not isinstance(region, dict): raise ValueError('plan_region')
        identifier = region.get('case_id')
        if not isinstance(identifier, str) or not re.fullmatch(r'[a-zA-Z0-9_-]{1,64}', identifier):
            raise ValueError('case_id')
        if identifier in identifiers: raise ValueError('duplicate_case_id')
        identifiers.add(identifier)
        if not (isinstance(region.get('roi'), list) and len(region['roi']) == 4
                and all(type(v) is int and v >= 0 for v in region['roi'])
                and region['roi'][2] > 0 and region['roi'][3] > 0): raise ValueError('roi')
        if region.get('split') not in ('development', 'reserved'): raise ValueError('case_split')
        if region.get('category') not in CASE_CATEGORIES: raise ValueError('case_category')
    if not isinstance(plan.get('native_corpus'), dict): raise ValueError('plan_native_corpus')
    return plan


def build(plan_path, output_dir):
    """Materialize the frozen reference set under ignored build/; model-free."""
    import cv2
    plan = validate_plan(json.loads(local_path(plan_path).read_bytes()))
    output_dir = local_path(output_dir)
    require_new(output_dir)
    cases_dir = output_dir / 'cases'
    cases_dir.mkdir(parents=True)
    references = {'cases': {}}
    receipt = {'rules_version': RULES_VERSION, 'plan_sha256': sha256(local_path(plan_path)),
               'frozen_at': time.strftime('%Y-%m-%dT%H:%M:%S'), 'sources': []}
    try:
        for region in plan.get('frame_regions', []):
            frame_references = json.loads(local_path(region['references']).read_bytes())
            frame_case = frame_references['cases'].get(region['frame'])
            if frame_case is None: raise ValueError('frame_reference')
            source = local_path(Path(region['source_dir']) / region['frame'] / 'source.png')
            image = cv2.imread(str(source), cv2.IMREAD_COLOR)
            if image is None: raise ValueError('image_read')
            height, width = image.shape[:2]
            rx, ry, rw, rh = region['roi']
            if rx + rw > width or ry + rh > height: raise ValueError('roi_bounds')
            case = derive_region_case(frame_case, region['roi'], region['split'], region['category'])
            case_path = cases_dir / region['case_id'] / 'source.png'
            case_path.parent.mkdir(parents=True)
            if not cv2.imwrite(str(case_path), image[ry:ry + rh, rx:rx + rw]): raise ValueError('image_write')
            case['image_sha256'] = sha256(case_path)
            case['provenance'] = {'material': 'saved_video_frame', 'source_frame': region['frame'],
                                  'source_image': source.relative_to(ROOT).as_posix(),
                                  'source_image_sha256': sha256(source),
                                  'roi_in_source': region['roi'],
                                  'frame_reference_sha256': sha256(local_path(region['references'])),
                                  'excluded_outside_kinds': case.pop('excluded_outside_kinds', [])}
            references['cases'][region['case_id']] = case
            receipt['sources'].append({'case': region['case_id'], 'source_image_sha256': sha256(source),
                                       'roi_in_source': region['roi']})
        for row in local_path(plan['native_corpus']['tsv']).read_text(encoding='utf-8').splitlines():
            if not row.strip(): continue
            columns = row.split('\t')
            if len(columns) != 2: raise ValueError('native_corpus_row')
            pgm, reference = local_path(columns[0]), columns[1].strip()
            index = int(re.search(r'roi_(\d+)', pgm.name).group(1))
            identifier = 'native-%02d' % index
            gray = cv2.imread(str(pgm), cv2.IMREAD_GRAYSCALE)
            if gray is None: raise ValueError('image_read')
            height, width = gray.shape[:2]
            if reference == '-': case = native_boundary_case(width, height)
            else:
                text = local_path(reference).read_text(encoding='utf-8')
                case = native_written_case(text, width, height) if normalize(text) \
                    else native_blank_case(width, height)
            case_path = cases_dir / identifier / 'source.png'
            case_path.parent.mkdir(parents=True)
            if not cv2.imwrite(str(case_path), gray): raise ValueError('image_write')
            case['image_sha256'] = sha256(case_path)
            case['provenance'] = {'material': 'saved_video_native_roi', 'source_pgm': pgm.name,
                                  'source_pgm_sha256': sha256(pgm),
                                  'native_reference': '-' if reference == '-' else Path(reference).name,
                                  'native_reference_sha256': None if reference == '-' else sha256(local_path(reference))}
            references['cases'][identifier] = case
            receipt['sources'].append({'case': identifier, 'source_pgm_sha256': sha256(pgm)})
        references['annotation_origin'] = ('assistant visual transcriptions frozen before any '
                                          'selected-region comparison; native strip references reused as frozen')
        references['prior_exposure'] = ('entire retained corpus previously OCR processed; not an '
                                        'independent holdout, random sample or full-video accuracy estimate')
        references['rules_version'] = RULES_VERSION
        references['frozen_at'] = receipt['frozen_at']
        references['box_format'] = ('xywh in source-image pixels; frame-region cases use ROI-local '
                                    'coordinates over the materialized selection image')
        references['splits'] = ['development', 'reserved']
        validate_reference_set(references)
        (output_dir / 'references.json').write_text(json.dumps(references, ensure_ascii=False, indent=2),
                                                    encoding='utf-8')
        receipt['cases'] = len(references['cases'])
        receipt['judged_items'] = sum(1 for case in references['cases'].values()
                                      for item in case['items'] if item.get('judged', True))
        receipt['unjudged_items'] = sum(len(case['items']) for case in references['cases'].values()) \
            - receipt['judged_items']
        (output_dir / 'freeze-receipt.local.json').write_text(json.dumps(receipt, ensure_ascii=False, indent=2),
                                                              encoding='utf-8')
    except BaseException:
        # A failed freeze never leaves a half-frozen reference set behind.
        import shutil
        shutil.rmtree(output_dir, ignore_errors=True)
        raise
    return {'cases': len(references['cases']), 'judged_items': receipt['judged_items'],
            'unjudged_items': receipt['unjudged_items'], 'frozen_at': receipt['frozen_at']}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    subparsers = parser.add_subparsers(dest='command', required=True)
    build_parser = subparsers.add_parser('build')
    build_parser.add_argument('--plan', required=True)
    build_parser.add_argument('--output-dir', required=True)
    arguments = parser.parse_args()
    print(json.dumps(build(arguments.plan, arguments.output_dir)))
