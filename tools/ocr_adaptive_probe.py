"""Opt-in local preprocessing comparison; no installs, capture, API or word repair.

Run with the existing Pillow-enabled Python and a frozen private build/ plan.
Only aggregate metrics are printed. References/outputs remain under build/.
"""
import argparse
import hashlib
import json
from pathlib import Path
import sys
import time

from local_translation_provider import run_contained
from subtitle_quality import local_path, measure, normalize, sha256

PROFILES = ('wide_gray', 'tight_gray', 'local_bright', 'local_dark', 'tight_sauvola')


def adaptive_gray(data, width, height, polarity, window=31, contrast=10):
    """Local mean threshold; output black foreground on white, without text edits.

    Edge windows are clipped, not padded. Both polarities are separate candidates;
    no reference-driven per-frame winner selection is allowed.
    """
    if (width <= 0 or height <= 0 or len(data) != width * height
            or polarity not in ('bright', 'dark') or window < 3 or window % 2 != 1
            or not 0 <= contrast <= 255):
        raise ValueError('preprocessing_bounds')
    stride = width + 1
    integral = [0] * (stride * (height + 1))
    for y in range(height):
        row = 0
        for x in range(width):
            row += data[y * width + x]
            integral[(y + 1) * stride + x + 1] = integral[y * stride + x + 1] + row
    radius = window // 2
    result = bytearray(width * height)
    for y in range(height):
        top, bottom = max(0, y - radius), min(height, y + radius + 1)
        for x in range(width):
            left, right = max(0, x - radius), min(width, x + radius + 1)
            area = (bottom - top) * (right - left)
            total = (integral[bottom * stride + right] - integral[top * stride + right]
                     - integral[bottom * stride + left] + integral[top * stride + left])
            delta = data[y * width + x] * area - total
            foreground = delta > contrast * area if polarity == 'bright' else delta < -contrast * area
            result[y * width + x] = 0 if foreground else 255
    return bytes(result)


def execute(plan_path, output_path):
    from PIL import Image
    plan_path, output = local_path(plan_path), local_path(output_path)
    if output.exists():
        raise ValueError('output_exists')
    plan_bytes = plan_path.read_bytes()
    plan = json.loads(plan_bytes)
    if plan.get('schema_version') != 1 or not 0 < len(plan['cases']) <= 16:
        raise ValueError('plan_bounds')
    profiles = plan.get('profiles')
    if (not isinstance(profiles, list) or not profiles or len(set(profiles)) != len(profiles)
            or any(p not in PROFILES for p in profiles)
            or any(plan.get(k) != v for k, v in {'scale': 2, 'window': 31, 'contrast': 10, 'psm': 6}.items())):
        raise ValueError('settings_changed')
    for name in ('wide_roi', 'proposed_roi'):
        roi = plan.get(name)
        if not isinstance(roi, list) or len(roi) != 4 or any(type(v) is not int for v in roi):
            raise ValueError('roi_bounds')
    engine, tessdata = local_path(plan['engine']), local_path(plan['tessdata'])
    if sha256(engine) != plan['engine_sha256'] or sha256(tessdata / 'eng.traineddata') != plan['eng_sha256']:
        raise ValueError('engine_changed')
    # Validate all inputs before any OCR, and retain their exact content identities.
    for case in plan['cases']:
        for name in ('frame', 'reference'):
            if sha256(local_path(case[name])) != case[name + '_sha256']:
                raise ValueError('input_changed')
    output.mkdir(parents=True)
    results = []
    for index, case in enumerate(plan['cases']):
        reference = local_path(case['reference']).read_text(encoding='utf-8')
        with Image.open(local_path(case['frame'])) as frame:
            gray = frame.convert('L')
        for profile in profiles:
            x, y, width, height = plan['wide_roi' if profile == 'wide_gray' else 'proposed_roi']
            if min(x, y) < 0 or width <= 0 or height <= 0 or x + width > gray.width or y + height > gray.height:
                raise ValueError('roi_bounds')
            crop = gray.crop((x, y, x + width, y + height))
            started = time.monotonic()
            if profile.startswith('local_'):
                crop = Image.frombytes('L', crop.size, adaptive_gray(crop.tobytes(), width, height, profile[6:]))
            # Same scaling for all four candidates; no per-frame tuning.
            crop = crop.resize((width * 2, height * 2), Image.Resampling.LANCZOS)
            image = output / f'case_{index:02d}_{profile}.png'
            crop.save(image)
            preprocessing_ms = round((time.monotonic() - started) * 1000)
            command = [str(engine), str(image), 'stdout', '--tessdata-dir', str(tessdata),
                       '-l', 'eng', '--psm', '6']
            if profile == 'tight_sauvola':
                command += ['-c', 'thresholding_method=2']
            result = run_contained(command, timeout=5)
            text = result['payload'].decode('utf-8', errors='strict') if result['status'] == 'ok' else ''
            results.append({'case_index': index, 'profile': profile, 'status': result['status'],
                            'raw_text': text, 'metrics': measure(reference, text),
                            'negative': not normalize(reference), 'preprocessing_ms': preprocessing_ms,
                            'latency_ms': result['latency_ms'], 'input_sha256': sha256(image),
                            'assigned_before_resume': result['assigned_before_resume'],
                            'cleanup_verified': result['cleanup_verified']})
    summary = {}
    for profile in profiles:
        rows = [r for r in results if r['profile'] == profile]
        positives = [r for r in rows if not r['negative']]
        negatives = [r for r in rows if r['negative']]
        summary[profile] = {'cases': len(rows), 'positives': len(positives), 'negatives': len(negatives),
                            'exact_positive': sum(r['status'] == 'ok' and r['metrics']['exact'] for r in positives),
                            'negative_false_positives': sum(bool(normalize(r['raw_text'])) for r in negatives),
                            'failed_calls': sum(r['status'] != 'ok' for r in rows),
                            **{k: sum(r['metrics'][k] for r in rows) for k in
                               ('char_errors', 'reference_chars', 'word_errors', 'reference_words')},
                            'all_cleanup_verified': all(r['cleanup_verified'] for r in rows)}
    report = {'tool_sha256': sha256(Path(__file__)), 'plan_sha256': hashlib.sha256(plan_bytes).hexdigest(), 'summary': summary, 'results': results}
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
        print('adaptive_probe_failed; inspect private inputs locally', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
