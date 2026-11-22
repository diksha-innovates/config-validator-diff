#include "cvd/json_loader.hpp"

#include <string>

#include <gtest/gtest.h>

using namespace cvd;

TEST(JsonLoader, ParsesValidJson) {
    auto result = ParseJsonText(R"({"a": 1, "b": [1,2,3]})");
    ASSERT_TRUE(result.Ok());
    EXPECT_EQ(result.value["a"], 1);
}

TEST(JsonLoader, ReportsLineAndColumnOnFirstLine) {
    auto result = ParseJsonText(R"({"a": )");
    ASSERT_EQ(result.error_kind, LoadErrorKind::ParseError);
    EXPECT_NE(result.error_message.find("line 1"), std::string::npos);
}

TEST(JsonLoader, ReportsCorrectLineForMultilineInput) {
    std::string text =
        "{\n"
        "  \"a\": 1,\n"
        "  \"b\": ,\n"  // syntax error on line 3
        "  \"c\": 3\n"
        "}\n";
    auto result = ParseJsonText(text);
    ASSERT_EQ(result.error_kind, LoadErrorKind::ParseError);
    EXPECT_NE(result.error_message.find("line 3"), std::string::npos);
}

TEST(JsonLoader, MissingFileIsIoError) {
    auto result = LoadJsonFile("/nonexistent/path/does/not/exist.json");
    EXPECT_EQ(result.error_kind, LoadErrorKind::IoError);
    EXPECT_FALSE(result.Ok());
}

TEST(JsonLoader, NoSilentCoercionOfNumberLikeStrings) {
    auto result = ParseJsonText(R"({"a": "5"})");
    ASSERT_TRUE(result.Ok());
    EXPECT_TRUE(result.value["a"].is_string());
    EXPECT_FALSE(result.value["a"].is_number());
}
