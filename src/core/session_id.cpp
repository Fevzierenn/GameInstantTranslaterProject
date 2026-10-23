#include "companion/session_id.hpp"
#include <atomic>
#include <limits>
#include <stdexcept>
namespace companion {
std::uint64_t allocate_session_id() {
    static std::atomic<std::uint64_t> next{0};
    auto current = next.load();
    do {
        if (current == std::numeric_limits<std::uint64_t>::max()) { throw std::overflow_error("Session IDs exhausted"); }
    } while (!next.compare_exchange_weak(current, current + 1));
    return current + 1;
}
}
