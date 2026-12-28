/**
 * @file remote_file_cache_test.cpp
 * @brief 车体文件 LRU 缓存：命中、过期、容量淘汰
 */
#include <gtest/gtest.h>

#include <QCoreApplication>

#include "ant_ui/protocol/remote_file_cache.h"

using ant_ui::protocol::RemoteFileCache;

TEST(RemoteFileCache, StoresAndLooksUp)
{
  RemoteFileCache cache;
  const QByteArray data("hello");
  cache.insert(QStringLiteral("/a.pcd"), data, 1000);

  QByteArray out;
  ASSERT_TRUE(cache.lookup(QStringLiteral("/a.pcd"), 1001, &out));
  EXPECT_EQ(out, data);
  EXPECT_EQ(cache.count(), 1);
  EXPECT_EQ(cache.bytes(), data.size());

  EXPECT_FALSE(cache.lookup(QStringLiteral("/missing"), 1001, &out));
}

TEST(RemoteFileCache, ExpiresAfterTtl)
{
  RemoteFileCache cache(64 * 1024 * 1024, 1000);
  cache.insert(QStringLiteral("/a"), "x", 5000);
  EXPECT_TRUE(cache.lookup(QStringLiteral("/a"), 5999, nullptr));
  EXPECT_FALSE(cache.lookup(QStringLiteral("/a"), 6001, nullptr));
}

TEST(RemoteFileCache, EvictsLeastRecentlyInserted)
{
  RemoteFileCache cache(10, 0);
  cache.insert(QStringLiteral("/a"), "12345", 1);
  cache.insert(QStringLiteral("/b"), "67890", 2);
  ASSERT_EQ(cache.bytes(), 10);

  // 再插一个必然触发淘汰；最先插入的 /a 应先被清掉。
  cache.insert(QStringLiteral("/c"), "abc", 3);
  EXPECT_FALSE(cache.lookup(QStringLiteral("/a"), 3, nullptr));
  EXPECT_TRUE(cache.lookup(QStringLiteral("/c"), 3, nullptr));
  EXPECT_LT(cache.bytes(), 11);
}

TEST(RemoteFileCache, KeepsOversizeItemOut)
{
  RemoteFileCache cache(4, 0);
  cache.insert(QStringLiteral("/big"), "1234567890", 1);
  EXPECT_EQ(cache.count(), 0);
  EXPECT_EQ(cache.bytes(), 0);
}

TEST(RemoteFileCache, ClearAndSetLimits)
{
  RemoteFileCache cache(100, 0);
  cache.insert(QStringLiteral("/a"), "123456", 1);
  cache.insert(QStringLiteral("/b"), "123456", 2);
  ASSERT_EQ(cache.bytes(), 12);

  cache.setLimits(6, 0);
  EXPECT_EQ(cache.bytes(), 6);
  EXPECT_EQ(cache.count(), 1);

  cache.clear();
  EXPECT_EQ(cache.count(), 0);
  EXPECT_EQ(cache.bytes(), 0);
}

int main(int argc, char** argv)
{
  ::testing::InitGoogleTest(&argc, argv);
  QCoreApplication app(argc, argv);
  return RUN_ALL_TESTS();
}
