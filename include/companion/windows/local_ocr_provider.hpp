#pragma once
#include "companion/ocr.hpp"
#include <cstdint>
#include <filesystem>
#include <memory>

namespace companion::windows {
struct LocalOcrOptions {
    std::filesystem::path python_executable, bootstrap, configuration;
};
// Observed microsecond durations; -1 marks a stage that did not run in the
// observed call. Attempted stages record elapsed time even when they fail.
struct LocalOcrStartupTiming {
    std::int64_t process_start_us = -1; // Spawn/Job/assignment cost.
    std::int64_t ready_us = -1;         // Bounded model-readiness wait.
    std::uint64_t attempts = 0;         // Construction plus request-triggered spawns.
};
struct LocalOcrStageTiming {
    std::int64_t restart_start_us = -1; // Request-triggered spawn cost.
    std::int64_t restart_ready_us = -1;  // Request-triggered readiness wait.
    std::int64_t write_us = -1;          // Request header + packed pixel write.
    std::int64_t reply_wait_us = -1;    // Child processing until status line.
    std::int64_t read_us = -1;          // Reply text bytes.
    bool restarted = false;             // This request triggered a spawn attempt.
};
// One worker owns the process, pipes and model lifetime. No frame/image files.
// Startup is bounded to 30 seconds off the UI thread; requests obey the caller
// deadline and cancellation. A cancelled request retires the owned process.
class LocalOcrProvider final : public OcrProvider {
public:
    explicit LocalOcrProvider(LocalOcrOptions options);
    ~LocalOcrProvider() override;
    bool available() const noexcept; // Worker-thread startup result; not OCR accuracy.
    // Timing is authored on the single worker thread and meaningful only when
    // read there after the corresponding call returns. It is offline process
    // observation, not recognition accuracy or end-to-end latency evidence.
    LocalOcrStartupTiming startup_timing() const noexcept;
    LocalOcrStageTiming last_request_timing() const noexcept;
    LocalOcrProvider(const LocalOcrProvider&) = delete;
    LocalOcrProvider& operator=(const LocalOcrProvider&) = delete;
    OcrResult recognize(const OcrInput&, std::stop_token,
        std::chrono::steady_clock::time_point deadline) override;
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
