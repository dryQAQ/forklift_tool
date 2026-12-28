#include <gtest/gtest.h>

#include "ant_ui/protocol/error_code.h"

using ant_ui::protocol::ErrorCode;
using ant_ui::protocol::errorCodeName;
using ant_ui::protocol::errorCodeText;
using ant_ui::protocol::errorCodeValue;

TEST(ErrorCode, FormatsFourDigits)
{
  EXPECT_EQ(errorCodeText(ErrorCode::Success), QStringLiteral("0000"));
  EXPECT_EQ(errorCodeText(ErrorCode::Connection), QStringLiteral("1001"));
  EXPECT_EQ(errorCodeText(ErrorCode::FrameParse), QStringLiteral("1002"));
  EXPECT_EQ(errorCodeText(ErrorCode::FileChecksum), QStringLiteral("3004"));
  EXPECT_EQ(errorCodeText(ErrorCode::CloudSubscribe), QStringLiteral("4003"));
}

TEST(ErrorCode, ValuesMatchSpecification)
{
  EXPECT_EQ(errorCodeValue(ErrorCode::Success), 0);
  EXPECT_EQ(errorCodeValue(ErrorCode::Connection), 1001);
  EXPECT_EQ(errorCodeValue(ErrorCode::InvalidMode), 1004);
  EXPECT_EQ(errorCodeValue(ErrorCode::RealtimeCommand), 2002);
  EXPECT_EQ(errorCodeValue(ErrorCode::FilePath), 3001);
  EXPECT_EQ(errorCodeValue(ErrorCode::FileInterrupted), 3005);
  EXPECT_EQ(errorCodeValue(ErrorCode::CloudStream), 4001);
}

TEST(ErrorCode, HasChineseName)
{
  EXPECT_FALSE(errorCodeName(ErrorCode::Success).isEmpty());
  EXPECT_FALSE(errorCodeName(ErrorCode::Connection).isEmpty());
  EXPECT_FALSE(errorCodeName(ErrorCode::CloudParse).isEmpty());
}
