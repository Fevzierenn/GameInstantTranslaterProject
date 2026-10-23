#pragma once
#include <cstdint>
namespace companion {
// Process-wide identity shared by every source implementation.
std::uint64_t allocate_session_id();
}
