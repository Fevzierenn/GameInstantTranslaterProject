"""Summarize a single viewer timing trace locally using the standard library."""

import argparse
import codecs
from collections import Counter, defaultdict
from dataclasses import dataclass
import io
import json
from pathlib import Path
import re
from typing import Iterable


PREFIX = "viewer_timing_v1"
HEADER = PREFIX + ",event,session,generation,ocr_epoch,sequence,revision,region,acquired_us,observed_us,status,detail"
META = {
    PREFIX + "_scope": "scope",
    PREFIX + "_dropped": "dropped_events",
    PREFIX + "_discarded_completions": "discarded_completions",
    "replay_ended observations": "replay_observations",
}
SKIPS = ("empty", "short", "oversized", "stale")
EVENTS = ("ocr_poll", "translation_submit", "translation_skip", "translation_poll", "translation_control_set")


class TraceError(ValueError):
    """The input trace violates the documented schema."""


@dataclass(frozen=True)
class Event:
    name: str
    identity: tuple[int, ...]
    acquired_us: int
    observed_us: int
    status: int
    detail: int


def _parse_event(line: str, line_number: int) -> Event:
    fields = line.split(",")
    if len(fields) != 12 or fields[1] not in EVENTS:
        raise TraceError(f"invalid timing row at line {line_number}")
    if any(re.fullmatch(r"-?[0-9]{1,20}", number) is None for number in fields[2:]):
        raise TraceError(f"invalid timing number at line {line_number}")
    values = tuple(map(int, fields[2:]))
    identity, (acquired, observed, status, detail) = values[:6], values[6:]
    name = fields[1]
    detail_maximum = 3 if name == "translation_poll" else 0 if name == "translation_skip" else 1
    invalid_status = ((name == "translation_submit" and status > 1)
                      or (name == "translation_skip" and status >= len(SKIPS))
                      or (name == "translation_control_set" and status != 0))
    if (any(value < 0 for value in identity) or observed < acquired
            or not 0 <= detail <= detail_maximum or status < 0 or invalid_status):
        raise TraceError(f"out-of-range timing value at line {line_number}")
    return Event(name, identity, acquired, observed, status, detail)


def _read_trace(lines: Iterable[str]):
    metadata = {}
    events = []
    header = False
    for line_number, line in enumerate(lines, 1):
        line = line.strip()
        if line == HEADER:
            if header:
                raise TraceError(f"duplicate header at line {line_number}; pass one run per file")
            header = True
        elif line.startswith(PREFIX + ","):
            if not header or "dropped_events" in metadata or "discarded_completions" in metadata:
                raise TraceError(f"timing row outside the run body at line {line_number}")
            events.append(_parse_event(line, line_number))
        else:
            key, separator, value = line.partition("=")
            if not separator or key not in META:
                continue
            field = META[key]
            if field in metadata:
                raise TraceError(f"duplicate {field} at line {line_number}")
            if field == "scope":
                if re.fullmatch(r"[a-z0-9_]+", value) is None:
                    raise TraceError(f"invalid scope at line {line_number}")
                metadata[field] = value
            else:
                if re.fullmatch(r"[0-9]{1,20}", value) is None:
                    raise TraceError(f"invalid {field} at line {line_number}")
                metadata[field] = int(value)
    if not header:
        raise TraceError("viewer timing header not found")
    return metadata, events


def _counts(events):
    return dict(Counter(str(event.status) for event in events))


