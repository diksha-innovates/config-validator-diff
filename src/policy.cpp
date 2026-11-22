#include "cvd/policy.hpp"

#include <stdexcept>

namespace cvd {

std::string SeverityToString(Severity severity) {
    switch (severity) {
        case Severity::Info: return "info";
        case Severity::Warn: return "warn";
        case Severity::Critical: return "critical";
    }
    throw std::invalid_argument("unknown Severity enum value");
}

Severity SeverityFromString(const std::string& text) {
    if (text == "info") return Severity::Info;
    if (text == "warn") return Severity::Warn;
    if (text == "critical") return Severity::Critical;
    throw std::invalid_argument("severity must be one of info/warn/critical, got: " + text);
}

SeverityPolicy SeverityPolicy::Default() { return SeverityPolicy{}; }

SeverityPolicy SeverityPolicy::FromJson(const nlohmann::json& policy_def) {
    SeverityPolicy policy;
    if (policy_def.contains("default") && policy_def.at("default").is_string()) {
        policy.default_severity_ = SeverityFromString(policy_def.at("default").get<std::string>());
    }
    if (policy_def.contains("rules") && policy_def.at("rules").is_array()) {
        for (const auto& rule_json : policy_def.at("rules")) {
            if (!rule_json.is_object() || !rule_json.contains("path") ||
                !rule_json.contains("severity")) {
                throw std::invalid_argument("policy rule must have 'path' and 'severity'");
            }
            Rule rule;
            rule.glob = ParseGlobString(rule_json.at("path").get<std::string>());
            rule.severity = SeverityFromString(rule_json.at("severity").get<std::string>());
            policy.rules_.push_back(std::move(rule));
        }
    }
    return policy;
}

Severity SeverityPolicy::Classify(const PointerSegments& path) const {
    for (const auto& rule : rules_) {
        if (PointerMatchesGlob(path, rule.glob)) {
            return rule.severity;
        }
    }
    return default_severity_;
}

}  // namespace cvd
