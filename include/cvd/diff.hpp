#ifndef CVD_DIFF_HPP
#define CVD_DIFF_HPP

#include <vector>

#include <nlohmann/json.hpp>

#include "cvd/json_pointer.hpp"

namespace cvd {

enum class DiffKind { Added, Removed, Modified };

struct DiffEntry {
    PointerSegments path;
    DiffKind kind;
    nlohmann::json old_value;  // null/unused for Added
    nlohmann::json new_value;  // null/unused for Removed
};

// Recursively diffs `old_value` against `new_value`.
//
// Object handling: the union of both objects' keys is visited in sorted
// order (deterministic regardless of input key order); a key present only
// in `new_value` is Added, only in `old_value` is Removed, in both but
// unequal recurses further.
//
// Array handling (documented limitation, not a semantic list-diff): arrays
// are compared position-by-position, i.e. index 0 of `old_value` against
// index 0 of `new_value`, and so on. Inserting an element at the front of
// an otherwise-unchanged array will therefore show every subsequent
// element as "Modified", not as a single Added entry. There is no
// LCS/edit-distance based alignment.
//
// `ignore_globs` is a list of JSON-Pointer-style glob patterns (see
// json_pointer.hpp's PointerMatchesGlob); any path matching one of them —
// and everything under it — is skipped entirely, not just omitted from
// the report after being computed.
std::vector<DiffEntry> DiffJson(const nlohmann::json& old_value, const nlohmann::json& new_value,
                                 const std::vector<PointerSegments>& ignore_globs = {});

}  // namespace cvd

#endif
