// Small helpers shared by the native tests.
#pragma once
#include <string>
#include <unity.h>
#include <vector>

using Strings = std::vector<std::string>;

inline std::string joined(const Strings &v) {
  std::string out;
  for (const auto &s : v) out += (out.empty() ? "" : " ") + s;
  return out;
}

#define EXPECT_WORDS(expected, actual) TEST_ASSERT_EQUAL_STRING((expected), joined(actual).c_str())
