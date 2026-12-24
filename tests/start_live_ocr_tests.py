"""Offline launcher tests for tools/start-live-ocr.ps1.

No window, no capture, no network and no real key: every case runs the
launcher with -ValidateOnly or -PrintArguments only. DeepL cases use a
synthetic config in a temporary directory whose python_executable is the
test interpreter itself; importing deepl_translation_worker performs no
network call on this path. The private build/translation-context config
and the real credential are never read here.
"""
import json
import re
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

REPO = Path(__file__).resolve().parents[1]
SCRIPT = REPO / 'tools' / 'start-live-ocr.ps1'
VIEWER = REPO / 'build' / 'release' / 'regions_debug.exe'
TESSERACT = REPO / 'build' / 'ocr-dependencies' / 'tesseract-5.5.3' / 'tesseract.exe'
TESSDATA = REPO / 'build' / 'ocr-dependencies' / 'tesseract-5.5.3' / 'tessdata' / 'eng.traineddata'
POWERSHELL = shutil.which('powershell')

sys.path.insert(0, str(REPO / 'tools'))
import deepl_translation_worker as worker  # noqa: E402

OCR_PASS_LINE = 'Live OCR prerequisites: PASS (tesseract). No process launched or game captured.'
OCR_PASS_LOCAL_LINE = 'Live OCR prerequisites: PASS (local). No process launched or game captured.'
DEEPL_PASS_LINE = 'DeepL translation prerequisites: PASS. No window opened, capture started or API called.'
IDENTITY_PATTERN = (r'^translation_provider=deepl context=(?P<context>on|off) '
                    r'fingerprint_prefix=(?P<prefix>[0-9a-f]{8}) offline_query=passed quality=unverified$')


def run_launcher(*arguments, timeout=90):
    """Run the launcher offline; validation switches only, never a launch."""
    command = [POWERSHELL, '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', str(SCRIPT)]
    command += [str(argument) for argument in arguments]
    return subprocess.run(command, capture_output=True, text=True, timeout=timeout, cwd=str(REPO))


def synthetic_config(directory, context='on', **overrides):
    """A real-shaped synthetic config; python_executable is this interpreter."""
    config = {
        'schema_version': 1,
        'python_executable': sys.executable,
        'provider_kind': 'deepl',
        'endpoint': worker.FREE_ENDPOINT,
        'model_type': 'quality_optimized',
        'key_file': str(worker.KEY_FILE),
        'developer_trial_confirmed': True,
        'transport': 'persistent',
        'context': context,
    }
    config.update(overrides)
    path = Path(directory) / 'deepl-synthetic.json'
    path.write_text(json.dumps(config), encoding='utf-8')
    return path, config


def expected_fingerprint(path):
    """The offline fingerprint computed by the real worker logic in-process."""
    return worker.fingerprint(worker.load_config(str(path)))


def quoted(path):
    return '"' + str(path) + '"'


def engine_arguments(plan):
    return plan['engine_arguments']


@unittest.skipIf(POWERSHELL is None, 'powershell is not available')
@unittest.skipIf(not (VIEWER.is_file() and TESSERACT.is_file() and TESSDATA.is_file()),
                 'the pinned release viewer or Tesseract runtime is not built/unpacked')
class OcrOnlyValidationTests(unittest.TestCase):
    """OCR-only validation must behave exactly as before the translation option."""

    def test_default_validate_only_output_is_unchanged(self):
        result = run_launcher('-ValidateOnly')
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.strip(), OCR_PASS_LINE)
        self.assertEqual(result.stderr, '')

    def test_explicit_none_matches_the_default(self):
        result = run_launcher('-ValidateOnly', '-TranslationEngine', 'none')
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.strip(), OCR_PASS_LINE)
        self.assertEqual(result.stderr, '')

    def test_local_engine_validate_only_output_is_unchanged(self):
        result = run_launcher('-ValidateOnly', '-OcrEngine', 'local')
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.strip(), OCR_PASS_LOCAL_LINE)

    def test_nothing_is_launched_by_validation(self):
        for extra in ([], ['-TranslationEngine', 'none']):
            with self.subTest(extra=extra):
                result = run_launcher('-ValidateOnly', *extra)
                self.assertNotIn('Live OCR viewer requested', result.stdout)
                self.assertNotIn('regions_debug', result.stdout)


@unittest.skipIf(POWERSHELL is None, 'powershell is not available')
@unittest.skipIf(not (VIEWER.is_file() and TESSERACT.is_file() and TESSDATA.is_file()),
                 'the pinned release viewer or Tesseract runtime is not built/unpacked')