def nearest_rank_summary(samples: list[int]) -> dict:
    """Summarize integer microseconds using exact nearest ranks."""
    count = len(samples)
    if not count:
        return {"count": 0, "min": None, "p50": None, "p95": None, "max": None}
    ordered = sorted(samples)

    def nearest_rank(percentile):
        return ordered[(percentile * count + 99) // 100 - 1]

    return {"count": count, "min": ordered[0], "p50": nearest_rank(50),
            "p95": nearest_rank(95), "max": ordered[-1]}


def unambiguous_stage_deltas(starts, ends):
    """Pair identities that have exactly one ordered start and end."""
    start_map, end_map = {}, {}
    for identity, timestamp in starts:
        start_map.setdefault(identity, []).append(timestamp)
    for identity, timestamp in ends:
        end_map.setdefault(identity, []).append(timestamp)

    elapsed = {}
    ambiguous = unmatched = reversed_count = 0
    for identity in start_map.keys() | end_map.keys():
        start_times = start_map.get(identity, ())
        end_times = end_map.get(identity, ())
        if not start_times or not end_times:
            unmatched += 1
        elif len(start_times) > 1 or len(end_times) > 1:
            ambiguous += 1
        elif end_times[0] < start_times[0]:
            reversed_count += 1
        else:
            elapsed[identity] = end_times[0] - start_times[0]
    return elapsed, ambiguous, unmatched, reversed_count


def _stage_summary(accepted, completions):
    elapsed, ambiguous, unmatched, reversed_count = unambiguous_stage_deltas(
        ((event.identity, event.observed_us) for event in accepted),
        ((event.identity, event.observed_us) for event in completions),
    )
    acquisition = {event.identity: event.acquired_us for event in accepted}
    cohorts = {False: [], True: []}
    mismatched = 0
    for event in completions:
        if event.identity in elapsed:
            if acquisition[event.identity] == event.acquired_us:
                cohorts[bool(event.detail & 1)].append(elapsed[event.identity])
            else:
                mismatched += 1
    return {
        "uncached": nearest_rank_summary(cohorts[False]),
        "cached": nearest_rank_summary(cohorts[True]),
        "ambiguous_identities": ambiguous,
        "unmatched_identities": unmatched,
        "reversed_identities": reversed_count,
        "mismatched_acquisitions": mismatched,
    }


def summarize(lines: Iterable[str]) -> dict:
    metadata, events = _read_trace(lines)
    by_name = defaultdict(list)
    for event in events:
        by_name[event.name].append(event)
    polls = by_name["ocr_poll"]
    submits = by_name["translation_submit"]
    accepted = [event for event in submits if event.status == 1]
    completions = by_name["translation_poll"]
    writes = by_name["translation_control_set"]
    skips = Counter(SKIPS[event.status] for event in by_name["translation_skip"])
    trace = {field: metadata.get(field) for field in META.values() if field != "scope"}
    trace["event_rows"] = len(events)
    return {
        "schema": "viewer_timing_report_v1",
        "scope": metadata.get("scope"),
        "complete": ("scope" in metadata and trace["dropped_events"] == 0
                     and trace["discarded_completions"] is not None),
        "trace": trace,
        "ocr": {
            "polls": len(polls),
            "nonempty": sum(event.status == 0 and event.detail == 1 for event in polls),
            "empty": sum(event.status == 0 and event.detail == 0 for event in polls),
            "errors_by_status": _counts(event for event in polls if event.status != 0),
        },
        "translation": {
            "accepted": len(accepted),
            "rejected": len(submits) - len(accepted),
            "automatic_accepted": sum(event.detail == 1 for event in accepted),
            "skips": {name: skips[name] for name in SKIPS},
            "polls_by_status": _counts(completions),
            "control_writes": len(writes),
        },
        "host_to_control_us": {
            name: nearest_rank_summary([event.observed_us - event.acquired_us for event in writes
                                        if (event.detail == 1) == cached])
            for name, cached in (("uncached", False), ("cached", True))
        },
        "submit_to_poll_us": _stage_summary(accepted, completions),
    }


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", type=Path, help="one viewer stdout trace")
    args = parser.parse_args(argv)
    try:
        with args.trace.open("rb") as source:
            prefix = source.peek(4)[:4]
            if prefix in (codecs.BOM_UTF32_LE, codecs.BOM_UTF32_BE):
                raise TraceError("UTF-32 traces are unsupported")
            encoding = "utf-16" if prefix[:2] in (codecs.BOM_UTF16_LE, codecs.BOM_UTF16_BE) else "utf-8-sig"
            with io.TextIOWrapper(source, encoding=encoding) as text:
                report = summarize(text)
    except (OSError, UnicodeError, TraceError) as error:
        parser.exit(1, f"replay timing report: {error}\n")
    print(json.dumps(report, indent=2, sort_keys=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
