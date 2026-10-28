#include "companion/subtitle_presentation.hpp"
#include <iostream>
#include <limits>
#include <stdexcept>
#include <thread>
#include <utility>

using namespace companion;
namespace {
using Clock = std::chrono::steady_clock;
using Phase = SubtitlePresentationPhase;
using namespace std::chrono_literals;
void check(bool value, const char* message) {
    if (!value) { throw std::runtime_error(message); }
}
template<class F> void rejects(F action) {
    try { action(); } catch (const std::exception&) { return; }
    throw std::runtime_error("Expected exception");
}
Clock::time_point at(std::int64_t milliseconds) { return Clock::time_point{} + std::chrono::milliseconds(milliseconds); }
struct Fixture {
    Clock::time_point now = at(0);
    SubtitlePresentation presentation;
    Fixture() : presentation(options()) { presentation.configure(7, 11, 3, 3); }
    SubtitlePresentationOptions options() {
        SubtitlePresentationOptions result;
        result.now = [this] { return now; };
        return result;
    }
    OcrResult result(std::uint64_t sequence, std::int64_t acquired_ms, std::string text,
        OcrStatus status = OcrStatus::success, std::size_t region = 0) {
        return {{7, 11, 3, sequence, region}, status, std::move(text), at(acquired_ms), 0ms};
    }
    void send(std::uint64_t sequence, std::int64_t acquired_ms, std::string text,
        OcrStatus status = OcrStatus::success, std::size_t region = 0) {
        now = at(acquired_ms);
        check(presentation.consume(result(sequence, acquired_ms, std::move(text), status, region)), "Accept observation");
    }
    SubtitlePresentationState view(std::size_t region = 0) { return presentation.region_state(region); }
};
void immediate_agreement_and_replacement() {
    Fixture f;
    check(f.view().phase == Phase::waiting && !f.view().latest_observation_status, "Initial state waiting");
    f.send(1, 0, "First\nSecond");
    const auto retained = f.view();
    check(retained.phase == Phase::provisional && retained.consistency_count == 1 &&
        retained.text_utf8 == "First\nSecond", "Whole multiline observation immediately provisional");
    f.send(2, 100, "First\nSecond");
    check(f.view().phase == Phase::temporal_agreement && f.view().consistency_count == 2 &&
        f.view().displayed_identity->sequence_id == 2 && f.view().acquired_at == at(100), "Second distinct exact sample agrees");
    f.send(3, 200, "First\nSecond");
    check(f.view().consistency_count == 2, "Agreement count capped at two");
    f.send(4, 300, "First");
    check(f.view().text_utf8 == "First" && f.view().phase == Phase::provisional, "Shorter partial replaces whole observation");
    f.send(5, 400, "First\nSecond");
    check(f.view().text_utf8 == "First\nSecond" && f.view().phase == Phase::provisional, "Full after partial is distinct");
    f.send(6, 500, "Other\nSecond");
    check(f.view().text_utf8 == "Other\nSecond", "No text union across observations");
    check(retained.text_utf8 == "First\nSecond" && retained.displayed_identity->sequence_id == 1,
        "Snapshot independently owns original data");
}
void a_b_a_and_empty_policy() {
    Fixture f;
    f.send(1, 0, "A"); f.send(2, 100, "B"); f.send(3, 200, "A");
    check(f.view().phase == Phase::provisional && f.view().consistency_count == 1, "A/B/A does not agree");
    const auto display = f.view();
    f.send(4, 300, "");
    const auto first_empty = f.view();
    check(first_empty.text_utf8 == "A" && first_empty.phase == Phase::provisional &&
        first_empty.consistency_count == 0 && first_empty.displayed_identity == display.displayed_identity &&
        first_empty.acquired_at == display.acquired_at && first_empty.display_expires_at == display.display_expires_at,
        "One empty retains fresh display without freshness renewal");
    check(first_empty.latest_observation_identity->sequence_id == 4 &&
        first_empty.latest_observation_status == OcrStatus::success &&
        first_empty.latest_observation_acquired_at == at(300), "Empty observation provenance independent of display");
    f.send(5, 400, "");
    check(f.view().phase == Phase::empty && f.view().text_utf8.empty() && !f.view().displayed_identity &&
        !f.view().acquired_at && !f.view().display_expires_at, "Two accepted empty samples clear displayed provenance");
    f.send(6, 500, "A");
    check(f.view().phase == Phase::provisional, "Nonempty after empties immediately provisional");
    f.send(7, 600, ""); f.send(8, 700, "A");
    check(f.view().phase == Phase::provisional && f.view().consistency_count == 1, "Empty breaks equal nonempty streak");
    f.send(9, 800, "");
    check(f.view().text_utf8 == "A", "New nonempty breaks empty streak");
    Fixture empty;
    empty.send(1, 0, "");
    check(empty.view().phase == Phase::empty, "First empty without held display is empty");
}
void failures_break_streaks_without_renewal() {
    Fixture f;
    f.send(1, 0, "A"); f.send(2, 100, "A");
    const auto agreed = f.view();
    f.send(3, 200, "", OcrStatus::process_failure);
    check(f.view().text_utf8 == "A" && f.view().phase == Phase::provisional &&
        f.view().consistency_count == 0 && f.view().displayed_identity == agreed.displayed_identity &&
        f.view().display_expires_at == agreed.display_expires_at &&
        f.view().latest_observation_status == OcrStatus::process_failure, "Failure retains display and separates provenance");
    f.send(4, 300, "A");
    check(f.view().phase == Phase::provisional && f.view().consistency_count == 1, "A/failure/A remains provisional");
    f.send(5, 400, ""); f.send(6, 500, "", OcrStatus::timeout); f.send(7, 600, "");
    check(f.view().text_utf8 == "A", "Empty/failure/empty does not clear");
    const OcrStatus failures[] = {OcrStatus::cancelled, OcrStatus::timeout, OcrStatus::unavailable,
        OcrStatus::invalid_input, OcrStatus::invalid_output, OcrStatus::output_limit,
        OcrStatus::process_failure, OcrStatus::resource_limit, OcrStatus::expired};
    std::uint64_t sequence = 8;
    std::int64_t acquired = 700;
    for (auto status : failures) {
        f.send(sequence++, acquired, "", status); acquired += 10;
        check(f.view().text_utf8 == "A" && f.view().display_expires_at == at(1800), "No failure renews display TTL");
    }
    f.now = at(1800);
    check(f.view().phase == Phase::expired && f.view().latest_observation_status == OcrStatus::expired,
        "Failure metadata persists through expiry without fabricated empty success");
}
void acquisition_ttl_without_frames() {
    Fixture f;
    f.now = at(1400);
    check(f.presentation.consume(f.result(1, 0, "brief")), "Delayed accepted sample");
    check(f.view().phase == Phase::provisional && f.view().display_expires_at == at(1500), "TTL uses acquisition not completion");
    f.now = at(1499);
    check(f.view().text_utf8 == "brief", "Fresh until exact boundary");
    f.now = at(1500);
    check(f.view().phase == Phase::expired && f.view().text_utf8.empty() && !f.view().displayed_identity &&
        f.view().latest_observation_identity->sequence_id == 1 && f.view().latest_observation_status == OcrStatus::success,
        "No frames or results required for expiry; latest success remains observation");
    f.now = at(1600);
    check(f.presentation.consume(f.result(2, 100, "brief")), "Late accepted successful metadata");
    check(f.view().phase == Phase::expired && f.view().text_utf8.empty() && f.view().consistency_count == 0,
        "Success already expired at consume cannot display or vote");
    f.send(3, 1700, "brief");
    check(f.view().phase == Phase::provisional && f.view().consistency_count == 1, "Expired prior equality cannot confirm");
    Fixture empty;
    empty.send(1, 0, "A"); empty.send(2, 1499, ""); empty.now = at(1500);
    check(empty.view().phase == Phase::expired, "One empty cannot extend text TTL");
    Fixture unseen_expiry;
    unseen_expiry.send(1, 0, "A");
    unseen_expiry.send(2, 1500, "A");
    check(unseen_expiry.view().phase == Phase::provisional && unseen_expiry.view().consistency_count == 1,
        "Consume expires prior display before considering equality, even without intermediate snapshots");
}
void identity_ordering_reset_and_regions() {
    Fixture f;
    f.send(10, 0, "A"); f.now = at(100);
    auto bad = f.result(11, 100, "bad");
    for (int field = 0; field != 4; ++field) {
        auto foreign = bad;
        if (field == 0) { ++foreign.identity.session_id; }
        if (field == 1) { ++foreign.identity.generation; }
        if (field == 2) { ++foreign.identity.ocr_epoch; }
        if (field == 3) { foreign.identity.region_index = 3; }
        check(!f.presentation.consume(foreign), "Reject foreign identities");
    }
    bad.identity.sequence_id = 10;
    check(!f.presentation.consume(bad), "Reject duplicate sequence");
    bad.identity.sequence_id = 9;
    check(!f.presentation.consume(bad), "Reject regressive sequence");
    bad = f.result(11, 0, "A");
    check(!f.presentation.consume(bad), "Equal acquisition cannot agree or renew freshness");
    bad.acquired_at = at(-1);
    check(!f.presentation.consume(bad), "Reject regressive acquisition");
    bad.acquired_at = at(101);
    check(!f.presentation.consume(bad), "Reject future acquisition");
    bad.acquired_at = at(100); bad.sample_age = -1ms;
    check(!f.presentation.consume(bad), "Reject negative age metadata");
    check(f.view().latest_observation_identity->sequence_id == 10 && f.view().text_utf8 == "A", "Rejected inputs do not update observation or display");
    f.send(11, 100, "A");
    check(f.view().phase == Phase::temporal_agreement, "Rejected inputs do not break valid streak");
    f.send(1, 110, "Other", OcrStatus::success, 1);
    check(f.view().text_utf8 == "A" && f.view(1).text_utf8 == "Other" && f.view(2).phase == Phase::waiting,
        "Region order and display state independent");
    f.presentation.reset();
    check(f.view().phase == Phase::waiting && !f.view().latest_observation_identity, "Reset clears all metadata immediately");
    check(!f.presentation.consume(f.result(12, 110, "old")), "Reset refuses input until explicit epoch configure");
    f.presentation.configure(7, 11, 4, 1);
    check(!f.presentation.consume(f.result(12, 110, "old")), "New epoch rejects old epoch");
    auto current = f.result(1, 110, "new"); current.identity.ocr_epoch = 4;
    check(f.presentation.consume(current) && f.view().text_utf8 == "new", "New epoch accepts fresh sequence baseline");
    rejects([&] { f.presentation.region_state(1); });
    f.presentation.configure(8, 12, 5, 0);
    rejects([&] { f.presentation.region_state(0); });
}
void bounds_utf8_and_ownership() {
    Fixture f;
    const std::string unicode = "\xc4\xb0\xc5\x9f\xc4\xb1k\n\xf0\x9f\x8c\x99";
    f.send(1, 0, unicode);
    check(f.view().text_utf8 == unicode, "UTF8 and line breaks preserved byte-for-byte");
    f.now = at(100);
    const std::string invalid[] = {"\xc0\x80", "\xed\xa0\x80", "\xf4\x90\x80\x80", "\xe2\x82", "\x80"};
    for (const auto& text : invalid) { check(!f.presentation.consume(f.result(2, 100, text)), "Reject malformed UTF8"); }
    check(!f.presentation.consume(f.result(2, 100, std::string(64 * 1024 + 1, 'x'))), "Reject text over hard bound");
    check(!f.presentation.consume(f.result(2, 100, "not failure text", OcrStatus::timeout)), "Reject failure with text");
    f.send(2, 100, std::string(64 * 1024, 'x'));
    check(f.view().text_utf8.size() == 64 * 1024, "Exact byte limit accepted");
    f.send(3, 200, "short");
    check(f.view().text_utf8 == "short", "Maximal text replacement retains no history");
    auto options = f.options(); options.max_text_bytes = 3;
    SubtitlePresentation small(options); small.configure(7, 11, 3, 1);
    check(!small.consume(f.result(1, 200, "four")), "Configured smaller byte limit enforced");
    check(small.consume(f.result(1, 200, "abc")), "Configured exact limit accepted");
    options = f.options(); options.max_text_bytes = 0; rejects([&] { SubtitlePresentation invalid_options(options); });
    options.max_text_bytes = 64 * 1024 + 1; rejects([&] { SubtitlePresentation invalid_options(options); });
    options = f.options(); options.display_ttl = 0ms; rejects([&] { SubtitlePresentation invalid_options(options); });
    options.display_ttl = std::chrono::hours(24) + 1ms; rejects([&] { SubtitlePresentation invalid_options(options); });
    options = f.options(); options.now = {}; rejects([&] { SubtitlePresentation invalid_options(options); });
    rejects([&] { f.presentation.configure(7, 11, 3, 4); });
    bool thread_rejected = false;
    std::thread other([&] { try { f.presentation.region_state(0); } catch (const std::logic_error&) { thread_rejected = true; } });
    other.join();
    check(thread_rejected, "Foreign thread rejected");
}
void clock_extremes() {
    Fixture f;
    f.now = Clock::time_point::max() - 500ms;
    auto near_max = f.result(1, 0, "A"); near_max.acquired_at = f.now;
    check(f.presentation.consume(near_max) && f.view().display_expires_at == Clock::time_point::max(),
        "Acquisition plus TTL saturates at maximum without overflow");
    f.now = Clock::time_point::max();
    check(f.view().phase == Phase::expired, "Saturated boundary expires");
    f.presentation.configure(7, 11, 3, 3);
    f.now = Clock::time_point::min();
    auto near_min = f.result(1, 0, "B"); near_min.acquired_at = f.now;
    check(f.presentation.consume(near_min) && f.view().display_expires_at == Clock::time_point::min() + 1500ms,
        "Minimum acquisition safely advances TTL");
    f.now = Clock::time_point::max();
    check(f.view().phase == Phase::expired, "Full signed clock range safely expires without subtraction");
    f.presentation.configure(7, 11, 3, 3);
    check(f.presentation.consume(near_min) && f.view().phase == Phase::expired && f.view().text_utf8.empty(),
        "Ancient accepted metadata cannot overflow into fresh display");
}
}
int main() {
    try {
        immediate_agreement_and_replacement();
        a_b_a_and_empty_policy();
        failures_break_streaks_without_renewal();
        acquisition_ttl_without_frames();
        identity_ordering_reset_and_regions();
        bounds_utf8_and_ownership();
        clock_extremes();
        std::cout << "Subtitle presentation deterministic tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Subtitle presentation test failure: " << error.what() << '\n';
        return 1;
    }
}
