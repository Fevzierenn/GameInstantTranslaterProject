"""Per-game names and fixed translations, applied with DeepL's ignored XML tags.

One entry per line: `Dutch` keeps the name, `bounty = ödül` fixes its Turkish.
Lines starting with # are comments.
"""
import html
from pathlib import Path
import re

TAG = 'x'
MAX_BYTES, MAX_TERMS, MAX_LENGTH = 65536, 500, 100


def parse(text):
    """Return ordered [source, replacement] pairs; an empty replacement keeps the source."""
    terms = {}
    for line in text.lstrip('\ufeff').splitlines():
        if line.lstrip().startswith('#'):
            continue
        source, _, target = (' '.join(part.split()) for part in line.partition('='))
        if source and max(len(source), len(target)) <= MAX_LENGTH:
            terms[source] = target
    return [[source, terms[source]] for source in list(terms)[:MAX_TERMS]]


def load(path):
    path = Path(path)
    if not path.is_file():
        return []
    raw = path.read_bytes()
    if len(raw) > MAX_BYTES:
        raise ValueError('config_bound')
    return parse(raw.decode('utf-8', errors='replace'))


def pattern(terms):
    """Capitalized entries match exactly or in full capitals, so the name Dutch
    does not catch other spellings; lowercase entries match in any case."""
    parts = []
    for source, _ in sorted(terms, key=lambda term: -len(term[0])):
        words = [re.escape(word) for word in source.split()]
        if source == source.lower():
            parts.append('(?i:' + r'\s+'.join(words) + ')')
        else:
            parts.append(r'\s+'.join(words))
            parts.append(r'\s+'.join(re.escape(word) for word in source.upper().split()))
    return re.compile(r'(?<!\w)(?:' + '|'.join(parts) + r')(?!\w)') if parts else None


def mark(text, terms):
    """Return XML with protected terms, or None when no term occurs."""
    matcher = pattern(terms)
    if not matcher or not matcher.search(text):
        return None
    targets = {source.casefold(): target for source, target in terms}
    output, position = [], 0
    for match in matcher.finditer(text):
        value = targets.get(' '.join(match[0].split()).casefold()) or match[0]
        output += [html.escape(text[position:match.start()], quote=False),
                   f'<{TAG}>', html.escape(value, quote=False), f'</{TAG}>']
        position = match.end()
    return ''.join(output) + html.escape(text[position:], quote=False)


def unmark(text):
    return html.unescape(re.sub(f'</?{TAG}>', '', text))
