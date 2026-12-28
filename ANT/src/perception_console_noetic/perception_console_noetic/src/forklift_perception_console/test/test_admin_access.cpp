#include <gtest/gtest.h>

#include "forklift_perception_console/admin_access.h"

namespace forklift_perception_console {
namespace {

TEST(AdminAccess, AcceptsConfiguredNonEmptyPassword) {
  EXPECT_TRUE(adminPasswordMatches(QStringLiteral("secret"),
                                   QStringLiteral("secret")));
}

TEST(AdminAccess, RejectsWrongPassword) {
  EXPECT_FALSE(adminPasswordMatches(QStringLiteral("secret"),
                                    QStringLiteral("wrong")));
}

TEST(AdminAccess, RejectsEmptyConfiguredPassword) {
  EXPECT_FALSE(adminPasswordMatches(QString(), QString()));
  EXPECT_FALSE(adminPasswordMatches(QString(), QStringLiteral("secret")));
}

}  // namespace
}  // namespace forklift_perception_console

int main(int argc, char** argv) {
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
