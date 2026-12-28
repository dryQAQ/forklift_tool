#include <gtest/gtest.h>

#include <unordered_set>

#include "ant_ui/protocol/request_id.h"

using ant_ui::protocol::kMaxRequestId;
using ant_ui::protocol::nextRequestId;

TEST(RequestId, ProducesUniqueIdsInRange)
{
  std::unordered_set<std::uint32_t> ids;
  constexpr int kCount = 10000;
  ids.reserve(kCount);
  for (int i = 0; i < kCount; ++i)
  {
    const std::uint32_t id = nextRequestId();
    EXPECT_GE(id, 1u);
    EXPECT_LE(id, kMaxRequestId);
    EXPECT_TRUE(ids.insert(id).second) << "duplicate id " << id;
  }
}

TEST(RequestId, NeverReturnsZero)
{
  for (int i = 0; i < 1000; ++i)
  {
    EXPECT_NE(nextRequestId(), 0u);
  }
}
