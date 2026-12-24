"""Reads and maintains the tab-separated line files written by the viewer.

history.tsv  epoch_ms, delay_ms, outcome, source, translation
memory.tsv   source, translation
Backslash escapes: \\\\ \\t \\n \\r. Damaged rows are skipped.
"""
import datetime
import html
import os
import re
import statistics

import translation_terms

HISTORY_LIMIT = 5000
SESSION_GAP_MS = 30 * 60 * 1000
OUTCOMES = {'deepl': 'DeepL', 'memory': 'Hafızadan', 'missed': 'Yetişmedi', 'failed': 'Çevrilemedi'}
ESCAPES = {'\\\\': '\\', '\\t': '\t', '\\n': '\n', '\\r': '\r'}


def unescape(value):
    return re.sub(r'\\[\\tnr]', lambda match: ESCAPES[match[0]], value)


def rows(path, columns):
    if not path.is_file():
        return []
    result = []
    for line in path.read_bytes().split(b'\n'):
        fields = line.decode('utf-8', errors='replace').rstrip('\r').split('\t')
        if len(fields) == columns:
            result.append([unescape(field) for field in fields])
    return result


def history(path):
    return [(int(time), int(delay), outcome, source, target)
            for time, delay, outcome, source, target in rows(path, 5)
            if re.fullmatch('[0-9]{1,14}', time) and re.fullmatch('[0-9]{1,9}', delay) and outcome in OUTCOMES]


def replace(path, data):
    """Replace a file in one step, so an interruption keeps the old content."""
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(path.name + '.new.local.txt')
    temporary.write_bytes(data)
    os.replace(temporary, path)


def forget_changed_terms(path, old, new):
    """Drop remembered translations that a changed term would affect."""
    before, after = dict(old), dict(new)
    changed = [[source, ''] for source in before.keys() | after.keys()
               if before.get(source) != after.get(source)]
    if not changed or not path.is_file():
        return
    matcher = translation_terms.pattern(changed)
    kept = []
    for line in path.read_bytes().split(b'\n'):
        fields = line.decode('utf-8', errors='replace').split('\t')
        if len(fields) == 2 and not matcher.search(unescape(fields[0])):
            kept.append(line + b'\n')
    replace(path, b''.join(kept))


STYLE = '''body{margin:0;background:#0f141e;color:#f1f5f9;font:16px/1.5 "Segoe UI",sans-serif}
main{max-width:1100px;margin:auto;padding:32px 24px}h1{margin:0 0 4px}h2{font-size:18px;margin:32px 0 8px;color:#7ee6be}
p{color:#a7b7ca;margin:0 0 20px}input{box-sizing:border-box;width:100%;padding:12px 16px;font:inherit;color:inherit;
background:#171f2d;border:1px solid #364356;border-radius:9px}table{width:100%;border-collapse:collapse;table-layout:fixed}
td{padding:9px 12px 9px 0;border-top:1px solid #263245;vertical-align:top;white-space:pre-wrap;overflow-wrap:anywhere}
td:first-child{width:74px;color:#a7b7ca}td:last-child{width:150px;color:#a7b7ca}.problem td:last-child{color:#facc78}'''
SCRIPT = '''const box=document.querySelector("input");box.addEventListener("input",()=>{const q=box.value.toLocaleLowerCase("tr");
document.querySelectorAll("section").forEach(s=>{let any=false;s.querySelectorAll("tr").forEach(r=>{
const hit=r.textContent.toLocaleLowerCase("tr").includes(q);r.hidden=!hit;any=any||hit});s.hidden=!any})})'''


def page(name, items):
    shown = [item for item in items if item[2] in {'deepl', 'memory'}]
    problems = len(items) - len(shown)
    if items:
        summary = f'{len(items)} replik'
        if shown:
            delay = statistics.median(item[1] for item in shown) / 1000
            summary += f' · ortanca gecikme {delay:.1f} sn'.replace('.', ',')
        summary += f' · hafızadan {sum(item[2] == "memory" for item in items)} · çevrilemeyen veya yetişmeyen {problems}'
    else:
        summary = 'Henüz kayıtlı replik yok.'
    sessions = []
    for item in items[-HISTORY_LIMIT:]:
        if not sessions or item[0] - sessions[-1][-1][0] > SESSION_GAP_MS:
            sessions.append([])
        sessions[-1].append(item)
    body = []
    for session in reversed(sessions):
        start = datetime.datetime.fromtimestamp(session[0][0] / 1000)
        body.append(f'<section><h2>{start:%d.%m.%Y %H:%M}</h2><table>')
        for time, delay, outcome, source, target in session:
            clock = datetime.datetime.fromtimestamp(time / 1000)
            note = OUTCOMES[outcome]
            if outcome in {'deepl', 'memory'}:
                note += f' · {delay / 1000:.1f} sn'.replace('.', ',')
            style = '' if outcome in {'deepl', 'memory'} else ' class="problem"'
            body.append(f'<tr{style}><td>{clock:%H:%M:%S}</td><td>{html.escape(source)}</td>'
                        f'<td>{html.escape(target)}</td><td>{note}</td></tr>')
        body.append('</table></section>')
    title = html.escape(name)
    return (f'<!doctype html><html lang="tr"><meta charset="utf-8"><title>{title} · Replik geçmişi</title>'
            f'<style>{STYLE}</style><main><h1>{title}</h1><p>{summary}</p>'
            f'<input type="search" placeholder="Repliklerde ara" aria-label="Repliklerde ara">{"".join(body)}</main>'
            f'<script>{SCRIPT}</script></html>')
