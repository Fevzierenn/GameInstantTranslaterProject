"""Bounded, deterministic CTC prefix search; no dependencies or model loading.

Prefixes contain token IDs. Equal rendered characters are never merged. Only
the current beam and one timestep's accumulation map are retained.
"""

import math
import time

BEAM_WIDTH = 10
MAX_TIMESTEPS = 2048
MAX_CLASSES = 438
ROW_SUM_TOLERANCE = 1e-4
NEGATIVE_INFINITY = -math.inf


class DecodeFailure(ValueError):
    def __init__(self, status="unsupported"):
        self.status = status
        super().__init__(status)


def log_add(left, right):
    """Stable addition of nonnegative masses represented in log space."""
    if left == NEGATIVE_INFINITY:
        return right
    if right == NEGATIVE_INFINITY:
        return left
    high, low = max(left, right), min(left, right)
    return high + math.log1p(math.exp(low - high))


def decode_prefix(rows, class_count, deadline):
    """Return the best token-ID tuple under the fixed width-ten search.

    Runtime ndarray dtype/batch validation belongs to the adapter. This pure
    function accepts small ordinary sequences for exhaustive fixture tests.
    Each input value is converted to Python float (IEEE binary64), normalized
    by the validated row sum and then logged. No distributions are retained.
    """
    if (type(class_count) is not int or not 2 <= class_count <= MAX_CLASSES
            or not 1 <= len(rows) <= MAX_TIMESTEPS
            or not math.isfinite(deadline)):
        raise DecodeFailure()
    beam = {(): (0.0, NEGATIVE_INFINITY)}
    # One canonical object per ID, including IDs outside Python's small-int cache.
    token_ids = tuple(range(class_count))
    nonblank_ids = token_ids[1:]
    for row in rows:
        if time.monotonic() >= deadline:
            raise DecodeFailure("timeout")
        if len(row) != class_count:
            raise DecodeFailure()
        values = [float(value) for value in row]
        if any(not math.isfinite(value) or value < 0 or value > 1 for value in values):
            raise DecodeFailure()
        total = math.fsum(values)
        if total <= 0 or abs(total - 1.0) > ROW_SUM_TOLERANCE:
            raise DecodeFailure()
        logs = [math.log(value / total) if value else NEGATIVE_INFINITY for value in values]
        following = {}

        def contribute(prefix, mass, blank):
            # Zero-probability transitions are impossible, not class pruning.
            if mass == NEGATIVE_INFINITY:
                return
            pb, pnb = following.get(prefix, (NEGATIVE_INFINITY, NEGATIVE_INFINITY))
            following[prefix] = (log_add(pb, mass), pnb) if blank else (pb, log_add(pnb, mass))

        for prefix in sorted(beam):
            pb, pnb = beam[prefix]
            prefix_mass = log_add(pb, pnb)
            contribute(prefix, prefix_mass + logs[0], True)
            for token_id in nonblank_ids:
                probability = logs[token_id]
                if prefix and token_id == prefix[-1]:
                    contribute(prefix, pnb + probability, False)
                    contribute(prefix + (token_id,), pb + probability, False)
                else:
                    contribute(prefix + (token_id,), prefix_mass + probability, False)
        if len(following) > BEAM_WIDTH * (class_count + 1):
            raise DecodeFailure("resource_limit")
        ranked = sorted(following, key=lambda prefix: (-log_add(*following[prefix]), prefix))
        beam = {prefix: following[prefix] for prefix in ranked[:BEAM_WIDTH]}
        del ranked, following, contribute, values, logs, prefix
    if time.monotonic() >= deadline:
        raise DecodeFailure("timeout")
    return min(beam, key=lambda prefix: (-log_add(*beam[prefix]), prefix))


def render(prefix, tokens):
    """Render only the selected IDs, preserving literal spaces and repeats."""
    return "".join(tokens[token_id] for token_id in prefix)
