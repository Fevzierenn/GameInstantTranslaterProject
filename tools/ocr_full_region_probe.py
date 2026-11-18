"""Opt-in full-region layout comparison; never filters recognized words.

Local frozen frames only. All dialogue/TSV stays in ignored build/ artifacts.
"""
import argparse
import csv
import hashlib
import io
import json
import math
from pathlib import Path
import sys

from local_translation_provider import run_contained
from subtitle_quality import bounded_bytes, local_path, measure, normalize, sha256

PROFILES = {'block_native': (6, 1), 'sparse_native': (11, 1),
            'block_2x': (6, 2), 'sparse_2x': (11, 2)}
FIELDS = ['level', 'page_num', 'block_num', 'par_num', 'line_num', 'word_num',
          'left', 'top', 'width', 'height', 'conf', 'text']


def parse_tsv(raw, width, height):
    """Retain every emitted word regardless of confidence or semantic category.

    Bounds are relative to the entire selected region, including its edges.
    A touching box is a warning, not permission to discard or complete a word.
    """
    if len(raw) > 65536 or width <= 0 or height <= 0:
        raise ValueError('tsv_bounds')
    reader = csv.DictReader(io.StringIO(raw.decode('utf-8', errors='strict')), delimiter='\t', quoting=csv.QUOTE_NONE)
    if reader.fieldnames != FIELDS:
        raise ValueError('tsv_header')
    lines, words, identities = {}, [], set()
    for row in reader:
        if set(row) != set(FIELDS) or any(v is None for v in row.values()):
            raise ValueError('tsv_shape')
        if int(row['level']) != 5 or not row['text'].strip():
            continue
        text = row['text']
        if any(ord(ch) < 32 for ch in text):
            raise ValueError('tsv_text')
        identity = tuple(int(row[k]) for k in ('page_num', 'block_num', 'par_num', 'line_num', 'word_num'))
        if identity in identities:
            raise ValueError('duplicate_word_identity')
        identities.add(identity)
        x, y, w, h = (int(row[k]) for k in ('left', 'top', 'width', 'height'))
        confidence = float(row['conf'])
        if (min(x, y) < 0 or min(w, h) <= 0 or x + w > width or y + h > height
                or not math.isfinite(confidence) or not -1 <= confidence <= 100):
            raise ValueError('tsv_word_bounds')
        words.append({'text': text, 'box': [x, y, w, h], 'confidence': confidence,
                      'identity': list(identity),
                      'touches_boundary': x == 0 or y == 0 or x + w == width or y + h == height})
        lines.setdefault(identity[:4], []).append(text)
    return {'lines': [' '.join(parts) for parts in lines.values()], 'words': words}


def score_lines(reference_lines, actual_lines):
    """Exact complete-line recall with ordered, non-reusable token spans.

    This is supplemental recall only. Whole-region edits count ALL emitted text.
    Partial human references are never treated as complete-region ground truth.
    """
    tokens = ' '.join(actual_lines).split()
    start, matched = 0, 0
    for reference in reference_lines:
        wanted = reference.split()
        if not wanted:
            raise ValueError('empty_reference_line')
        for index in range(start, len(tokens) - len(wanted) + 1):
            if tokens[index:index + len(wanted)] == wanted:
                matched += 1
                start = index + len(wanted)
                break
    return matched


def summarize_rows(rows):
    summary = {}
    for profile in PROFILES:
        current = [r for r in rows if r['profile'] == profile]
        known = [r for r in current if r['full_reference_known']]
        negative = [r for r in known if not r['complete_line_count']]
        positive = [r for r in known if r['complete_line_count']]
        summary[profile] = {'cases': len(current), 'known_full_region_cases': len(known),
                            'partial_unscored_cases': len(current) - len(known),
                            'exact_known_positive': sum(r['status'] == 'ok' and r['metrics']['exact'] for r in positive),
                            'known_positive_count': len(positive),
                            'true_negative_count': len(negative),
                            'true_negative_nonempty': sum(bool(r['words']) for r in negative),
                            'complete_line_matches': sum(r['complete_line_matches'] for r in current),
                            'complete_line_count': sum(r['complete_line_count'] for r in current),
                            'failed_calls': sum(r['status'] != 'ok' for r in current),
                            'all_assignment_cleanup_verified': all(r['assigned_before_resume'] and r['cleanup_verified'] for r in current),
                            **{key: sum(r['metrics'][key] for r in known) for key in
                               ('char_errors', 'reference_chars', 'word_errors', 'reference_words')}}
    return summary


