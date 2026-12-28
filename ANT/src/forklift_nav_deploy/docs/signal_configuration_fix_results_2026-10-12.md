# 声光配置修复结果

已实现 [修复方案](signal_configuration_fix_plan_2026-10-11.md)，并在 `ant_ros_sim` 容器的 ROS Melodic、Qt 5.9、GCC 7.5 环境完成构建与验证。

## 修复内容

| 项目 | 最终行为 |
| --- | --- |
| 脏状态和数值格式 | YAML 映射顺序不影响比较；未修改保存不写盘、不生成备份或锁文件；语义未变的小数保留原文 |
| 双文件保存和导出 | 两个稳定侧边锁按顺序加锁；提交前后检查版本；覆盖确认期间改变的目标不会被覆盖；失败回滚保护外部新版本 |
| 默认配置路径 | 支持源码、devel、合并和隔离 install；优先工作区源码完整配置对；显式路径优先；支持 HOME 展开 |
| 防滚轮误操作 | 所有声光下拉框、数值输入框和新增音频编号忽略滚轮，保留键盘、弹出列表和箭头操作 |
| 音频 254 | 保留编号不能删除；缺失时可显式恢复 BGM，不在加载时自动修改配置 |
| 优先级提示 | 拖动后同步下拉框的当前值和提示文本 |
| 实时监控 | 使用 max(2000, 两倍业务快照周期) 毫秒；支持正整数 active_code_timeout_ms 覆盖；无效配置回退并提示 |
| MP3 保存 | 后台快照、ffprobe 实际解析、超时和取消；覆盖绑定目标版本；无效候选可继续下载，同名更新可重试；等待浏览器退出前已启动的保存 |
| 部署校验 | 调用目标版本的实际配置加载器；检查暂存快照；缺少工具不显示通过；文件、模型和工具变化使结果失效 |
| 空描述校验 | 修复旧 yaml-cpp 对隐式 null 的特殊解析，拒绝空描述，同时保留引号内的字面文本 null |

新增检查工具正常随运行包安装，也提供无 ROS 消息依赖的独立构建入口；编辑器仍可单包构建。操作说明和命令见 [声光配置](signal_configuration.md)。

## 验证结果

`colcon build --packages-select forklift_nav_deploy` 成功，编辑器及两个独立配置检查工具已安装。

| 测试 | 数量 | 结果 |
| --- | ---: | --- |
| 声光编辑器、存储、监控、异步音频和部署校验 | 91 | 全部通过 |
| 原有五组地图回归 | 28 | 全部通过 |
| business_status 配置加载器回归 | 15 | 全部通过 |
| signal_controller 配置加载器回归 | 26 | 全部通过 |
| 真实检查工具命令行集成 | 8 | 全部通过 |
| 合计 | 168 | 无失败 |

91 项声光测试包含显式启用的两个集成用例：

- 使用真实 Chromium，在独立 Xvfb 显示及临时浏览器配置中验证两次 MP3 下载、不同下载目录、Cookie 保留和正常关闭，不访问用户日常浏览器配置。
- 编辑器自动定位安装的真实检查工具，接受合法快照，并拒绝编辑器格式校验允许、运行版本要求不满足的缺失 `/can_info` 配置。

最终 GUI 完整回归命令为：

```bash
source /opt/ros/melodic/setup.bash
source install/setup.bash
cmake --build build/forklift_nav_deploy --target tests -j4
GTEST_ALSO_RUN_DISABLED_TESTS=1 xvfb-run -a \
  colcon test --packages-select forklift_nav_deploy --return-code-on-test-failure
```

旧版 GoogleTest 的 XML 仍将这两项命名为 DISABLED，但本次 XML 中均为 `status="run"`，确实执行通过。原始结果位于 `build/forklift_nav_deploy/test_results/forklift_nav_deploy/`；加载器结果位于两个 `build/*_config_tools/Testing/Temporary/LastTest.log`。

加载器既有回归包含出厂预设音频和优先级断言，不能直接使用用户定制配置。测试通过 `tools/test_signal_config_checkers.py --runtime-fixtures build/config_factory_fixtures` 生成独立夹具，恢复这些断言所需预设，并通过 CMake 的 TEST_CONFIG 参数指定。该夹具没有替换实际 YAML；现有配置另外交由两个真实检查工具验证，均返回 `valid: true`。

最小 640x420 和常规 1140x760 Qt 窗口均经过测试，已查看最小窗口截图，按钮及状态文本可见；宽表格通过滚动查看。

## 配置保护

两份用户配置的 SHA-256 与修复前一致：

```text
9a05891ea388b4387b47f1362b597f43f9c6d8f1bf02fe83a2ec1aa04d704e39  signal_controller/config/signal_outputs.yaml
d913a4312a212db15a0cf5ab4acf05ed003cf8a3a91a3f51d92242bb6aff7179  business_status/config/legacy_state_constraints.yaml
```

修复前源码归档保留于 `build/signal_configuration_before_fix_20261011.tar.gz`。没有重启当前编辑器或车辆运行节点，没有执行喇叭、灯光或底盘指令。容器新增 Chromium、Xvfb、xauth 等测试依赖；没有升级已有软件包。

## 验证范围

- 当前运行环境缺少完整运行包的 `forklift_3d_protection` 消息依赖，因此本次编译、测试了两个运行包的实际配置解析源码和独立检查工具，没有重编整套车辆节点，也没有做车辆硬件试验。
- 部署校验工具必须与目标运行版本一致。本次结果绑定本地重新构建的检查工具，不说明当前仍在运行的旧节点已加载新配置。
- flock 协调遵守同一协议的编辑器；外部文本编辑器在最后一次检查到重命名之间仍有竞争窗口。两个文件不具备跨文件断电原子性。
- ffprobe 校验容器和 MP3 音轨，并非完整逐帧解码。真实浏览器测试使用本地下载站点，没有自动操作外部配音站点的验证码或验证其网络可用性。

重新启动编辑器后加载新安装的程序及 launch 默认值。配置内容只有经用户保存、部署并重启相应运行节点后，才会影响实际声光输出。
