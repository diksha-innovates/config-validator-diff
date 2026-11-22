#include "cvd/diff.hpp"

#include <gtest/gtest.h>

using namespace cvd;
using nlohmann::json;

TEST(Diff, NoDifferencesForEqualValues) {
    json a = {{"x", 1}, {"y", "hi"}};
    json b = {{"x", 1}, {"y", "hi"}};
    EXPECT_TRUE(DiffJson(a, b).empty());
}

TEST(Diff, AddedKeyReported) {
    json old_v = {{"x", 1}};
    json new_v = {{"x", 1}, {"y", 2}};
    auto entries = DiffJson(old_v, new_v);
    ASSERT_EQ(entries.size(), 1u);
    EXPECT_EQ(entries[0].kind, DiffKind::Added);
    EXPECT_EQ(PointerToString(entries[0].path), "/y");
}

TEST(Diff, RemovedKeyReported) {
    json old_v = {{"x", 1}, {"y", 2}};
    json new_v = {{"x", 1}};
    auto entries = DiffJson(old_v, new_v);
    ASSERT_EQ(entries.size(), 1u);
    EXPECT_EQ(entries[0].kind, DiffKind::Removed);
    EXPECT_EQ(PointerToString(entries[0].path), "/y");
}

TEST(Diff, ModifiedScalarReported) {
    json old_v = {{"x", 1}};
    json new_v = {{"x", 2}};
    auto entries = DiffJson(old_v, new_v);
    ASSERT_EQ(entries.size(), 1u);
    EXPECT_EQ(entries[0].kind, DiffKind::Modified);
    EXPECT_EQ(entries[0].old_value, 1);
    EXPECT_EQ(entries[0].new_value, 2);
}

TEST(Diff, NestedObjectDiff) {
    json old_v = {{"a", {{"b", 1}}}};
    json new_v = {{"a", {{"b", 2}}}};
    auto entries = DiffJson(old_v, new_v);
    ASSERT_EQ(entries.size(), 1u);
    EXPECT_EQ(PointerToString(entries[0].path), "/a/b");
}

TEST(Diff, ArrayComparedByIndexPosition) {
    // Documented limitation: no LCS alignment. Prepending an element shifts
    // every subsequent index and shows up as "modified", not one "added".
    json old_v = {{"items", {1, 2, 3}}};
    json new_v = {{"items", {0, 1, 2, 3}}};
    auto entries = DiffJson(old_v, new_v);
    ASSERT_EQ(entries.size(), 4u);
    EXPECT_EQ(entries[0].kind, DiffKind::Modified);  // index 0: 1 -> 0
    EXPECT_EQ(entries[3].kind, DiffKind::Added);      // index 3: new element
}

TEST(Diff, TypeChangeIsModifiedNotRecursed) {
    json old_v = {{"x", {{"nested", 1}}}};
    json new_v = {{"x", "now a string"}};
    auto entries = DiffJson(old_v, new_v);
    ASSERT_EQ(entries.size(), 1u);
    EXPECT_EQ(entries[0].kind, DiffKind::Modified);
    EXPECT_EQ(PointerToString(entries[0].path), "/x");
}

TEST(Diff, IgnoreGlobSkipsWholeSubtree) {
    json old_v = {{"metadata", {{"timestamp", 1}, {"stable", "x"}}}, {"value", 1}};
    json new_v = {{"metadata", {{"timestamp", 2}, {"stable", "x"}}}, {"value", 2}};
    auto entries = DiffJson(old_v, new_v, {ParseGlobString("/metadata")});
    ASSERT_EQ(entries.size(), 1u);
    EXPECT_EQ(PointerToString(entries[0].path), "/value");
}

TEST(Diff, IgnoreGlobWithWildcardOnArrayIndex) {
    json old_v = {{"items", {{{"id", 1}, {"ts", 100}}, {{"id", 2}, {"ts", 200}}}}};
    json new_v = {{"items", {{{"id", 1}, {"ts", 999}}, {{"id", 2}, {"ts", 888}}}}};
    auto entries = DiffJson(old_v, new_v, {ParseGlobString("/items/*/ts")});
    EXPECT_TRUE(entries.empty());
}

TEST(Diff, DeterministicKeyOrderingRegardlessOfInsertionOrder) {
    json old_v = json::parse(R"({"z": 1, "a": 1})");
    json new_v = json::parse(R"({"a": 2, "z": 2})");
    auto entries = DiffJson(old_v, new_v);
    ASSERT_EQ(entries.size(), 2u);
    EXPECT_EQ(PointerToString(entries[0].path), "/a");
    EXPECT_EQ(PointerToString(entries[1].path), "/z");
}
