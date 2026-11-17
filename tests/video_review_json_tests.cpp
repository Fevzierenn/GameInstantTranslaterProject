#include "json_string.hpp"
#include <iostream>
#include <string>

int main() {
    using companion::video_review::json_string;
    // Multiline OCR and local Windows paths must remain valid JSON string
    // literals. A std::quoted overload chosen by ADL does not escape controls.
    const std::string observation = "He said \"no\".\\path\nnext\tline\r\n";
    if (json_string(observation) != "\"He said \\\"no\\\".\\\\path\\u000anext\\u0009line\\u000d\\u000a\"") return 1;
    if (json_string(std::string{}) != "\"\"") return 2;
    if (json_string(std::string("\0\x01\x1f", 3)) != "\"\\u0000\\u0001\\u001f\"") return 3;
    const std::string unicode = "\xc4\xb0\xc5\x9f\xc3\xa7";
    if (json_string(unicode) != '"' + unicode + '"') return 4;
    std::cout << "synthetic_json_serialization_checks=4 passed\n";
}
