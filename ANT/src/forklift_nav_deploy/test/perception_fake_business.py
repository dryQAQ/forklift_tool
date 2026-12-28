#!/usr/bin/env python3
"""Minimal in-process fake Business for the ANT perception bridge smoke test.

Only the fields used by RosPerceptionBackend are populated. This is a test
fixture, not an alternative Business implementation.
"""
import threading
import time

import rospy
from autoware_msgs.msg import VehicleStatus
from forklift_3d_protection.msg import SafetyStatus
from forklift_perception_business.msg import (
    DirectionConfig,
    Forklift3DProtectionConfigSnapshot,
    ForkliftPerceptionFilterConfigSnapshot,
    ForkliftTrajectoryEvaluatorConfigSnapshot,
    MultilineSensorConfig,
    PerceptionSuiteMetadata,
    RegionGroupConfig,
    SafetyBox,
    SensorConfig,
)
from forklift_perception_business.srv import (
    ApplyPerceptionConfig,
    ApplyPerceptionConfigResponse,
    DeletePerceptionProfile,
    DeletePerceptionProfileResponse,
    GetPerceptionProfile,
    GetPerceptionProfileResponse,
    GetPerceptionTemplate,
    GetPerceptionTemplateResponse,
    ListPerceptionProfiles,
    ListPerceptionProfilesResponse,
    ListPerceptionTemplates,
    ListPerceptionTemplatesResponse,
    SavePerceptionSuite,
    SavePerceptionSuiteResponse,
)


LOCK = threading.Lock()
STATE = {"revision": 20, "bundle": None}


def set_identity(identity, revision):
    identity.profile_id = "demo_suite"
    identity.profile_version = 1
    identity.calibration_version = 1
    identity.effective_sha256 = "demo"
    identity.config_revision = revision


def build_bundle(revision):
    filt = ForkliftPerceptionFilterConfigSnapshot()
    set_identity(filt.identity, revision)
    filt.config_revision = revision
    filt.base_frame = "base_link"
    filt.sensor_receive_timeout_ms = 1000
    sensor = SensorConfig()
    sensor.sensor_id = "front_left"
    sensor.kind = "single"
    sensor.enabled = True
    sensor.fusion_enabled = True
    sensor.input_topic = "/forklift_perception/front_left/filtered"
    sensor.output_topic = sensor.input_topic
    filt.sensors = [sensor]
    multiline = MultilineSensorConfig()
    multiline.sensor_id = "front_left"
    multiline.enabled = True
    multiline.fusion_enabled = True
    filt.multiline.sensors = [multiline]

    protection = Forklift3DProtectionConfigSnapshot()
    set_identity(protection.identity, revision)
    protection.config_revision = revision
    protection.base_frame = "base_link"
    protection.sensor_receive_timeout_ms = 1000
    protection.body_3d.enabled = True
    direction = DirectionConfig()
    direction.direction = "front"
    direction.enabled = True
    group = RegionGroupConfig()
    group.group_id = "front_main"
    group.enabled = True
    group.cloud_source = "front_left"
    stop = SafetyBox()
    stop.id = "front_stop"
    stop.enabled = True
    stop.center_x = 0.9
    stop.center_y = 0.0
    stop.center_z = 0.8
    stop.length = 0.8
    stop.width = 1.0
    stop.height = 1.6
    stop.recommended_speed_kmh = 0.0
    decel = SafetyBox()
    decel.id = "front_decel"
    decel.enabled = True
    decel.center_x = 1.6
    decel.center_y = 0.0
    decel.center_z = 0.8
    decel.length = 1.0
    decel.width = 1.2
    decel.height = 1.6
    decel.recommended_speed_kmh = 1.0
    group.stop_boxes = [stop]
    group.decel_boxes = [decel]
    direction.groups = [group]
    protection.directions = [direction]
    protection.body_3d.directions = [direction]

    evaluator = ForkliftTrajectoryEvaluatorConfigSnapshot()
    set_identity(evaluator.identity, revision)
    evaluator.config_revision = revision
    evaluator.enabled = True
    evaluator.base_frame = "base_link"
    evaluator.input_timeout_ms = 1000
    evaluator.start_offset_m = 0.0
    evaluator.stop_zone.length = 0.8
    evaluator.stop_zone.width = 1.0
    evaluator.stop_zone.height = 1.5
    evaluator.stop_zone.offset_z = 0.75
    evaluator.decel_zone.length = 1.2
    evaluator.decel_zone.width = 1.2
    evaluator.decel_zone.height = 1.6
    evaluator.decel_zone.offset_z = 0.8
    return filt, protection, evaluator


