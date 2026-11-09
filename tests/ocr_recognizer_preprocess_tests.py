"""Stdlib branch tests; run_real_fixture is invoked only inside a bounded job."""
from pathlib import Path
import hashlib
import sys
import unittest
ROOT = Path(__file__).resolve().parents[1]
if not any(Path(entry).resolve() == (ROOT / 'tools').resolve() for entry in sys.path):
    sys.path.insert(0, str(ROOT / 'tools'))
import ocr_recognizer_preprocess as preprocess


class DimensionTests(unittest.TestCase):
    def test_actual_dsize_not_canvas_selects_area(self):
        canvas, resized, area = preprocess.resize_dimensions(100, 100, 320 / 48)
        self.assertEqual((canvas, resized, area), (320, 48, True))

    def test_up_identity_and_mixed_use_linear(self):
        self.assertFalse(preprocess.resize_dimensions(100, 20, 320 / 48)[2])
        self.assertFalse(preprocess.resize_dimensions(80, 48, 320 / 48)[2])
        self.assertFalse(preprocess.resize_dimensions(400, 24, 320 / 48)[2])

    def test_one_axis_down_without_upsampling_uses_area(self):
        self.assertTrue(preprocess.resize_dimensions(400, 48, 320 / 48)[2])

    def test_pinned_fractional_width_floor_ceil(self):
        self.assertEqual(preprocess.resize_dimensions(464, 49, 464 / 49), (454, 454, True))
        self.assertEqual(preprocess.resize_dimensions(460, 45, 460 / 45), (490, 490, False))

    def test_invalid_dimensions(self):
        for args in ((0, 5, 7), (5, 0, 7), (5, 5, 0), (5, 5, 100), (5, 5, 7, 47)):
            with self.assertRaises(ValueError):
                preprocess.resize_dimensions(*args)


def run_real_fixture(np, cv2):
    class Base:
        rec_image_shape = [3, 48, 320]
    observed_type = preprocess.make_recognizer_type(Base, np, cv2)
    recognizer = observed_type()
    vectors = [(460,45),(464,49),(100,100),(80,48),(100,20),(400,24)]
    results = []
    for width, height in vectors:
        gray = (np.arange(width * height, dtype=np.uint32) % 251).astype(np.uint8).reshape(height,width)
        image = cv2.cvtColor(gray, cv2.COLOR_GRAY2BGR)
        ratio = max(320 / 48, width / float(height))
        recognizer.clear_preprocess_records()
        returned = recognizer.resize_norm_img(image, ratio)
        record = recognizer.take_preprocess_record()
        canvas, resized_width, area = preprocess.resize_dimensions(width,height,ratio)
        interpolation = cv2.INTER_AREA if area else cv2.INTER_LINEAR
        reference = cv2.resize(image, (resized_width,48), interpolation=interpolation).astype('float32')
        reference = reference.transpose((2,0,1)) / 255
        reference -= 0.5
        reference /= 0.5
        padded = np.zeros((3,48,canvas),dtype=np.float32)
        padded[:,:,0:resized_width] = reference
        assert np.array_equal(returned,padded)
        assert record['c_order_sha256'] == hashlib.sha256(returned.tobytes(order='C')).hexdigest()
        assert record['returned_shape'] == list(returned.shape) and record['dtype'] == 'float32'
        assert record['source_size'] == [width,height] and record['resized_size'] == [resized_width,48]
        assert record['interpolation'] == ('AREA' if area else 'LINEAR')
        singleton = np.concatenate([returned[np.newaxis,:]]).astype(np.float32)
        assert singleton.shape == (1,3,48,canvas)
        assert singleton.tobytes(order='C') == returned.tobytes(order='C')
        if not area:
            unchanged = cv2.resize(image,(resized_width,48)).astype('float32').transpose((2,0,1)) / 255
            unchanged -= 0.5
            unchanged /= 0.5
            original = np.zeros((3,48,canvas),dtype=np.float32)
            original[:,:,0:resized_width] = unchanged
            assert np.array_equal(returned,original)
        assert all(not isinstance(value,np.ndarray) for value in record.values())
        results.append({'source_size':[width,height],'interpolation':record['interpolation'],'shape':list(returned.shape),'singleton_bytes_equal':True,'actual_hash_verified':True})
    recognizer.clear_preprocess_records()
    try:
        recognizer.take_preprocess_record()
    except ValueError:
        pass
    else:
        raise AssertionError('empty_record_accepted')
    image = np.zeros((20,100,3),dtype=np.uint8)
    recognizer.clear_preprocess_records()
    recognizer.resize_norm_img(image,320/48)
    recognizer.resize_norm_img(image,320/48)
    try:
        recognizer.take_preprocess_record()
    except ValueError:
        pass
    else:
        raise AssertionError('multiple_records_accepted')
    recognizer.clear_preprocess_records()
    assert recognizer._preprocess_records == []
    return {'status':'ok','real_array_vectors':len(results),'results':results,'call_lifecycle_checks_pass':True,'inherited_singleton_concat_astype_byte_equivalence':True,'model_ocr_calls':0}


if __name__ == '__main__':
    unittest.main()
