#ifndef CVD_JSON_POINTER_HPP
#define CVD_JSON_POINTER_HPP

#include <string>
#include <vector>

namespace cvd {

// A JSON Pointer (RFC 6901) represented as unescaped path segments, e.g.
// the pointer "/a/b~1c/0" is {"a", "b/c", "0"}. Kept as segments rather
// than a raw string throughout the library so comparisons, globs, and
// path-building never have to worry about escaping until final render.
using PointerSegments = std::vector<std::string>;

// Renders segments as an RFC 6901 pointer string ("" for the root, i.e.
// empty segments). Escapes '~' -> "~0" and '/' -> "~1" per the RFC.
std::string PointerToString(const PointerSegments& segments);

// Appends a plain property-name segment.
PointerSegments AppendSegment(const PointerSegments& base, const std::string& segment);

// Appends an array index segment.
PointerSegments AppendIndex(const PointerSegments& base, std::size_t index);

// Parses a glob pattern string (same syntax as a JSON Pointer, but a
// segment that is exactly "*" matches any single segment at that
// position) into segments. Used for ignore rules and severity policy
// path patterns.
PointerSegments ParseGlobString(const std::string& glob);

// True if `path` matches `glob` segment-by-segment, where a glob segment
// of "*" matches any single path segment. Lengths must match exactly —
// there is no "**" (match any number of segments) in this subset.
bool PointerMatchesGlob(const PointerSegments& path, const PointerSegments& glob);

}  // namespace cvd

#endif
