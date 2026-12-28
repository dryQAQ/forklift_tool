/**
 * @file signal_config_fixtures.h
 * @brief 声光输出/业务约束的最小合法 YAML 夹具（测试共用）
 *
 * 满足 signal_config_validation.cpp 的 schema：灯条型号需定义 0-16 号灯光、
 * 音频字典至少含 0/1/253，两份配置的状态码必须一致。
 * 纯头文件、inline，避免测试目标额外注册源文件。
 */
#ifndef ANT_UI_TEST_SIGNAL_CONFIG_FIXTURES_H
#define ANT_UI_TEST_SIGNAL_CONFIG_FIXTURES_H

#include <QString>

namespace ant_ui
{
namespace test
{

inline QString signalOutputsYaml()
{
  QString modes;
  for (int id = 0; id <= 16; ++id)
  {
    modes += QStringLiteral("  %1: 模式%1\n").arg(id);
  }
  return QStringLiteral(
             "schema_version: 1\n"
             "transport: {command_repeat_period_ms: 200, snapshot_stale_timeout_ms: 2000}\n"
             "idle: {light_mode: 0}\n"
             "audio:\n"
             "  default_horn_sound: {manual: 0, auto: 1}\n"
             "light_modes:\n") +
         modes +
         QStringLiteral(
             "horn_sounds:\n"
             "  0: 静音\n"
             "  1: 提示\n"
             "  253: 继承\n"
             "hardware:\n"
             "  light: {model: light_strip, enabled: false}\n"
             "  horn: {startup_volume_percent: 50}\n"
             "outputs:\n"
             "  C2500007: {rank: 1, light_mode: 1, horn_sound: 1, description: 测试}\n");
}

inline QString stateConstraintsYaml()
{
  return QStringLiteral(
      "schema_version: 3\n"
      "phase: legacy_retained\n"
      "global:\n"
      "  evaluation_period_ms: 100\n"
      "  active_snapshot_period_ms: 500\n"
      "  complete_status_stale_timeout_ms: 1000\n"
      "  lqr_state_stale_timeout_ms: 1000\n"
      "  execution_status_stale_timeout_ms: 1000\n"
      "  safety_input_stale_timeout_ms: 1000\n"
      "  safety_input_startup_grace_ms: 0\n"
      "  can_info_stale_timeout_ms: 1000\n"
      "  fork_status_stale_timeout_ms: 1000\n"
      "  stationary_speed_kmh: 0.5\n"
      "  moving_speed_kmh: 1.0\n"
      "  turn_angle_min_rad: 0.1\n"
      "  spot_turn_angle_min_rad: 0.2\n"
      "  low_soc_percent: 20\n"
      "  fork_motion_min_delta_mm: 1\n"
      "  localization_lost_input_value: true\n"
      "topics:\n"
      "  /safety/detailed_command: {behavior: CONTINUOUS}\n"
      "  /safe/perceptions: {behavior: CONTINUOUS}\n"
      "states:\n"
      "  C2500007: {required_consecutive_samples: 3, min_active_ms: 10, mode_filter: ANY}\n");
}

}  // namespace test
}  // namespace ant_ui

#endif  // ANT_UI_TEST_SIGNAL_CONFIG_FIXTURES_H
