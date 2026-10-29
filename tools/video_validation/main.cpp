#include <windows.h>
#include <shellapi.h>
#include "vlc_bridge.h"
#include "companion/ocr.hpp"
#include "companion/subtitle_presentation.hpp"
#include "companion/windows/tesseract_cli_provider.hpp"
#include <atomic>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <map>
#include <sstream>
#include <thread>

namespace {
using namespace companion;
using Clock = std::chrono::steady_clock;
struct ProfileArgumentError {};
struct Delivery {
    std::mutex mutex;
    FramePtr latest;
    Clock::time_point last_sample{};
    std::uint64_t callbacks{}, sampled{}, replaced{}, failures{};
    std::chrono::microseconds maximum_gap{};
    Clock::time_point last_callback{};
    std::chrono::microseconds maximum_callback_gap{};
};
// No exception may escape across the C/library callback. The source exposes one
// bounded latest sample; Frame::copy breaks every alias to decoder-owned pixels.
void delivered(void* context, const unsigned char* pixels, std::size_t width,
    std::size_t height, std::size_t stride) noexcept {
    auto& delivery = *static_cast<Delivery*>(context);
    try {
        const auto now = Clock::now();
        std::lock_guard lock(delivery.mutex);
        ++delivery.callbacks;
        if (delivery.last_callback != Clock::time_point{}) {
            delivery.maximum_callback_gap = std::max(delivery.maximum_callback_gap,
                std::chrono::duration_cast<std::chrono::microseconds>(now - delivery.last_callback));
        }
        delivery.last_callback = now;
        if (delivery.last_sample != Clock::time_point{} && now - delivery.last_sample < std::chrono::milliseconds(100)) { return; }
        if (delivery.last_sample != Clock::time_point{}) {
            delivery.maximum_gap = std::max(delivery.maximum_gap,
                std::chrono::duration_cast<std::chrono::microseconds>(now - delivery.last_sample));
        }
        delivery.last_sample = now;
        auto frame = Frame::copy({1, ++delivery.sampled, now, width, height, stride,
            PixelFormat::bgra8, ColorSpace::srgb_sdr, {}},
            {reinterpret_cast<const std::byte*>(pixels), stride * height});
        if (delivery.latest) { ++delivery.replaced; }
        delivery.latest = std::move(frame);
    } catch (...) {
        // Allocation failure is observable without diagnostics or private data.
        std::lock_guard lock(delivery.mutex); ++delivery.failures;
    }
}
bool local_path(const std::filesystem::path& path) {
    const auto& value = path.native();
    return path.is_absolute() && value.size() > 2 && value[1] == L':' &&
        ((value[0] >= L'A' && value[0] <= L'Z') || (value[0] >= L'a' && value[0] <= L'z'));
}
std::string utf8_path(std::filesystem::path path) {
    path.make_preferred();
    const auto& text = path.native();
    const auto length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
        text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (!length) { throw std::runtime_error("path"); }
    std::string result(static_cast<std::size_t>(length), '\0');
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
        static_cast<int>(text.size()), result.data(), length, nullptr, nullptr)) { throw std::runtime_error("path"); }
    return result;
}
void save_bmp(const std::filesystem::path& path, const Frame& frame) {
    const auto& metadata = frame.metadata();
    BITMAPFILEHEADER file{};
    file.bfType = 0x4d42; file.bfOffBits = sizeof(file) + sizeof(BITMAPINFOHEADER);
    file.bfSize = static_cast<DWORD>(file.bfOffBits + frame.pixels().size());
    BITMAPINFOHEADER info{};
    info.biSize = sizeof(info); info.biWidth = static_cast<LONG>(metadata.width);
    info.biHeight = -static_cast<LONG>(metadata.height); info.biPlanes = 1; info.biBitCount = 32;
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(reinterpret_cast<const char*>(&file), sizeof(file));
    output.write(reinterpret_cast<const char*>(&info), sizeof(info));
    output.write(reinterpret_cast<const char*>(frame.pixels().data()), static_cast<std::streamsize>(frame.pixels().size()));
    output.close();
    if (!output || std::filesystem::file_size(path) != file.bfSize) { throw std::runtime_error("export"); }
}
FramePtr read_validated_bmp(const std::filesystem::path& path) {
    if (!local_path(path) || path.extension() != L".bmp" ||
        std::filesystem::weakly_canonical(path).parent_path() != std::filesystem::weakly_canonical("build/video-validation") ||
        !std::filesystem::is_regular_file(path)) { throw std::runtime_error("baseline_frame"); }
    std::ifstream input(path, std::ios::binary);
    BITMAPFILEHEADER file{};
    BITMAPINFOHEADER info{};
    input.read(reinterpret_cast<char*>(&file), sizeof(file));
    input.read(reinterpret_cast<char*>(&info), sizeof(info));
    constexpr std::size_t bytes = 1920 * 1080 * 4;
    if (!input || file.bfType != 0x4d42 || file.bfOffBits != sizeof(file) + sizeof(info) ||
        file.bfSize != file.bfOffBits + bytes || std::filesystem::file_size(path) != file.bfSize ||
        info.biSize != sizeof(info) || info.biWidth != 1920 || info.biHeight != -1080 ||
        info.biPlanes != 1 || info.biBitCount != 32 || info.biCompression != BI_RGB) {
        throw std::runtime_error("baseline_frame");
    }
    std::vector<std::byte> pixels(bytes);
    input.read(reinterpret_cast<char*>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
    if (!input) { throw std::runtime_error("baseline_frame"); }
    return Frame::copy({1, 1, Clock::now(), 1920, 1080, 1920 * 4,
        PixelFormat::bgra8, ColorSpace::srgb_sdr, {}}, pixels);
}
struct DecoderOwner {
    VideoDecoder* value{};
    ~DecoderOwner() { video_decoder_destroy(value); }
    DecoderOwner() = default;
    DecoderOwner(const DecoderOwner&) = delete;
    DecoderOwner& operator=(const DecoderOwner&) = delete;
};
struct SchedulerOwner {
    OcrScheduler& scheduler;
    ~SchedulerOwner() {
        scheduler.request_shutdown();
        while (!scheduler.shutdown_complete()) { std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
    }
};
struct Counts {
    std::uint64_t submitted{}, success{}, empty{}, failed{}, changed{}, busy_skips{}, received{}, expired{};
    std::uint64_t accepted_age_ms_sum{}, accepted_age_ms_max{};
    std::uint64_t expected_exact{}, expected_samples{}, expected_tokens{}, matched_tokens{};
    std::uint64_t normalized_bytes{};
    std::uint64_t success_raw{}, success_prepared_candidate{}, success_full_roi_fallback{};
};
// Presentation observations/transitions are deliberately separate from raw OCR
// jobs and expected-text comparisons. These counters never measure event accuracy.
struct PresentationCounts {
    SubtitlePresentation presentation;
    SubtitlePresentationPhase previous=SubtitlePresentationPhase::waiting;
    bool displayed=false;
    std::uint64_t provisional_observations{}, agreement_observations{}, empty_clears{}, expirations{};
    void observe() {
        const auto state=presentation.region_state(0);
        if(state.phase==SubtitlePresentationPhase::expired && previous!=state.phase && displayed) ++expirations;
        previous=state.phase; displayed=state.displayed_identity.has_value();
    }
    void accept(const OcrResult& result) {
        observe();
        if(!presentation.consume(result)) return;
        const auto state=presentation.region_state(0);
        const auto phase=state.phase;
        if(result.status==OcrStatus::success && !result.text_utf8.empty()) {
            if(phase==SubtitlePresentationPhase::provisional) ++provisional_observations;
            if(phase==SubtitlePresentationPhase::temporal_agreement) ++agreement_observations;
        }
        if(phase==SubtitlePresentationPhase::empty && previous!=phase && displayed) ++empty_clears;
        if(phase==SubtitlePresentationPhase::expired && previous!=phase && displayed) ++expirations;
        previous=phase; displayed=state.displayed_identity.has_value();
    }
};
std::map<std::string, std::size_t> tokens(std::string_view text) {
    std::map<std::string, std::size_t> result;
    std::string word;
    for (const auto character : text) {
        if ((character >= 'A' && character <= 'Z') || (character >= 'a' && character <= 'z') ||
            (character >= '0' && character <= '9')) {
            word.push_back(character >= 'A' && character <= 'Z' ? static_cast<char>(character + ('a' - 'A')) : character);
        } else if (!word.empty()) { ++result[word]; word.clear(); }
    }
    if (!word.empty()) { ++result[word]; }
    return result;
}
void poll(OcrScheduler& scheduler, Counts& counts, const std::optional<std::string>& expected,
    PresentationCounts* presentation=nullptr) {
    if (auto completion = scheduler.poll()) {
            if(presentation) presentation->accept(completion->result);
            ++counts.received;
            if (completion->result.status == OcrStatus::expired) { ++counts.expired; }
            else if (completion->result.status == OcrStatus::success) {
                const auto age=static_cast<std::uint64_t>(std::max<std::int64_t>(0,completion->result.sample_age.count()));
                counts.accepted_age_ms_sum+=age; counts.accepted_age_ms_max=std::max(counts.accepted_age_ms_max,age);
                ++counts.success;
                // Scheduler-authored outcome of this accepted successful job.
                // Baseline null bounds are raw input, never preparation fallback;
                // failed/expired/predispatch observations do not enter this count.
                if(completion->result.preparation_profile==OcrPreparationProfile::baseline) ++counts.success_raw;
                else if(completion->result.prepared_bounds) ++counts.success_prepared_candidate;
                else ++counts.success_full_roi_fallback;
                counts.normalized_bytes += completion->result.text_utf8.size();
                if (completion->result.text_utf8.empty()) { ++counts.empty; }
                if (completion->text_changed) { ++counts.changed; }
                if (expected) {
                    ++counts.expected_samples;
                    if (completion->result.text_utf8 == *expected) { ++counts.expected_exact; }
                    const auto recognized = tokens(completion->result.text_utf8);
                    for (const auto& [word, count] : tokens(*expected)) {
                        counts.expected_tokens += count;
                        const auto found = recognized.find(word);
                        if (found != recognized.end()) { counts.matched_tokens += std::min(count, found->second); }
                    }
                }
            } else { ++counts.failed; }
    }
    if(presentation) presentation->observe();
}
void recognize(OcrScheduler& scheduler, std::vector<RegionUpdate>&& batch, Counts& counts,
    PresentationCounts* presentation=nullptr) {
    if (batch.empty()) { return; }
    const auto metadata=batch.front().crop->metadata();
    ++counts.submitted;
    scheduler.submit(std::move(batch));
    auto state = scheduler.region_state(0);
    if (!state.work_pending && state.phase == OcrPhase::terminal && state.status!=OcrStatus::success) {
        if(state.status==OcrStatus::expired) ++counts.expired; else ++counts.failed;
        if(presentation && state.status && state.identity.sequence_id==metadata.sequence_id)
            presentation->accept({state.identity,*state.status,{},metadata.acquired_at,{}});
    }
}
void report(const char* name, const Counts& counts) {
    std::cout << "route=" << name << " submitted=" << counts.submitted << " success=" << counts.success
        << " empty=" << counts.empty << " failed=" << counts.failed << " changed=" << counts.changed << '\n';
    std::cout << "route=" << name << " busy_skips=" << counts.busy_skips
        << " expected_samples=" << counts.expected_samples << " expected_exact=" << counts.expected_exact
        << " expected_token_occurrences=" << counts.expected_tokens << " matched_token_occurrences=" << counts.matched_tokens << '\n';
    std::cout << "route=" << name << " normalized_bytes=" << counts.normalized_bytes
        << " received=" << counts.received << " accepted=" << counts.success << " observed_expired=" << counts.expired
        << " accepted_age_ms_sum=" << counts.accepted_age_ms_sum << " accepted_age_ms_max=" << counts.accepted_age_ms_max << '\n';
    std::cout << "route=" << name << " success_raw=" << counts.success_raw
        << " success_prepared_candidate=" << counts.success_prepared_candidate
        << " success_full_roi_fallback=" << counts.success_full_roi_fallback << '\n';
}
int run(int argc, wchar_t** argv) {
    bool enabled = false, subtitle_mode = false, prepare_subtitles = false;
    auto preparation_profile=OcrPreparationProfile::baseline;
    const auto preparation_name=[&]() {
        return preparation_profile==OcrPreparationProfile::glyph_mask_v3?"glyph_mask_v3":
            preparation_profile==OcrPreparationProfile::glyph_union_v2?"glyph_union_v2":"baseline";
    };
    std::filesystem::path media, vlc, preview, executable, tessdata, expected_path, baseline_frame;
    std::optional<std::string> expected;
    double start = 0, seconds = 3;
    unsigned width = 1920, height = 1080;
    NormalizedRegion roi{};
    bool has_roi = false;
    for (int i = 1; i < argc; ++i) {
        const std::wstring_view key(argv[i]);
        if (key == L"--help") {
            std::cout << "video_validation --run --media <absolute-local-file> --vlc <absolute-libvlc.dll>\n"
                "  --start <seconds> --seconds <1..60> [--width N --height N]\n"
                "  --preview <absolute-path-under-build/video-validation> OR\n"
                "  --roi <x,y,width,height> --executable <absolute-exe> --tessdata <absolute-dir>\n"
                "  [--subtitle-mode] Experimental 250ms ROI admission; 1500ms recognition age/display TTL.\n"
                "  [--prepare-subtitles] Experimental glyph_union_v2, bright-on-dark 1080p; baseline still or subtitle mode.\n"
                "  Or [--subtitle-profile <glyph_union_v2|glyph_mask_v3>] Explicit experimental preparation; same mode requirements.\n"
                "  Preparation selectors cannot repeat or combine; profiles do not establish text correctness.\n"
                "  [--expected-text-file <absolute-ignored-UTF8-file>] (fixed line valid for entire segment)\n"
                "Or --run --baseline-frame <validated-1920x1080-BMP> --roi ... --executable ... --tessdata ... --expected-text-file ...\n"
                "Local supplied-video evidence only. 10Hz sampled paced rendered delivery; actual callback steady time.\n"
                "Player time is approximate; source PTS absent. OCR polls asynchronously; latest delivery may replace.\n"
                "observed_expired counts surfaced expiry observations, not every dropped admission.\n"
                "No recognized-text logging, capture, installation or network access.\n";
            return 0;
        }
        if (key == L"--run" && !enabled) { enabled = true; continue; }
        if (key == L"--prepare-subtitles") {
            if(prepare_subtitles) throw ProfileArgumentError{};
            prepare_subtitles=true; preparation_profile=OcrPreparationProfile::glyph_union_v2; continue;
        }
        if (key == L"--subtitle-profile") {
            if(prepare_subtitles || ++i>=argc) throw ProfileArgumentError{};
            const std::wstring_view value(argv[i]);
            if(value==L"glyph_union_v2") preparation_profile=OcrPreparationProfile::glyph_union_v2;
            else if(value==L"glyph_mask_v3") preparation_profile=OcrPreparationProfile::glyph_mask_v3;
            else throw ProfileArgumentError{};
            prepare_subtitles=true; continue;
        }
        if (key == L"--subtitle-mode" && !subtitle_mode) { subtitle_mode = true; continue; }
        if (++i >= argc) { throw std::runtime_error("arguments"); }
        const std::wstring value(argv[i]);
        if (key == L"--media") { media = value; }
        else if (key == L"--vlc") { vlc = value; }
        else if (key == L"--preview") { preview = value; }
        else if (key == L"--executable") { executable = value; }
        else if (key == L"--tessdata") { tessdata = value; }
        else if (key == L"--expected-text-file") { expected_path = value; }
        else if (key == L"--baseline-frame") { baseline_frame = value; }
        else if (key == L"--start") { start = std::stod(value); }
        else if (key == L"--seconds") { seconds = std::stod(value); }
        else if (key == L"--width") { width = static_cast<unsigned>(std::stoul(value)); }
        else if (key == L"--height") { height = static_cast<unsigned>(std::stoul(value)); }
        else if (key == L"--roi") {
            auto text = value;
            for (auto& character : text) { if (character == L',') { character = L' '; } }
            std::wistringstream input(text);
            if (!(input >> roi.x >> roi.y >> roi.width >> roi.height)) { throw std::runtime_error("roi"); }
            has_roi = true;
        } else { throw std::runtime_error("arguments"); }
    }
    if(prepare_subtitles && ((!subtitle_mode && baseline_frame.empty()) || !preview.empty())) { throw std::runtime_error("preparation_arguments"); }
    if (!enabled || (baseline_frame.empty() && (!local_path(media) || !local_path(vlc) ||
        !std::filesystem::is_regular_file(media) || !std::filesystem::is_regular_file(vlc))) ||
        !std::isfinite(start) || start < 0 || start > 86400 ||
        !std::isfinite(seconds) || seconds < 1 || seconds > 60 || width == 0 || height == 0 ||
        width > 8192 || height > 8192 || static_cast<std::uint64_t>(width) * height * 4 > 64 * 1024 * 1024) {
        throw std::runtime_error("arguments");
    }
    if(subtitle_mode && (!preview.empty() || !baseline_frame.empty())) { throw std::runtime_error("subtitle_arguments"); }
    if (!preview.empty()) {
        const auto allowed = std::filesystem::weakly_canonical("build/video-validation");
        if (!local_path(preview) || std::filesystem::weakly_canonical(preview.parent_path()) != allowed ||
            std::filesystem::exists(std::filesystem::symlink_status(preview)) ||
            preview.extension() != L".bmp") { throw std::runtime_error("preview"); }
    } else if (!has_roi || !local_path(executable) || !local_path(tessdata)) { throw std::runtime_error("ocr_arguments"); }
    if (!expected_path.empty()) {
        if (!preview.empty() || !local_path(expected_path) ||
            std::filesystem::weakly_canonical(expected_path.parent_path()) != std::filesystem::weakly_canonical("build/video-validation") ||
            !std::filesystem::is_regular_file(expected_path) || std::filesystem::file_size(expected_path) > 64 * 1024) {
            throw std::runtime_error("expected");
        }
        std::ifstream input(expected_path, std::ios::binary);
        expected = std::string(std::istreambuf_iterator<char>(input), {});
        if (!input.eof() && input.fail()) { throw std::runtime_error("expected"); }
        // Match the corpus comparator: normalize line endings and outer ASCII
        // whitespace only; preserve internal spaces, punctuation and case.
        std::string normalized;
        normalized.reserve(expected->size());
        for(std::size_t index=0;index<expected->size();++index) {
            const auto character=(*expected)[index];
            if(character=='\r') {
                normalized.push_back('\n');
                if(index+1<expected->size() && (*expected)[index+1]=='\n') ++index;
            } else normalized.push_back(character);
        }
        expected=std::move(normalized);
        const auto whitespace = [](char character) { return character == ' ' || character == '\r' || character == '\n' || character == '\t' || character == '\f' || character == '\v'; };
        while (!expected->empty() && whitespace(expected->back())) { expected->pop_back(); }
        while (!expected->empty() && whitespace(expected->front())) { expected->erase(0, 1); }
    }
    Regions region_map;
    PixelRegion bounds{};
    if (has_roi) { region_map.set({&roi, 1}); bounds = region_map.map(width, height).at(0); }
    if (!baseline_frame.empty()) {
        if (!preview.empty() || !media.empty() || !vlc.empty() || !expected || width != 1920 || height != 1080) {
            throw std::runtime_error("baseline_arguments");
        }
        auto frame = read_validated_bmp(baseline_frame);
        windows::TesseractCliOptions options;
        options.executable = executable; options.tessdata_directory = tessdata; options.page_segmentation_mode = 6;
        OcrSchedulerOptions scheduler_options;
        scheduler_options.preparation_profile=preparation_profile;
        OcrScheduler scheduler([options] { return std::make_unique<windows::TesseractCliProvider>(options); },scheduler_options);
        SchedulerOwner owner{scheduler};
        scheduler.configure(1, 1, 1);
        Counts counts;
        auto crop = crop_frame(*frame, bounds);
        recognize(scheduler, {RegionUpdate{0, 1, bounds, std::move(crop)}}, counts);
        const auto deadline = Clock::now() + std::chrono::seconds(8);
        while (scheduler.has_work() && Clock::now() < deadline) {
            poll(scheduler, counts, expected);
            if(!scheduler.has_work()) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        const auto route=prepare_subtitles?"experimental_prepared":"raw_baseline";
        std::cout << "evidence=supplied_local_video_selected_still route="<<route<<" psm=6 source_pts=absent preparation="<<preparation_name()<<" quality=unverified\n";
        report(route, counts);
        return counts.success == 1 && !counts.failed && !scheduler.has_work() ? 0 : 1;
    }
    Delivery delivery;
    DecoderOwner decoder;
    vlc.make_preferred();
    const auto media_utf8 = utf8_path(media);
    decoder.value = video_decoder_create(vlc.c_str(), media_utf8.c_str(), width, height,
        start, seconds, delivered, &delivery);
    if (!decoder.value) { std::cerr << "decoder_setup_failed\n"; return 1; }
    if (video_decoder_play(decoder.value) != 0) { std::cerr << "decoder_play_failed\n"; return 1; }
    std::cout << "evidence=supplied_local_video timing=actual_callback_steady_clock source_pts=absent"
        << " rendered_width=" << width << " rendered_height=" << height << " render_scaling=libvlc_requested_output\n";
    std::unique_ptr<OcrScheduler> stable;
    std::unique_ptr<SchedulerOwner> stable_owner;
    RegionPipeline pipeline;
    if (preview.empty()) {
        windows::TesseractCliOptions options;
        options.executable = executable; options.tessdata_directory = tessdata;
        options.page_segmentation_mode = 6;
        auto factory = [options] { return std::make_unique<windows::TesseractCliProvider>(options); };
        OcrSchedulerOptions scheduler_options;
        scheduler_options.preparation_profile=preparation_profile;
        if(subtitle_mode) {
            scheduler_options.admission_policy=OcrAdmissionPolicy::subtitle_latest_pending;
            scheduler_options.max_recognition_age=std::chrono::milliseconds(1500);
            scheduler_options.display_ttl=std::chrono::milliseconds(1500);
        }
        stable = std::make_unique<OcrScheduler>(factory,scheduler_options);
        stable_owner = std::make_unique<SchedulerOwner>(*stable);
        pipeline.configure({1, width, height, {0,0,1,1}, {roi}});
        stable->configure(1, pipeline.generation(), 1);
    }
    Counts stable_counts;
    std::uint64_t consumed = 0, last_sequence = 0;
    std::optional<Clock::time_point> subtitle_sample_time;
    std::unique_ptr<PresentationCounts> presentation;
    if(subtitle_mode) {
        presentation=std::make_unique<PresentationCounts>();
        const auto identity=stable->region_state(0).identity;
        presentation->presentation.configure(identity.session_id,identity.generation,identity.ocr_epoch,1);
    }
    const auto watchdog = Clock::now() + std::chrono::duration<double>(seconds + 20);
    bool ended = false;
    while (Clock::now() < watchdog) {
        if (stable) {
            poll(*stable, stable_counts, expected,presentation.get());
        }
        FramePtr frame;
        { std::lock_guard lock(delivery.mutex); frame = std::move(delivery.latest); }
        if (frame) {
            ++consumed;
            if (!preview.empty()) {
                save_bmp(preview, *frame);
                std::cout << "preview_validated_bytes=" << frame->pixels().size() << " width=" << width
                    << " height=" << height << " approximate_player_ms=" << video_decoder_approximate_time_ms(decoder.value) << '\n';
                ended = true; break;
            }
            std::vector<RegionUpdate> updates;
            if(subtitle_mode) {
                const auto& metadata=frame->metadata();
                if(metadata.sequence_id>last_sequence) {
                    last_sequence=metadata.sequence_id;
                    if(!subtitle_sample_time || metadata.acquired_at-*subtitle_sample_time>=std::chrono::milliseconds(250)) {
                        updates.push_back({0,pipeline.generation(),bounds,crop_frame(*frame,bounds)});
                        subtitle_sample_time=metadata.acquired_at;
                    }
                }
            } else { updates=pipeline.process(*frame); }
            // Raw recognition is a separate explicitly selected still mode;
            // paced validation owns one existing scheduler/provider only.
            recognize(*stable, std::move(updates), stable_counts,presentation.get());
        }
        const auto state = video_decoder_state(decoder.value);
        if (state == 6) { ended = true; break; }
        if (state == 7) { break; }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    // Quiesce the decoder before reading counters or destroying its context.
    video_decoder_destroy(decoder.value); decoder.value = nullptr;
    bool drained = true;
    if (stable) {
        const auto drain_deadline = Clock::now() + std::chrono::seconds(12);
        while (stable->has_work() && Clock::now() < drain_deadline) {
            poll(*stable, stable_counts, expected,presentation.get());
            if (!stable->has_work()) { break; }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        drained = !stable->has_work();
    }
    std::cout << "callbacks=" << delivery.callbacks << " sampled=" << delivery.sampled
        << " consumed=" << consumed << " latest_replacements=" << delivery.replaced
        << " callback_failures=" << delivery.failures << " maximum_sample_gap_ms="
        << delivery.maximum_gap.count() / 1000.0 << " ended=" << ended << '\n';
    std::cout << "maximum_callback_gap_ms=" << delivery.maximum_callback_gap.count() / 1000.0 << " drained=" << drained << '\n';
    if (preview.empty()) {
        report(subtitle_mode?"experimental_subtitle":"stable", stable_counts);
        if(subtitle_mode) {
            presentation->observe();
            std::cout<<"policy=subtitle_latest_pending preparation="<<preparation_name()<<" temporal_presentation=experimental quality=unverified sample_ms=250 max_age_ms=1500 display_ttl_ms=1500\n";
            std::cout<<"presentation_provisional_observations="<<presentation->provisional_observations
                <<" presentation_agreement_observations="<<presentation->agreement_observations
                <<" presentation_empty_clears="<<presentation->empty_clears
                <<" presentation_expirations="<<presentation->expirations<<" event_accuracy=unmeasured\n";
        }
    }
    return ended && consumed && drained && !delivery.failures && !stable_counts.failed ? 0 : 1;
}
}
int main() {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    int argc = 0;
    auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) { std::cerr << "argument_decoding_failed\n"; return 2; }
    int result = 1;
    try { result = run(argc, argv); }
    catch (const ProfileArgumentError&) { std::cerr << "subtitle_profile_arguments\n"; }
    catch (...) { std::cerr << "validation_setup_or_processing_failed\n"; }
    LocalFree(argv);
    return result;
}