class SimulatedValidationTests(unittest.TestCase):
    def test_live_selects_the_fast_worker_and_translation(self):
        result = run_launcher('-Live', '-TranslationEngine', 'simulated', '-PrintArguments')
        self.assertEqual(result.returncode, 0, result.stderr)
        plan = json.loads(result.stdout)
        self.assertEqual(plan['ocr_engine'], 'fast')
        arguments = engine_arguments(plan)
        self.assertIn('--live', arguments)
        self.assertIn(quoted(REPO / 'tools' / 'ocr_fast_worker.py'), arguments)

    def test_live_requires_translation(self):
        result = run_launcher('-Live', '-TranslationEngine', 'none', '-ValidateOnly')
        self.assertNotEqual(result.returncode, 0)

    def test_simulated_validate_only_reports_synthetic_provider(self):
        result = run_launcher('-ValidateOnly', '-TranslationEngine', 'simulated')
        self.assertEqual(result.returncode, 0, result.stderr)
        lines = result.stdout.strip().splitlines()
        self.assertEqual(lines[0], OCR_PASS_LINE)
        self.assertEqual(lines[1], 'Simulated translation selected: scripted fake replies only, '
                                   'never real quality. No window opened or API called.')
        self.assertEqual(len(lines), 2)


@unittest.skipIf(POWERSHELL is None, 'powershell is not available')
class DeeplWrongConfigurationTests(unittest.TestCase):
    """Each broken setting fails fast with the specific offending item named.

    These run before the viewer/dependency existence loop, so they do not
    require any built artifact.
    """

    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.directory = Path(self.temporary.name)

    def assert_launcher_failure(self, *arguments, message, stderr=True):
        result = run_launcher('-ValidateOnly', *arguments)
        self.assertNotEqual(result.returncode, 0, 'validation unexpectedly passed')
        stream = result.stderr if stderr else result.stdout
        self.assertIn(message, stream)
        self.assertNotIn('Live OCR viewer requested', result.stdout + stream)
        self.assertNotIn('PASS', result.stdout)
        return result

    def test_deepl_config_requires_deepl_engine(self):
        self.assert_launcher_failure('-DeeplConfig', self.directory / 'deepl.json',
                                     message='DeeplConfig requires TranslationEngine deepl')

    def test_measurement_requires_translation_engine(self):
        self.assert_launcher_failure('-MeasureTranslation',
                                     message='MeasureTranslation requires a translation engine')

    def test_missing_config_file(self):
        missing = self.directory / 'absent-deepl.json'
        self.assert_launcher_failure('-TranslationEngine', 'deepl', '-DeeplConfig', missing,
                                     message=f'DeepL configuration is missing: {missing}')

    def test_invalid_json(self):
        path = self.directory / 'deepl-broken.json'
        path.write_text('not json {{{', encoding='utf-8')
        self.assert_launcher_failure('-TranslationEngine', 'deepl', '-DeeplConfig', path,
                                     message=f'DeepL configuration is not valid JSON: {path}')

    def test_missing_python_executable_field(self):
        path = self.directory / 'deepl-no-python.json'
        path.write_text(json.dumps({'schema_version': 1, 'provider_kind': 'deepl'}),
                        encoding='utf-8')
        self.assert_launcher_failure('-TranslationEngine', 'deepl', '-DeeplConfig', path,
                                     message="DeepL configuration is missing the 'python_executable' field")

    def test_relative_python_path(self):
        path, _ = synthetic_config(self.directory, python_executable='python.exe')
        self.assert_launcher_failure('-TranslationEngine', 'deepl', '-DeeplConfig', path,
                                     message="must be an absolute local path; the configuration has 'python.exe'")

    def test_absent_python_executable(self):
        absent = self.directory / 'no-such-python.exe'
        path, _ = synthetic_config(self.directory, python_executable=str(absent))
        self.assert_launcher_failure('-TranslationEngine', 'deepl', '-DeeplConfig', path,
                                     message=f'DeepL python_executable does not exist: {absent}')

    def test_bad_context_value(self):
        path, _ = synthetic_config(self.directory, context='maybe')
        self.assert_launcher_failure('-TranslationEngine', 'deepl', '-DeeplConfig', path,
                                     message="DeepL context must be 'on' or 'off'; "
                                             "the configuration has 'maybe'")

    def test_fingerprint_query_failure_names_worker_reason(self):
        # A config that passes launcher shape checks but is rejected by the
        # worker's own load_config: the offline query must fail clearly and
        # surface only the allowlisted worker reason.
        path, _ = synthetic_config(self.directory, developer_trial_confirmed=False)
        result = self.assert_launcher_failure('-TranslationEngine', 'deepl', '-DeeplConfig', path,
                                              message='The offline DeepL fingerprint query failed')
        self.assertIn('developer_trial_required', result.stderr)
        self.assertIn('endpoint, model_type, key_file and developer_trial_confirmed', result.stderr)


@unittest.skipIf(POWERSHELL is None, 'powershell is not available')
@unittest.skipIf(not (VIEWER.is_file() and TESSERACT.is_file() and TESSDATA.is_file()),
                 'the pinned release viewer or Tesseract runtime is not built/unpacked')
