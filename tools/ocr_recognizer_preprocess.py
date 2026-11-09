"""Injected recognizer resize override; no model, imaging or runtime imports.

All dependencies are supplied only after the bounded worker verifies their
origins and thread policy. Records contain scalars/hashes only, never arrays.
"""
import hashlib
import math


def resize_dimensions(width, height, max_wh_ratio, image_height=48):
    if type(width) is not int or type(height) is not int or width <= 0 or height <= 0:
        raise ValueError('invalid_source_dimensions')
    canvas = int(image_height * max_wh_ratio)
    ratio = width / float(height)
    resized_width = canvas if math.ceil(image_height * ratio) > canvas else int(math.ceil(image_height * ratio))
    if canvas <= 0 or canvas > 1920 or resized_width <= 0 or image_height != 48:
        raise ValueError('invalid_normalized_dimensions')
    use_area = resized_width <= width and image_height <= height and (resized_width < width or image_height < height)
    return canvas, resized_width, use_area


def make_recognizer_type(base, np, cv2):
    """Override only preprocessing; the installed decoder/call path is inherited."""
    class ObservedRecognizer(base):
        def clear_preprocess_records(self):
            self._preprocess_records = []

        def take_preprocess_record(self):
            records = getattr(self, '_preprocess_records', [])
            self._preprocess_records = []
            if len(records) != 1:
                raise ValueError('expected_one_actual_normalized_tensor')
            return records[0]

        def resize_norm_img(self, img, max_wh_ratio):
            channel, image_height, _ = self.rec_image_shape
            if channel != 3 or img.ndim != 3 or img.shape[2] != channel:
                raise ValueError('invalid_recognizer_channels')
            height, width = img.shape[:2]
            canvas, resized_width, use_area = resize_dimensions(width, height, max_wh_ratio, image_height)
            interpolation = cv2.INTER_AREA if use_area else cv2.INTER_LINEAR
            resized = cv2.resize(img, (resized_width, image_height), interpolation=interpolation)
            normalized = resized.astype('float32')
            normalized = normalized.transpose((2, 0, 1)) / 255
            normalized -= 0.5
            normalized /= 0.5
            returned = np.zeros((channel, image_height, canvas), dtype=np.float32)
            returned[:, :, 0:resized_width] = normalized
            if returned.shape != (3, 48, canvas) or returned.dtype != np.dtype('float32') or not returned.flags.c_contiguous:
                raise ValueError('invalid_returned_normalized_tensor')
            records = getattr(self, '_preprocess_records', None)
            if records is None or len(records) >= 16:
                raise ValueError('preprocess_record_lifecycle')
            records.append({'source_size': [width, height], 'resized_size': [resized_width, image_height],
                            'right_zero_padding_columns': canvas - resized_width,
                            'interpolation': 'AREA' if use_area else 'LINEAR',
                            'returned_shape': list(returned.shape), 'dtype': str(returned.dtype),
                            'c_order_sha256': hashlib.sha256(returned.tobytes(order='C')).hexdigest()})
            return returned
    return ObservedRecognizer
