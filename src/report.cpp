#include "cvd/report.hpp"

#include <sstream>

namespace cvd {

namespace {

std::string DiffKindToString(DiffKind kind) {
    switch (kind) {
        case DiffKind::Added: return "added";
        case DiffKind::Removed: return "removed";
        case DiffKind::Modified: return "modified";
    }
    return "unknown";
}

std::string PathOrRoot(const PointerSegments& path) {
    std::string s = PointerToString(path);
    return s.empty() ? "/" : s;
}

}  // namespace

std::string RenderValidationText(const std::vector<ValidationError>& errors) {
    std::ostringstream oss;
    if (errors.empty()) {
        oss << "Config is valid.\n";
        return oss.str();
    }
    oss << errors.size() << " validation error(s):\n";
    for (const auto& err : errors) {
        oss << "  " << PathOrRoot(err.path) << ": " << err.message << "\n";
    }
    return oss.str();
}

nlohmann::json RenderValidationJson(const std::vector<ValidationError>& errors) {
    nlohmann::json out = nlohmann::json::array();
    for (const auto& err : errors) {
        out.push_back({{"path", PointerToString(err.path)}, {"message", err.message}});
    }
    return out;
}

std::string RenderDiffText(const std::vector<DiffEntry>& entries, const SeverityPolicy& policy) {
    std::ostringstream oss;
    if (entries.empty()) {
        oss << "No differences found.\n";
        return oss.str();
    }
    oss << entries.size() << " difference(s):\n";
    for (const auto& entry : entries) {
        Severity sev = policy.Classify(entry.path);
        oss << "  [" << SeverityToString(sev) << "] " << DiffKindToString(entry.kind) << " "
            << PathOrRoot(entry.path);
        switch (entry.kind) {
            case DiffKind::Added:
                oss << ": + " << entry.new_value.dump();
                break;
            case DiffKind::Removed:
                oss << ": - " << entry.old_value.dump();
                break;
            case DiffKind::Modified:
                oss << ": " << entry.old_value.dump() << " -> " << entry.new_value.dump();
                break;
        }
        oss << "\n";
    }
    return oss.str();
}

nlohmann::json RenderDiffJson(const std::vector<DiffEntry>& entries, const SeverityPolicy& policy) {
    nlohmann::json out = nlohmann::json::array();
    for (const auto& entry : entries) {
        nlohmann::json item;
        item["path"] = PointerToString(entry.path);
        item["kind"] = DiffKindToString(entry.kind);
        item["severity"] = SeverityToString(policy.Classify(entry.path));
        if (entry.kind != DiffKind::Added) {
            item["old"] = entry.old_value;
        }
        if (entry.kind != DiffKind::Removed) {
            item["new"] = entry.new_value;
        }
        out.push_back(std::move(item));
    }
    return out;
}

}  // namespace cvd
