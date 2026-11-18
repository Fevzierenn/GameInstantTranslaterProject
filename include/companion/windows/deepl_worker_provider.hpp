#pragma once
#include "companion/translation.hpp"
#include <filesystem>
#include <memory>
#include <string>

namespace companion::windows {
// Bounded bridge to the existing warm DeepL worker. The child owns the
// credential and the network; this parent never reads keys, logs request text
// or response bodies, or falls back to another host/provider.
struct DeeplWorkerOptions {
    // Explicit absolute local paths. No PATH search, shell or discovery.
    std::filesystem::path python_executable; // Interpreter hosting the worker.
    std::filesystem::path bootstrap;         // tools/deepl_translation_worker.py.
    std::filesystem::path configuration;     // Private absolute worker config (never a key file).
    // 64-hex provider/configuration fingerprint of the worker policy. The
    // parent obtains it offline (documented query); it is identity metadata,
    // never a credential, and every response must echo it.
    std::string provider_fingerprint;
    std::size_t max_request_bytes = 32768;   // Mirrors the worker request bound.
    std::size_t max_response_bytes = 65536;  // Mirrors the worker response bound.
    std::size_t max_source_bytes = 8192;
    std::size_t max_context_entries = 4;     // Mirrors the worker earlier-source bound.
    std::size_t max_translation_bytes = 16384;
};

// One worker owns the process, pipes and request lifetime. Spawned suspended,
// assigned to a kill-on-close Job (one process) before resume; overlapped
// bounded pipe I/O; per-request integrity (identity echoed and validated);
// explicit deadlines; cooperative cancellation retires the stream so a fresh
// request can restart it. Typed provider errors keep the warm child; I/O,
// integrity and deadline failures close it.
class DeeplWorkerProvider final : public TranslationProvider {
public:
    // Throws std::invalid_argument for malformed options; a failed spawn is
    // reported as unavailability, never an exception.
    explicit DeeplWorkerProvider(DeeplWorkerOptions options);
    ~DeeplWorkerProvider() override;
    DeeplWorkerProvider(const DeeplWorkerProvider&) = delete;
    DeeplWorkerProvider& operator=(const DeeplWorkerProvider&) = delete;
    bool available() const noexcept; // Spawn result; not translation quality.
    TranslationResult translate(const TranslationInput& input, std::stop_token stop,
        std::chrono::steady_clock::time_point deadline) override;
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
