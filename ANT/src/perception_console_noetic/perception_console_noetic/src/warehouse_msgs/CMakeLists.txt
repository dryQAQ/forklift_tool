cmake_minimum_required(VERSION 3.0.2)
project(warehouse_msgs)

# 仅镜像控制台需要的订单状态接口。 / Mirror only the order-state interface used by Console.
find_package(catkin REQUIRED COMPONENTS geometry_msgs message_generation std_msgs)
add_message_files(FILES OrderState.msg)
generate_messages(DEPENDENCIES geometry_msgs std_msgs)
catkin_package(CATKIN_DEPENDS geometry_msgs message_runtime std_msgs)
