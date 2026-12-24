cmake_minimum_required(VERSION 3.25)
project(game_translation_companion VERSION 0.2.0 LANGUAGES CXX)
set(CMAKE_CXX_EXTENSIONS OFF)
include(CTest)
find_package(Threads REQUIRED)

function(companion_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

add_library(companion_core
    src/core/frame.cpp
    src/core/session_id.cpp
    src/core/regions.cpp
    src/core/region_pipeline.cpp
    src/core/ocr_scheduler.cpp
    src/core/translation_scheduler.cpp
    src/core/live_text.cpp
    src/core/line_store.cpp
    src/core/subtitle_preparation.cpp
    src/core/subtitle_presentation.cpp
    src/adapters/mock/mock_frame_source.cpp)
target_include_directories(companion_core PUBLIC include)
target_link_libraries(companion_core PUBLIC Threads::Threads)
target_compile_features(companion_core PUBLIC cxx_std_20)
companion_warnings(companion_core)
add_executable(debug_cli apps/debug_cli/main.cpp)
target_link_libraries(debug_cli PRIVATE companion_core)
companion_warnings(debug_cli)
if(BUILD_TESTING)
    add_executable(core_tests tests/core_tests.cpp)
    target_link_libraries(core_tests PRIVATE companion_core)
    companion_warnings(core_tests)
    add_test(NAME core_tests COMMAND core_tests)
    add_executable(live_text_tests tests/live_text_tests.cpp)
    target_link_libraries(live_text_tests PRIVATE companion_core)
    companion_warnings(live_text_tests)
    add_test(NAME live_text_tests COMMAND live_text_tests)
    add_executable(line_store_tests tests/line_store_tests.cpp)
    target_link_libraries(line_store_tests PRIVATE companion_core)
    companion_warnings(line_store_tests)
    add_test(NAME line_store_tests COMMAND line_store_tests)
    add_test(NAME debug_cli_smoke COMMAND debug_cli)
    add_executable(region_pipeline_tests tests/region_pipeline_tests.cpp)
    target_link_libraries(region_pipeline_tests PRIVATE companion_core)
    companion_warnings(region_pipeline_tests)
    add_test(NAME region_pipeline_tests COMMAND region_pipeline_tests)
    add_executable(ocr_scheduler_tests tests/ocr_scheduler_tests.cpp)
    target_link_libraries(ocr_scheduler_tests PRIVATE companion_core)
    companion_warnings(ocr_scheduler_tests)
    add_test(NAME ocr_scheduler_tests COMMAND ocr_scheduler_tests)
    set_tests_properties(ocr_scheduler_tests PROPERTIES TIMEOUT 120)
    add_executable(subtitle_presentation_tests tests/subtitle_presentation_tests.cpp)
    target_link_libraries(subtitle_presentation_tests PRIVATE companion_core)
    companion_warnings(subtitle_presentation_tests)
    add_test(NAME subtitle_presentation_tests COMMAND subtitle_presentation_tests)
endif()

option(COMPANION_BUILD_WINDOWS_OCR "Build optional Windows Tesseract CLI adapter (no engine included)" OFF)
if(WIN32 AND COMPANION_BUILD_WINDOWS_OCR)
    add_library(companion_windows_ocr src/adapters/windows/tesseract_cli_provider.cpp
        src/adapters/windows/local_ocr_provider.cpp)
    target_link_libraries(companion_windows_ocr PUBLIC companion_core PRIVATE bcrypt)
    target_compile_definitions(companion_windows_ocr PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    companion_warnings(companion_windows_ocr)
    add_executable(local_ocr_fixture_cli apps/ocr_fixture_cli/local_main.cpp)
    target_link_libraries(local_ocr_fixture_cli PRIVATE companion_windows_ocr shell32)
    companion_warnings(local_ocr_fixture_cli)
    add_executable(ocr_fixture_cli apps/ocr_fixture_cli/main.cpp)
    target_link_libraries(ocr_fixture_cli PRIVATE companion_windows_ocr gdi32 shell32)
    target_compile_definitions(ocr_fixture_cli PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    companion_warnings(ocr_fixture_cli)
    if(BUILD_TESTING)
        # Real-engine fixtures require explicit --run and local dependency paths;
        # ordinary CTest only exercises help/parser rejection, without an engine.
        add_test(NAME local_ocr_fixture_cli_help COMMAND local_ocr_fixture_cli --help)
        add_test(NAME local_ocr_fixture_requires_run COMMAND ${CMAKE_COMMAND}
            "-DCLI=$<TARGET_FILE:local_ocr_fixture_cli>" "-DEXPECTED=explicit_run_and_four_paths_required"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/expect_cli_failure.cmake")
        add_test(NAME local_ocr_fixture_measure_requires_paths COMMAND ${CMAKE_COMMAND}
            "-DCLI=$<TARGET_FILE:local_ocr_fixture_cli>" "-DCLI_ARGS=--measure"
            "-DEXPECTED=explicit_measure_and_five_arguments_required"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/expect_cli_failure.cmake")
        add_test(NAME local_ocr_fixture_measure_rejects_repeats COMMAND ${CMAKE_COMMAND}
            "-DCLI=$<TARGET_FILE:local_ocr_fixture_cli>"
            "-DCLI_ARGS=--measure;C:/python.exe;C:/boot.py;C:/cfg.json;C:/corpus.tsv;9"
            "-DEXPECTED=measure_repeats_must_be_1_to_6"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/expect_cli_failure.cmake")
        add_test(NAME ocr_fixture_cli_help COMMAND ocr_fixture_cli --help)
        add_test(NAME ocr_fixture_cli_requires_flags COMMAND ${CMAKE_COMMAND}
            "-DCLI=$<TARGET_FILE:ocr_fixture_cli>"
            "-DEXPECTED=Explicit --run, --executable and --tessdata are required"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/expect_cli_failure.cmake")
        add_test(NAME ocr_fixture_cli_requires_run COMMAND ${CMAKE_COMMAND}
            "-DCLI=$<TARGET_FILE:ocr_fixture_cli>"
            "-DCLI_ARGS=--executable;C:/missing.exe;--tessdata;C:/missing"
            "-DEXPECTED=Explicit --run, --executable and --tessdata are required"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/expect_cli_failure.cmake")
        add_test(NAME ocr_fixture_cli_rejects_relative_paths COMMAND ${CMAKE_COMMAND}
            "-DCLI=$<TARGET_FILE:ocr_fixture_cli>"
            "-DCLI_ARGS=--run;--executable;relative.exe;--tessdata;relative"
            "-DEXPECTED=Executable and tessdata paths must be absolute local paths"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/expect_cli_failure.cmake")
        add_executable(local_ocr_fake_child tests/local_ocr_fake_child.cpp)
        target_link_libraries(local_ocr_fake_child PRIVATE shell32)
        target_compile_features(local_ocr_fake_child PRIVATE cxx_std_20)
        companion_warnings(local_ocr_fake_child)
        add_executable(local_ocr_provider_tests tests/local_ocr_provider_tests.cpp)
        target_link_libraries(local_ocr_provider_tests PRIVATE companion_windows_ocr)
        companion_warnings(local_ocr_provider_tests)
        add_test(NAME local_ocr_provider_tests COMMAND local_ocr_provider_tests $<TARGET_FILE:local_ocr_fake_child>)
        set_tests_properties(local_ocr_provider_tests PROPERTIES TIMEOUT 45)
        add_executable(ocr_fake_child tests/ocr_fake_child.cpp)
        target_link_libraries(ocr_fake_child PRIVATE shell32)
        target_compile_features(ocr_fake_child PRIVATE cxx_std_20)
        target_compile_definitions(ocr_fake_child PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
        companion_warnings(ocr_fake_child)
        add_executable(tesseract_cli_provider_tests tests/tesseract_cli_provider_tests.cpp)
        target_link_libraries(tesseract_cli_provider_tests PRIVATE companion_windows_ocr)
        target_compile_definitions(tesseract_cli_provider_tests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
        companion_warnings(tesseract_cli_provider_tests)
        add_dependencies(tesseract_cli_provider_tests ocr_fake_child)
        add_test(NAME tesseract_cli_provider_tests COMMAND tesseract_cli_provider_tests $<TARGET_FILE:ocr_fake_child>)
        set_tests_properties(tesseract_cli_provider_tests PROPERTIES TIMEOUT 120)
    endif()
endif()

option(COMPANION_BUILD_WINDOWS_TRANSLATION "Build optional Windows DeepL warm-worker bridge" ${WIN32})
if(WIN32 AND COMPANION_BUILD_WINDOWS_TRANSLATION)
    add_library(companion_windows_translation src/adapters/windows/deepl_worker_provider.cpp)
    target_link_libraries(companion_windows_translation PUBLIC companion_core PRIVATE bcrypt)
    target_compile_definitions(companion_windows_translation PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    companion_warnings(companion_windows_translation)
    if(BUILD_TESTING)
        # Fake-worker tests are explicit offline fixtures; ordinary CTest never
        # loads a credential, spawns the real worker or calls the network.
        add_executable(deepl_worker_fake_child tests/deepl_worker_fake_child.cpp)
        target_link_libraries(deepl_worker_fake_child PRIVATE shell32 bcrypt)
        target_compile_features(deepl_worker_fake_child PRIVATE cxx_std_20)
        target_compile_definitions(deepl_worker_fake_child PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
        companion_warnings(deepl_worker_fake_child)
        add_executable(deepl_worker_provider_tests tests/deepl_worker_provider_tests.cpp)
        target_link_libraries(deepl_worker_provider_tests PRIVATE companion_windows_translation)
        target_compile_definitions(deepl_worker_provider_tests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
        companion_warnings(deepl_worker_provider_tests)
        add_test(NAME deepl_worker_provider_tests COMMAND deepl_worker_provider_tests $<TARGET_FILE:deepl_worker_fake_child>)
        set_tests_properties(deepl_worker_provider_tests PROPERTIES TIMEOUT 120)
    endif()
endif()
option(COMPANION_BUILD_WINDOWS_CAPTURE "Build Windows Graphics Capture spike" ${WIN32})
option(COMPANION_BUILD_VIDEO_VALIDATION "Build explicit local-video validation tool (installed libVLC required at runtime)" OFF)
if(WIN32 AND COMPANION_BUILD_VIDEO_VALIDATION AND COMPANION_BUILD_WINDOWS_OCR)
    enable_language(C)
    add_executable(video_validation tools/video_validation/main.cpp tools/video_validation/vlc_bridge.c)
    set_target_properties(video_validation PROPERTIES C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    target_link_libraries(video_validation PRIVATE companion_windows_ocr shell32)
    target_compile_definitions(video_validation PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    companion_warnings(video_validation)
    add_executable(video_review_export apps/video_review_export/main.cpp tools/video_validation/vlc_bridge.c)
    set_target_properties(video_review_export PROPERTIES C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    target_include_directories(video_review_export PRIVATE tools/video_validation)
    target_link_libraries(video_review_export PRIVATE companion_windows_ocr shell32 bcrypt)
    target_compile_definitions(video_review_export PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    companion_warnings(video_review_export)
    if(BUILD_TESTING)
        add_executable(video_review_json_tests tests/video_review_json_tests.cpp)
        target_include_directories(video_review_json_tests PRIVATE apps/video_review_export)
        target_compile_features(video_review_json_tests PRIVATE cxx_std_20)
        companion_warnings(video_review_json_tests)
        add_test(NAME video_review_json_tests COMMAND video_review_json_tests)
        add_test(NAME video_review_failure_and_no_overwrite COMMAND ${CMAKE_COMMAND}
            "-DCLI=$<TARGET_FILE:video_review_export>"
            "-DREPO=${CMAKE_CURRENT_SOURCE_DIR}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/video_review_failure_test.cmake")
        find_package(Python3 COMPONENTS Interpreter QUIET)
        if(Python3_Interpreter_FOUND)
            add_test(NAME translation_review_tests COMMAND ${Python3_EXECUTABLE}
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/translation_review_tests.py")
            set_tests_properties(translation_review_tests PROPERTIES TIMEOUT 30)
            add_test(NAME local_translation_provider_tests COMMAND ${Python3_EXECUTABLE}
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/local_translation_provider_tests.py")
            set_tests_properties(local_translation_provider_tests PROPERTIES TIMEOUT 30)
            add_test(NAME context_translation_tests COMMAND ${Python3_EXECUTABLE}
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/context_translation_tests.py")
            set_tests_properties(context_translation_tests PROPERTIES TIMEOUT 30)
            add_test(NAME deepl_translation_tests COMMAND ${Python3_EXECUTABLE}
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/deepl_translation_tests.py")
            set_tests_properties(deepl_translation_tests PROPERTIES TIMEOUT 30)
            if(WIN32)
                add_test(NAME deepl_persistent_tests COMMAND ${Python3_EXECUTABLE}
                    "${CMAKE_CURRENT_SOURCE_DIR}/tests/deepl_persistent_tests.py")
                set_tests_properties(deepl_persistent_tests PROPERTIES TIMEOUT 30)
                add_test(NAME ocr_adaptive_probe_tests COMMAND ${Python3_EXECUTABLE}
                    "${CMAKE_CURRENT_SOURCE_DIR}/tests/ocr_adaptive_probe_tests.py")
                set_tests_properties(ocr_adaptive_probe_tests PROPERTIES TIMEOUT 30)
                add_test(NAME ocr_full_region_probe_tests COMMAND ${Python3_EXECUTABLE}
                    "${CMAKE_CURRENT_SOURCE_DIR}/tests/ocr_full_region_probe_tests.py")
                set_tests_properties(ocr_full_region_probe_tests PROPERTIES TIMEOUT 30)
                add_test(NAME ocr_local_candidate_backend_tests COMMAND ${Python3_EXECUTABLE}
                    "${CMAKE_CURRENT_SOURCE_DIR}/tests/ocr_local_candidate_backend_tests.py")
                set_tests_properties(ocr_local_candidate_backend_tests PROPERTIES TIMEOUT 30)
                add_test(NAME ocr_warm_candidate_backend_tests COMMAND ${Python3_EXECUTABLE}
                    "${CMAKE_CURRENT_SOURCE_DIR}/tests/ocr_warm_candidate_backend_tests.py")
                set_tests_properties(ocr_warm_candidate_backend_tests PROPERTIES TIMEOUT 30)
                add_test(NAME ocr_stream_candidate_backend_tests COMMAND ${Python3_EXECUTABLE}
                    "${CMAKE_CURRENT_SOURCE_DIR}/tests/ocr_stream_candidate_backend_tests.py")
                set_tests_properties(ocr_stream_candidate_backend_tests PROPERTIES TIMEOUT 30)
                add_test(NAME ocr_report_backend_tests COMMAND ${Python3_EXECUTABLE}
                    "${CMAKE_CURRENT_SOURCE_DIR}/tests/ocr_report_backend_tests.py")
                set_tests_properties(ocr_report_backend_tests PROPERTIES TIMEOUT 30)
                add_test(NAME video_report_tests COMMAND ${Python3_EXECUTABLE}
                    "${CMAKE_CURRENT_SOURCE_DIR}/tests/video_report_tests.py")
                set_tests_properties(video_report_tests PROPERTIES TIMEOUT 30)
                add_test(NAME replay_timing_report_tests COMMAND ${Python3_EXECUTABLE}
                    "${CMAKE_CURRENT_SOURCE_DIR}/tests/replay_timing_report_tests.py")
                set_tests_properties(replay_timing_report_tests PROPERTIES TIMEOUT 30)
                add_test(NAME ocr_fidelity_audit_tests COMMAND ${Python3_EXECUTABLE}
                    "${CMAKE_CURRENT_SOURCE_DIR}/tests/ocr_fidelity_audit_tests.py")
                set_tests_properties(ocr_fidelity_audit_tests PROPERTIES TIMEOUT 30)
                add_test(NAME ocr_local_profile_tests COMMAND ${Python3_EXECUTABLE}
                    "${CMAKE_CURRENT_SOURCE_DIR}/tests/ocr_local_profile_tests.py")
                set_tests_properties(ocr_local_profile_tests PROPERTIES TIMEOUT 30)
                add_test(NAME app_setup_tests COMMAND ${Python3_EXECUTABLE}
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/app_setup_tests.py")
        set_tests_properties(app_setup_tests PROPERTIES TIMEOUT 30)
        add_test(NAME ocr_fast_worker_tests COMMAND ${Python3_EXECUTABLE}
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/ocr_fast_worker_tests.py")
        set_tests_properties(ocr_fast_worker_tests PROPERTIES TIMEOUT 30)
        add_test(NAME start_live_ocr_tests COMMAND ${Python3_EXECUTABLE}
                    "${CMAKE_CURRENT_SOURCE_DIR}/tests/start_live_ocr_tests.py")
                set_tests_properties(start_live_ocr_tests PROPERTIES TIMEOUT 180)
            endif()
        endif()
        add_test(NAME video_review_export_help COMMAND video_review_export --help)
        function(companion_review_rejection name expected)
            add_test(NAME ${name} COMMAND ${CMAKE_COMMAND}
                "-DCLI=$<TARGET_FILE:video_review_export>"
                "-DCLI_ARGS=${ARGN}"
                "-DEXPECTED=${expected}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/expect_cli_failure.cmake")
        endfunction()
        companion_review_rejection(video_review_export_requires_explicit_arguments "explicit_run_and_all_paths_and_sampling_required")
        companion_review_rejection(video_review_export_rejects_duplicate "unknown_or_repeated_option" --run --run)
        companion_review_rejection(video_review_export_rejects_unknown "unknown_or_repeated_option" --unknown)
        set(review_paths --run --media C:/missing.mkv --vlc C:/missing.dll --output C:/missing --start 0 --interval 5 --executable C:/missing.exe --tessdata C:/missing)
        companion_review_rejection(video_review_export_rejects_count "count_must_be_integer_1_to_12" ${review_paths} --count 13 --roi 0,0,1920,1080)
        companion_review_rejection(video_review_export_rejects_fractional_count "count_must_be_integer_1_to_12" ${review_paths} --count 1.5 --roi 0,0,1920,1080)
        companion_review_rejection(video_review_export_rejects_long_segment "sampling_bounds_invalid" --run --media C:/missing --vlc C:/missing --output C:/missing --start 0 --interval 60 --count 3 --roi 0,0,1,1 --executable C:/missing --tessdata C:/missing)
        companion_review_rejection(video_review_export_rejects_roi "roi_must_fit_1920x1080" ${review_paths} --count 1 --roi 1900,1000,200,200)
        companion_review_rejection(video_review_export_rejects_nan "invalid_numeric_argument" --run --media C:/missing --vlc C:/missing --output C:/missing --start nan --interval 1 --count 1 --roi 0,0,1,1 --executable C:/missing --tessdata C:/missing)
        companion_review_rejection(video_review_export_rejects_profile "invalid_profile" ${review_paths} --count 1 --roi 0,0,1,1 --profile unknown)
        companion_review_rejection(video_review_export_rejects_relative "absolute_local_paths_required" --run --media relative --vlc C:/missing --output C:/missing --start 0 --interval 1 --count 1 --roi 0,0,1,1 --executable C:/missing --tessdata C:/missing)
        set(continuous_paths --run --continuous --media C:/missing --vlc C:/missing --output C:/missing --start 0 --roi 0,0,1,1 --executable C:/missing --tessdata C:/missing)
        companion_review_rejection(video_review_continuous_rejects_mixed "mixed_sampling_modes" ${continuous_paths} --seconds 30 --count 3)
        companion_review_rejection(video_review_continuous_rejects_seconds "seconds_must_be_1_to_60" ${continuous_paths} --seconds 61)
        companion_review_rejection(video_review_continuous_rejects_cadence "sample_ms_must_be_integer_500_to_5000" ${continuous_paths} --seconds 30 --sample-ms 499)
        companion_review_rejection(video_review_continuous_rejects_fractional_cadence "sample_ms_must_be_integer_500_to_5000" ${continuous_paths} --seconds 30 --sample-ms 999.5)
        companion_review_rejection(video_review_continuous_rejects_archive_overflow "continuous_observation_limit_64" ${continuous_paths} --seconds 60 --sample-ms 500)
        companion_review_rejection(video_review_continuous_rejects_profile "continuous_requires_baseline_profile" ${continuous_paths} --seconds 30 --profile glyph_mask_v3)
        add_test(NAME video_validation_help COMMAND video_validation --help)
        function(companion_video_rejection name expected)
            add_test(NAME ${name} COMMAND ${CMAKE_COMMAND}
                "-DCLI=$<TARGET_FILE:video_validation>"
                "-DCLI_ARGS=${ARGN}"
                "-DEXPECTED=${expected}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/expect_cli_failure.cmake")
        endfunction()
        companion_video_rejection(video_validation_profile_missing_value "subtitle_profile_arguments" --subtitle-profile)
        companion_video_rejection(video_validation_profile_unknown "subtitle_profile_arguments" --subtitle-profile unknown)
        companion_video_rejection(video_validation_profile_duplicate "subtitle_profile_arguments" --subtitle-profile glyph_mask_v3 --subtitle-profile glyph_mask_v3)
        companion_video_rejection(video_validation_profile_conflicts_legacy "subtitle_profile_arguments" --prepare-subtitles --subtitle-profile glyph_mask_v3)
        companion_video_rejection(video_validation_legacy_conflicts_profile "subtitle_profile_arguments" --subtitle-profile glyph_mask_v3 --prepare-subtitles)
        companion_video_rejection(video_validation_prepare_duplicate "subtitle_profile_arguments" --prepare-subtitles --prepare-subtitles)
        companion_video_rejection(video_validation_profile_requires_mode "validation_setup_or_processing_failed" --subtitle-profile glyph_mask_v3)
    endif()
endif()
if(WIN32 AND COMPANION_BUILD_WINDOWS_CAPTURE)
    enable_language(C)
    add_library(companion_windows
        src/adapters/windows/bridge.c
        src/adapters/windows/window_capture_source.cpp)
    set_target_properties(companion_windows PROPERTIES C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    target_link_libraries(companion_windows PUBLIC companion_core PRIVATE runtimeobject d3d11 dxgi windowscodecs ole32 uuid)
    target_compile_definitions(companion_windows PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    companion_warnings(companion_windows)
    add_executable(capture_cli apps/capture_cli/main.cpp)
    target_link_libraries(capture_cli PRIVATE companion_windows)
    target_compile_definitions(capture_cli PRIVATE NOMINMAX)
    companion_warnings(capture_cli)
    add_executable(regions_debug apps/regions_debug/main.cpp)
    if(COMPANION_BUILD_VIDEO_VALIDATION)
        target_sources(regions_debug PRIVATE tools/video_validation/vlc_bridge.c)
        target_include_directories(regions_debug PRIVATE tools/video_validation)
        target_compile_definitions(regions_debug PRIVATE COMPANION_REGIONS_REPLAY)
        set_target_properties(regions_debug PROPERTIES C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    endif()
    target_link_libraries(regions_debug PRIVATE companion_windows user32 gdi32 shell32 dwmapi)
    if(COMPANION_BUILD_WINDOWS_OCR)
        target_link_libraries(regions_debug PRIVATE companion_windows_ocr)
        target_compile_definitions(regions_debug PRIVATE COMPANION_REGIONS_OCR)
    endif()
    if(COMPANION_BUILD_WINDOWS_TRANSLATION)
        target_link_libraries(regions_debug PRIVATE companion_windows_translation)
        target_compile_definitions(regions_debug PRIVATE COMPANION_REGIONS_TRANSLATION)
    endif()
    target_compile_definitions(regions_debug PRIVATE NOMINMAX _WIN32_WINNT=0x0A00)
    companion_warnings(regions_debug)
    add_executable(oyun_ceviri WIN32 apps/companion_home/main.cpp)
    target_compile_features(oyun_ceviri PRIVATE cxx_std_20)
    target_compile_definitions(oyun_ceviri PRIVATE UNICODE NOMINMAX _WIN32_WINNT=0x0A00)
    target_compile_options(oyun_ceviri PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
    target_link_libraries(oyun_ceviri PRIVATE user32 gdi32 shell32 comdlg32 dwmapi)
    companion_warnings(oyun_ceviri)
    if(MINGW)
        # Started by double-click, where the compiler's DLLs are not on PATH.
        target_link_options(oyun_ceviri PRIVATE -static)
        target_link_options(regions_debug PRIVATE -static)
    endif()
    if(BUILD_TESTING)
        add_executable(windows_capture_tests tests/windows_capture_tests.cpp)
        target_link_libraries(windows_capture_tests PRIVATE companion_windows)
        companion_warnings(windows_capture_tests)
        add_executable(synthetic_capture_test tests/synthetic_capture_test.cpp)
        target_link_libraries(synthetic_capture_test PRIVATE companion_windows gdi32 user32)
        target_compile_definitions(synthetic_capture_test PRIVATE NOMINMAX)
        companion_warnings(synthetic_capture_test)
        # Deliberately not registered in CTest: requires an explicit --run and a desktop.
        add_test(NAME windows_capture_invalid_target COMMAND windows_capture_tests)
        add_test(NAME capture_cli_help COMMAND capture_cli --help)
        add_test(NAME regions_debug_help COMMAND regions_debug --help)
        function(companion_cli_rejection name expected)
            add_test(NAME ${name} COMMAND ${CMAKE_COMMAND}
                "-DCLI=$<TARGET_FILE:capture_cli>"
                "-DCLI_ARGS=${ARGN}"
                "-DEXPECTED=${expected}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/expect_cli_failure.cmake")
        endfunction()
        companion_cli_rejection(capture_cli_requires_pid "Explicit --pid is required")
        companion_cli_rejection(capture_cli_rejects_seconds "Seconds must be positive and at most 60" --pid 1 --seconds 0)
        companion_cli_rejection(capture_cli_rejects_nan "Seconds must be positive and at most 60" --pid 1 --seconds nan)
        companion_cli_rejection(capture_cli_rejects_long_run "Seconds must be positive and at most 60" --pid 1 --seconds 61)
        companion_cli_rejection(capture_cli_rejects_png_path "PNG must be directly inside captures/" --pid 1 --png outside.png)
        companion_cli_rejection(capture_cli_rejects_invalid_hwnd "Invalid HWND" --pid 1 --hwnd 0)
        function(companion_regions_rejection name expected)
            add_test(NAME ${name} COMMAND ${CMAKE_COMMAND}
                "-DCLI=$<TARGET_FILE:regions_debug>"
                "-DCLI_ARGS=${ARGN}"
                "-DEXPECTED=${expected}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/expect_cli_failure.cmake")
        endfunction()
        if(COMPANION_BUILD_WINDOWS_OCR)
        companion_regions_rejection(regions_debug_local_requires_three_paths "All three local OCR paths are required" --demo --ocr-local-config C:/missing.json)
        companion_regions_rejection(regions_debug_local_rejects_relative "OCR paths must be absolute local paths" --demo --ocr-local-python python.exe --ocr-local-bootstrap b.py --ocr-local-config c.json)
        companion_regions_rejection(regions_debug_local_rejects_mask "Local OCR cannot combine with Tesseract paths, preparation or engine tests" --demo --ocr-local-python C:/python.exe --ocr-local-bootstrap C:/b.py --ocr-local-config C:/c.json --ocr-subtitle-mode --ocr-subtitle-profile glyph_mask_v3)
        endif()
        set(regions_mode_error "Use --demo, explicit --pid [--hwnd], or --self-test --run")
        if(COMPANION_BUILD_VIDEO_VALIDATION)
            companion_regions_rejection(regions_debug_replay_rejects_mixed "Video replay cannot combine with other source modes" --demo --replay C:/missing.mkv)
            companion_regions_rejection(regions_debug_replay_requires_paths "Video replay requires an existing absolute local video and VLC library" --replay relative.mkv)
        endif()
        companion_regions_rejection(regions_debug_replay_rejects_interval "Invalid video replay interval" --replay-seconds 61)
        companion_regions_rejection(regions_debug_replay_check_requires_source "Replay check requires saved video and translation timing" --replay-check 1,2,3,4)
        companion_regions_rejection(regions_debug_replay_check_rejects_bounds "Replay check region falls outside the frame" --replay-check 1900,0,50,10)
        companion_regions_rejection(regions_debug_measure_requires_translation "Viewer timing requires both OCR and translation, or --self-test --run" --demo --measure-translation)
        companion_regions_rejection(regions_debug_live_requires_engines "Live mode requires subtitle mode, local OCR and translation" --demo --live)
        companion_regions_rejection(regions_debug_rejects_language "Language must be tr or en" --demo --language de)
        companion_regions_rejection(regions_debug_region_rejects_test "A start region requires an interactive source" --self-test --run --region 1,2,3,4)
        companion_regions_rejection(regions_debug_requires_mode "${regions_mode_error}")
        companion_regions_rejection(regions_debug_self_test_requires_run "${regions_mode_error}" --self-test)
        companion_regions_rejection(regions_debug_rejects_mixed_capture "${regions_mode_error}" --demo --pid 1)
        companion_regions_rejection(regions_debug_rejects_orphan_hwnd "${regions_mode_error}" --hwnd 1)
        companion_regions_rejection(regions_debug_rejects_duplicate_mode "Unknown or repeated option" --demo --demo)
        if(COMPANION_BUILD_WINDOWS_OCR)
            companion_regions_rejection(regions_debug_subtitle_prepare_requires_mode "Subtitle preparation requires subtitle mode" --demo --ocr-subtitle-prepare)
            companion_regions_rejection(regions_debug_subtitle_prepare_requires_paths "Subtitle mode requires both explicit OCR paths" --demo --ocr-subtitle-mode --ocr-subtitle-prepare)
            companion_regions_rejection(regions_debug_subtitle_prepare_rejects_duplicate "Unknown or repeated option" --demo --ocr-subtitle-prepare --ocr-subtitle-prepare)
            companion_regions_rejection(regions_debug_subtitle_profile_requires_mode "Subtitle preparation requires subtitle mode" --demo --ocr-subtitle-profile glyph_mask_v3)
            companion_regions_rejection(regions_debug_subtitle_profile_requires_paths "Subtitle mode requires both explicit OCR paths" --demo --ocr-subtitle-mode --ocr-subtitle-profile glyph_mask_v3)
            companion_regions_rejection(regions_debug_subtitle_profile_v2_requires_mode "Subtitle preparation requires subtitle mode" --demo --ocr-subtitle-profile glyph_union_v2)
            companion_regions_rejection(regions_debug_subtitle_profile_missing_value "Missing subtitle profile" --demo --ocr-subtitle-profile)
            companion_regions_rejection(regions_debug_subtitle_profile_unknown "Unknown subtitle profile" --demo --ocr-subtitle-profile unknown)
            companion_regions_rejection(regions_debug_subtitle_profile_rejects_duplicate "Unknown or repeated option" --demo --ocr-subtitle-profile glyph_mask_v3 --ocr-subtitle-profile glyph_mask_v3)
            companion_regions_rejection(regions_debug_subtitle_profile_conflicts_legacy "Unknown or repeated option" --demo --ocr-subtitle-prepare --ocr-subtitle-profile glyph_mask_v3)
            companion_regions_rejection(regions_debug_subtitle_legacy_conflicts_profile "Unknown or repeated option" --demo --ocr-subtitle-profile glyph_mask_v3 --ocr-subtitle-prepare)
            companion_regions_rejection(regions_debug_subtitle_requires_paths "Subtitle mode requires both explicit OCR paths" --demo --ocr-subtitle-mode)
            companion_regions_rejection(regions_debug_subtitle_rejects_duplicate "Unknown or repeated option" --demo --ocr-subtitle-mode --ocr-subtitle-mode)
            companion_regions_rejection(regions_debug_requires_ocr_pair "Both OCR paths are required together" --demo --ocr-executable C:/missing.exe)
            companion_regions_rejection(regions_debug_rejects_relative_ocr "OCR paths must be absolute local paths" --demo --ocr-executable relative.exe --ocr-tessdata relative)
            companion_regions_rejection(regions_debug_self_test_rejects_engine "Self-test uses a fake provider; real engine paths are not accepted" --self-test --run --ocr-executable C:/missing.exe --ocr-tessdata C:/missing)
            companion_regions_rejection(regions_debug_engine_test_requires_paths "Generated engine UI test requires both explicit OCR paths" --demo-ocr-test --run)
            companion_regions_rejection(regions_debug_engine_test_requires_run "${regions_mode_error}" --demo-ocr-test --ocr-executable C:/missing.exe --ocr-tessdata C:/missing)
            companion_regions_rejection(regions_debug_rejects_duplicate_ocr "Unknown or repeated option" --demo --ocr-executable C:/missing.exe --ocr-executable C:/missing.exe)
        companion_regions_rejection(regions_debug_deepl_requires_four "All four DeepL bridge options are required" --demo --deepl-config C:/missing.json)
        companion_regions_rejection(regions_debug_deepl_rejects_simulated_mix "DeepL bridge options cannot combine with the simulated provider" --demo --deepl-simulated --deepl-python C:/p.exe --deepl-bootstrap C:/b.py --deepl-config C:/c.json --deepl-fingerprint 1111111111111111111111111111111111111111111111111111111111111111)
        companion_regions_rejection(regions_debug_deepl_rejects_tests "DeepL bridge options cannot combine with self-test or engine tests" --demo-ocr-test --run --deepl-python C:/p.exe --deepl-bootstrap C:/b.py --deepl-config C:/c.json --deepl-fingerprint 1111111111111111111111111111111111111111111111111111111111111)
        companion_regions_rejection(regions_debug_deepl_simulated_rejects_self "Simulated translation cannot combine with self-test" --self-test --run --deepl-simulated)
        companion_regions_rejection(regions_debug_deepl_rejects_relative "DeepL paths must be absolute local paths" --demo --deepl-python python.exe --deepl-bootstrap b.py --deepl-config c.json --deepl-fingerprint 1111111111111111111111111111111111111111111111111111111111111111)
        companion_regions_rejection(regions_debug_deepl_rejects_fingerprint "DeepL fingerprint must be 64 lowercase hex characters" --demo --deepl-python C:/p.exe --deepl-bootstrap C:/b.py --deepl-config C:/c.json --deepl-fingerprint nothex)
        companion_regions_rejection(regions_debug_deepl_rejects_context "DeepL context must be on or off" --demo --deepl-context maybe)
        else()
            companion_regions_rejection(regions_debug_rejects_disabled_ocr "OCR is disabled in this build" --demo --ocr-executable C:/missing.exe)
            companion_regions_rejection(regions_debug_rejects_disabled_profile "OCR is disabled in this build" --demo --ocr-subtitle-profile glyph_mask_v3)
        endif()
    endif()
endif()
