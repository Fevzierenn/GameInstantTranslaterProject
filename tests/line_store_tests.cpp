#include "companion/line_store.hpp"
#include "companion/live_text.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>

using namespace companion;
namespace {
void check(bool value, const char* message) {
    if (!value) { throw std::runtime_error(message); }
}
std::string read(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    std::ostringstream text;
    text << input.rdbuf();
    return text.str();
}
struct Directory {
    std::filesystem::path path = std::filesystem::temp_directory_path() /
        ("companion-lines-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Directory() { std::filesystem::create_directory(path); }
    ~Directory() { std::error_code ignored; std::filesystem::remove_all(path, ignored); }
};
struct CountingProvider final : TranslationProvider {
    int* calls;
    explicit CountingProvider(int* count) : calls(count) {}
    TranslationResult translate(const TranslationInput& input, std::stop_token,
        std::chrono::steady_clock::time_point) override {
        ++*calls;
        if (input.source_text == "fail") { return {input.identity, TranslationStatus::network_error, {}}; }
        return {input.identity, TranslationStatus::success, "tr:" + input.source_text};
    }
};
void memory_tests(const Directory& directory) {
    const std::string tricky = "Line\\one\n\tüç\r";
    check(unescape_field(escape_field(tricky)) == tricky, "Escaping lost text");
    check(escape_field(tricky).find_first_of("\t\n\r") == std::string::npos, "Separator left in a field");
    const auto path = directory.path / "memory.tsv";
    {
        TranslationMemory memory(path);
        check(!memory.find(tricky), "Empty memory answered");
        memory.remember(tricky, "çeviri");
        memory.remember(tricky, "other");
        memory.remember("Get down!", "Yere yat!");
    }
    std::ofstream(path, std::ios::binary | std::ios::app) << "no tab\n\tno source\ntoo\tmany\ttabs\ncut\tof";
    TranslationMemory reopened(path);
    check(reopened.size() == 2 && reopened.find(tricky) == "çeviri", "Memory not kept or damage accepted");
    TranslationMemory small(path, 1);
    check(small.size() == 1 && small.find("Get down!") && read(path) == "Get down!\tYere yat!\n", "Oldest line kept");
    TranslationMemory missing(directory.path / "absent" / "memory.tsv");
    missing.remember("a", "b");
    check(missing.find("a") == "b", "Unwritable memory lost the session copy");
}
void provider_tests(const Directory& directory) {
    int calls = 0;
    const auto ask = [&](const char* text) {
        LiveTranslationProvider provider(std::make_unique<CountingProvider>(&calls), 4,
            std::make_unique<TranslationMemory>(directory.path / "provider.tsv"));
        TranslationInput input;
        input.source_text = text;
        input.identity.sequence_id = 7;
        return provider.translate(input, {}, {});
    };
    check(!ask("hello").from_cache && calls == 1, "First request not sent");
    const auto kept = ask("hello");
    check(kept.from_cache && kept.text_utf8 == "tr:hello" && kept.identity.sequence_id == 7 && calls == 1,
        "New session billed a known line");
    ask("fail"); ask("fail");
    check(calls == 3, "Failure was remembered");
}
void history_tests(const Directory& directory) {
    const auto path = directory.path / "history.tsv";
    LineHistory history(path);
    const std::chrono::system_clock::time_point time{std::chrono::milliseconds(1700000000123)};
    check(history.add(time, std::chrono::milliseconds(310), LineOutcome::deepl, "a\nb", "ç"), "Line not written");
    check(history.add(time, std::chrono::milliseconds(-5), LineOutcome::missed, "c", ""), "Line not written");
    check(read(path) == "1700000000123\t310\tdeepl\ta\\nb\tç\n1700000000123\t0\tmissed\tc\t\n", "Unexpected history format");
    check(!LineHistory(directory.path / "absent" / "h.tsv").add(time, {}, LineOutcome::failed, "x", ""), "Write failure hidden");
}
}
int main() {
    try {
        const Directory directory;
        memory_tests(directory);
        provider_tests(directory);
        history_tests(directory);
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
    return 0;
}
