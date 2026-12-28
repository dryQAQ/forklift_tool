# ============================================================================
# 部署工具「可移植源码」清单（附录 L 的 W0）
#
# 只收录**不依赖 ROS 运行时 / rviz / Ogre / PCL / OpenCV**的文件。
# 排除清单与理由见 plan/2026-11-16-...附录 L 的 L2/L3/L5。
#
# 新增文件前先确认：
#   1) 该文件及其头文件的 #include 链里没有
#        <ros/...>(除 compat 提供的最小头)、<rviz/...>、<pcl/...>、<opencv2/...>
#   2) 它用到的“被排除能力”在下面的替身里已有对应接口：
#
#   ┌─ 替身（ant_ui 侧实现，不是工具源码）─────────────────────────────
#   │ tool_shim/rviz_embed_widget_compat.cpp
#   │   + tool_shim/forklift_nav_deploy/ui/rviz_embed_widget.h
#   │     工具 RvizEmbedWidget 的替身：内部托管 GlMapView，转发全部
#   │     方法/信号（视角、点云来源、车体模型、框选/曲线控制点/右键/Tab）。
#   │     新增工具调用的方法必须先在这里实现，否则链接报 undefined reference。
#   │ tool_shim/point_cloud_manager_compat.cpp
#   │     去 PCL 的 PointCloudManager 替身（instance()/setCurrentFloor() 等最小面）。
#   │     若要支持“多楼层缓存”，先扩这个替身。
#   │ tool_shim/editor_point_cloud_controller_compat.cpp
#   │     用 ant_ui::view 的 PCD/PLY 解析替代 PCL/OpenCV 的导入/出图。
#   │
#   ├─ ROS 头替身（只给 IDL + 进程内收发，不给节点运行时）─────────────────
#   │ compat/ros/log.h            ROS_* 日志宏 → stderr
#   │ compat/ros/pose_sink.h      /current_pose 的进程内发布/订阅
#   │ compat/ros/subscriber.h     最小 Subscriber 替身（车体状态类面板用）
#   │ compat/geometry_msgs/PoseStamped.h  POD 结构体
#   │ compat/sys/file.h           fcntl/flock 的 Windows 替身（LockFileEx 语义）
#   │                             —— config_file_transaction 用它给 YAML 加建议锁；
#   │                             Linux 下 include_next 转回系统头，不要删
#   │ 原则：真依赖 ros::init / NodeHandle / param / Publisher 时**编译期失败**，
#   │       不要加“看起来能用”的空实现（会静默跑错）。
#   └──────────────────────────────────────────────────────────────────
#
# 另：工具侧最低版本要求（ant_ui 直接调用的两处改动）见 docs/阶段B自检.md §4。
# ============================================================================

set(ANT_UI_TOOL_PORTABLE_SOURCES
  # ---- 业务层：地图数据模型 ----
  ${ANT_UI_TOOL_ROOT}/src/core/enums.cpp
  ${ANT_UI_TOOL_ROOT}/src/core/map_data.cpp
  ${ANT_UI_TOOL_ROOT}/src/core/station.cpp

  # ---- 业务层：JSON v2 文档 / 服务 / 工作区 / 持久化 ----
  ${ANT_UI_TOOL_ROOT}/src/json/json_batch_node_generator.cpp
  ${ANT_UI_TOOL_ROOT}/src/json/json_curve_fit.cpp
  ${ANT_UI_TOOL_ROOT}/src/json/json_durable_io.cpp
  ${ANT_UI_TOOL_ROOT}/src/json/json_map_document.cpp
  ${ANT_UI_TOOL_ROOT}/src/json/json_map_service.cpp
  ${ANT_UI_TOOL_ROOT}/src/json/json_map_workspace.cpp

  # ---- 业务层：Markers（纯数据生成，渲染由 ant_ui 视图层消费）----
  ${ANT_UI_TOOL_ROOT}/src/json/json_rviz_marker_builder.cpp

  # ---- 业务层：地图管理器（命令式增删改 + 变更通知）----
  ${ANT_UI_TOOL_ROOT}/src/manager/map_manager.cpp
  ${ANT_UI_TOOL_ROOT}/src/manager/map_service.cpp

  # ---- 旧格式：TXT 装载与 TXT→JSON 导出 ----
  ${ANT_UI_TOOL_ROOT}/src/loader/txt_loader.cpp
  ${ANT_UI_TOOL_ROOT}/src/export/txt_to_json_exporter.cpp

  # ---- UI：纯 Qt 面板与对话框（不依赖 rviz / PCL / ROS 运行时）----
  # 暂缺：vehicle_error_widget / vehicle_error_monitor（依赖 ros::Subscriber，
  #       等 TCP 数据源落地）、curve_path_panel 与 station_module
  #       （依赖 RvizMarkerPublisher 的发布语义，等 W4 接线时加入）。
  # 排除（POSIX 专属）：signal_audio_web_session / signal_audio_web_dialog 用
  #       pipe + QSocketNotifier + 外部浏览器进程做音频试听，Windows 无对应机制；
  #       Windows 上由 tool_shim 提供同名桩类，明确提示"仅 Linux 提供"。
  ${ANT_UI_TOOL_ROOT}/src/ui/config_file_transaction.cpp
  # JSON v2 编辑器：站点/路径/曲线/区域/属性/绑定/撤销/框选/右键菜单/快捷键
  # 全部在它的实现里。画布是 tool_shim 的 RvizEmbedWidget（内部是 GlMapView）。
  ${ANT_UI_TOOL_ROOT}/src/ui/json_editor_widget.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/editor_action_set.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/editor_log_widget.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/json_duplicate_edge_dialog.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/json_value_editor.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/map_canvas_widget.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/mp3_file_io.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/path_list_widget.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/property_panel.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/signal_config_document.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/signal_config_validation.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/vehicle_error_state.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/station_list_widget.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/vehicle_model_defaults.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/yaml_source_editor.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/yaml_value_utils.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/undo_redo/undo_redo_manager.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/operation_command.cpp

  # ---- 交互 handler（不依赖 rviz 实现，只依赖 shim 的少量方法）----
  # 通过 tool_shim 提供的 RvizEmbedWidget 薄适配类转发给 IMapView。
  ${ANT_UI_TOOL_ROOT}/src/ui/handlers/box_selection_handler.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/handlers/context_menu_handler.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/handlers/curve_control_handler.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/handlers/ruler_measure_handler.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/handlers/station_move_handler.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/handlers/virtual_path_handler.cpp

  # ---- 曲线路径（完整还原工具行为：面板 + 控制点 + 预览）----
  # 布局管理器：纯 Qt（无 rviz 依赖），部署页用它复刻工具的浮层控件。
  ${ANT_UI_TOOL_ROOT}/src/ui/layout/editor_layout_manager.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/curve_path_panel.cpp
  # Marker 发布器：ros::Publisher 已被 compat 接到进程内 MarkerSink
  ${ANT_UI_TOOL_ROOT}/src/ui/layout/rviz_marker_publisher.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/dialogs/editor_search_dialog.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/dialogs/add_path_dialog.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/dialogs/curve_path_dialog.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/dialogs/signal_config_dialog.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/dialogs/signal_audio_web_dialog.cpp

  # 音频试听：真实现依赖 POSIX 管道 + 外部浏览器。
  # 交叉编译到 Windows 时这两个文件会被 CMake 剔除并替换为桩。
  ${ANT_UI_TOOL_ROOT}/src/ui/signal_audio_web_session.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/signal_deployment_check.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/signal_config_paths.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/vehicle_model_selector.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/vehicle_model_defaults.cpp
  ${ANT_UI_TOOL_ROOT}/src/ui/dialogs/station_dialogs.cpp
)

