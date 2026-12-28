Header header  #头

string vehicle_id  #车辆id
string vehicle_ip  #车辆ip
geometry_msgs/Pose pose  #当前位置
int8 current_floor

string task_id    #任务id
uint8 taskInfo_state  #当前任务状态
uint8 taskInfo_type   #当前任务类型

uint8 mode        # 控制模式 (对应mode) 
RcsVehiclekeys[] keys      # 按键的信息 (对应keys)

float64 speed     # 速度 (对应speed) 
float64 angle     # 转角 (对应angle)
float64 obstacle_distance     # 障碍物距离 （0表示已停障）



