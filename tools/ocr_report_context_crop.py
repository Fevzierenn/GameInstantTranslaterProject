"""Fixed two-pixel context from original gray samples; no warp or padding.

Original polygon/base bounds are validated first. Only added context is clamped
at ROI edges. The owned result survives source mutation or shutdown; the caller
must keep source and polygon stable during the call.
"""
from dataclasses import dataclass
import ocr_report_axis_crop as axis

REQUESTED_MARGIN = 2


@dataclass(frozen=True)
class ContextCrop:
    pixels: bytes
    bounds: tuple[int, int, int, int]
    width: int
    height: int
    normalized_width: int
    sha256: str
    original_to_crop: tuple[tuple[int, int, int], ...]
    polygon: tuple[tuple[int | float, int | float], ...]
    base_bounds: tuple[int, int, int, int]
    requested_margin: int
    effective_margins_ltrb: tuple[int, int, int, int]
    boundary_limited_ltrb: tuple[bool, bool, bool, bool]


def crop_gray(source, width, height, polygon):
    """Preserve valid base geometry and copy fixed clamped original context."""
    left, top, right, bottom = axis.polygon_bounds(polygon, width, height)
    axis.normalized_width(right - left, bottom - top)
    final = (max(0, left - REQUESTED_MARGIN), max(0, top - REQUESTED_MARGIN),
             min(width, right + REQUESTED_MARGIN), min(height, bottom + REQUESTED_MARGIN))
    l2, t2, r2, b2 = final
    assert l2 <= left < right <= r2 and t2 <= top < bottom <= b2
    # This validated rectangle names inclusive endpoint samples for the existing
    # ownership/copy helper. It cannot change or repair original polygon bounds.
    owned = axis.crop_gray(source, width, height,
                           ((l2, t2), (r2 - 1, t2), (r2 - 1, b2 - 1), (l2, b2 - 1)))
    assert owned.bounds == final
    effective = (left - l2, top - t2, r2 - right, b2 - bottom)
    return ContextCrop(owned.pixels, final, owned.width, owned.height,
                       owned.normalized_width, owned.sha256, owned.original_to_crop,
                       tuple(tuple(point) for point in polygon), (left, top, right, bottom),
                       REQUESTED_MARGIN, effective, tuple(value < REQUESTED_MARGIN for value in effective))
