#pragma once
// 本地语法检查用：仓库自带 GTest 1.8 没有 GTEST_SKIP，补一个不跳过、只吞消息的版本。
#ifndef GTEST_SKIP
namespace ant_ui_local_test_compat
{
struct SkipSink
{
  template <typename T>
  SkipSink& operator<<(const T&)
  {
    return *this;
  }
};
}  // namespace ant_ui_local_test_compat
#define GTEST_SKIP() ::ant_ui_local_test_compat::SkipSink()
#endif