# ---- ant_ui 侧的替身实现（不是工具源码）----
# RvizEmbedWidget（托管 GlMapView）、PointCloudManager（去 PCL）、
# EditorPointCloudController（去 PCL/OpenCV）。
# 放进同一个静态库：工具源码（json_editor_widget）引用了这些符号，
# 分成两个库时静态链接顺序会把它们漏掉。
list(APPEND ANT_UI_TOOL_PORTABLE_SOURCES
  ${ANT_UI_TOOL_SHIM_ROOT}/rviz_embed_widget_compat.cpp
  ${ANT_UI_TOOL_SHIM_ROOT}/point_cloud_manager_compat.cpp
  ${ANT_UI_TOOL_SHIM_ROOT}/editor_point_cloud_controller_compat.cpp
)

# AUTOMOC 必须看到带 Q_OBJECT 的头文件本体，否则 moc 不生成，
# 链接时会缺 staticMetaObject / 信号实现。
# 这里收录**所有参与编译**的 Q_OBJECT 头（不含 rviz/PCL/ROS 专属的那些）。
set(ANT_UI_TOOL_PORTABLE_HEADERS
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/manager/map_manager.h
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/json/json_map_service.h
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/json/json_map_workspace.h

  # 面板与对话框（部署工具页直接使用）
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/editor_log_widget.h
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/station_list_widget.h
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/path_list_widget.h
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/property_panel.h
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/map_canvas_widget.h
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/operation_command.h
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/undo_redo/undo_redo_manager.h
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/editor_action_set.h
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/json_editor_widget.h
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/json_value_editor.h
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/json_duplicate_edge_dialog.h
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/dialogs/add_path_dialog.h
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/dialogs/editor_search_dialog.h
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/dialogs/curve_path_dialog.h
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/dialogs/station_dialogs.h
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/dialogs/signal_config_dialog.h
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/vehicle_model_selector.h
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/signal_deployment_check.h
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/signal_audio_web_session.h
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/dialogs/signal_audio_web_dialog.h

  # 交互 handler 与曲线组件：信号需要 moc，否则链接期报 undefined reference
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/handlers/box_selection_handler.h
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/handlers/context_menu_handler.h
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/handlers/curve_control_handler.h
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/handlers/ruler_measure_handler.h
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/handlers/station_move_handler.h
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/handlers/virtual_path_handler.h
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/layout/editor_layout_manager.h
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/curve_path_panel.h
  ${ANT_UI_TOOL_ROOT}/include/forklift_nav_deploy/ui/layout/rviz_marker_publisher.h

  # 替身头（带 Q_OBJECT，需要 AUTOMOC）
  ${ANT_UI_TOOL_SHIM_ROOT}/forklift_nav_deploy/ui/rviz_embed_widget.h
  ${ANT_UI_TOOL_SHIM_ROOT}/forklift_nav_deploy/ui/editor_point_cloud_controller.h
  ${ANT_UI_TOOL_SHIM_ROOT}/forklift_nav_deploy/point_cloud/point_cloud_manager.h
)