STATE["bundle"] = build_bundle(STATE["revision"])


def list_profiles(_request):
    return ListPerceptionProfilesResponse(
        profile_ids=["demo_suite"],
        versions=[1],
        display_names=["演示套件"],
        suite_kinds=["base"],
    )


def list_templates(_request):
    return ListPerceptionTemplatesResponse(
        template_ids=[], versions=[], display_names=[]
    )


def get_profile(request):
    with LOCK:
        if request.profile_id != "demo_suite" or request.version != 1:
            return GetPerceptionProfileResponse(found=False, message="缺失")
        filt, protection, evaluator = STATE["bundle"]
        metadata = PerceptionSuiteMetadata(suite_kind="base")
        return GetPerceptionProfileResponse(
            found=True,
            filter=filt,
            protection=protection,
            evaluator=evaluator,
            metadata=metadata,
            message="ok",
        )


def get_template(_request):
    return GetPerceptionTemplateResponse(found=False, message="无模板")


def apply_config(request):
    global LOCK
    with LOCK:
        if request.base_revision != STATE["revision"]:
            return ApplyPerceptionConfigResponse(
                accepted=False, config_revision=STATE["revision"], message="revision 冲突"
            )
        target = STATE["revision"] + 1
        request.filter.config_revision = target
        request.protection.config_revision = target
        request.evaluator.config_revision = target
        STATE["bundle"] = (request.filter, request.protection, request.evaluator)
        STATE["revision"] = target
        return ApplyPerceptionConfigResponse(
            accepted=True, config_revision=target, message="accepted"
        )


def save_suite(request):
    with LOCK:
        return SavePerceptionSuiteResponse(
            accepted=True,
            version=request.version + 1,
            message="saved",
        )


def delete_profile(_request):
    return DeletePerceptionProfileResponse(
        accepted=True, route_mappings_removed=2, message="deleted"
    )


def main():
    rospy.init_node("fake_perception_business", anonymous=True)
    rospy.Service("/forklift_perception/list_profiles", ListPerceptionProfiles, list_profiles)
    rospy.Service("/forklift_perception/list_templates", ListPerceptionTemplates, list_templates)
    rospy.Service("/forklift_perception/get_profile", GetPerceptionProfile, get_profile)
    rospy.Service("/forklift_perception/get_template", GetPerceptionTemplate, get_template)
    rospy.Service("/forklift_perception/apply_config", ApplyPerceptionConfig, apply_config)
    rospy.Service("/forklift_perception/save_suite", SavePerceptionSuite, save_suite)
    rospy.Service("/forklift_perception/delete_profile", DeletePerceptionProfile, delete_profile)

    publishers = [
        rospy.Publisher(
            "/forklift_perception/applied_config/filter",
            ForkliftPerceptionFilterConfigSnapshot,
            queue_size=1,
            latch=True,
        ),
        rospy.Publisher(
            "/forklift_perception/applied_config/protection",
            Forklift3DProtectionConfigSnapshot,
            queue_size=1,
            latch=True,
        ),
        rospy.Publisher(
            "/forklift_perception/applied_config/trajectory_evaluator",
            ForkliftTrajectoryEvaluatorConfigSnapshot,
            queue_size=1,
            latch=True,
        ),
    ]
    vehicle = rospy.Publisher("/vehicle/complete_status", VehicleStatus, queue_size=1, latch=True)
    safety = rospy.Publisher("/forklift_perception/safety_status", SafetyStatus, queue_size=1, latch=True)
    rospy.sleep(0.5)
    print("PERCEPTION_FAKE_READY", flush=True)
    printed = 0
    while not rospy.is_shutdown():
        with LOCK:
            bundle = STATE["bundle"]
            rev = STATE["revision"]
            filt, protection, evaluator = bundle
        publishers[0].publish(filt)
        publishers[1].publish(protection)
        publishers[2].publish(evaluator)
        status = VehicleStatus()
        status.Vehicle.vehicle_state = 1
        vehicle.publish(status)
        safe = SafetyStatus()
        safe.level = "CLEAR"
        safe.health = "HEALTH_OK"
        safe.requested_action = "ACTION_NONE"
        safe.config_consistent = True
        safe.config.config_revision = rev
        safety.publish(safe)
        if printed < 10:
            print("PERCEPTION_FAKE_PUBLISH rev=%d conns=%s/%s/%s vehicle=%s" % (
                rev,
                publishers[0].get_num_connections(),
                publishers[1].get_num_connections(),
                publishers[2].get_num_connections(),
                vehicle.get_num_connections(),
            ), flush=True)
            printed += 1
        time.sleep(0.2)


if __name__ == "__main__":
    main()
