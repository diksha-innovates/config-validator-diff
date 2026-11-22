#ifndef CVD_JSON_LOADER_HPP
#define CVD_JSON_LOADER_HPP

#include <string>

#include <nlohmann/json.hpp>

namespace cvd {

enum class LoadErrorKind { None, IoError, ParseError };

struct LoadResult {
    LoadErrorKind error_kind = LoadErrorKind::None;
    std::string error_message;  // includes "line L, column C" for ParseError
    nlohmann::json value;

    bool Ok() const { return error_kind == LoadErrorKind::None; }
};

// Reads the file at `path` and parses it as JSON. On a parse failure,
// `error_message` includes a 1-based line/column computed from the raw
// source text (nlohmann::json only reports a byte offset natively).
LoadResult LoadJsonFile(const std::string& path);

// Same as LoadJsonFile but parses already-in-memory text (used by tests
// so they don't need to touch the filesystem for every case).
LoadResult ParseJsonText(const std::string& text);

}  // namespace cvd

#endif
