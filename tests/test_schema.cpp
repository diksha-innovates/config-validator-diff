#include "cvd/schema.hpp"

#include <string>

#include <gtest/gtest.h>

using namespace cvd;
using nlohmann::json;

TEST(Schema, ValidSimpleObjectPasses) {
    json schema = {{"type", "object"},
                    {"required", {"name"}},
                    {"properties", {{"name", {{"type", "string"}}}}}};
    json value = {{"name", "diksha"}};
    EXPECT_TRUE(ValidateAgainstSchema(schema, value).empty());
}

TEST(Schema, MissingRequiredKeyReportsPointerPath) {
    json schema = {{"type", "object"}, {"required", {"name"}}};
    json value = json::object();
    auto errors = ValidateAgainstSchema(schema, value);
    ASSERT_EQ(errors.size(), 1u);
    EXPECT_EQ(PointerToString(errors[0].path), "/name");
}

TEST(Schema, WrongTypeReported) {
    json schema = {{"type", "string"}};
    json value = 5;
    auto errors = ValidateAgainstSchema(schema, value);
    ASSERT_EQ(errors.size(), 1u);
    EXPECT_NE(errors[0].message.find("expected type string"), std::string::npos);
}

TEST(Schema, IntegerTypeRejectsFloatLiteral) {
    // No silent coercion: 5.0 is a JSON float literal, not an integer.
    json schema = {{"type", "integer"}};
    json value = json::parse("5.0");
    auto errors = ValidateAgainstSchema(schema, value);
    EXPECT_EQ(errors.size(), 1u);
}

TEST(Schema, IntegerTypeAcceptsIntegerLiteral) {
    json schema = {{"type", "integer"}};
    json value = json::parse("5");
    EXPECT_TRUE(ValidateAgainstSchema(schema, value).empty());
}

TEST(Schema, MinMaxBoundaries) {
    json schema = {{"type", "number"}, {"minimum", 0}, {"maximum", 10}};
    EXPECT_TRUE(ValidateAgainstSchema(schema, json(0)).empty());
    EXPECT_TRUE(ValidateAgainstSchema(schema, json(10)).empty());
    EXPECT_EQ(ValidateAgainstSchema(schema, json(-1)).size(), 1u);
    EXPECT_EQ(ValidateAgainstSchema(schema, json(11)).size(), 1u);
}

TEST(Schema, EnumRejectsUnknownValue) {
    json schema = {{"enum", {"red", "green", "blue"}}};
    EXPECT_TRUE(ValidateAgainstSchema(schema, json("red")).empty());
    EXPECT_EQ(ValidateAgainstSchema(schema, json("purple")).size(), 1u);
}

TEST(Schema, PatternMatchesSubstring) {
    json schema = {{"type", "string"}, {"pattern", "^[a-z]+$"}};
    EXPECT_TRUE(ValidateAgainstSchema(schema, json("abc")).empty());
    EXPECT_EQ(ValidateAgainstSchema(schema, json("ABC")).size(), 1u);
}

TEST(Schema, NestedObjectValidation) {
    json schema = {{"type", "object"},
                    {"properties",
                     {{"address",
                       {{"type", "object"},
                        {"required", {"city"}},
                        {"properties", {{"city", {{"type", "string"}}}}}}}}}};
    json bad_value = {{"address", json::object()}};
    auto errors = ValidateAgainstSchema(schema, bad_value);
    ASSERT_EQ(errors.size(), 1u);
    EXPECT_EQ(PointerToString(errors[0].path), "/address/city");
}

TEST(Schema, ArrayItemsAndBounds) {
    json schema = {{"type", "array"},
                    {"minItems", 1},
                    {"maxItems", 2},
                    {"items", {{"type", "integer"}}}};
    EXPECT_TRUE(ValidateAgainstSchema(schema, json::parse("[1,2]")).empty());
    EXPECT_FALSE(ValidateAgainstSchema(schema, json::parse("[]")).empty());
    EXPECT_FALSE(ValidateAgainstSchema(schema, json::parse("[1,2,3]")).empty());
    EXPECT_FALSE(ValidateAgainstSchema(schema, json::parse(R"(["a"])")).empty());
}

TEST(Schema, ArrayItemErrorPathIncludesIndex) {
    json schema = {{"type", "array"}, {"items", {{"type", "integer"}}}};
    json value = json::parse(R"([1, "bad", 3])");
    auto errors = ValidateAgainstSchema(schema, value);
    ASSERT_EQ(errors.size(), 1u);
    EXPECT_EQ(PointerToString(errors[0].path), "/1");
}

TEST(Schema, NoTypeConstraintMeansAnythingPasses) {
    json schema = json::object();
    EXPECT_TRUE(ValidateAgainstSchema(schema, json(42)).empty());
    EXPECT_TRUE(ValidateAgainstSchema(schema, json("x")).empty());
}

TEST(Schema, TypeArrayAllowsAnyOf) {
    json schema = {{"type", {"string", "null"}}};
    EXPECT_TRUE(ValidateAgainstSchema(schema, json("x")).empty());
    EXPECT_TRUE(ValidateAgainstSchema(schema, json(nullptr)).empty());
    EXPECT_FALSE(ValidateAgainstSchema(schema, json(5)).empty());
}
