#include "forklift_perception_business/business_controller.hpp"
#include <ros/callback_queue.h>
#include "forklift_perception_business/perception_report_publisher.hpp"

int main(int argc, char** argv) {
  ros::init(argc, argv, "forklift_perception_business");
  ros::NodeHandle nh;
  ros::NodeHandle pnh("~");
  try {
    forklift_perception_business::BusinessController controller(nh, pnh);
    forklift_perception_business::PerceptionReportPublisher report(
        nh, pnh, [&controller]() { return controller.conditionStopRequired(); },
        [&controller]() { return controller.lowSpeedRouteBypassRequired(); });
    ros::spin();
  } catch (const std::exception& error) {
    ROS_FATAL("%s", error.what());
    return 2;
  }
  return 0;
}
