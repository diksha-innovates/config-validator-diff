#include "cvd/diff.hpp"

#include <algorithm>
#include <set>

namespace cvd {

namespace {

bool IsIgnored(const PointerSegments& path, const std::vector<PointerSegments>& ignore_globs) {
    return std::any_of(ignore_globs.begin(), ignore_globs.end(),
                        [&](const PointerSegments& glob) { return PointerMatchesGlob(path, glob); });
}

void DiffNode(const nlohmann::json& old_value, const nlohmann::json& new_value,
              const PointerSegments& path, const std::vector<PointerSegments>& ignore_globs,
              std::vector<DiffEntry>& out) {
    if (IsIgnored(path, ignore_globs)) {
        return;
    }
    if (old_value == new_value) {
        return;
    }

    if (old_value.type() != new_value.type()) {
        out.push_back({path, DiffKind::Modified, old_value, new_value});
        return;
    }

    if (old_value.is_object()) {
        std::set<std::string> keys;
        for (const auto& [k, v] : old_value.items()) {
            (void)v;
            keys.insert(k);
        }
        for (const auto& [k, v] : new_value.items()) {
            (void)v;
            keys.insert(k);
        }
        for (const auto& key : keys) {
            PointerSegments child_path = AppendSegment(path, key);
            if (IsIgnored(child_path, ignore_globs)) {
                continue;
            }
            bool in_old = old_value.contains(key);
            bool in_new = new_value.contains(key);
            if (in_old && !in_new) {
                out.push_back({child_path, DiffKind::Removed, old_value.at(key), nullptr});
            } else if (!in_old && in_new) {
                out.push_back({child_path, DiffKind::Added, nullptr, new_value.at(key)});
            } else {
                DiffNode(old_value.at(key), new_value.at(key), child_path, ignore_globs, out);
            }
        }
        return;
    }

    if (old_value.is_array()) {
        std::size_t max_len = std::max(old_value.size(), new_value.size());
        for (std::size_t i = 0; i < max_len; i++) {
            PointerSegments child_path = AppendIndex(path, i);
            if (IsIgnored(child_path, ignore_globs)) {
                continue;
            }
            if (i >= old_value.size()) {
                out.push_back({child_path, DiffKind::Added, nullptr, new_value.at(i)});
            } else if (i >= new_value.size()) {
                out.push_back({child_path, DiffKind::Removed, old_value.at(i), nullptr});
            } else {
                DiffNode(old_value.at(i), new_value.at(i), child_path, ignore_globs, out);
            }
        }
        return;
    }

    // Scalar leaf of the same type, already known unequal above.
    out.push_back({path, DiffKind::Modified, old_value, new_value});
}

}  // namespace

std::vector<DiffEntry> DiffJson(const nlohmann::json& old_value, const nlohmann::json& new_value,
                                 const std::vector<PointerSegments>& ignore_globs) {
    std::vector<DiffEntry> out;
    DiffNode(old_value, new_value, {}, ignore_globs, out);
    return out;
}

}  // namespace cvd
