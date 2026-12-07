#pragma once

#include <string>

namespace JsonLite {

inline std::string trim(const std::string& s) {
    size_t start = s.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return "";
    size_t end = s.find_last_not_of(" \t\r\n");
    return s.substr(start, end - start + 1);
}

inline std::string escapeString(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c == '\\') out += "\\\\";
        else if (c == '"') out += "\\\"";
        else out += c;
    }
    return out;
}

inline std::string extractString(const std::string& content, const std::string& key) {
    std::string pattern = "\"" + key + "\"";
    size_t keyPos = content.find(pattern);
    if (keyPos == std::string::npos) return "";

    size_t colonPos = content.find(':', keyPos + pattern.size());
    if (colonPos == std::string::npos) return "";

    size_t firstQuote = content.find('"', colonPos + 1);
    if (firstQuote == std::string::npos) return "";

    size_t cur = firstQuote + 1;
    std::string out;
    while (cur < content.size()) {
        if (content[cur] == '\\' && cur + 1 < content.size()) {
            char next = content[cur + 1];
            if (next == '\\' || next == '"') {
                out += next;
                cur += 2;
                continue;
            }
        }
        if (content[cur] == '"') break;
        out += content[cur++];
    }
    return out;
}

inline bool extractNumber(const std::string& content, const std::string& key, double& outVal) {
    std::string pattern = "\"" + key + "\"";
    size_t keyPos = content.find(pattern);
    if (keyPos == std::string::npos) return false;

    size_t colonPos = content.find(':', keyPos + pattern.size());
    if (colonPos == std::string::npos) return false;

    size_t valStart = content.find_first_not_of(" \t\r\n", colonPos + 1);
    if (valStart == std::string::npos) return false;

    size_t valEnd = content.find_first_of(",}\r\n]", valStart);
    std::string numStr = trim(content.substr(valStart, valEnd == std::string::npos ? std::string::npos : valEnd - valStart));
    if (numStr.empty()) return false;

    try {
        outVal = std::stod(numStr);
        return true;
    } catch (...) {
        return false;
    }
}

} // namespace JsonLite