class DeeplValidationTests(unittest.TestCase):
    """A synthetic real-shaped config passes the full offline validation."""

    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.directory = Path(self.temporary.name)

    def validate_with_synthetic_config(self, context):
        path, _ = synthetic_config(self.directory, context=context)
        result = run_launcher('-ValidateOnly', '-TranslationEngine', 'deepl', '-DeeplConfig', path)
        self.assertEqual(result.returncode, 0, result.stderr)
        lines = result.stdout.strip().splitlines()
        self.assertEqual(lines[0], OCR_PASS_LINE)
        self.assertEqual(lines[1], DEEPL_PASS_LINE)
        match = re.match(IDENTITY_PATTERN, lines[2])
        self.assertIsNotNone(match, lines[2] if lines else 'missing identity line')
        self.assertEqual(match.group('context'), context)
        self.assertEqual(match.group('prefix'), expected_fingerprint(path)[:8])
        self.assertEqual(len(lines), 3)
        return result

    def test_synthetic_config_context_on_passes(self):
        self.validate_with_synthetic_config('on')

    def test_synthetic_config_context_off_passes(self):
        self.validate_with_synthetic_config('off')

    def test_identity_line_never_contains_key_material(self):
        path, _ = synthetic_config(self.directory)
        result = self.validate_with_synthetic_config('on')
        self.assertNotIn('credentials', result.stdout)
        self.assertNotIn('deepl-api-key', result.stdout)


@unittest.skipIf(POWERSHELL is None, 'powershell is not available')
@unittest.skipIf(not (VIEWER.is_file() and TESSERACT.is_file() and TESSDATA.is_file()),
                 'the pinned release viewer or Tesseract runtime is not built/unpacked')
class ArgumentMappingTests(unittest.TestCase):
    """-PrintArguments exposes the exact regions_debug engine argument plan."""

    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.directory = Path(self.temporary.name)

    def plan(self, *arguments):
        result = run_launcher('-PrintArguments', *arguments)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertNotIn('Live OCR viewer requested', result.stdout)
        return json.loads(result.stdout)

    def test_deepl_argument_mapping(self):
        path, _ = synthetic_config(self.directory, context='on')
        plan = self.plan('-TranslationEngine', 'deepl', '-DeeplConfig', path)
        self.assertEqual(plan['translation_engine'], 'deepl')
        self.assertEqual(plan['translation_context'], 'on')
        self.assertEqual(plan['translation_fingerprint_prefix'], expected_fingerprint(path)[:8])
        arguments = engine_arguments(plan)
        expected_deepl = ['--deepl-python', quoted(sys.executable),
                         '--deepl-bootstrap', quoted(REPO / 'tools' / 'deepl_translation_worker.py'),
                         '--deepl-config', quoted(path),
                         '--deepl-fingerprint', expected_fingerprint(path),
                         '--deepl-context', 'on']
        expected_full = ['--ocr-subtitle-mode',
                         '--ocr-executable', quoted(TESSERACT),
                         '--ocr-tessdata', quoted(TESSDATA.parent)] + expected_deepl
        self.assertEqual(arguments, expected_full)
        self.assertNotIn('--pid', arguments)
        for item in arguments:
            self.assertNotIn('credentials', item)
            self.assertNotIn('deepl-api-key', item)

    def test_deepl_argument_mapping_context_off(self):
        path, _ = synthetic_config(self.directory, context='off')
        plan = self.plan('-TranslationEngine', 'deepl', '-DeeplConfig', path)
        arguments = engine_arguments(plan)
        self.assertEqual(plan['translation_context'], 'off')
        self.assertIn('--deepl-context', arguments)
        self.assertEqual(arguments[arguments.index('--deepl-context') + 1], 'off')
        self.assertEqual(arguments[arguments.index('--deepl-fingerprint') + 1],
                         expected_fingerprint(path))

    def test_simulated_argument_mapping(self):
        plan = self.plan('-TranslationEngine', 'simulated')
        arguments = engine_arguments(plan)
        self.assertEqual([item for item in arguments if item.startswith('--deepl')],
                         ['--deepl-simulated'])
        self.assertNotIn('translation_context', plan)

    def test_measurement_argument_is_explicit(self):
        default = self.plan('-TranslationEngine', 'simulated')
        measured = self.plan('-TranslationEngine', 'simulated', '-MeasureTranslation')
        self.assertEqual(engine_arguments(measured), engine_arguments(default) + ['--measure-translation'])

    def test_ocr_only_argument_plan_is_unchanged(self):
        plan = self.plan()
        self.assertEqual(plan['translation_engine'], 'none')
        self.assertEqual(engine_arguments(plan),
                         ['--ocr-subtitle-mode',
                          '--ocr-executable', quoted(TESSERACT),
                          '--ocr-tessdata', quoted(TESSDATA.parent)])
        deepl_arguments = [item for item in engine_arguments(plan) if item.startswith('--deepl')]
        self.assertEqual(deepl_arguments, [])


if __name__ == '__main__':
    unittest.main()
