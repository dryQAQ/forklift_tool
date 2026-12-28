#!/usr/bin/env python3
"""启动入口隔离回归；不启动 ROS 节点或访问真实 master。

Isolated entrypoint checks; never start ROS nodes or contact a real master.
"""

import json
import os
from pathlib import Path
import pty
import shlex
import shutil
import subprocess
import tempfile
import threading
import unittest
from xmlrpc.server import SimpleXMLRPCServer


SOURCE = Path(__file__).resolve().parents[1]


class ConsoleEntrypointTests(unittest.TestCase):
    """使用临时 HOME/工作区和假的 master/roslaunch。 / Use temporary roots and fake ROS endpoints."""

    def setUp(self):
        """建立路径含空格的部署；返回空。 / Build a deployment with spaced paths; no return value."""
        self.temporary = tempfile.TemporaryDirectory(prefix="console-entrypoints-")
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.workspace = self.root / "training workspace 中文"
        self.workspace.mkdir()
        for name in ("run_console.sh", "run_console_training.sh", "console_env.sh", "console_launch.sh"):
            shutil.copy2(SOURCE / name, self.workspace / name)
        self.home = self.root / "vehicle home"
        self.vehicle_config = self.home / "work/workspace/config/perception"
        self.vehicle_param = self.home / "work/PARAM"
        self.training_config = self.root / "workspace/config/perception"
        self.backup_config = self.workspace / "src/forklift_perception_console/config"
        self.builtin_param = self.workspace / "PARAM"
        for path in (self.vehicle_config, self.training_config, self.backup_config):
            path.mkdir(parents=True)
        for path in (self.vehicle_param, self.builtin_param):
            self.model_fixture(path)
        self.bin = self.root / "fake bin"
        self.bin.mkdir()
        launch = self.bin / "roslaunch"
        launch.write_text("#!/usr/bin/python3\nimport json,sys\nprint(json.dumps(sys.argv[1:]))\n")
        launch.chmod(0o755)
        self.setup = self.root / "fake_noetic.bash"
        self.setup.write_text("export ROS_DISTRO=noetic\nexport PATH=" + shlex.quote(str(self.bin)) + ":/usr/bin:/bin\n")
        (self.workspace / "devel").mkdir()
        (self.workspace / "devel/setup.bash").write_text(":\n")
        self.calls = []
        self.duplicate = False
        self.server = SimpleXMLRPCServer(("127.0.0.1", 0), logRequests=False)
        self.server.register_function(self.system_state, "getSystemState")
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()
        self.addCleanup(self.close_server)
        self.env = dict(os.environ, HOME=str(self.home), DISPLAY=":test-no-gui",
                        ROS_MASTER_URI="http://127.0.0.1:%d" % self.server.server_address[1],
                        CONSOLE_ROS_SETUP=str(self.setup))
        self.env.pop("CONSOLE_CONFIG_ROOT", None)

    def model_fixture(self, path):
        """写入启动校验所需文件；返回目录。 / Write shell-validation fixtures and return their root."""
        path.mkdir(parents=True, exist_ok=True)
        (path / "vehicle_model.yaml").write_text("vehicle_id: fixture\n")
        (path / "default.urdf").write_text('<robot name="fixture"><link name="base_link"/></robot>\n')
        return path

    def system_state(self, caller):
        """记录唯一检查请求并模拟重复节点；返回 master 三元组。 / Record calls and return fake state."""
        self.calls.append(caller)
        pubs = [["/fixture/status", ["/forklift_perception_console"]]] if self.duplicate else []
        return [1, "isolated shell fixture", [pubs, [], []]]

    def close_server(self):
        """关闭测试自有服务器；无返回。 / Stop only this test's fake server; no return value."""
        self.server.shutdown()
        self.server.server_close()
        self.thread.join(timeout=2)

    def run_entry(self, training=False, args=(), terminal=False, replies=None, clean=False, env=None, cwd=None):
        """执行一个入口并返回结果/参数；终端可保持零输入。 / Run an entrypoint, optionally with an idle TTY."""
        name = "run_console_training.sh" if training else "run_console.sh"
        command = [str(self.workspace / name)]
        if not clean:
            command.append("--clean-environment")
        command += list(args)
        master_fd = slave_fd = None
        if terminal:
            master_fd, slave_fd = pty.openpty()
        child = subprocess.Popen(command, stdin=slave_fd if terminal else subprocess.DEVNULL,
                                 stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
                                 env=env or self.env, cwd=str(cwd or self.root))
        if slave_fd is not None:
            os.close(slave_fd)
        try:
            if replies is not None:
                os.write(master_fd, replies.encode())
            try:
                stdout, stderr = child.communicate(timeout=10)
            except subprocess.TimeoutExpired:
                child.kill()
                stdout, stderr = child.communicate()
                self.fail("entrypoint unexpectedly waited for input: " + stdout + stderr)
        finally:
            if master_fd is not None:
                os.close(master_fd)
        return child.returncode, stdout, stderr

    def arguments(self, result):
        """成功输出的最后一行为假 roslaunch 参数。 / Return fake roslaunch arguments from successful output."""
        code, stdout, stderr = result
        self.assertEqual(code, 0, stdout + stderr)
        return json.loads(stdout.splitlines()[-1])

    def assert_argument(self, arguments, name, expected):
        """断言参数只有一个且值正确；无返回。 / Assert a unique launch argument and its exact value."""
        self.assertEqual([arg for arg in arguments if arg.startswith(name + ":=")],
                         [name + ":=" + str(expected)])

    def test_vehicle_defaults_never_prompt_even_on_terminal(self):
        """实车 TTY 无输入也启动，默认仅使用 HOME/work。 / Vehicle defaults launch without TTY input."""
        result = self.run_entry(terminal=True)
        args = self.arguments(result)
        self.assertNotIn("请选择", result[1])
        self.assert_argument(args, "config_root", self.vehicle_config)
        self.assert_argument(args, "vehicle_model_path", self.vehicle_param / "vehicle_model.yaml")
        self.assert_argument(args, "robot_model_root", self.vehicle_param)
        self.assert_argument(args, "robot_model_path", self.vehicle_param / "default.urdf")
        self.assertEqual(self.calls, ["/console_start_check"])

    def test_vehicle_pipe_defaults_match_terminal_defaults(self):
        """非交互实车保持同一默认。 / Vehicle pipe defaults match terminal defaults."""
        args = self.arguments(self.run_entry())
        self.assert_argument(args, "config_root", self.vehicle_config)
        self.assert_argument(args, "vehicle_model_path", self.vehicle_param / "vehicle_model.yaml")

    def test_training_retains_both_menus_and_builtin_param(self):
        """培训选择工作区配置和内置 PARAM。 / Training menus select workspace config and built-in PARAM."""
        result = self.run_entry(training=True, terminal=True, replies="1\n1\n")
        args = self.arguments(result)
        self.assertIn("请选择控制台配置目录", result[1])
        self.assertIn("请选择车辆 PARAM 目录", result[1])
        self.assert_argument(args, "config_root", self.training_config)
        self.assert_argument(args, "vehicle_model_path", self.builtin_param / "vehicle_model.yaml")

    def test_training_backup_config_and_custom_param(self):
        """保留包内配置和自定义 PARAM 菜单。 / Keep backup config and custom PARAM choices."""
        custom = self.model_fixture(self.root / "custom PARAM")
        result = self.run_entry(training=True, terminal=True, replies="2\n3\n" + str(custom) + "\n")
        args = self.arguments(result)
        self.assert_argument(args, "config_root", self.backup_config)
        self.assert_argument(args, "robot_model_root", custom)

    def test_training_custom_config_and_user_param(self):
        """保留自定义配置和用户 PARAM 选项。 / Keep custom config and user PARAM choices."""
        custom = self.root / "custom config"
        custom.mkdir()
        args = self.arguments(self.run_entry(training=True, terminal=True,
                                             replies="3\n" + str(custom) + "\n2\n"))
        self.assert_argument(args, "config_root", custom)
        self.assert_argument(args, "robot_model_root", self.vehicle_param)

    def test_training_noninteractive_preserves_previous_defaults(self):
        """培训无终端沿用原相邻配置/用户 PARAM 默认。 / Preserve prior noninteractive training defaults."""
        args = self.arguments(self.run_entry(training=True))
        self.assert_argument(args, "config_root", self.training_config)
        self.assert_argument(args, "robot_model_root", self.vehicle_param)

    def test_explicit_overrides_are_shared_and_independent(self):
        """两入口保留相对路径及三个独立模型参数。 / Both entries keep independent model overrides."""
        resources = self.model_fixture(self.root / "model resources")
        model = self.root / "custom model.urdf"
        model.write_text('<robot name="fixture"><link name="base_link"/></robot>\n')
        forwarded = "literal:=$(printf unsafe)`printf unsafe`"
        for training in (False, True):
            result = self.run_entry(training=training, terminal=True, args=(
                "config_root:=workspace/config/perception",
                "vehicle_model_path:=vehicle home/work/PARAM/vehicle_model.yaml",
                "robot_model_root:=model resources", "robot_model_path:=custom model.urdf", forwarded))
            args = self.arguments(result)
            self.assertNotIn("请选择", result[1])
            self.assert_argument(args, "robot_model_root", resources)
            self.assert_argument(args, "robot_model_path", model)
            self.assertIn(forwarded, args)

    def test_yaml_parent_and_each_model_override(self):
        """YAML 父目录、仅覆盖root、仅覆盖path保持独立。 / Cover YAML parent and single overrides."""
        resources = self.model_fixture(self.root / "separate resources")
        model = self.root / "external.urdf"
        model.write_text("fixture\n")
        for extra, root, path in (([], self.builtin_param, self.builtin_param / "default.urdf"),
                                  (["robot_model_root:=" + str(resources)], resources, resources / "default.urdf"),
                                  (["robot_model_path:=" + str(model)], self.builtin_param, model)):
            args = self.arguments(self.run_entry(args=["vehicle_model_path:=" + str(self.builtin_param / "vehicle_model.yaml")] + extra))
            self.assert_argument(args, "robot_model_root", root)
            self.assert_argument(args, "robot_model_path", path)

    def test_environment_override_skips_training_config_menu(self):
        """环境配置优先于菜单，命令行又优先于环境。 / Environment beats menus; CLI beats environment."""
        self.env["CONSOLE_CONFIG_ROOT"] = str(self.backup_config)
        result = self.run_entry(training=True, terminal=True,
                                args=["vehicle_model_path:=" + str(self.builtin_param / "vehicle_model.yaml")])
        self.assertNotIn("请选择", result[1])
        self.assert_argument(self.arguments(result), "config_root", self.backup_config)
        args = self.arguments(self.run_entry(args=["config_root:=" + str(self.training_config)]))
        self.assert_argument(args, "config_root", self.training_config)

    def test_invalid_or_missing_paths_fail_before_master_check(self):
        """空参数和缺文件明确失败，不查询 master。 / Invalid paths fail before querying a master."""
        cases = [("config_root:=", "config_root 不能为空"),
                 ("vehicle_model_path:=", "vehicle_model_path 不能为空"),
                 ("robot_model_root:=", "robot_model_root 不能为空"),
                 ("robot_model_path:=", "robot_model_path 不能为空"),
                 ("robot_model_path:=missing.urdf", "机器人模型文件不存在或不可读"),
                 ("robot_model_root:=missing", "机器人模型目录不存在")]
        for arg, diagnostic in cases:
            code, stdout, stderr = self.run_entry(args=[arg])
            self.assertNotEqual(code, 0, stdout + stderr)
            self.assertIn(diagnostic, stderr)
        self.assertEqual(self.calls, [])

    def test_vehicle_missing_default_model_does_not_fallback_or_prompt(self):
        """真实部署缺模型时不回退内置文件。 / Missing vehicle models never fall back to training files."""
        (self.vehicle_param / "vehicle_model.yaml").unlink()
        code, stdout, stderr = self.run_entry(terminal=True)
        self.assertNotEqual(code, 0)
        self.assertNotIn("请选择", stdout)
        self.assertIn(str(self.vehicle_param / "vehicle_model.yaml"), stderr)
        self.assertEqual(self.calls, [])

    def test_duplicate_console_is_rejected_by_both_entries(self):
        """两个入口保留重复节点保护。 / Keep the duplicate-node guard in both entrypoints."""
        self.duplicate = True
        for training in (False, True):
            code, stdout, stderr = self.run_entry(training=training)
            self.assertNotEqual(code, 0)
            self.assertIn("已有 /forklift_perception_console 注册", stderr)
            self.assertNotIn("forklift_perception_console.launch", stdout)
        self.assertEqual(len(self.calls), 2)

    def test_clean_environment_preserves_explicit_overrides_and_master(self):
        """正常清洁环境重启仍保留关键覆盖。 / Normal clean re-exec retains explicit paths and master."""
        args = self.arguments(self.run_entry(clean=True, args=[
            "config_root:=" + str(self.training_config),
            "vehicle_model_path:=" + str(self.builtin_param / "vehicle_model.yaml")]))
        self.assert_argument(args, "config_root", self.training_config)
        self.assert_argument(args, "robot_model_root", self.builtin_param)
        self.assertEqual(self.calls, ["/console_start_check"])

    def test_help_does_not_contact_master_or_prompt(self):
        """两个入口帮助不依赖配置/ROS状态。 / Help for both entries needs no ROS state or input."""
        for training in (False, True):
            code, stdout, stderr = self.run_entry(training=training, terminal=True, args=["--help"])
            self.assertEqual(code, 0, stderr)
            self.assertNotIn("请选择", stdout)
            self.assertIn("run_console_training.sh" if training else "run_console.sh", stdout)
        self.assertEqual(self.calls, [])


if __name__ == "__main__":
    unittest.main()
