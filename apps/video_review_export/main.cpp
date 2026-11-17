#include <windows.h>
#include <shellapi.h>
#include <bcrypt.h>
#include "json_string.hpp"
#include "vlc_bridge.h"
#include "companion/ocr.hpp"
#include "companion/windows/tesseract_cli_provider.hpp"
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>
#include <algorithm>

namespace {
using namespace companion;
using companion::video_review::json_string;
using Clock = std::chrono::steady_clock;
namespace fs = std::filesystem;
struct Failure { const char* code; };
void require(bool condition, const char* code) { if (!condition) throw Failure{code}; }
std::string utf8(const std::wstring& value) {
    const auto size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
        static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    require(size > 0, "invalid_unicode");
    std::string out(static_cast<std::size_t>(size), '\0');
    require(WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
        static_cast<int>(value.size()), out.data(), size, nullptr, nullptr) == size, "invalid_unicode");
    return out;
}
bool local_path(const fs::path& path) {
    const auto value = path.native();
    return path.is_absolute() && value.size() > 2 && value[1] == L':' &&
        ((value[0] >= L'A' && value[0] <= L'Z') || (value[0] >= L'a' && value[0] <= L'z'));
}
double number(const std::wstring& value) {
    std::size_t end{}; double result{};
    try { result = std::stod(value, &end); } catch (...) { throw Failure{"invalid_numeric_argument"}; }
    require(end == value.size() && std::isfinite(result), "invalid_numeric_argument"); return result;
}
struct Options {
    fs::path media, vlc, output, executable, tessdata;
    double start{}, interval{};
    unsigned count{};
    bool continuous{};
    double seconds{};
    unsigned sample_ms = 1000;
    PixelRegion roi{};
    OcrPreparationProfile profile = OcrPreparationProfile::baseline;
    std::string profile_name = "baseline";
};
Options parse(int argc, wchar_t** argv) {
    std::map<std::wstring, std::wstring> args;
    bool run = false, continuous = false;
    for (int i = 1; i < argc; ++i) {
        const std::wstring key = argv[i];
        if (key == L"--run") { require(!run, "unknown_or_repeated_option"); run = true; continue; }
        if (key == L"--continuous") { require(!continuous, "unknown_or_repeated_option"); continuous = true; continue; }
        require(key == L"--media" || key == L"--vlc" || key == L"--output" || key == L"--start" ||
            key == L"--count" || key == L"--interval" || key == L"--roi" || key == L"--executable" ||
            key == L"--tessdata" || key == L"--profile" || key == L"--seconds" || key == L"--sample-ms", "unknown_or_repeated_option");
        require(!args.contains(key) && i + 1 < argc, "unknown_or_repeated_option");
        args.emplace(key, argv[++i]);
    }
    require(run && args.contains(L"--media") && args.contains(L"--vlc") && args.contains(L"--output") &&
        args.contains(L"--start") && (continuous ? args.contains(L"--seconds") :
            (args.contains(L"--count") && args.contains(L"--interval"))) &&
        args.contains(L"--roi") && args.contains(L"--executable") && args.contains(L"--tessdata"), "explicit_run_and_all_paths_and_sampling_required");
    Options out;
    out.media = args[L"--media"]; out.vlc = args[L"--vlc"]; out.output = args[L"--output"];
    out.executable = args[L"--executable"]; out.tessdata = args[L"--tessdata"];
    out.start = number(args[L"--start"]); out.continuous = continuous;
    require(continuous ? (!args.contains(L"--count") && !args.contains(L"--interval")) :
        (!args.contains(L"--seconds") && !args.contains(L"--sample-ms")), "mixed_sampling_modes");
    if (continuous) {
        out.seconds = number(args[L"--seconds"]);
        require(out.seconds >= 1 && out.seconds <= 60, "seconds_must_be_1_to_60");
        const auto sample_ms = args.contains(L"--sample-ms") ? number(args[L"--sample-ms"]) : 1000;
        require(sample_ms >= 500 && sample_ms <= 5000 && std::floor(sample_ms) == sample_ms,
            "sample_ms_must_be_integer_500_to_5000");
        out.sample_ms = static_cast<unsigned>(sample_ms);
        out.interval = sample_ms / 1000;
        const auto count = std::ceil(out.seconds * 1000 / sample_ms);
        require(count <= 64, "continuous_observation_limit_64");
        out.count = static_cast<unsigned>(count);
        require(out.start >= 0 && out.start + out.seconds <= 86400, "sampling_bounds_invalid");
    } else {
    out.interval = number(args[L"--interval"]);
    const auto count = number(args[L"--count"]);
    require(count >= 1 && count <= 12 && std::floor(count) == count, "count_must_be_integer_1_to_12");
    out.count = static_cast<unsigned>(count);
    require(out.start >= 0 && out.start <= 86400 && out.interval >= 0.1 && out.interval <= 60 &&
        out.start + (out.count - 1) * out.interval <= 86400 && (out.count - 1) * out.interval <= 60, "sampling_bounds_invalid");
    }
    std::wistringstream roi(args[L"--roi"]); wchar_t c1{}, c2{}, c3{}; long long x{}, y{}, w{}, h{};
    roi >> x >> c1 >> y >> c2 >> w >> c3 >> h;
    require(roi && roi.peek() == std::char_traits<wchar_t>::eof() && c1 == L',' && c2 == L',' && c3 == L',' &&
        x >= 0 && y >= 0 && w > 0 && h > 0 && x <= 1920 && y <= 1080 && w <= 1920 - x && h <= 1080 - y,
        "roi_must_fit_1920x1080");
    out.roi = {static_cast<std::size_t>(x), static_cast<std::size_t>(y), static_cast<std::size_t>(w), static_cast<std::size_t>(h)};
    if (args.contains(L"--profile")) {
        require(args[L"--profile"] == L"baseline" || args[L"--profile"] == L"glyph_mask_v3", "invalid_profile");
        if (args[L"--profile"] == L"glyph_mask_v3") { out.profile = OcrPreparationProfile::glyph_mask_v3; out.profile_name = "glyph_mask_v3"; }
    }
    require(!continuous || out.profile == OcrPreparationProfile::baseline, "continuous_requires_baseline_profile");
    require(local_path(out.media) && local_path(out.vlc) && local_path(out.output) && local_path(out.executable) && local_path(out.tessdata), "absolute_local_paths_required");
    // LoadLibraryExW's restricted DLL search flags require native separators;
    // filesystem checks accept forward slashes but the loader can reject them.
    out.vlc.make_preferred();
    const auto expected_root = fs::canonical(fs::current_path()) / "build/translation-prototype";
    const auto root = fs::weakly_canonical(expected_root);
    require(root == expected_root, "output_root_must_not_redirect_outside_repository");
    out.output = fs::weakly_canonical(out.output);
    require(out.output.parent_path() == root && !fs::exists(out.output) && out.output.filename() != L"." && out.output.filename() != L"..", "output_must_be_new_session_under_build_translation_prototype");
    require(fs::is_regular_file(out.media) && fs::is_regular_file(out.vlc) && fs::is_regular_file(out.executable) &&
        fs::is_regular_file(out.tessdata / "eng.traineddata"), "required_local_file_missing");
    return out;
}
struct Hash {
    BCRYPT_ALG_HANDLE algorithm{}; BCRYPT_HASH_HANDLE hash{};
    ~Hash() { if (hash) BCryptDestroyHash(hash); if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0); }
};
std::string sha256(const fs::path& path) {
    Hash state;
    require(BCryptOpenAlgorithmProvider(&state.algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0 &&
        BCryptCreateHash(state.algorithm, &state.hash, nullptr, 0, nullptr, 0, 0) >= 0, "hash_failed");
    std::ifstream input(path, std::ios::binary); require(static_cast<bool>(input), "hash_failed");
    std::array<char, 64 * 1024> buffer{};
    const auto deadline = Clock::now() + std::chrono::seconds(30);
    while (input) {
        input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        require(Clock::now() < deadline && BCryptHashData(state.hash, reinterpret_cast<PUCHAR>(buffer.data()), static_cast<ULONG>(input.gcount()), 0) >= 0, "hash_failed");
    }
    require(input.eof(), "hash_failed");
    std::array<unsigned char, 32> digest{};
    require(BCryptFinishHash(state.hash, digest.data(), static_cast<ULONG>(digest.size()), 0) >= 0, "hash_failed");
    std::ostringstream out;
    for (const auto byte : digest) out << std::hex << std::setw(2) << std::setfill('0') << static_cast<unsigned>(byte);
    return out.str();
}
std::string pixel_sha256(const Frame& frame) {
    Hash state;
    require(BCryptOpenAlgorithmProvider(&state.algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0 &&
        BCryptCreateHash(state.algorithm, &state.hash, nullptr, 0, nullptr, 0, 0) >= 0, "hash_failed");
    const auto& m = frame.metadata();
    for (std::size_t y = 0; y < m.height; ++y) {
        require(BCryptHashData(state.hash, reinterpret_cast<PUCHAR>(const_cast<std::byte*>(
            frame.pixels().data() + y * m.stride)), static_cast<ULONG>(m.width * 4), 0) >= 0, "hash_failed");
    }
    std::array<unsigned char, 32> digest{};
    require(BCryptFinishHash(state.hash, digest.data(), static_cast<ULONG>(digest.size()), 0) >= 0, "hash_failed");
    std::ostringstream out;
    for (const auto byte : digest) out << std::hex << std::setw(2) << std::setfill('0') << static_cast<unsigned>(byte);
    return out.str();
}
struct ExportCounts {
    std::uint64_t submitted{}, received{}, dropped{}, replaced{}, inflight{}, errors{};
    std::uint64_t decoded_frames{}, sampled_frames{}, cadence_skipped_frames{};
};
// Callback-thread writes and owner-thread takes are protected by this mutex.
// At most one latest sampled full frame is retained. The decoder owns its
// original buffer; this slot always owns an immutable copy.
struct ContinuousDelivery {
    std::mutex mutex;
    FramePtr latest;
    Clock::time_point first{}, last{};
    unsigned sample_ms{}, max_observations{};
    double seconds{};
    std::uint64_t next_bucket{}, decoded{}, sampled{}, skipped{}, replaced{}, failures{};
};
void continuous_delivered(void* context, const unsigned char* pixels, std::size_t width,
    std::size_t height, std::size_t stride) noexcept {
    auto& d = *static_cast<ContinuousDelivery*>(context);
    std::lock_guard lock(d.mutex);
    ++d.decoded;
    if (d.failures) { ++d.skipped; return; }
    try {
        require(width == 1920 && height == 1080 && stride == 1920 * 4, "decoder_dimensions_invalid");
        const auto now = Clock::now();
        if (d.first == Clock::time_point{}) d.first = now;
        d.last = now;
        const auto elapsed = std::chrono::duration<double, std::milli>(now - d.first).count();
        const auto bucket = static_cast<std::uint64_t>(elapsed / d.sample_ms);
        if (elapsed >= d.seconds * 1000 || bucket < d.next_bucket || bucket >= d.max_observations) {
            ++d.skipped; return;
        }
        auto frame = Frame::copy({1, ++d.sampled, now, width, height, stride,
            PixelFormat::bgra8, ColorSpace::srgb_sdr, {}}, {reinterpret_cast<const std::byte*>(pixels), stride * height});
        d.next_bucket = bucket + 1;
        if (d.latest) ++d.replaced;
        d.latest = std::move(frame);
    } catch (...) { ++d.failures; }
}
struct Delivery {
    std::mutex mutex; FramePtr frame; bool failed{}; unsigned sequence{};
};
// Callback borrows the decoder buffer. Exactly one immutable owned copy survives
// decoder shutdown; callbacks cannot throw into libVLC.
void delivered(void* context, const unsigned char* pixels, std::size_t width, std::size_t height, std::size_t stride) noexcept {
    auto& d = *static_cast<Delivery*>(context);
    std::lock_guard lock(d.mutex);
    if (d.frame || d.failed) return;
    try {
        require(width == 1920 && height == 1080 && stride == 1920 * 4, "decoder_dimensions_invalid");
        d.frame = Frame::copy({1, d.sequence, Clock::now(), width, height, stride,
            PixelFormat::bgra8, ColorSpace::srgb_sdr, {}}, {reinterpret_cast<const std::byte*>(pixels), stride * height});
    } catch (...) { d.failed = true; }
}
struct Decoder {
    VideoDecoder* value{};
    ~Decoder() { video_decoder_destroy(value); }
    Decoder() = default; Decoder(const Decoder&) = delete; Decoder& operator=(const Decoder&) = delete;
};
FramePtr sample(const Options& o, unsigned index, double seek, std::optional<std::int64_t>& approximate) {
    Delivery delivery; delivery.sequence = index + 1;
    Decoder decoder;
    const auto media = utf8(o.media.native());
    decoder.value = video_decoder_create(o.vlc.c_str(), media.c_str(), 1920, 1080, seek, 1, delivered, &delivery);
    require(decoder.value && video_decoder_play(decoder.value) == 0, "decoder_setup_failed");
    const auto deadline = Clock::now() + std::chrono::seconds(10);
    FramePtr result;
    while (Clock::now() < deadline) {
        { std::lock_guard lock(delivery.mutex); require(!delivery.failed, "decoder_copy_failed"); result = delivery.frame; }
        if (result) {
            const auto time = video_decoder_approximate_time_ms(decoder.value);
            if (time >= 0) approximate = time;
            break;
        }
        const auto state = video_decoder_state(decoder.value);
        require(state != 6 && state != 7, "decoder_ended_without_frame");
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    require(static_cast<bool>(result), "decoder_sample_timeout"); return result;
}
void save_ppm(const fs::path& path, const Frame& frame) {
    std::ofstream out(path, std::ios::binary); require(static_cast<bool>(out), "frame_write_failed");
    const auto& m = frame.metadata(); out << "P6\n" << m.width << ' ' << m.height << "\n255\n";
    std::vector<char> row(m.width * 3);
    for (std::size_t y = 0; y < m.height; ++y) {
        for (std::size_t x = 0; x < m.width; ++x) {
            const auto p = y * m.stride + x * 4;
            row[x * 3] = static_cast<char>(frame.pixels()[p + 2]);
            row[x * 3 + 1] = static_cast<char>(frame.pixels()[p + 1]);
            row[x * 3 + 2] = static_cast<char>(frame.pixels()[p]);
        }
        out.write(row.data(), static_cast<std::streamsize>(row.size()));
    }
    out.close(); require(static_cast<bool>(out), "frame_write_failed");
}
const char* status_name(OcrStatus status) {
    switch (status) {
    case OcrStatus::success: return "success"; case OcrStatus::cancelled: return "cancelled";
    case OcrStatus::timeout: return "timeout"; case OcrStatus::unavailable: return "unavailable";
    case OcrStatus::invalid_input: return "invalid_input"; case OcrStatus::invalid_output: return "invalid_output";
    case OcrStatus::output_limit: return "output_limit"; case OcrStatus::process_failure: return "process_failure";
    case OcrStatus::resource_limit: return "resource_limit"; case OcrStatus::expired: return "expired";
    }
    return "unknown";
}
std::string region_json(PixelRegion r) {
    return "{\"x\":" + std::to_string(r.x) + ",\"y\":" + std::to_string(r.y) + ",\"width\":" + std::to_string(r.width) + ",\"height\":" + std::to_string(r.height) + "}";
}
struct SchedulerShutdown {
    OcrScheduler& value;
    ~SchedulerShutdown() {
        // Existing provider guarantees bounded child cancellation/cleanup. This
        // process cannot forcibly interrupt a stalled third-party decoder stop
        // or provider destructor; explicit runs also need an outer watchdog.
        value.request_shutdown();
        while (!value.shutdown_complete()) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
};
void write_manifest(const Options& o, std::string_view media_hash, const std::vector<std::string>& samples,
    const char* error, const ExportCounts* counts = nullptr) {
    const auto pending = o.output / "manifest.pending.json";
    std::ofstream out(pending, std::ios::binary); require(static_cast<bool>(out), "manifest_write_failed");
    out << "{\"schema_version\":1,\"status\":" << json_string(error ? "partial" : "complete")
        << ",\"media\":{\"path\":" << json_string(utf8(o.media.native())) << ",\"sha256\":" << json_string(media_hash)
        << "},\"sampling\":{\"start_seconds\":" << std::setprecision(15) << o.start << ",\"count\":" << o.count
        << ",\"interval_seconds\":" << o.interval << ",\"width\":1920,\"height\":1080,\"roi\":" << region_json(o.roi)
        << ",\"ocr_profile\":" << json_string(o.profile_name)
        << ",\"mode\":" << json_string(o.continuous ? "continuous" : "stills");
    if (o.continuous) out << ",\"seconds\":" << o.seconds << ",\"sample_ms\":" << o.sample_ms
        << ",\"max_observations\":" << o.count;
    out << "},\"samples\":[";
    for (std::size_t i = 0; i < samples.size(); ++i) { if (i) out << ','; out << samples[i]; }
    out << ']';
    if (counts) out << ",\"counters\":{\"submitted\":" << counts->submitted << ",\"received\":" << counts->received
        << ",\"dropped\":" << counts->dropped << ",\"replaced\":" << counts->replaced
        << ",\"inflight\":" << counts->inflight << ",\"errors\":" << counts->errors
        << ",\"decoded_frames\":" << counts->decoded_frames << ",\"sampled_frames\":" << counts->sampled_frames
        << ",\"cadence_skipped_frames\":" << counts->cadence_skipped_frames << '}';
    if (error) out << ",\"error_code\":" << json_string(error);
    out << "}\n";
    out.close(); require(static_cast<bool>(out), "manifest_write_failed");
    const auto target = o.output / (error ? "manifest.partial.json" : "manifest.json");
    require(MoveFileExW(pending.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0, "manifest_commit_failed");
    if (!error) fs::remove(o.output / "manifest.partial.json");
}
double elapsed_ms(Clock::time_point time, Clock::time_point origin) {
    return std::chrono::duration<double, std::milli>(time - origin).count();
}
void export_continuous(const Options& o, std::string_view media_hash,
    std::vector<std::string>& samples, OcrScheduler& scheduler) {
    ExportCounts counts;
    ContinuousDelivery delivery;
    delivery.sample_ms = o.sample_ms; delivery.seconds = o.seconds; delivery.max_observations = o.count;
    // Declared after delivery: decoder stop joins callbacks before context dies,
    // including every exception path. Controls remain on this owner thread.
    Decoder decoder;
    const auto origin = Clock::now();
    struct Pending {
        FrameMetadata metadata;
        std::string id, filename, frame_hash, crop_hash;
        std::optional<std::int64_t> approximate;
        Clock::time_point clock_read, submitted;
    };
    std::optional<Pending> pending;
    const auto snapshot = [&] {
        std::lock_guard lock(delivery.mutex);
        counts.decoded_frames = delivery.decoded; counts.sampled_frames = delivery.sampled;
        counts.cadence_skipped_frames = delivery.skipped; counts.replaced = delivery.replaced;
        counts.dropped = delivery.replaced; counts.inflight = pending ? 1 : 0;
    };
    const auto poll = [&] {
        auto completion = scheduler.poll();
        if (!completion) return;
        require(pending && completion->result.identity.sequence_id == pending->metadata.sequence_id &&
            completion->result.identity.session_id == pending->metadata.session_id &&
            completion->result.identity.generation == 1 && completion->result.identity.region_index == 0,
            "ocr_completion_identity_mismatch");
        auto& p = *pending;
        const auto now = Clock::now(); const auto& result = completion->result;
        ++counts.received;
        if (result.status != OcrStatus::success) ++counts.errors;
        std::ostringstream row; row << std::setprecision(15)
            << "{\"id\":" << json_string(p.id) << ",\"requested_seek_seconds\":"
            << o.start + elapsed_ms(p.metadata.acquired_at, delivery.first) / 1000
            << ",\"position_basis\":\"estimated_start_plus_callback_elapsed\",\"approximate_player_ms\":"
            << (p.approximate ? std::to_string(*p.approximate) : "null")
            << ",\"source_pts\":null,\"frame_file\":" << json_string(p.filename)
            << ",\"frame_sha256\":" << json_string(p.frame_hash) << ",\"frame_sequence_id\":" << p.metadata.sequence_id
            << ",\"crop_sha256\":" << json_string(p.crop_hash) << ",\"crop_hash_format\":\"packed_bgra8_rows\""
            << ",\"roi\":" << region_json(o.roi) << ",\"confirmed\":false,\"timing\":{\"clock\":\"steady_elapsed_ms\""
            << ",\"acquired_ms\":" << elapsed_ms(p.metadata.acquired_at, origin)
            << ",\"player_clock_read_ms\":" << elapsed_ms(p.clock_read, origin)
            << ",\"submitted_ms\":" << elapsed_ms(p.submitted, origin)
            << ",\"completed_ms\":" << elapsed_ms(now, origin)
            << "},\"ocr\":{\"status\":" << json_string(status_name(result.status))
            << ",\"raw_text\":" << json_string(result.text_utf8) << ",\"profile\":\"baseline\",\"elapsed_ms\":"
            << elapsed_ms(now, p.submitted) << ",\"prepared_bounds\":null}}";
        samples.push_back(row.str()); pending.reset(); snapshot();
        write_manifest(o, media_hash, samples, "export_in_progress", &counts);
        std::cout << "sample_completed=" << samples.size() << " ocr_status=" << status_name(result.status) << '\n';
    };
    const auto admit = [&] {
        if (pending || scheduler.has_work()) return;
        FramePtr frame;
        { std::lock_guard lock(delivery.mutex); frame = std::move(delivery.latest); }
        if (!frame) return;
        require(samples.size() < o.count && samples.size() < 64, "continuous_observation_limit_64");
        Pending p; p.metadata = frame->metadata();
        std::ostringstream id; id << "sample_" << std::setfill('0') << std::setw(3) << samples.size() + 1;
        p.id = id.str(); p.filename = p.id + ".ppm";
        p.clock_read = Clock::now();
        if (decoder.value) {
            const auto time = video_decoder_approximate_time_ms(decoder.value);
            if (time >= 0) p.approximate = time;
        }
        save_ppm(o.output / p.filename, *frame); p.frame_hash = sha256(o.output / p.filename);
        auto crop = crop_frame(*frame, o.roi); p.crop_hash = pixel_sha256(*crop); frame.reset();
        p.submitted = Clock::now();
        std::vector<RegionUpdate> batch; batch.push_back({0, 1, o.roi, std::move(crop)});
        scheduler.submit(std::move(batch)); pending = std::move(p); ++counts.submitted;
        // Allocation/admission failures have no worker completion. Preserve the
        // admitted frame with that terminal status using the same identity path.
        if (!scheduler.has_work()) {
            const auto state = scheduler.region_state(0);
            throw Failure{state.status == OcrStatus::resource_limit ? "ocr_admission_resource_limit" : "ocr_admission_failed"};
        }
    };
    try {
        write_manifest(o, media_hash, samples, "export_in_progress", &counts);
        const auto media = utf8(o.media.native());
        decoder.value = video_decoder_create(o.vlc.c_str(), media.c_str(), 1920, 1080,
            o.start, o.seconds, continuous_delivered, &delivery);
        require(decoder.value && video_decoder_play(decoder.value) == 0, "decoder_setup_failed");
        const auto startup_deadline = origin + std::chrono::seconds(10);
        const auto watchdog = origin + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(o.seconds + 10));
        bool ended = false;
        while (Clock::now() < watchdog) {
            poll(); admit();
            Clock::time_point first;
            { std::lock_guard lock(delivery.mutex); require(!delivery.failures, "decoder_copy_failed"); first = delivery.first; }
            require(first != Clock::time_point{} || Clock::now() < startup_deadline, "decoder_sample_timeout");
            const auto state = video_decoder_state(decoder.value);
            require(state != 7, "decoder_stream_failed");
            if (state == 6 || (first != Clock::time_point{} && elapsed_ms(Clock::now(), first) >= o.seconds * 1000)) {
                ended = true; break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        require(ended, "decoder_stream_timeout");
        video_decoder_destroy(decoder.value); decoder.value = nullptr;
        const auto deadline = Clock::now() + std::chrono::seconds(12);
        for (;;) {
            poll(); admit();
            bool latest{};
            { std::lock_guard lock(delivery.mutex); latest = static_cast<bool>(delivery.latest); }
            if (!pending && !latest && !scheduler.has_work()) break;
            require(Clock::now() < deadline, "ocr_drain_timeout");
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        require(!samples.empty(), "decoder_ended_without_frame");
        require(sha256(o.media) == media_hash, "media_changed_during_export");
        snapshot(); write_manifest(o, media_hash, samples, nullptr, &counts);
    } catch (const Failure& failure) {
        video_decoder_destroy(decoder.value); decoder.value = nullptr;
        snapshot(); write_manifest(o, media_hash, samples, failure.code, &counts); throw;
    } catch (...) {
        video_decoder_destroy(decoder.value); decoder.value = nullptr;
        snapshot(); write_manifest(o, media_hash, samples, "export_processing_failed", &counts); throw;
    }
}
int run(int argc, wchar_t** argv) {
    if (argc == 2 && std::wstring(argv[1]) == L"--help") {
        std::cout << "Explicit offline development review export. Run from repository root.\n"
            "--run --media ABS --vlc ABS --output ABS_NEW_SESSION --start SECONDS --count 1..12 --interval 0.1..60\n"
            "--roi x,y,width,height --executable ABS --tessdata ABS [--profile baseline|glyph_mask_v3]\n"
            "Continuous alternative: --continuous --seconds 1..60 [--sample-ms 500..5000, default 1000] instead of --count/--interval.\n"
            "Continuous mode requires baseline and at most 64 observations; one decoder, unconfirmed raw OCR only.\n"
            "Output is private PPM + JSON under build/translation-prototype; no translation or quality claim.\n";
        return 0;
    }
    const auto o = parse(argc, argv);
    const auto media_hash = sha256(o.media);
    fs::create_directories(o.output.parent_path());
    require(fs::create_directory(o.output), "output_creation_failed");
    std::vector<std::string> samples;
    try {
        write_manifest(o, media_hash, samples, "export_in_progress");
        windows::TesseractCliOptions provider_options{o.executable, o.tessdata, 6};
        OcrSchedulerOptions options; options.preparation_profile = o.profile;
        OcrScheduler scheduler([provider_options] { return std::make_unique<windows::TesseractCliProvider>(provider_options); }, options);
        SchedulerShutdown shutdown{scheduler}; scheduler.configure(1, 1, 1);
        if (o.continuous) {
            export_continuous(o, media_hash, samples, scheduler);
            std::cout << "export_complete samples=" << samples.size() << " quality=unverified\n";
            return 0;
        }
        for (unsigned i = 0; i < o.count; ++i) {
            const auto seek = o.start + i * o.interval;
            std::optional<std::int64_t> approximate;
            auto frame = sample(o, i, seek, approximate);
            std::ostringstream id; id << "sample_" << std::setfill('0') << std::setw(3) << i + 1;
            const auto filename = id.str() + ".ppm";
            save_ppm(o.output / filename, *frame);
            const auto frame_hash = sha256(o.output / filename);
            const auto start = Clock::now();
            std::vector<RegionUpdate> batch; batch.push_back({0, 1, o.roi, crop_frame(*frame, o.roi)});
            scheduler.submit(std::move(batch));
            std::optional<OcrCompletion> completion;
            const auto deadline = Clock::now() + std::chrono::seconds(12);
            while (Clock::now() < deadline) {
                completion = scheduler.poll(); if (completion || !scheduler.has_work()) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            OcrResult result;
            if (completion) result = std::move(completion->result);
            else { result.status = scheduler.region_state(0).status.value_or(OcrStatus::timeout); }
            const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
            std::ostringstream row; row << std::setprecision(15)
                << "{\"id\":" << json_string(id.str()) << ",\"requested_seek_seconds\":" << seek
                << ",\"approximate_player_ms\":" << (approximate ? std::to_string(*approximate) : "null")
                << ",\"source_pts\":null,\"frame_file\":" << json_string(filename) << ",\"frame_sha256\":" << json_string(frame_hash)
                << ",\"roi\":" << region_json(o.roi) << ",\"ocr\":{\"status\":" << json_string(status_name(result.status))
                << ",\"raw_text\":" << json_string(result.text_utf8) << ",\"profile\":" << json_string(o.profile_name)
                << ",\"elapsed_ms\":" << elapsed << ",\"prepared_bounds\":"
                << (result.prepared_bounds ? region_json(*result.prepared_bounds) : "null") << "}}";
            samples.push_back(row.str());
            write_manifest(o, media_hash, samples, "export_in_progress");
            std::cout << "sample_completed=" << i + 1 << " ocr_status=" << status_name(result.status) << '\n';
            require(result.status == OcrStatus::success, "ocr_sample_failed");
        }
        require(sha256(o.media) == media_hash, "media_changed_during_export");
        write_manifest(o, media_hash, samples, nullptr);
    } catch (const Failure& failure) { if (!o.continuous) write_manifest(o, media_hash, samples, failure.code); throw; }
    catch (...) { if (!o.continuous) write_manifest(o, media_hash, samples, "export_processing_failed"); throw; }
    std::cout << "export_complete samples=" << samples.size() << " quality=unverified\n"; return 0;
}
}
int main() {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    int argc{}; auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) { std::cerr << "argument_decoding_failed\n"; return 2; }
    int result = 1;
    try { result = run(argc, argv); }
    catch (const Failure& failure) { std::cerr << failure.code << '\n'; }
    catch (...) { std::cerr << "export_setup_or_processing_failed\n"; }
    LocalFree(argv); return result;
}
