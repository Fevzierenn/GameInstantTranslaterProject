#pragma once
#include "companion/ocr.hpp"
#include <filesystem>
#include <memory>

namespace companion::windows {
struct LocalOcrOptions {
    std::filesystem::path python_executable, bootstrap, configuration;
};
// One worker owns the process, pipes and model lifetime. No frame/image files.
// Startup is bounded to 30 seconds off the UI thread; requests obey the caller
// deadline and cancellation. A cancelled request retires the owned process.
class LocalOcrProvider final : public OcrProvider {
public:
    explicit LocalOcrProvider(LocalOcrOptions options);
    ~LocalOcrProvider() override;
    bool available() const noexcept; // Worker-thread startup result; not OCR accuracy.
    LocalOcrProvider(const LocalOcrProvider&) = delete;
    LocalOcrProvider& operator=(const LocalOcrProvider&) = delete;
    OcrResult recognize(const OcrInput&, std::stop_token,
        std::chrono::steady_clock::time_point deadline) override;
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
