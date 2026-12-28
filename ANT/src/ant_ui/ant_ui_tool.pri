# 自动生成的文件，请勿手改。
# 生成器：tools/gen_qmake_pri.py（数据源：cmake/ToolSources.cmake + CMakeLists.txt）
# 重新生成：python3 tools/gen_qmake_pri.py

# .pro 里已设置 ANT_UI_TOOL_ROOT（默认 $$PWD/../forklift_nav_deploy）。

ANT_UI_TOOL_PORTABLE_SOURCES += \
    $$ANT_UI_TOOL_ROOT/src/core/enums.cpp \
    $$ANT_UI_TOOL_ROOT/src/core/map_data.cpp \
    $$ANT_UI_TOOL_ROOT/src/core/station.cpp \
    $$ANT_UI_TOOL_ROOT/src/json/json_batch_node_generator.cpp \
    $$ANT_UI_TOOL_ROOT/src/json/json_curve_fit.cpp \
    $$ANT_UI_TOOL_ROOT/src/json/json_durable_io.cpp \
    $$ANT_UI_TOOL_ROOT/src/json/json_map_document.cpp \
    $$ANT_UI_TOOL_ROOT/src/json/json_map_service.cpp \
    $$ANT_UI_TOOL_ROOT/src/json/json_map_workspace.cpp \
    $$ANT_UI_TOOL_ROOT/src/json/json_rviz_marker_builder.cpp \
    $$ANT_UI_TOOL_ROOT/src/manager/map_manager.cpp \
    $$ANT_UI_TOOL_ROOT/src/manager/map_service.cpp \
    $$ANT_UI_TOOL_ROOT/src/loader/txt_loader.cpp \
    $$ANT_UI_TOOL_ROOT/src/export/txt_to_json_exporter.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/config_file_transaction.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/json_editor_widget.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/editor_action_set.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/editor_log_widget.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/json_duplicate_edge_dialog.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/json_value_editor.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/map_canvas_widget.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/mp3_file_io.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/path_list_widget.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/property_panel.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/signal_config_document.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/signal_config_validation.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/vehicle_error_state.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/station_list_widget.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/vehicle_model_defaults.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/yaml_source_editor.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/yaml_value_utils.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/undo_redo/undo_redo_manager.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/operation_command.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/handlers/box_selection_handler.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/handlers/context_menu_handler.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/handlers/curve_control_handler.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/handlers/ruler_measure_handler.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/handlers/station_move_handler.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/handlers/virtual_path_handler.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/layout/editor_layout_manager.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/curve_path_panel.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/layout/rviz_marker_publisher.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/dialogs/editor_search_dialog.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/dialogs/add_path_dialog.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/dialogs/curve_path_dialog.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/dialogs/signal_config_dialog.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/dialogs/signal_audio_web_dialog.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/signal_audio_web_session.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/signal_deployment_check.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/signal_config_paths.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/vehicle_model_selector.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/dialogs/station_dialogs.cpp \
    $$PWD/shims/tool_shim/rviz_embed_widget_compat.cpp \
    $$PWD/shims/tool_shim/point_cloud_manager_compat.cpp \
    $$PWD/shims/tool_shim/editor_point_cloud_controller_compat.cpp \

ANT_UI_TOOL_PORTABLE_HEADERS += \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/manager/map_manager.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/json/json_map_service.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/json/json_map_workspace.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/editor_log_widget.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/station_list_widget.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/path_list_widget.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/property_panel.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/map_canvas_widget.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/operation_command.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/undo_redo/undo_redo_manager.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/editor_action_set.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/json_editor_widget.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/json_value_editor.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/json_duplicate_edge_dialog.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/dialogs/add_path_dialog.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/dialogs/editor_search_dialog.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/dialogs/curve_path_dialog.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/dialogs/station_dialogs.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/dialogs/signal_config_dialog.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/vehicle_model_selector.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/signal_deployment_check.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/signal_audio_web_session.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/dialogs/signal_audio_web_dialog.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/handlers/box_selection_handler.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/handlers/context_menu_handler.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/handlers/curve_control_handler.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/handlers/ruler_measure_handler.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/handlers/station_move_handler.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/handlers/virtual_path_handler.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/layout/editor_layout_manager.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/curve_path_panel.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/layout/rviz_marker_publisher.h \
    $$PWD/shims/tool_shim/forklift_nav_deploy/ui/rviz_embed_widget.h \
    $$PWD/shims/tool_shim/forklift_nav_deploy/ui/editor_point_cloud_controller.h \
    $$PWD/shims/tool_shim/forklift_nav_deploy/point_cloud/point_cloud_manager.h \

# Windows 下这些实现要用桩替换（POSIX 管道 / st_mtim），在 .pro 里清除。
ANT_UI_TOOL_POSIX_SOURCES += \
    $$ANT_UI_TOOL_ROOT/src/ui/mp3_file_io.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/signal_audio_web_session.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/dialogs/signal_audio_web_dialog.cpp \
    $$ANT_UI_TOOL_ROOT/src/ui/signal_deployment_check.cpp \

ANT_UI_TOOL_POSIX_HEADERS += \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/signal_audio_web_session.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/dialogs/signal_audio_web_dialog.h \
    $$ANT_UI_TOOL_ROOT/include/forklift_nav_deploy/ui/signal_deployment_check.h \
