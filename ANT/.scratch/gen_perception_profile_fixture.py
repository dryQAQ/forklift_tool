from pathlib import Path

src = Path("src/perception_console_noetic/perception_console_noetic/src/forklift_perception_console/config/perception")
dst = Path("src/ant_ui/test/qmake/perception_profile_fixture.h")
files = {
    "kEightProfile": src / "profiles/eight_v2/profile.yaml",
    "kEightFilter": src / "profiles/eight_v2/forklift_perception_filter.yaml",
    "kEightProtection": src / "profiles/eight_v2/forklift_3d_protection.yaml",
    "kEightEvaluator": src / "profiles/eight_v2/op_trajectory_evaluator_v2.yaml",
}
lines = [
    "// Generated from perception_console_noetic config/perception/profiles/eight_v2.",
    "// Test-only fixture: real four-file suite layout used by perception_profile_store_smoke.",
    "#ifndef ANT_UI_PERCEPTION_PROFILE_FIXTURE_H",
    "#define ANT_UI_PERCEPTION_PROFILE_FIXTURE_H",
    "",
    "namespace perception_fixture {",
    "",
]
for name, path in files.items():
    text = path.read_text(encoding="utf-8")
    assert ")PERC_YAML\"" not in text
    lines.append("const char %s[] = R\"PERC_YAML(%s)PERC_YAML\";" % (name, text))
    lines.append("")
lines += [
    "const char kCalibrationSensors[] = R\"PERC_YAML(",
    "schema_version: 2",
    "version: 1",
    "base_frame: base_link",
    "sensors:",
    "  main: {kind: multiline_3d, enabled: true, topic: /points_16, frame: velodyne}",
    "  top: {kind: multiline_3d, enabled: true, topic: /points_mid, frame: velodyne_mid}",
    "  left: {kind: single_line, enabled: false, topic: /scan_left, frame: laser_left}",
    "  right: {kind: single_line, enabled: false, topic: /scan_right, frame: laser_right}",
    "  bleft: {kind: single_line, enabled: false, topic: /scan_bleft, frame: laser_bleft}",
    "  bright: {kind: single_line, enabled: false, topic: /scan_bright, frame: laser_bright}",
    ")PERC_YAML\";",
    "",
    "const char kRuntime[] = R\"PERC_YAML(",
    "schema_version: 2",
    "base_frame: base_link",
    "sensors:",
    "  main: {output_topic: /forklift_perception/main/filtered, debug_topic: /forklift_perception/debug/main}",
    "  top: {output_topic: /forklift_perception/top/filtered, debug_topic: /forklift_perception/debug/top}",
    "  left: {output_topic: /forklift_perception/left/filtered, debug_topic: /forklift_perception/debug/left}",
    "  right: {output_topic: /forklift_perception/right/filtered, debug_topic: /forklift_perception/debug/right}",
    "  bleft: {output_topic: /forklift_perception/bleft/filtered, debug_topic: /forklift_perception/debug/bleft}",
    "  bright: {output_topic: /forklift_perception/bright/filtered, debug_topic: /forklift_perception/debug/bright}",
    ")PERC_YAML\";",
    "",
    "}  // namespace perception_fixture",
    "",
    "#endif  // ANT_UI_PERCEPTION_PROFILE_FIXTURE_H",
    "",
]
dst.write_text("\n".join(lines), encoding="utf-8")
print("wrote", dst, dst.stat().st_size)
