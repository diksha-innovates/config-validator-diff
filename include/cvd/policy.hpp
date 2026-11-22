#ifndef CVD_POLICY_HPP
#define CVD_POLICY_HPP

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "cvd/json_pointer.hpp"

namespace cvd {

enum class Severity { Info, Warn, Critical };

std::string SeverityToString(Severity severity);
// Throws std::invalid_argument if `text` isn't "info"/"warn"/"critical".
Severity SeverityFromString(const std::string& text);

// A severity policy classifies a diff path into info/warn/critical.
// File format:
//   {
//     "default": "critical",
//     "rules": [
//       {"path": "/metadata/*", "severity": "info"},
//       {"path": "/version", "severity": "warn"}
//     ]
//   }
// Rules are matched in file order, first match wins; a path matching no
// rule gets "default" (which itself defaults to "critical" — unclassified
// changes are not silently downgraded).
class SeverityPolicy {
public:
    static SeverityPolicy Default();
    static SeverityPolicy FromJson(const nlohmann::json& policy_def);

    Severity Classify(const PointerSegments& path) const;

private:
    struct Rule {
        PointerSegments glob;
        Severity severity;
    };
    std::vector<Rule> rules_;
    Severity default_severity_ = Severity::Critical;
};

}  // namespace cvd

#endif
