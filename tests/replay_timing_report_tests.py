"""Offline viewer trace acceptance tests with invented events."""

import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from replay_timing_report import TraceError, summarize


HEADER = "viewer_timing_v1,event,session,generation,ocr_epoch,sequence,revision,region,acquired_us,observed_us,status,detail"


def row(event, sequence, observed, status=0, detail=0, revision=0, acquired=1000):
    return f"viewer_timing_v1,{event},1,1,3,{sequence},{revision},0,{acquired},{observed},{status},{detail}"


def trace(*rows, dropped=0, discarded=0, end=True, scope="saved_video_deepl"):
    values = [f"viewer_timing_v1_scope={scope}", HEADER, *rows]
    if end:
        values += [f"viewer_timing_v1_dropped={dropped}",
                   f"viewer_timing_v1_discarded_completions={discarded}"]
    return values


class ReplayTimingReportTests(unittest.TestCase):
    def test_observed_outcomes_and_cache_cohorts(self):
        result = summarize(trace(
            "replay_ended observations=7",
            row("ocr_poll", 1, 1040),
            row("ocr_poll", 2, 1050, detail=1),
            row("ocr_poll", 3, 1060, status=9),
            row("translation_skip", 2, 1070, status=1),
            row("translation_submit", 4, 1080, status=1, detail=1),
            row("translation_poll", 4, 1100, detail=2),
            row("translation_control_set", 4, 1120),
            row("translation_submit", 5, 1100, status=1),
            row("translation_poll", 5, 1130, detail=3),
            row("translation_control_set", 5, 1160, detail=1),
            discarded=2,
        ))
        self.assertTrue(result["complete"])
        self.assertEqual(result["trace"]["replay_observations"], 7)
        self.assertEqual(result["trace"]["discarded_completions"], 2)
        self.assertEqual(result["ocr"], {
            "polls": 3, "empty": 1, "nonempty": 1, "errors_by_status": {"9": 1},
        })
        self.assertEqual(result["translation"]["skips"]["short"], 1)
        self.assertEqual(result["translation"]["accepted"], 2)
        self.assertEqual(result["translation"]["control_writes"], 2)
        self.assertEqual(result["host_to_control_us"]["uncached"]["p50"], 120)
        self.assertEqual(result["host_to_control_us"]["cached"]["p95"], 160)
        self.assertEqual(result["submit_to_poll_us"]["uncached"]["p50"], 20)
        self.assertEqual(result["submit_to_poll_us"]["cached"]["p50"], 30)

    def test_nearest_rank_and_empty_distribution(self):
        result = summarize(trace(*[
            row("translation_control_set", index, 1000 + index)
            for index in range(1, 21)
        ]))
        self.assertEqual(result["host_to_control_us"]["uncached"],
                         {"count": 20, "min": 1, "p50": 10, "p95": 19, "max": 20})
        self.assertEqual(result["host_to_control_us"]["cached"],
                         {"count": 0, "min": None, "p50": None, "p95": None, "max": None})

    def test_ambiguous_and_unmatched_are_not_assigned_durations(self):
        result = summarize(trace(
            row("translation_submit", 3, 1100, status=1),
            row("translation_submit", 3, 1110, status=1),
            row("translation_poll", 3, 1130, detail=2),
            row("translation_control_set", 3, 1150),
            row("translation_submit", 4, 1210, status=1),
            row("translation_poll", 5, 1240, detail=2),
            row("translation_submit", 4, 1310, status=1, revision=1),
            row("translation_poll", 4, 1350, detail=2, revision=1),
        ))
        self.assertEqual(result["submit_to_poll_us"]["ambiguous_identities"], 1)
        self.assertEqual(result["submit_to_poll_us"]["unmatched_identities"], 2)
        self.assertEqual(result["submit_to_poll_us"]["uncached"]["p50"], 40)
        self.assertEqual(result["host_to_control_us"]["uncached"]["p50"], 150)

    def test_reversed_stage_times_are_surfaced(self):
        result = summarize(trace(
            row("translation_submit", 1, 2000, status=1),
            row("translation_poll", 1, 1500, detail=2),
        ))
        self.assertEqual(result["submit_to_poll_us"]["reversed_identities"], 1)
        self.assertEqual(result["submit_to_poll_us"]["uncached"]["count"], 0)

    def test_conflicting_acquisition_times_refuse_pairing(self):
        result = summarize(trace(
            row("translation_submit", 1, 1200, status=1),
            row("translation_poll", 1, 1400, detail=2, acquired=1100),
        ))
        self.assertEqual(result["submit_to_poll_us"]["mismatched_acquisitions"], 1)
        self.assertEqual(result["submit_to_poll_us"]["uncached"]["count"], 0)

    def test_incomplete_and_dropped_traces_keep_unknown_distinct_from_zero(self):
        incomplete = summarize(trace(row("ocr_poll", 1, 1100), end=False))
        self.assertFalse(incomplete["complete"])
        self.assertIsNone(incomplete["trace"]["dropped_events"])
        self.assertIsNone(incomplete["trace"]["discarded_completions"])
        self.assertFalse(summarize(trace(dropped=1))["complete"])

    def test_malformed_and_mixed_traces_fail(self):
        for lines in (
            trace("viewer_timing_v1,ocr_poll,invalid"),
            trace(row("unknown_event", 1, 1000)),
            trace(row("translation_control_set", 1, 999)),
            trace() + trace(),
            ["unrelated console text"],
        ):
            with self.subTest(lines=lines), self.assertRaises(TraceError):
                summarize(lines)

    def test_cli_reads_utf8_and_bom_marked_utf16(self):
        script = Path(__file__).resolve().parents[1] / "tools" / "replay_timing_report.py"
        payload = "\n".join(["unrelated console text", *trace()])
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "trace.log"
            for prefix, encoding in ((b"", "utf-8"), (b"", "utf-8-sig"), (b"\xff\xfe", "utf-16-le"),
                                     (b"\xfe\xff", "utf-16-be")):
                with self.subTest(encoding=encoding):
                    path.write_bytes(prefix + payload.encode(encoding))
                    result = subprocess.run([sys.executable, str(script), str(path)],
                                            capture_output=True, text=True)
                    self.assertEqual(result.returncode, 0, result.stderr)
                    self.assertEqual(json.loads(result.stdout)["scope"], "saved_video_deepl")
                    self.assertNotIn("unrelated console text", result.stdout)

    def test_cli_rejects_invalid_encoding(self):
        script = Path(__file__).resolve().parents[1] / "tools" / "replay_timing_report.py"
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "invalid.log"
            for payload in (b"\xff\xfeA", HEADER.encode("utf-32")):
                with self.subTest(payload_length=len(payload)):
                    path.write_bytes(payload)
                    result = subprocess.run([sys.executable, str(script), str(path)],
                                            capture_output=True, text=True)
                    self.assertEqual(result.returncode, 1)
                    self.assertNotIn("Traceback", result.stderr)


if __name__ == "__main__":
    unittest.main()
