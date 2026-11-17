#pragma once
#include <iomanip>
#include <sstream>
#include <string>
#include <string_view>

namespace companion::video_review {
inline std::string json_string(std::string_view text) {
    std::ostringstream out; out << '"';
    for (const unsigned char c : text) {
        if (c == '"' || c == '\\') out << '\\' << c;
        else if (c < 32) out << "\\u00" << std::hex << std::setw(2) << std::setfill('0') << static_cast<unsigned>(c);
        else out << c;
    }
    out << '"'; return out.str();
}
}
