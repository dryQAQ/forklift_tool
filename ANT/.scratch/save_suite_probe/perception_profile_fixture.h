// Generated from perception_console_noetic config/perception/profiles/eight_v2.
// Test-only fixture: real four-file suite layout used by perception_profile_store_smoke.
#ifndef ANT_UI_PERCEPTION_PROFILE_FIXTURE_H
#define ANT_UI_PERCEPTION_PROFILE_FIXTURE_H

namespace perception_fixture {

const char kEightProfile[] = R"PERC_YAML(schema_version: 2
profile_id: eight
display_name: eight
version: 2
calibration_version: 1
example_only: false
status: approved
description: Created from default_v2 console baseline.
)PERC_YAML";

const char kEightFilter[] = R"PERC_YAML(schema_version: 2
profile_id: eight
version: 2
calibration_version: 1
# Manual promotion after calibration and field validation:
status: approved
example_only: false
# status: design_only
# example_only: true
base_frame: base_link
common: {receive_timeout_ms: 2000, preserve_source_stamp: true}
fusion: {topic: /forklift_perception/points_fused, rate_hz: 10.0, freshness_timeout_ms: 2000}
multiline:
  height_clip: {enabled: true, min_m: -3.0, max_m: 3.0}
  # Disabled to preserve the previous two_v2 behavior until coverage is approved.
  range_clip: {enabled: true, min_x: -2.0, max_x: 6.0, min_y: -3.0, max_y: 3.0}
  ground_filter:
    enabled: true
    fallback: retain_ground_stage_input
    seed_roi: {min_x: -2.0, max_x: 2.0, min_y: -2.0, max_y: 2.0, seed_max_z_m: 0.3}
    min_seed_points: 3
    max_tilt_deg: 15.0
    distance_threshold_m: 0.05
    removal_distance_m: 0.10
    max_iterations: 50
  main: {enabled: true, fusion_enabled: true, voxel_leaf_m: 0.10, minimum_points_per_voxel: 1}
  top: {enabled: true, fusion_enabled: true, voxel_leaf_m: 0.10, minimum_points_per_voxel: 1}
single_line: {left: {enabled: true, fusion_enabled: true}, right: {enabled: true, fusion_enabled: true}, bleft: {enabled: true, fusion_enabled: true}, bright: {enabled: true, fusion_enabled: true}}
)PERC_YAML";

const char kEightProtection[] = R"PERC_YAML(schema_version: 2
profile_id: eight
version: 2
calibration_version: 1
status: approved
example_only: false
# status: design_only
# example_only: true
base_frame: base_link
body_3d:
  enabled: true
  layout: parallel_touching
  detection: {hit_policy: any_valid_point, boundary: inclusive, sensor_receive_timeout_ms: 2000, source_timestamp_future_tolerance_ms: 50, clear_ms: 200}
  sensor_fault: {requested_action: STOP, report_failed_topics: true}
  directions:
    front: {enabled: true, sensors: {main: {enabled: true, required: true}, top: {enabled: true, required: true}, left: {enabled: true, required: true}, right: {enabled: true, required: true}}, groups: {default: {enabled: true, cloud_source: top, decel_box: {id: front_decel, center: {x: 2.862, y: 0.0, z: 0.75}, length: 2.0, width: 1.2, height: 1.5, recommended_speed_kmh: 1.0}, stop_box: {id: front_stop, center: {x: 1.582, y: 0.0, z: 0.75}, length: 0.5, width: 1.2, height: 1.5}}}}
    rear: {enabled: true, sensors: {main: {enabled: true, required: true}, top: {enabled: true, required: true}}, groups: {default: {enabled: true, cloud_source: fused, decel_box: {id: rear_decel, center: {x: -1.83, y: 0.0, z: 0.75}, length: 1.5, width: 1.2, height: 1.5, recommended_speed_kmh: 1.0}, stop_boxes: [{id: rear_stop, center: {x: -0.53, y: 0.25, z: 0.75}, length: 0.2, width: 0.2, height: 0.2}, {id: rear_stop2, center: {x: -0.53, y: -0.25, z: 0.75}, length: 0.2, width: 0.2, height: 0.2}]}}}
    left: {enabled: true, sensors: {main: {enabled: true, required: true}, top: {enabled: true, required: true}, left: {enabled: true, required: true}}, groups: {default: {enabled: true, cloud_source: top, decel_box: {id: left_decel, center: {x: 0.416, y: 1.39, z: 0.75}, length: 3.0, width: 1.5, height: 1.5, recommended_speed_kmh: 1.0}, stop_box: {id: left_stop, enabled: false, center: {x: 0.416, y: 0.89, z: 0.75}, length: 3.0, width: 0.5, height: 1.5}}}}
    right: {enabled: true, sensors: {main: {enabled: true, required: true}, top: {enabled: true, required: true}, right: {enabled: true, required: true}}, groups: {default: {enabled: true, cloud_source: top, decel_box: {id: right_decel, center: {x: 0.416, y: -1.39, z: 0.75}, length: 3.0, width: 1.5, height: 1.5, recommended_speed_kmh: 1.0}, stop_box: {id: right_stop, enabled: false, center: {x: 0.416, y: -0.89, z: 0.75}, length: 3.0, width: 0.5, height: 1.5}}}}
route_work: {enabled: false}
)PERC_YAML";

const char kEightEvaluator[] = R"PERC_YAML(schema_version: 2
enabled: true
base_frame: base_link
route_work:
  input_timeout_ms: 2000
  vehicle_status_timeout_ms: 2000
  source_timestamp_future_tolerance_ms: 50
  clear_ms: 200
  start_offset_m: 0.0
  stop_zone:
    length: 1.5
    width: 0.6
    height: 2.0
    offset: {y: 0.0, z: 1.0}
  decel_zone:
    length: 3.5
    width: 0.6
    height: 2.0
    offset: {y: 0.0, z: 1.0}
)PERC_YAML";

const char kCalibrationSensors[] = R"PERC_YAML(
schema_version: 2
version: 1
base_frame: base_link
sensors:
  main: {kind: multiline_3d, enabled: true, topic: /points_16, frame: velodyne}
  top: {kind: multiline_3d, enabled: true, topic: /points_mid, frame: velodyne_mid}
  left: {kind: single_line, enabled: false, topic: /scan_left, frame: laser_left}
  right: {kind: single_line, enabled: false, topic: /scan_right, frame: laser_right}
  bleft: {kind: single_line, enabled: false, topic: /scan_bleft, frame: laser_bleft}
  bright: {kind: single_line, enabled: false, topic: /scan_bright, frame: laser_bright}
)PERC_YAML";

const char kRuntime[] = R"PERC_YAML(
schema_version: 2
base_frame: base_link
sensors:
  main: {output_topic: /forklift_perception/main/filtered, debug_topic: /forklift_perception/debug/main}
  top: {output_topic: /forklift_perception/top/filtered, debug_topic: /forklift_perception/debug/top}
  left: {output_topic: /forklift_perception/left/filtered, debug_topic: /forklift_perception/debug/left}
  right: {output_topic: /forklift_perception/right/filtered, debug_topic: /forklift_perception/debug/right}
  bleft: {output_topic: /forklift_perception/bleft/filtered, debug_topic: /forklift_perception/debug/bleft}
  bright: {output_topic: /forklift_perception/bright/filtered, debug_topic: /forklift_perception/debug/bright}
)PERC_YAML";

}  // namespace perception_fixture

#endif  // ANT_UI_PERCEPTION_PROFILE_FIXTURE_H
