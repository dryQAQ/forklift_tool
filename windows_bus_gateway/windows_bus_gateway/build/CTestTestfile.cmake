# CMake generated Testfile for 
# Source directory: /home/wel/work/external_ws/src/windows_bus_gateway
# Build directory: /home/wel/work/external_ws/src/windows_bus_gateway/build
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test(windows_bus_gateway_file_service "/home/wel/work/external_ws/src/windows_bus_gateway/build/windows_bus_gateway_file_service_test")
set_tests_properties(windows_bus_gateway_file_service PROPERTIES  _BACKTRACE_TRIPLES "/home/wel/work/external_ws/src/windows_bus_gateway/CMakeLists.txt;429;add_test;/home/wel/work/external_ws/src/windows_bus_gateway/CMakeLists.txt;0;")
add_test(windows_bus_gateway_frame "/home/wel/work/external_ws/src/windows_bus_gateway/build/windows_bus_gateway_frame_test")
set_tests_properties(windows_bus_gateway_frame PROPERTIES  _BACKTRACE_TRIPLES "/home/wel/work/external_ws/src/windows_bus_gateway/CMakeLists.txt;438;add_test;/home/wel/work/external_ws/src/windows_bus_gateway/CMakeLists.txt;0;")
add_test(windows_bus_gateway_protocol_rules "/home/wel/work/external_ws/src/windows_bus_gateway/build/windows_bus_gateway_protocol_rules_test")
set_tests_properties(windows_bus_gateway_protocol_rules PROPERTIES  _BACKTRACE_TRIPLES "/home/wel/work/external_ws/src/windows_bus_gateway/CMakeLists.txt;448;add_test;/home/wel/work/external_ws/src/windows_bus_gateway/CMakeLists.txt;0;")
add_test(windows_bus_gateway_discovery "/home/wel/work/external_ws/src/windows_bus_gateway/build/windows_bus_gateway_discovery_test")
set_tests_properties(windows_bus_gateway_discovery PROPERTIES  _BACKTRACE_TRIPLES "/home/wel/work/external_ws/src/windows_bus_gateway/CMakeLists.txt;457;add_test;/home/wel/work/external_ws/src/windows_bus_gateway/CMakeLists.txt;0;")
add_test(windows_bus_gateway_config "/home/wel/work/external_ws/src/windows_bus_gateway/build/windows_bus_gateway_config_test")
set_tests_properties(windows_bus_gateway_config PROPERTIES  _BACKTRACE_TRIPLES "/home/wel/work/external_ws/src/windows_bus_gateway/CMakeLists.txt;468;add_test;/home/wel/work/external_ws/src/windows_bus_gateway/CMakeLists.txt;0;")
add_test(windows_bus_gateway_twist "/home/wel/work/external_ws/src/windows_bus_gateway/build/windows_bus_gateway_twist_test")
set_tests_properties(windows_bus_gateway_twist PROPERTIES  _BACKTRACE_TRIPLES "/home/wel/work/external_ws/src/windows_bus_gateway/CMakeLists.txt;478;add_test;/home/wel/work/external_ws/src/windows_bus_gateway/CMakeLists.txt;0;")
add_test(windows_bus_gateway_keyboard_control "/home/wel/work/external_ws/src/windows_bus_gateway/build/windows_bus_gateway_keyboard_control_test")
set_tests_properties(windows_bus_gateway_keyboard_control PROPERTIES  _BACKTRACE_TRIPLES "/home/wel/work/external_ws/src/windows_bus_gateway/CMakeLists.txt;488;add_test;/home/wel/work/external_ws/src/windows_bus_gateway/CMakeLists.txt;0;")
add_test(windows_bus_gateway_keyboard_control_message "/home/wel/work/external_ws/src/windows_bus_gateway/build/windows_bus_gateway_keyboard_control_message_test")
set_tests_properties(windows_bus_gateway_keyboard_control_message PROPERTIES  _BACKTRACE_TRIPLES "/home/wel/work/external_ws/src/windows_bus_gateway/CMakeLists.txt;500;add_test;/home/wel/work/external_ws/src/windows_bus_gateway/CMakeLists.txt;0;")
subdirs("gtest")
