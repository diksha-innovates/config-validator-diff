#include "cvd/policy.hpp"

#include <gtest/gtest.h>

using namespace cvd;
using nlohmann::json;

TEST(Policy, DefaultIsCriticalForEverything) {
    SeverityPolicy policy = SeverityPolicy::Default();
    EXPECT_EQ(policy.Classify({"anything"}), Severity::Critical);
}

TEST(Policy, FirstMatchingRuleWins) {
    json def = {{"default", "critical"},
                {"rules",
                 {{{"path", "/metadata/*"}, {"severity", "info"}},
                  {{"path", "/version"}, {"severity", "warn"}}}}};
    SeverityPolicy policy = SeverityPolicy::FromJson(def);
    EXPECT_EQ(policy.Classify({"metadata", "timestamp"}), Severity::Info);
    EXPECT_EQ(policy.Classify({"version"}), Severity::Warn);
    EXPECT_EQ(policy.Classify({"something_else"}), Severity::Critical);
}

TEST(Policy, CustomDefaultSeverity) {
    json def = {{"default", "warn"}};
    SeverityPolicy policy = SeverityPolicy::FromJson(def);
    EXPECT_EQ(policy.Classify({"x"}), Severity::Warn);
}

TEST(Policy, InvalidSeverityStringThrows) {
    json def = {{"default", "not_a_real_severity"}};
    EXPECT_THROW(SeverityPolicy::FromJson(def), std::invalid_argument);
}

TEST(Policy, RuleMissingPathOrSeverityThrows) {
    json def = {{"rules", {{{"path", "/x"}}}}};
    EXPECT_THROW(SeverityPolicy::FromJson(def), std::invalid_argument);
}

TEST(Policy, SeverityToStringAndBackRoundTrip) {
    for (Severity s : {Severity::Info, Severity::Warn, Severity::Critical}) {
        EXPECT_EQ(SeverityFromString(SeverityToString(s)), s);
    }
}
