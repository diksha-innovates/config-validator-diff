#include "cvd/json_pointer.hpp"

#include <gtest/gtest.h>

using namespace cvd;

TEST(JsonPointer, EmptySegmentsIsRoot) {
    EXPECT_EQ(PointerToString({}), "");
}

TEST(JsonPointer, BasicSegments) {
    EXPECT_EQ(PointerToString({"a", "b", "0"}), "/a/b/0");
}

TEST(JsonPointer, EscapesTildeAndSlash) {
    EXPECT_EQ(PointerToString({"a/b", "c~d"}), "/a~1b/c~0d");
}

TEST(JsonPointer, AppendSegmentAndIndex) {
    PointerSegments base = {"a"};
    EXPECT_EQ(PointerToString(AppendSegment(base, "b")), "/a/b");
    EXPECT_EQ(PointerToString(AppendIndex(base, 3)), "/a/3");
    EXPECT_EQ(PointerToString(base), "/a");  // base unmodified
}

TEST(JsonPointer, ParseGlobStringRoundTrips) {
    EXPECT_EQ(ParseGlobString("/a/b/*"), (PointerSegments{"a", "b", "*"}));
    EXPECT_EQ(ParseGlobString(""), PointerSegments{});
    EXPECT_EQ(ParseGlobString("/"), PointerSegments{});
}

TEST(JsonPointer, ParseGlobStringUnescapes) {
    EXPECT_EQ(ParseGlobString("/a~1b/c~0d"), (PointerSegments{"a/b", "c~d"}));
}

TEST(JsonPointer, MatchesGlobExact) {
    EXPECT_TRUE(PointerMatchesGlob({"a", "b"}, {"a", "b"}));
    EXPECT_FALSE(PointerMatchesGlob({"a", "c"}, {"a", "b"}));
}

TEST(JsonPointer, MatchesGlobWildcard) {
    EXPECT_TRUE(PointerMatchesGlob({"a", "0", "timestamp"}, {"a", "*", "timestamp"}));
    EXPECT_TRUE(PointerMatchesGlob({"a", "99", "timestamp"}, {"a", "*", "timestamp"}));
    EXPECT_FALSE(PointerMatchesGlob({"a", "0", "value"}, {"a", "*", "timestamp"}));
}

TEST(JsonPointer, MatchesGlobRequiresSameLength) {
    EXPECT_FALSE(PointerMatchesGlob({"a", "b", "c"}, {"a", "*"}));
    EXPECT_FALSE(PointerMatchesGlob({"a"}, {"a", "*"}));
}