def execute(plan_path, output_path):
    from PIL import Image
    plan_path, output = local_path(plan_path), local_path(output_path)
    if output.exists():
        raise ValueError('output_exists')
    plan_bytes = bounded_bytes(plan_path, 1024 * 1024)
    plan = json.loads(plan_bytes)
    if plan.get('schema_version') != 1 or plan.get('scope') != 'all_visible_text_inside_roi':
        raise ValueError('plan_scope')
    if (plan.get('profiles') != {name: list(settings) for name, settings in PROFILES.items()}
            or plan.get('no_confidence_filter') is not True or plan.get('no_category_filter') is not True):
        raise ValueError('profile_policy_changed')
    cases = plan['cases']
    if not 0 < len(cases) <= 32:
        raise ValueError('case_bound')
    engine, tessdata = local_path(plan['engine']), local_path(plan['tessdata'])
    if sha256(engine) != plan['engine_sha256'] or sha256(tessdata / 'eng.traineddata') != plan['eng_sha256']:
        raise ValueError('engine_changed')
    roi = plan['roi']
    if len(roi) != 4 or any(type(v) is not int for v in roi) or min(roi[:2]) < 0 or min(roi[2:]) <= 0:
        raise ValueError('roi_bounds')
    snapshots = []
    for case in cases:
        frame_bytes = bounded_bytes(local_path(case['frame']), 16 * 1024 * 1024)
        reference_bytes = bounded_bytes(local_path(case['reference']), 16384)
        if len(frame_bytes) > 16 * 1024 * 1024 or len(reference_bytes) > 16384:
            raise ValueError('input_size')
        if (hashlib.sha256(frame_bytes).hexdigest() != case['frame_sha256']
                or hashlib.sha256(reference_bytes).hexdigest() != case['reference_sha256']):
            raise ValueError('input_changed')
        reference = json.loads(reference_bytes)
        if (type(reference['full_reference_known']) is not bool
                or type(reference['boundary_partial']) is not bool
                or (reference['boundary_partial'] and reference['full_reference_known'])):
            raise ValueError('reference_scope')
        if (not isinstance(reference['complete_lines'], list)
                or not all(isinstance(line, str) and normalize(line) for line in reference['complete_lines'])):
            raise ValueError('reference_lines')
        with Image.open(io.BytesIO(frame_bytes)) as image:
            x, y, width, height = roi
            if x + width > image.width or y + height > image.height:
                raise ValueError('roi_bounds')
            # Full unchanged geometry. No learned detection or central crop.
            crop = image.crop((x, y, x + width, y + height)).convert('RGB')
        snapshots.append((crop, reference))
    output.mkdir(parents=True)
    rows = []
    for index, (crop, reference) in enumerate(snapshots):
        for profile, (psm, scale) in PROFILES.items():
            prepared = crop if scale == 1 else crop.resize((crop.width * scale, crop.height * scale), Image.Resampling.LANCZOS)
            image_path = output / f'case_{index:02d}_{profile}.png'
            prepared.save(image_path)
            result = run_contained([str(engine), str(image_path), 'stdout', '--tessdata-dir', str(tessdata),
                                    '-l', 'eng', '--psm', str(psm), 'tsv'], timeout=5)
            parsed, status = {'lines': [], 'words': []}, result['status']
            if status == 'ok':
                try:
                    parsed = parse_tsv(result['payload'], prepared.width, prepared.height)
                except (ValueError, UnicodeError, TypeError, csv.Error):
                    status = 'invalid_tsv'
            actual = ' '.join(parsed['lines'])
            known = reference['full_reference_known']
            rows.append({'case_index': index, 'profile': profile, 'status': status,
                         'raw_tsv': result['payload'].decode('utf-8', errors='replace'), **parsed,
                         'full_reference_known': known, 'boundary_partial': reference['boundary_partial'],
                         'complete_line_count': len(reference['complete_lines']),
                         'complete_line_matches': score_lines(reference['complete_lines'], parsed['lines']) if status == 'ok' else 0,
                         'metrics': measure(' '.join(reference['complete_lines']), actual) if known else None,
                         'latency_ms': result['latency_ms'], 'input_sha256': sha256(image_path),
                         'assigned_before_resume': result['assigned_before_resume'],
                         'cleanup_verified': result['cleanup_verified']})
    summary = summarize_rows(rows)
    report = {'plan_sha256': hashlib.sha256(plan_bytes).hexdigest(), 'tool_sha256': sha256(Path(__file__)),
              'summary': summary, 'rows': rows}
    (output / 'results.local.json').write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
    print(json.dumps(summary))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--run', action='store_true', required=True)
    parser.add_argument('--plan', required=True)
    parser.add_argument('--output', required=True)
    args = parser.parse_args()
    try:
        execute(args.plan, args.output)
    except Exception:
        print('full_region_probe_failed; inspect private inputs locally', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
