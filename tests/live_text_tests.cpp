#include "companion/live_text.hpp"
#include <iostream>
#include <stdexcept>

using namespace companion;
namespace {
void check(bool value, const char* message) {
    if (!value) { throw std::runtime_error(message); }
}
LiveTextGate::TimePoint at(int milliseconds) {
    return LiveTextGate::TimePoint{} + std::chrono::hours(1) + std::chrono::milliseconds(milliseconds);
}
void gate_tests() {
    using Action = LiveTextAction;
    LiveTextGate gate;
    check(gate.observe("", at(0)) == Action::none, "Initial blank acted");
    check(gate.observe("Get down!", at(100)) == Action::none, "Single read submitted");
    check(gate.observe("Get down!", at(200)) == Action::submit, "Agreeing reads withheld");
    check(gate.first_seen() == at(100), "First sight not kept");
    check(gate.observe("Get down!", at(300)) == Action::none, "Repeated text resubmitted");
    check(gate.observe("Get down!", at(1200)) == Action::refresh, "Visible text not refreshed");
    check(gate.observe("Get dovn!", at(1300)) == Action::none, "One-frame misread submitted");
    check(gate.observe("Get down!", at(1400)) == Action::none, "Recovery resubmitted");
    check(gate.observe("", at(1500)) == Action::none, "Blank cleared without linger");
    check(gate.observe("Get down!", at(1600)) == Action::none, "Flicker resubmitted");
    check(gate.observe("", at(2000)) == Action::none, "Linger skipped");
    check(gate.observe("", at(3200)) == Action::clear, "Linger never ended");
    check(gate.observe("", at(3300)) == Action::none, "Cleared twice");
    check(gate.observe("a", at(4000)) == Action::none, "Unstable text sent early");
    check(gate.observe("ab", at(4500)) == Action::none, "Unstable text sent early");
    check(gate.observe("abc", at(4900)) == Action::submit, "Unstable text withheld forever");
    gate.reset();
    check(gate.observe("abc", at(5000)) == Action::none, "Reset kept state");
    check(gate.observe("abc", at(5100)) == Action::submit, "Reset suppressed new text");
    check(has_translatable_letters("12 HP") && !has_translatable_letters("12/40 $%"), "Letter check failed");
}
struct CountingProvider final : TranslationProvider {
    int* calls;
    bool* stoppable;
    std::vector<std::string>* context;
    TranslationStatus status = TranslationStatus::success;
    CountingProvider(int* c, bool* s, std::vector<std::string>* lines) : calls(c), stoppable(s), context(lines) {}
    TranslationResult translate(const TranslationInput& input, std::stop_token stop,
        std::chrono::steady_clock::time_point) override {
        ++*calls;
        *stoppable = stop.stop_possible();
        context->clear();
        for (const auto& item : input.context) { context->push_back(item.source_text); }
        const auto outcome = input.source_text == "fail" ? TranslationStatus::network_error : status;
        return {input.identity, outcome, outcome == TranslationStatus::success ? "tr:" + input.source_text : ""};
    }
};
void cache_tests() {
    int calls = 0;
    bool stoppable = true;
    std::vector<std::string> context;
    LiveTranslationProvider cache(std::make_unique<CountingProvider>(&calls, &stoppable, &context), 2);
    std::stop_source stop;
    const auto ask = [&](const char* text, std::uint64_t sequence, int time = 0, const char* scene = "s1") {
        TranslationInput input;
        input.identity.sequence_id = sequence;
        input.source_text = text;
        input.sample_id = "obs" + std::to_string(sequence);
        input.scene_id = scene;
        input.acquired_at = at(time);
        return cache.translate(input, stop.get_token(), at(0));
    };
    check(ask("a", 1).text_utf8 == "tr:a" && calls == 1 && !stoppable, "First request was cancellable");
    const auto repeated = ask("a", 2);
    check(repeated.from_cache && repeated.identity.sequence_id == 2 && calls == 1, "Repeat was billed");
    ask("b", 3); ask("a", 4); ask("c", 5); // Evicts b, the least recently used.
    ask("a", 6);
    check(calls == 3, "Recently used entry evicted");
    ask("b", 7);
    check(calls == 4, "Capacity not enforced");
    ask("fail", 8); ask("fail", 9);
    check(calls == 6, "Failure was cached");
    using Lines = std::vector<std::string>;
    ask("d", 10); ask("e", 11);
    check(context == Lines({"b", "fail", "d"}), "Preceding lines not sent as context");
    ask("f", 12, 60000);
    check(context.empty(), "Context crossed a long pause");
    ask("g", 13, 60100, "s2");
    check(context.empty(), "Context crossed a scene");
    ask("a", 14, 60200, "s2");
    stop.request_stop();
    check(ask("a", 15, 60300, "s2").status == TranslationStatus::cancelled, "Stopped request ran");
}
}
int main() {
    try { gate_tests(); cache_tests(); }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
    return 0;
}
