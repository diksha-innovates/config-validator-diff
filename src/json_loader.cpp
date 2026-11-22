#include "cvd/json_loader.hpp"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <utility>

namespace cvd {

namespace {

// nlohmann::json reports a 1-based byte offset for parse errors. Converts
// that into a 1-based (line, column) pair by scanning the original text,
// since that's far more actionable in an error message than a raw offset.
std::pair<std::size_t, std::size_t> ByteOffsetToLineCol(const std::string& text,
                                                          std::size_t byte_offset_1based) {
    std::size_t target = byte_offset_1based == 0 ? 0 : byte_offset_1based - 1;
    target = std::min(target, text.size());

    std::size_t line = 1;
    std::size_t last_newline = static_cast<std::size_t>(-1);
    for (std::size_t i = 0; i < target; i++) {
        if (text[i] == '\n') {
            line++;
            last_newline = i;
        }
    }
    std::size_t column = target - last_newline;
    return {line, column};
}

}  // namespace

LoadResult ParseJsonText(const std::string& text) {
    LoadResult result;
    try {
        result.value = nlohmann::json::parse(text);
        result.error_kind = LoadErrorKind::None;
    } catch (const nlohmann::json::parse_error& ex) {
        auto [line, col] = ByteOffsetToLineCol(text, static_cast<std::size_t>(ex.byte));
        std::ostringstream oss;
        oss << "invalid JSON at line " << line << ", column " << col << ": " << ex.what();
        result.error_kind = LoadErrorKind::ParseError;
        result.error_message = oss.str();
    }
    return result;
}

LoadResult LoadJsonFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        LoadResult result;
        result.error_kind = LoadErrorKind::IoError;
        result.error_message = "cannot open file: " + path;
        return result;
    }
    std::ostringstream buf;
    buf << in.rdbuf();
    if (in.bad()) {
        LoadResult result;
        result.error_kind = LoadErrorKind::IoError;
        result.error_message = "error reading file: " + path;
        return result;
    }
    return ParseJsonText(buf.str());
}

}  // namespace cvd
