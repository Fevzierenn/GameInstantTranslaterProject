"""Unintegrated grayscale axis crop prototype; no OCR or image resampling.

Coordinates identify sample centers in supplied cyclic order, either winding.
The owned immutable result has no source lifetime or thread affinity dependency.
"""

from dataclasses import dataclass
import hashlib
import math


MAX_SOURCE_WIDTH = 3840
MAX_SOURCE_HEIGHT = 2160
MAX_NORMALIZED_WIDTH = 3840


@dataclass(frozen=True)
class AxisCrop:
    pixels: bytes
    bounds: tuple[int, int, int, int]
    width: int
    height: int
    normalized_width: int
    sha256: str
    original_to_crop: tuple[tuple[int, int, int], ...]
    polygon: tuple[tuple[int | float, int | float], ...]


def normalized_width(width, height):
    """Preserve the frozen backend's recognition-width rule without resizing."""
    if type(width) is not int or type(height) is not int or width <= 0 or height <= 0:
        raise ValueError("invalid_crop_dimensions")
    result = int(48 * max(320 / 48, width / height))
    if result > MAX_NORMALIZED_WIDTH:
        raise ValueError("normalized_width_limit")
    return result


def polygon_bounds(polygon, width, height):
    """Return half-open bounds with endpoint samples; reject rather than clip."""
    if (type(width) is not int or type(height) is not int
            or not 0 < width <= MAX_SOURCE_WIDTH or not 0 < height <= MAX_SOURCE_HEIGHT):
        raise ValueError("invalid_source_dimensions")
    if not isinstance(polygon, (tuple, list)) or len(polygon) != 4:
        raise ValueError("invalid_polygon")
    for point in polygon:
        if not isinstance(point, (tuple, list)) or len(point) != 2:
            raise ValueError("invalid_polygon")
        for coordinate in point:
            if type(coordinate) not in (int, float):
                raise ValueError("invalid_coordinate")
            try:
                finite = math.isfinite(coordinate)
            except OverflowError:
                finite = False
            if not finite:
                raise ValueError("nonfinite_coordinate")
        # Validate before cross products, avoiding overflow for extreme floats.
        if not (0 <= point[0] < width and 0 <= point[1] < height):
            raise ValueError("polygon_outside_source")
    crosses = []
    for index in range(4):
        a, b, c = (polygon[(index + offset) % 4] for offset in range(3))
        cross = (b[0] - a[0]) * (c[1] - b[1]) - (b[1] - a[1]) * (c[0] - b[0])
        crosses.append(cross)
    if not (all(value > 0 for value in crosses) or all(value < 0 for value in crosses)):
        raise ValueError("polygon_not_strictly_convex")
    left = math.floor(min(point[0] for point in polygon))
    top = math.floor(min(point[1] for point in polygon))
    right = math.ceil(max(point[0] for point in polygon)) + 1
    bottom = math.ceil(max(point[1] for point in polygon)) + 1
    if not (0 <= left < right <= width and 0 <= top < bottom <= height):
        raise ValueError("polygon_bounds_outside_source")
    return left, top, right, bottom


def crop_gray(source, width, height, polygon):
    """Copy packed grayscale, limited to 3840x2160, into immutable owned bytes.

    The caller must keep source pixels and polygon stable during this call.
    The returned crop is independent of their subsequent lifetime and threads.
    """
    bounds = polygon_bounds(polygon, width, height)
    left, top, right, bottom = bounds
    crop_width, crop_height = right - left, bottom - top
    recognition_width = normalized_width(crop_width, crop_height)
    try:
        view = memoryview(source)
    except (TypeError, BufferError) as error:
        raise ValueError("invalid_gray_source") from error
    byte_view = None
    try:
        if view.ndim != 1 or view.itemsize != 1 or not view.c_contiguous or view.nbytes != width * height:
            raise ValueError("invalid_gray_source")
        byte_view = view.cast("B")
        pixels = b"".join(bytes(byte_view[row * width + left:row * width + right])
                          for row in range(top, bottom))
    finally:
        if byte_view is not None:
            byte_view.release()
        view.release()
    return AxisCrop(pixels, bounds, crop_width, crop_height, recognition_width,
                    hashlib.sha256(pixels).hexdigest(),
                    ((1, 0, -left), (0, 1, -top), (0, 0, 1)),
                    tuple(tuple(point) for point in polygon))
