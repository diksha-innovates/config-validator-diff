#include "cvd/json_pointer.hpp"

namespace cvd {

namespace {

std::string EscapeSegment(const std::string& segment) {
    std::string out;
    out.reserve(segment.size());
    for (char c : segment) {
        if (c == '~') {
            out += "~0";
        } else if (c == '/') {
            out += "~1";
        } else {
            out += c;
        }
    }
    return out;
}

std::string UnescapeSegment(const std::string& segment) {
    std::string out;
    out.reserve(segment.size());
    for (std::size_t i = 0; i < segment.size(); i++) {
        if (segment[i] == '~' && i + 1 < segment.size()) {
            if (segment[i + 1] == '0') {
                out += '~';
                i++;
                continue;
            }
            if (segment[i + 1] == '1') {
                out += '/';
                i++;
                continue;
            }
        }
        out += segment[i];
    }
    return out;
}

}  // namespace

std::string PointerToString(const PointerSegments& segments) {
    if (segments.empty()) {
        return "";
    }
    std::string out;
    for (const auto& seg : segments) {
        out += '/';
        out += EscapeSegment(seg);
    }
    return out;
}

PointerSegments AppendSegment(const PointerSegments& base, const std::string& segment) {
    PointerSegments result = base;
    result.push_back(segment);
    return result;
}

PointerSegments AppendIndex(const PointerSegments& base, std::size_t index) {
    return AppendSegment(base, std::to_string(index));
}

PointerSegments ParseGlobString(const std::string& glob) {
    PointerSegments segments;
    if (glob.empty() || glob == "/") {
        return segments;
    }
    std::size_t start = glob.front() == '/' ? 1 : 0;
    std::string current;
    for (std::size_t i = start; i <= glob.size(); i++) {
        if (i == glob.size() || glob[i] == '/') {
            segments.push_back(UnescapeSegment(current));
            current.clear();
        } else {
            current += glob[i];
        }
    }
    return segments;
}

bool PointerMatchesGlob(const PointerSegments& path, const PointerSegments& glob) {
    if (path.size() != glob.size()) {
        return false;
    }
    for (std::size_t i = 0; i < path.size(); i++) {
        if (glob[i] != "*" && glob[i] != path[i]) {
            return false;
        }
    }
    return true;
}

}  // namespace cvd
