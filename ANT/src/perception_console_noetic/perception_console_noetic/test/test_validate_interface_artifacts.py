#!/usr/bin/env python3
"""接口镜像兼容性回归。 / Regression checks for partial interface mirrors."""

import importlib.util
from pathlib import Path
import tempfile
import unittest


MODULE_PATH = Path(__file__).resolve().parents[1] / "validate_interface_artifacts.py"
SPEC = importlib.util.spec_from_file_location("validate_interface_artifacts", MODULE_PATH)
VALIDATOR = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(VALIDATOR)
ORDER_KEY = "msg:warehouse_msgs/OrderState"
ORDER_MD5 = "38a10d1e2c97241539df8d762b0ddfd8"


class InterfaceArtifactTests(unittest.TestCase):
    """覆盖缺失、不匹配及严格包检查。 / Cover missing, mismatched and strict-package cases."""

    def setUp(self):
        """建立独立安装产物目录。 / Create isolated generated artifact roots."""
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        for package in VALIDATOR.PACKAGES:
            (self.root / package / "lib/python3/site-packages" / package / "msg").mkdir(parents=True)

    def artifact(self, package, name, content):
        """写入测试消息产物；返回路径。 / Write a generated-message fixture and return its path."""
        path = self.root / package / "lib/python3/site-packages" / package / "msg" / ("_" + name + ".py")
        path.write_text(content)
        return path

    def test_whitelisted_message_preserves_md5_and_ignores_unmirrored_artifacts(self):
        """忽略非镜像车辆消息，包括未解析产物。 / Ignore unrelated vehicle artifacts."""
        self.artifact("warehouse_msgs", "OrderState", '_md5sum = "%s"' % ORDER_MD5)
        self.artifact("warehouse_msgs", "Unmirrored", "unrelated malformed artifact")
        installed, missing = VALIDATOR.installed_md5s(self.root)
        self.assertEqual(missing, [])
        self.assertEqual(VALIDATOR.compare_interfaces({ORDER_KEY: ORDER_MD5}, installed), ([], []))

    def test_missing_order_state_is_rejected(self):
        """安装包存在但缺少消息时失败。 / Reject a missing message in an installed package."""
        installed, missing = VALIDATOR.installed_md5s(self.root)
        bad, extras = VALIDATOR.compare_interfaces({ORDER_KEY: ORDER_MD5}, installed)
        self.assertEqual(missing, [])
        self.assertEqual(bad, [(ORDER_KEY, ORDER_MD5, "缺少")])
        self.assertEqual(extras, [])

    def test_mismatched_order_state_is_rejected(self):
        """镜像白名单不放过 MD5 不匹配。 / The allowlist never bypasses MD5 mismatches."""
        wrong_md5 = "0" * 32
        self.artifact("warehouse_msgs", "OrderState", '_md5sum = "%s"' % wrong_md5)
        installed, _ = VALIDATOR.installed_md5s(self.root)
        self.assertEqual(VALIDATOR.compare_interfaces({ORDER_KEY: ORDER_MD5}, installed)[0],
                         [(ORDER_KEY, ORDER_MD5, wrong_md5)])

    def test_existing_packages_still_reject_extra_artifacts(self):
        """四个已有包继续执行全集校验。 / Keep exact interface-set checking for existing packages."""
        for package in VALIDATOR.PACKAGES:
            if package not in VALIDATOR.PARTIAL_PACKAGE_INTERFACES:
                self.artifact(package, "Unexpected", '_md5sum = "%s"' % ORDER_MD5)
        installed, missing = VALIDATOR.installed_md5s(self.root)
        _, extras = VALIDATOR.compare_interfaces({}, installed)
        self.assertEqual(missing, [])
        self.assertEqual(extras, sorted("msg:%s/Unexpected" % package
                                       for package in VALIDATOR.PACKAGES
                                       if package not in VALIDATOR.PARTIAL_PACKAGE_INTERFACES))

    def test_existing_packages_still_report_malformed_artifacts(self):
        """四个已有包的坏产物仍报错。 / Preserve malformed-artifact checks for existing packages."""
        path = self.artifact("forklift_3d_protection", "Invalid", "no generated md5")
        _, missing = VALIDATOR.installed_md5s(self.root)
        self.assertEqual(missing, [str(path)])

    def test_missing_local_mirror_source_is_rejected(self):
        """不能删除本地源码绕过镜像校验。 / Deleting local source cannot bypass validation."""
        with self.assertRaisesRegex(RuntimeError, "OrderState.msg"):
            VALIDATOR.validate_partial_sources(self.root)
        source = self.root / "warehouse_msgs/msg/OrderState.msg"
        source.parent.mkdir(parents=True)
        source.write_text("Header header\n")
        VALIDATOR.validate_partial_sources(self.root)


if __name__ == "__main__":
    unittest.main()
