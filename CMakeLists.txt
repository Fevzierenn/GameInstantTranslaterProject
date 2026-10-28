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
    add_library(companion_windows_ocr src/adapters/windows/tesseract_cli_provider.cpp)
    target_link_libraries(companion_windows_ocr PUBLIC companion_core PRIVATE bcrypt)
    target_compile_definitions(companion_windows_ocr PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    companion_warnings(companion_windows_ocr)
    add_executable(ocr_fixture_cli apps/ocr_fixture_cli/main.cpp)
    target_link_libraries(ocr_fixture_cli PRIVATE companion_windows_ocr gdi32 shell32)
    target_compile_definitions(ocr_fixture_cli PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    companion_warnings(ocr_fixture_cli)
    if(BUILD_TESTING)
        # Real-engine fixtures require explicit --run and local dependency paths;
        # ordinary CTest only exercises help/parser rejection, without an engine.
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

option(COMPANION_BUILD_WINDOWS_CAPTURE "Build Windows Graphics Capture spike" ${WIN32})
option(COMPANION_BUILD_VIDEO_VALIDATION "Build explicit local-video validation tool (installed libVLC required at runtime)" OFF)
if(WIN32 AND COMPANION_BUILD_VIDEO_VALIDATION AND COMPANION_BUILD_WINDOWS_OCR)
    enable_language(C)
    add_executable(video_validation tools/video_validation/main.cpp tools/video_validation/vlc_bridge.c)
    set_target_properties(video_validation PROPERTIES C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    target_link_libraries(video_validation PRIVATE companion_windows_ocr shell32)
    target_compile_definitions(video_validation PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    companion_warnings(video_validation)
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
    target_link_libraries(regions_debug PRIVATE companion_windows user32 gdi32 shell32)
    if(COMPANION_BUILD_WINDOWS_OCR)
        target_link_libraries(regions_debug PRIVATE companion_windows_ocr)
        target_compile_definitions(regions_debug PRIVATE COMPANION_REGIONS_OCR)
    endif()
    target_compile_definitions(regions_debug PRIVATE NOMINMAX)
    companion_warnings(regions_debug)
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
        set(regions_mode_error "Use --demo, explicit --pid [--hwnd], or --self-test --run")
        companion_regions_rejection(regions_debug_requires_mode "${regions_mode_error}")
        companion_regions_rejection(regions_debug_self_test_requires_run "${regions_mode_error}" --self-test)
        companion_regions_rejection(regions_debug_rejects_mixed_capture "${regions_mode_error}" --demo --pid 1)
        companion_regions_rejection(regions_debug_rejects_orphan_hwnd "${regions_mode_error}" --hwnd 1)
        companion_regions_rejection(regions_debug_rejects_duplicate_mode "Unknown or repeated option" --demo --demo)
        if(COMPANION_BUILD_WINDOWS_OCR)
            companion_regions_rejection(regions_debug_subtitle_prepare_requires_mode "Subtitle preparation requires subtitle mode" --demo --ocr-subtitle-prepare)
            companion_regions_rejection(regions_debug_subtitle_prepare_requires_paths "Subtitle mode requires both explicit OCR paths" --demo --ocr-subtitle-mode --ocr-subtitle-prepare)
            companion_regions_rejection(regions_debug_subtitle_prepare_rejects_duplicate "Unknown or repeated option" --demo --ocr-subtitle-prepare --ocr-subtitle-prepare)
            companion_regions_rejection(regions_debug_subtitle_requires_paths "Subtitle mode requires both explicit OCR paths" --demo --ocr-subtitle-mode)
            companion_regions_rejection(regions_debug_subtitle_rejects_duplicate "Unknown or repeated option" --demo --ocr-subtitle-mode --ocr-subtitle-mode)
            companion_regions_rejection(regions_debug_requires_ocr_pair "Both OCR paths are required together" --demo --ocr-executable C:/missing.exe)
            companion_regions_rejection(regions_debug_rejects_relative_ocr "OCR paths must be absolute local paths" --demo --ocr-executable relative.exe --ocr-tessdata relative)
            companion_regions_rejection(regions_debug_self_test_rejects_engine "Self-test uses a fake provider; real engine paths are not accepted" --self-test --run --ocr-executable C:/missing.exe --ocr-tessdata C:/missing)
            companion_regions_rejection(regions_debug_engine_test_requires_paths "Generated engine UI test requires both explicit OCR paths" --demo-ocr-test --run)
            companion_regions_rejection(regions_debug_engine_test_requires_run "${regions_mode_error}" --demo-ocr-test --ocr-executable C:/missing.exe --ocr-tessdata C:/missing)
            companion_regions_rejection(regions_debug_rejects_duplicate_ocr "Unknown or repeated option" --demo --ocr-executable C:/missing.exe --ocr-executable C:/missing.exe)
        else()
            companion_regions_rejection(regions_debug_rejects_disabled_ocr "OCR is disabled in this build" --demo --ocr-executable C:/missing.exe)
        endif()
    endif()
endif()
