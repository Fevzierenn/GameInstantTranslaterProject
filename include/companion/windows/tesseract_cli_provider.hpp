#pragma once
#include "companion/ocr.hpp"
#include <filesystem>

namespace companion::windows {
struct TesseractCliOptions {
    // Explicit absolute local paths. No PATH search, shell or engine discovery.
    std::filesystem::path executable;
    std::filesystem::path tessdata_directory;
    unsigned page_segmentation_mode = 6; // Supported choices: 6, 7, 11; language: eng.
};

// Worker-thread owned, single invocation at a time. All process/pipe resources
// are invocation-local; no child or image reference survives recognize().
class TesseractCliProvider final : public OcrProvider {
public:
    explicit TesseractCliProvider(TesseractCliOptions options);
    OcrResult recognize(const OcrInput& input, std::stop_token stop,
        std::chrono::steady_clock::time_point deadline) override;
private:
    TesseractCliOptions options_;
};
}
