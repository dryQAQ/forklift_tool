#!/usr/bin/env python3
"""Exercise local xacro/mesh preparation without a ROS master.

不依赖 ROS master，验证真实 xacro 展开、姿态保留和资源错误。
"""
import importlib.util
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET
from unittest import mock


SCRIPT = Path(__file__).resolve().parents[1] / "scripts/prepare_robot_description.py"
SPEC = importlib.util.spec_from_file_location("prepare_robot_description", str(SCRIPT))
PREPARE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(PREPARE)


class PrepareRobotDescription(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="console model ")
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.model = self.root / "default.urdf"
        self.mesh = self.root / "forklift mesh.STL"
        self.mesh.write_text("solid empty\nendsolid empty\n")

    def write_model(self, filename, origin="1.2 -0.4 0.7", rpy="0.1 0.2 -0.3"):
        self.model.write_text('''<robot name="test" xmlns:xacro="http://www.ros.org/wiki/xacro">
  <xacro:arg name="param_root" default="/unavailable"/>
  <link name="base_link"><visual>
    <origin xyz="%s" rpy="%s"/>
    <geometry><mesh filename="%s" scale="0.002 0.003 0.004"/></geometry>
    <material name="original"><color rgba="0.2 0.4 0.7 0.6"/></material>
  </visual></link>
</robot>''' % (origin, rpy, filename))

    def result(self):
        return ET.fromstring(PREPARE.prepare_description(self.model, self.root))

    def test_xacro_expands_and_preserves_pose_scale_and_material_without_yaml(self):
        self.write_model("file://$(arg param_root)/forklift mesh.STL")
        root = self.result()
        visual = root.find("./link/visual")
        self.assertEqual({"xyz": "1.2 -0.4 0.7", "rpy": "0.1 0.2 -0.3"},
                         visual.find("origin").attrib)
        self.assertEqual("0.002 0.003 0.004", visual.find("geometry/mesh").get("scale"))
        self.assertEqual(self.mesh.as_uri(), visual.find("geometry/mesh").get("filename"))
        self.assertEqual("0.2 0.4 0.7 0.6", visual.find("material/color").get("rgba"))
        self.assertNotIn("$(arg", ET.tostring(root, encoding="unicode"))

    def test_relative_and_absolute_filenames_become_local_file_uris(self):
        for filename in (self.mesh.name, str(self.mesh), self.mesh.as_uri()):
            with self.subTest(filename=filename):
                self.write_model(filename)
                self.assertEqual(self.mesh.as_uri(), self.result().find(".//mesh").get("filename"))

    def test_container_path_maps_to_selected_param_directory(self):
        self.write_model("file:///home/autoware/work/PARAM/forklift%20mesh.STL")
        self.assertEqual(self.mesh.as_uri(), self.result().find(".//mesh").get("filename"))

    def test_package_resources_are_resolved_on_the_console_host(self):
        self.write_model("package://test_robot/forklift%20mesh.STL")
        with mock.patch.object(PREPARE.rospkg.RosPack, "get_path", return_value=str(self.root)):
            self.assertEqual(self.mesh.as_uri(), self.result().find(".//mesh").get("filename"))

    def test_independent_urdf_path_keeps_relative_mesh_resolution(self):
        model_directory = self.root / "independent model"
        model_directory.mkdir()
        self.write_model("../forklift mesh.STL")
        self.model.rename(model_directory / "special.urdf")
        self.model = model_directory / "special.urdf"
        self.assertEqual(self.mesh.as_uri(), self.result().find(".//mesh").get("filename"))

    def test_missing_mesh_reports_resolved_path(self):
        self.write_model("missing.STL")
        with self.assertRaisesRegex(ValueError, "mesh 文件不存在或不可读.*missing.STL"):
            self.result()

    def test_invalid_urdf_and_link_tree_fail_before_rviz(self):
        for xml in ("<robot>", "<not_robot/>", '<robot name="empty"/>',
                    '<robot name="two"><link name="one"/><link name="two"/></robot>',
                    '<robot name="duplicate"><link name="base_link"/><link name="base_link"/></robot>',
                    '<robot name="bad"><link name="base_link"/><joint name="j" type="fixed">'
                    '<parent link="base_link"/><child link="missing"/></joint></robot>'):
            with self.subTest(xml=xml):
                self.model.write_text(xml)
                with self.assertRaises(ValueError):
                    self.result()

    def test_nonfinite_transform_is_rejected_without_changing_valid_transforms(self):
        self.write_model(self.mesh.name, origin="nan 0 0")
        with self.assertRaisesRegex(ValueError, "origin.xyz"):
            self.result()

    def test_cli_error_leaves_stdout_empty(self):
        self.write_model("absent.STL")
        result = subprocess.run([sys.executable, str(SCRIPT), str(self.model), str(self.root)],
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                universal_newlines=True, check=False)
        self.assertEqual(1, result.returncode)
        self.assertEqual("", result.stdout)
        self.assertIn("absent.STL", result.stderr)
        self.assertNotIn("Traceback", result.stderr)


if __name__ == "__main__":
    unittest.main()
