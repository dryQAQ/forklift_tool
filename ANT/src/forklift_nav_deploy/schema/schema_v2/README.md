# 叉车地图格式 V2（多文件版）

## 概述

基于行业通用方案，结合原有项目设计的多文件地图格式。

## 文件结构

```
schema_v2/
├── meta.json           # 元信息
├── nodes.json         # 节点（坐标、朝向、楼层）
├── edges.json         # 边（路线、限速）
├── zones.json         # 区域
├── landmarks.json     # 地标
├── bindings.json      # 绑定信息（设备、动作等）
└── README.md
```

---

## 文件说明

### 1. meta.json - 元信息

```json
{
  "version": "1.0",
  "name": "仓库001",
  "description": "一楼仓库布局图",
  "created": "2024-01-15",
  "updated": "2024-01-20",
  "creator": "某某机器人公司",
  "coordinateSystem": {
    "type": "右手坐标系",
    "unit": "米",
    "originX": 0,
    "originY": 0
  },
  "summary": {
    "nodeCount": 8,
    "edgeCount": 7,
    "zoneCount": 3,
    "landmarkCount": 4
  }
}
```

| 字段 | 说明 |
|------|------|
| `version` | 地图版本号 |
| `name` | 地图名称 |
| `description` | 地图描述 |
| `created` | 创建日期 |
| `updated` | 更新日期 |
| `creator` | 创建者 |
| `coordinateSystem` | 坐标系定义 |
| `summary` | 统计摘要 |

#### coordinateSystem 坐标系

| 字段 | 说明 |
|------|------|
| `type` | 坐标系类型（如：右手坐标系） |
| `unit` | 单位（如：米） |
| `originX` | 原点X坐标 |
| `originY` | 原点Y坐标 |

#### summary 统计摘要

| 字段 | 说明 |
|------|------|
| `nodeCount` | 节点数量 |
| `edgeCount` | 边数量 |
| `zoneCount` | 区域数量 |
| `landmarkCount` | 地标数量 |

---

### 2. nodes.json - 节点

```json
{
  "nodes": [
    {
      "id": 0,
      "name": "入库点",
      "position": {"x": -11.4685, "y": 3.13003, "z": 0.0},
      "quaternion": {"x": -0.991422, "y": 0.130698, "z": 0.0, "w": 1.0},
      "floor": 1
    }
  ]
}
```

| 字段 | 说明 |
|------|------|
| `id` | 节点ID（字符串，如N001） |
| `name` | 名称 |
| `position` | 位置坐标 |
| `quaternion` | 四元数朝向 |
| `floor` | 楼层 |

### 3. edges.json - 边

```json
{
  "edges": [
    {
      "id": 0,
      "from": "N001",
      "to": "N002",
      "name": "主通道1",
      "type": ["standard"],
      "maxSpeed": 20,
      "direction": "BOTH",
      "avoidance": {
        "enabled": true,
        "left": 0.3,
        "right": 0.3,
        "front": 1.0,
        "rear": 0.5
      },
      "rotationAllowed": false,
      "maxLoad": 2000,
      "allowedVehicles": ["叉车01号"],
      "perception": {
        "name": "standard",
        "disabledSensors": []
      }
    },
    {
      "id": 1,
      "from": "N006",
      "to": "N007",
      "name": "弧形通道",
      "type": ["standard", "tight_turn"],
      "maxSpeed": 10,
      "direction": "BOTH",
      "avoidance": {
        "enabled": true,
        "left": 0.3,
        "right": 0.3,
        "front": 1.0,
        "rear": 0.5
      },
      "rotationAllowed": false,
      "maxAcceleration": 0.3,
      "maxDeceleration": 0.5,
      "curve": {
        "sampleDistance": 0.2,
        "points": [
          {"x": 0.0, "y": 0.0, "z": 0.0},
          {"x": 1.0, "y": 0.5, "z": 0.0},
          {"x": 2.0, "y": 1.5, "z": 0.0},
          {"x": 3.0, "y": 2.0, "z": 0.0}
        ]
      }
    }
  ]
}
```

| 字段 | 说明 |
|------|------|
| `id` | 边序号 |
| `from` | 起点节点ID（字符串） |
| `to` | 终点节点ID（字符串） |
| `name` | 边名称 |
| `type` | 类型数组（可多个） |
| `maxSpeed` | 最大速度（km/h） |
| `direction` | 方向（ONE单向/BOTH双向） |
| `avoidance` | 避障参数对象，包含 enabled/left/right/front/rear |
| `rotationAllowed` | 是否允许旋转 |
| `maxAcceleration` | 最大加速度（m/s²） |
| `maxDeceleration` | 最大减速度（m/s²） |
| `curve` | 曲线信息，包含 `sampleDistance` 和 `points` |
| `curve.sampleDistance` | 曲线离散采样间距（米），例如 `0.2` |
| `curve.points` | 贝塞尔曲线控制点数组 |
| `maxLoad` | 最大负载（kg） |
| `allowedVehicles` | 允许通过的车辆 |
| `perception` | 感知参数，包含 name 和 disabledSensors |

### 4. zones.json - 区域

```json
{
  "zones": [
    {
      "id": "ZONE_STORAGE",
      "name": "存储区",
      "type": "STORAGE",
      "members": [
        {
          "type": "node_group",
          "name": "A区货架",
          "nodes": ["N001", "N002", "N003"]
        },
        {
          "type": "polygon",
          "name": "危险区",
          "nodes": ["N010", "N011", "N012"]
        }
      ],
      "subTypes": ["ROUTE"]
    }
  ]
}
```

| 字段 | 说明 |
|------|------|
| `id` | 区域ID |
| `name` | 区域名称 |
| `type` | 区域业务类型 |
| `members` | 区域成员数组（节点组或多边形） |
| `subTypes` | 区域用途（ROUTE/RESTRICTED/PUBLIC_RESTRICTED/ZONE_RESTRICTED/WORKSPACE/STAGING/DANGER/DEADLOCK_AVOID/ASSOCIATED） |
| `properties` | 扩展属性 |

#### members 成员类型

| 字段 | 说明 |
|------|------|
| `type` | 成员类型：`node_group`（节点组）或 `polygon`（多边形） |
| `name` | 成员名称（可选） |
| `nodes` | 节点ID列表（node_group任意数量，polygon至少3个点；polygon写入时按相对质心的极角排序，同角度按距离、ID排序） |
| `properties` | 扩展属性 |

### 6. landmarks.json - 地标

```json
{
  "landmarks": [
    {
      "id": "LM001",
      "name": "反光柱1",
      "type": "REFLECTOR",
      "nodeId": "N001",
      "zoneId": "ZONE_STORAGE",
      "properties": {
        "diameter": 0.06
      }
    }
  ]
}
```

| 字段 | 说明 |
|------|------|
| `id` | 地标ID |
| `name` | 地标名称 |
| `type` | 地标类型 |
| `nodeId` | 引用的节点ID |
| `zoneId` | 所属区域ID |
| `properties` | 扩展属性 |

### 7. bindings.json - 绑定信息

```json
{
  "bindings": [
    {
      "pointId": "N003",
      "pointName": "动作点1",
      "type": "ACTION",
      "actionRules": [
        {
          "actions": [
            {"type": "lift", "params": 0.20},
            {"type": "wait", "params": 1.0}
          ]
        }
      ]
    },
    {
      "pointId": "N004",
      "pointName": "A1前置点",
      "type": "PRE_POINT",
      "boundCarports": ["A1"],
      "actionRules": [
        {
          "fromNodeId": "N003",
          "actions": [{"type": "lift", "params": 0.20}]
        },
        {
          "fromNodeId": "N005",
          "actions": [{"type": "lower", "params": 0.20}]
        }
      ]
    }
  ]
}
```

| 字段 | 说明 |
|------|------|
| `pointId` | 对应的节点ID |
| `pointName` | 对应的节点名称 |
| `type` | 绑定类型 |
| `boundCarports` | 绑定的库位（PRE_POINT类型） |
| `actionRules` | 按路线前驱/后继方向配置的动作规则（ACTION/PRE_POINT类型） |
| `actions` | ACTION/PRE_POINT的旧版顶层动作；CONNECT动作位于modules[].actions |
| `chargerIp` | 充电桩IP |
| `boundVehicleIps` | 绑定的车辆IP |
| `boundVehicleNames` | 绑定的车辆名称 |
| `modules` | 模块列表；CONNECT模块可配置geometry和actions |
| `geometry` | 库位或充电点的可选完整实体几何（STOCK/CHARGE类型） |
| `stockProperties` | 库位属性（STOCK类型） |

---

## 绑定类型 (bindings.type)

| 类型 | 说明 | 特有字段 |
|------|------|----------|
| `CHARGE` | 充电点 | geometry, chargerIp, boundVehicleIps, boundVehicleNames |
| `STOP` | 停止点 | boundVehicleIps, boundVehicleNames |
| `ACTION` | 动作点 | actionRules |
| `PRE_POINT` | 前置点 | boundCarports, actionRules |
| `DETECT` | 识别点 | modules, enabled, actionType, actionMode |
| `CONNECT` | 设备对接点 | modules（模块内配置actions） |
| `WAIT` | 等待点 | walkRequest |
| `STOCK` | 库位点 | geometry, stockProperties |

---

## 动作规则 (actionRules)

`ACTION` 和 `PRE_POINT` 使用 `actionRules` 配置动作。每条规则中的 `actions` 按数组顺序串行执行。

`fromNodeId` 表示车辆进入当前点时，当前规划路线中的直接前驱节点ID；`toNodeId` 表示车辆离开当前点时的直接后继节点ID。匹配依据是规划路线的节点顺序，不依据节点坐标、节点四元数或边的声明方向。

- `fromNodeId` 和 `toNodeId` 可以同时配置，且必须同时匹配；也可以只配置其中一个。任意规则均可省略两个字段，表示不限制对应方向。
- 允许多条规则使用相同的方向组合，也允许方向条件重叠并同时匹配多条规则。具体选择或处理方式由使用该配置的软件决定。
- 同一 `(pointId,type)` 可以有多条绑定；`actions` 数组允许重复动作，包括多个 `arrivalOffset`。软件不对绑定、规则或动作做唯一性限制，操作人员负责确认配置及执行结果。
- 没有匹配规则时不执行动作。
- 已配置的节点ID必须与当前点直接相连。
- 新格式使用 `actionRules`；旧版顶层 `actions` 继续兼容读取，并等价于一条不带 `fromNodeId` 和 `toNodeId` 的规则。两者不得同时出现。

两个方向都配置时，规则约束的是当前点周围的直接连续片段“前驱 → 当前点 → 后继”，不会匹配该点的其他前驱/后继分支；若完整路线在更远处不同但共享此片段，仍会匹配。

前置点还必须满足当前任务的目标库位存在于 `boundCarports` 中，才进行方向匹配和动作执行。例如：

```text
规划路线 N003 -> N004 -> N005，目标库位 A1：可匹配 fromNodeId=N003、toNodeId=N005 的规则
规划路线 N003 -> N004 -> N006，目标库位 A1：不匹配上述规则（直接后继不同）
规划路线 N003 -> N004，目标库位 B1：不触发该前置点
```

---

## CONNECT设备对接动作

`CONNECT` 表示设备对接点。每个 `module` 同时定义设备身份、可选几何和该设备的方向动作。CONNECT 必须配置 `modules`，不再使用顶层 `actions`、`actionType`、`actionMode` 或 `actionRules`。

```json
{
  "pointId": "N009",
  "pointName": "电梯入口",
  "type": "CONNECT",
  "modules": [
    {
      "code": "elevator_01",
      "type": "elevator",
      "connectRole": "elevator_hall",
      "actions": [
        {
          "fromNodeId": "N008",
          "action": "call",
          "doorMode": "front",
          "waitMode": "feedback",
          "waitSec": 0.0,
          "timeoutSec": 30.0,
          "maintainMode": "once",
          "maintainPeriodSec": 0.0
        }
      ]
    }
  ]
}
```

### CONNECT字段

| 字段 | 说明 |
|------|------|
| `pointId` | 当前设备对接点对应的节点ID |
| `modules` | 当前对接点的设备模块列表 |
| `modules[].code` | 设备ID，是模块内动作所属设备的唯一标识 |
| `modules[].type` | 设备类型：`elevator`、`door`、`lift`、`conveyor`、`custom` |
| `modules[].connectRole` | 可选；仅 `elevator` 使用。`elevator_hall` 表示楼层厅外点，`elevator_cabin` 表示电梯轿厢内点 |
| `modules[].geometry` | 设备的可选几何信息 |
| `modules[].actions` | 该设备的方向动作列表；可省略或为空 |
| `fromNodeId` | 可选，路线进入当前点的前驱节点ID |
| `toNodeId` | 可选，路线离开当前点的后继节点ID |
| `action` | 设备动作：`open`、`close`、`call`、`transfer`、`release`、`reset` |
| `doorMode` | 仅电梯动作使用的门模式：`front`=前门，`rear`=后门，`both`=双门；省略时默认使用前门 |
| `waitMode` | `none`立即完成，`timer`等待`waitSec`，`feedback`等待设备成功反馈 |
| `waitSec` | timer模式等待时间，单位秒 |
| `timeoutSec` | feedback模式等待首次反馈的超时时间，单位秒 |
| `maintainMode` | `once`只执行一次，`continuous`首次成功后持续保持 |
| `maintainPeriodSec` | 持续保持周期，单位秒；`once`时必须为0 |

每条动作至少配置 `fromNodeId` 或 `toNodeId` 之一；两者都配置时必须同时匹配当前路线的前驱和后继。动作不再重复配置设备ID和类型，业务逻辑直接使用所属模块的 `code` 和 `type` 生成设备操作。

业务逻辑遍历各模块并匹配模块内的方向动作。同一模块匹配出的多条动作按 `actions[]` 数组顺序串行执行，上一条满足等待条件后才执行下一条；不同模块的动作默认并行。`waitMode=none` 立即完成当前串行阶段。`maintainMode=continuous` 的保持动作持续到同一设备收到后续释放或控制结束请求。

例如连续门对接点中，`door_01` 模块的 `close` 与 `door_02` 模块的 `open` 可以并行；若某个模块的 `actions[]` 依次配置 `reset`、`open`，则该模块先完成 `reset` 再执行 `open`。模块未配置动作或 `actions` 为空时只作为设备或几何声明，不产生设备操作。

电梯楼层信息不在 CONNECT action 中重复保存，由业务根据节点 `floor` 和任务路线计算源楼层、目标楼层；`elevator_access` 仍只表示路线边属性，不等同于电梯动作。

`connectRole` 描述车辆所在的物理空间，只用于地图展示、路线编排和业务校验，不改变设备命令。它是可选字段，以兼容已有地图；非电梯模块不得配置。典型四点流程为：

```text
A 普通点 -> 源楼层厅外呼梯点 H -> 源楼层轿厢内转运点 T
  -> 目标楼层厅外呼梯点 H -> 普通点

H（呼梯点）                 elevator_hall  + call/release
T（转运点）                 elevator_cabin + transfer/open
```

一键部署按上述 H/T 拓扑生成动作；已有地图中采用独立目标厅点和目标轿厢点的旧式四点配置仍可继续加载，不会被自动迁移。
一键部署生成的门控和梯控动作统一使用 `waitMode=feedback`、`waitSec=0`、`timeoutSec=30`、`maintainMode=once`；手工动作仍可按实际设备能力单独配置等待方式。

电梯动作是由电梯执行包完成的复合动作，不在地图中拆分轿厢门或厅门动作：

`doorMode` 只对 `elevator` 模块生效。`call` 使用当前 `source_floor` 的门；`transfer` 使用源楼层门完成关门并跨楼层运行；转运点 T 的 `open(toNodeId=A)` 在前往呼梯点 A 前打开目标楼层门；`release` 的 `fromNodeId` 必须是配对转运点 T，使用目标楼层门完成关门并释放电梯占用。源楼层关门所需的门模式由电梯会话保存的首个 `call` 门模式确定。普通 `door` 模块不配置该字段。业务或设备执行层再将 `front/rear/both` 转换为底层协议的门位掩码。

```text
elevator + call
  -> 呼梯到源楼层
  -> 源楼层开门
  -> 返回 READY_TO_ENTER

elevator + transfer
  -> 关闭源楼层门
  -> 确保电梯运行会话已建立（呼梯请求幂等或复用）
  -> 跨楼层运行
  -> 到达目标楼层

elevator + open（转运点，toNodeId=A）
  -> 打开目标楼层门
  -> 等待设备反馈
  -> 返回 READY_TO_EXIT

elevator + release
  -> 确认车辆完全驶出
  -> 关闭目标楼层厅门
  -> 等待设备反馈
  -> 释放电梯占用
```

只有与电梯无关的独立门控才单独配置 `door` 模块和 `open/close` 动作。`toNodeId` 表示当前点的真实后继节点，不能填写当前 `pointId` 自身。

---

## 库位属性 (stockProperties)

| 字段 | 说明 | 单位 |
|------|------|------|
| `shelfName` | 库位名称 | - |
| `shelfCode` | 库位编号 | - |
| `length` | 已废弃；库位长度，新格式使用 `geometry.size.x` | 米 |
| `width` | 已废弃；库位宽度，新格式使用 `geometry.size.y` | 米 |
| `height` | 已废弃；库位高度，新格式使用 `geometry.size.z` | 米 |
| `storageHeight` | 叉臂取放货使用的库位基准高度，与实体几何高度独立 | 米 |
| `passageWidth` | 已废弃；旧版通道宽度，新路线生成不再使用 | 米 |
| `approachProfile` | 转入库位前的靠边路线参数 | - |
| `maxLoad` | 最大负载 | kg |
| `actionGroup` | 动作组 | - |

---

## 实体几何 (geometry)

库位和充电点在 binding 顶层独立设置完整的 `geometry`；对接点中的电梯、输送线等设备在各自的 `modules[].geometry` 中独立设置。未设置 `geometry` 表示对应实体不配置区域，由业务程序跳过相关区域识别。

| 字段 | 说明 | 单位 |
|------|------|------|
| `shape` | 几何形状，当前仅支持 `box` | - |
| `size.x` | 沿节点局部X轴的长度 | 米 |
| `size.y` | 沿节点局部Y轴的宽度 | 米 |
| `size.z` | 沿节点局部Z轴的高度 | 米 |
| `pose.position` | 从节点坐标到包围盒中心的局部坐标偏移 | 米 |
| `pose.yaw` | 相对于节点朝向的附加偏航角 | 弧度 |

局部坐标约定为X向前、Y向左、Z向上。最终包围盒中心为节点位置加上经节点四元数旋转后的 `pose.position`，最终方向为节点 `quaternion` 叠加 `pose.yaw`。

`geometry` 一旦出现，就必须完整提供 `shape`、`size` 和 `pose`；`size` 与 `pose.position` 均须提供完整的 `x/y/z`，`pose` 还须提供 `yaw`。CONNECT binding 顶层不使用 `geometry`，其几何分别归属于各模块。新格式库位禁止同时填写 `geometry` 与旧的 `stockProperties.length/width/height`。`stockProperties.storageHeight` 用于叉臂取放货的基准高度，不受该限制影响。

兼容读取旧地图时，程序仅在库位没有 `geometry` 时读取 `stockProperties.length/width/height`；新地图应以 binding 的 `geometry` 作为唯一实体几何数据源，叉臂作业高度则优先读取 `stockProperties.storageHeight`，缺失时回退到 `geometry.size.z`。

---

## 库位靠边路线 (approachProfile)

`stockProperties.approachProfile` 用于描述车辆直角转入库位前的靠边轨迹。未设置时保持原路线；一旦设置，三个参数必须全部提供。

```json
"approachProfile": {
  "lateralDistance": 0.3,
  "longitudinalDistance": 1.0,
  "diagonalLongitudinalDistance": 0.8
}
```

| 字段 | 说明 | 单位 |
|------|------|------|
| `lateralDistance` | 主通道中心线到靠边路线的横向距离，必须大于0 | 米 |
| `longitudinalDistance` | 完成横移后，沿靠边路线直行到转弯点的距离，允许为0 | 米 |
| `diagonalLongitudinalDistance` | 斜行段在主通道方向上的纵向投影距离，必须大于0 | 米 |

路线位置关系：

```text
主通道中心线
A ----------------
                  \
                   \ 斜行靠边
                    B -------- C
                               |
                               | 转入库位
```

- A：开始横向偏移的位置。
- B：完成横向偏移、进入靠边直线的位置。
- C：直角转弯点。
- A到B的横向位移为 `lateralDistance`。
- A到B沿主通道方向的投影为 `diagonalLongitudinalDistance`。
- B到C为 `longitudinalDistance`。
- 距离C开始横向偏移的位置为 `longitudinalDistance + diagonalLongitudinalDistance`。
- 斜线实际长度为 `sqrt(lateralDistance^2 + diagonalLongitudinalDistance^2)`。
- 左右方向由路线生成程序根据主通道方向与库位进入支路方向判断，不在参数中保存。

`approachProfile` 改变路线的空间形状；动作中的 `arrivalOffset` 只改变沿路线方向的动作触发位置，两者互不替代。旧字段 `passageWidth` 仅用于历史数据兼容，不再参与靠边距离计算。

---

## 动作组 (actionGroup)

| 字段 | 说明 | 单位 |
|------|------|------|
| `liftSpeed` | 抬升速度 | 米/秒 |
| `lowerSpeed` | 下降速度 | 米/秒 |
| `liftHeight` | 取货时抬升高度（相对于库位高度） | 米 |

---

## 边类型 (edge.type)

| 类型 | 说明 |
|------|------|
| `standard` | 标准 |
| `offset` | 由原路线横向偏移生成的边 |
| `charge` | 充电路线，推荐与基础通行类型组合使用，如 `["standard", "charge"]` |
| `elevator_access` | 电梯 |
| `narrow` | 窄道 |
| `reverse` | 倒着走 |
| `slope_up` | 上坡 |
| `slope_down` | 下坡 |
| `tight_turn` | 急转弯 |
| `large_turn_right_only` | 仅右转 |
| `large_turn_left_only` | 仅左转 |
| `turn_angle_forward_reverse` | 航向自适应行驶 |
| `intersection` | 交叉路口 |
| `blind_spot` | 盲区 |
| `uneven` | 路面不平 |
| `wet` | 湿滑 |

---

## 区域业务类型 (zone.type)

| 类型 | 说明 |
|------|------|
| `STORAGE` | 存储区 |
| `PARKING` | 停车区 |
| `CHARGING` | 充电区 |
| `RESTRICTED` | 限制区 |
| `SPEED_LIMIT` | 限速区 |
| `NARROW` | 窄通道区 |
| `ENTRY` | 入口区 |
| `EXIT` | 出口区 |
| `WORKSPACE` | 工作区 |
| `GENERIC` | 通用区域 |
| `KEYPOINT` | 关键点区域 |

---

## 区域用途 (zone.subTypes)

| 类型 | 说明 |
|------|------|
| `ROUTE` | 路线区域 |
| `RESTRICTED` | 管制区 |
| `PUBLIC_RESTRICTED` | 公共管制区 |
| `DEADLOCK_AVOID` | 避让区（死锁解锁搜避让点的兜底停靠区） |
| `ZONE_RESTRICTED` | 区域管制（关联区域） |
| `WORKSPACE` | 工作区域（成员为路网节点，车辆可用区域由配置同步下发） |
| `STAGING` | 暂存区（接驳库位区，可作路径首末段，不可作中途穿越或临时停靠） |
| `DANGER` | 危险区域 |
| `ASSOCIATED` | 关联点 |

---

## 区域成员类型 (zone.members[].type)

| 类型 | 说明 |
|------|------|
| `node_group` | 节点组 |
| `polygon` | 多边形区域（至少3个顶点） |

区域成员类型按新建时的选择方式自动判定：

- Ctrl 拖框选中 **≥ 3 个站点** 时创建 `polygon`；
- Ctrl 逐点选择、右键单选，或框选少于 3 个站点时创建 `node_group`；
- `polygon` 至少包含 3 个有效节点（去重后），节点按相对质心的极角排序
  （同角度按距离、ID 排序），保证边界连线顺序稳定。

区域站点列表同时展示 `node_group` 与 `polygon` 成员；同一站点在一个区域内只计一次。

---

## 方向 (edge.direction)

| 类型 | 说明 |
|------|------|
| `ONE` | 单向（按from→to方向） |
| `BOTH` | 双向 |

---

## 避障参数 (avoidance)

| 字段 | 说明 | 类型 |
|------|------|------|
| `enabled` | 是否启用避障 | boolean |
| `left` | 左侧避障距离（米） | number |
| `right` | 右侧避障距离（米） | number |
| `front` | 前方避障距离（米） | number |
| `rear` | 后方避障距离（米） | number |

---

## 感知参数 (perception)

| 字段 | 说明 |
|------|------|
| `name` | 参数名称 |
| `disabledSensors` | 禁用的传感器 |

---

## 感知参数名称 (perception.name)

| 类型 | 说明 |
|------|------|
| `standard` | 标准 |
| `narrow` | 窄通道 |
| `slope` | 上坡下坡 |

---

## 传感器编码 (perception.disabledSensors)

| 编码 | 名称 |
|------|------|
| `left_front_sensor` | 左前传感器 |
| `right_front_sensor` | 右前传感器 |
| `front_radar` | 前雷达 |
| `top_radar` | 顶雷达 |
| `front_camera` | 前相机 |
| `left_rear_sensor` | 左后传感器 |
| `right_rear_sensor` | 右后传感器 |

---

## 模块类型 (module.moduleType)

| 类型 | 说明 |
|------|------|
| `elevator` | 电梯 |
| `sensor` | 传感器 |
| `camera` | 摄像头 |
| `conveyor` | 输送线 |
| `door` | 门禁 |
| `custom` | 自定义 |

---

## 传统动作类型 (action.type)

| 类型 | 说明 | 参数 |
|------|------|------|
| `lift` | 抬升 | params: 高度（米） |
| `lower` | 下降 | params: 高度（米） |
| `free_rotate` | 自由旋转 | params: 预留值；转向节点四元数对应的目标朝向 |
| `rotate_left` | 左旋转 | params: 预留值；逆时针转向节点四元数对应的目标朝向 |
| `rotate_right` | 右旋转 | params: 预留值；顺时针转向节点四元数对应的目标朝向 |
| `stop` | 停车 | 无参数 |
| `wait` | 等待 | params: 时间（秒） |
| `arrivalOffset` | 到点偏移 | params: 沿路线方向的到点偏移距离（米）；正值表示通过节点后触发，负值表示到节点前提前触发 |

## CONNECT动作类型 (connectAction.action)

| 类型 | 说明 |
|------|------|
| `open` | 请求设备打开或进入可通行状态 |
| `close` | 请求设备关闭或停止保持 |
| `call` | 呼叫电梯到当前楼层并准备进梯 |
| `transfer` | 请求电梯完成源层关门、跨楼层运行并到达目标层 |
| `open` | 请求转运点在前往目标呼梯点前打开目标层门 |
| `release` | 确认车辆从转运点方向驶出后关闭目标层厅门并释放电梯占用 |
| `reset` | 请求设备复位 |

---

## 与原有TXT的对应关系

| TXT文件 | JSON文件 |
|---------|----------|
| initpoints.txt | nodes.json |
| initpaths.txt | edges.json |
| actions.txt | bindings.json (type=ACTION) |
| carports.txt | bindings.json (type=STOCK) |
| charges.txt | bindings.json (type=CHARGE) |
| detects.txt | bindings.json (type=DETECT) |
| connects.txt | bindings.json (type=CONNECT) |
| stops.txt | bindings.json (type=STOP) |
| waits.txt | bindings.json (type=WAIT) |
| association.txt | zones.json |

---

## 程序操作示例

### 增加节点

```python
def add_node(name, position, quaternion, floor):
    new_id = max(nodes.keys()) + 1
    nodes[new_id] = {
        "id": new_id,
        "name": name,
        "position": position,
        "quaternion": quaternion,
        "floor": floor
    }
    return new_id

def add_binding(node_id, binding_type, **kwargs):
    node = nodes.get(node_id)
    binding = {
        "pointId": node_id,
        "pointName": node["name"] if node else None,
        "type": binding_type,
        **kwargs
    }
    bindings[node_id] = binding
```

### 删除节点

```python
def delete_node(node_id):
    # 删除节点
    del nodes[node_id]
    # 删除关联的绑定
    if node_id in bindings:
        del bindings[node_id]
    # 删除关联的边
    edges[:] = [e for e in edges if e["from"] != node_id and e["to"] != node_id]
```

### 更新节点名称

```python
def update_node_name(node_id, new_name):
    nodes[node_id]["name"] = new_name
    # 同步更新bindings中的名称
    if node_id in bindings:
        bindings[node_id]["pointName"] = new_name
```

---

## 示例数据

### nodes.json

```json
{
  "nodes": [
    {"id": "N001", "name": "入库点", "position": {"x": -11.4685, "y": 3.13003, "z": 0.0}, "quaternion": {"x": -0.991422, "y": 0.130698, "z": 0.0, "w": 1.0}, "floor": 1},
    {"id": "N002", "name": "普通点1", "position": {"x": 0.0, "y": 0.0, "z": 0.0}, "quaternion": {"x": 0.0, "y": 0.0, "z": 0.0, "w": 1.0}, "floor": 1},
    {"id": "N003", "name": "动作点1", "position": {"x": 5.0, "y": 0.0, "z": 0.0}, "quaternion": {"x": 0.0, "y": 0.0, "z": 0.707107, "w": 0.707107}, "floor": 1},
    {"id": "N004", "name": "A1前置点", "position": {"x": 10.0, "y": 0.0, "z": 0.0}, "quaternion": {"x": 0.0, "y": 0.0, "z": 0.0, "w": 1.0}, "floor": 1},
    {"id": "N005", "name": "停止点1", "position": {"x": 15.0, "y": 0.0, "z": 0.0}, "quaternion": {"x": 0.0, "y": 0.0, "z": 0.0, "w": 1.0}, "floor": 1},
    {"id": "N006", "name": "普通点3", "position": {"x": 10.0, "y": 5.0, "z": 0.0}, "quaternion": {"x": 0.0, "y": 0.0, "z": 0.0, "w": 1.0}, "floor": 1},
    {"id": "N007", "name": "充电点1", "position": {"x": 15.0, "y": 5.0, "z": 0.0}, "quaternion": {"x": 0.0, "y": 0.0, "z": 0.707107, "w": 0.707107}, "floor": 1},
    {"id": "N008", "name": "识别点1", "position": {"x": 20.0, "y": 0.0, "z": 0.0}, "quaternion": {"x": 0.0, "y": 0.0, "z": 0.0, "w": 1.0}, "floor": 1},
    {"id": "N009", "name": "对接点1", "position": {"x": 25.0, "y": 0.0, "z": 0.0}, "quaternion": {"x": 0.0, "y": 0.0, "z": 0.0, "w": 1.0}, "floor": 1},
    {"id": "N010", "name": "等待点1", "position": {"x": 30.0, "y": 0.0, "z": 0.0}, "quaternion": {"x": 0.0, "y": 0.0, "z": 0.0, "w": 1.0}, "floor": 1},
    {"id": "N011", "name": "库位A1", "position": {"x": 5.0, "y": 10.0, "z": 0.0}, "quaternion": {"x": 0.0, "y": 0.0, "z": 0.707107, "w": 0.707107}, "floor": 1},
    {"id": "N012", "name": "二楼电梯口", "position": {"x": 5.0, "y": 0.0, "z": 4.0}, "quaternion": {"x": 0.0, "y": 0.0, "z": 0.0, "w": 1.0}, "floor": 2}
  ]
}
```

### edges.json

```json
{
  "edges": [
    {"id": 0, "from": "N001", "to": "N002", "name": "主通道1", "type": ["standard"], "maxSpeed": 20, "direction": "BOTH", "avoidance": {"enabled": true, "left": 0.3, "right": 0.3, "front": 1.0, "rear": 0.5}, "rotationAllowed": false, "maxLoad": 2000, "allowedVehicles": ["叉车01号"]},
    {"id": 1, "from": "N002", "to": "N003", "name": "窄通道", "type": ["narrow", "tight_turn"], "maxSpeed": 10, "direction": "ONE", "avoidance": {"enabled": true, "left": 0.2, "right": 0.2, "front": 0.8, "rear": 0.2}, "rotationAllowed": false, "maxAcceleration": 0.3, "maxDeceleration": 0.5},
    {"id": 2, "from": "N003", "to": "N004", "name": "上坡路段", "type": ["slope_up"], "maxSpeed": 15, "direction": "BOTH", "avoidance": {"enabled": true, "left": 0.3, "right": 0.3, "front": 1.0, "rear": 0.5}, "rotationAllowed": false, "maxAcceleration": 0.4, "maxDeceleration": 0.6},
    {"id": 3, "from": "N004", "to": "N005", "name": "倒车区", "type": ["reverse", "blind_spot"], "maxSpeed": 8, "direction": "ONE", "avoidance": {"enabled": true, "left": 0.5, "right": 0.5, "front": 1.5, "rear": 0.8}, "rotationAllowed": true, "maxAcceleration": 0.2, "maxDeceleration": 0.3},
    {"id": 4, "from": "N005", "to": "N006", "name": "交叉路口", "type": ["intersection", "wet"], "maxSpeed": 12, "direction": "BOTH", "avoidance": {"enabled": true, "left": 0.4, "right": 0.4, "front": 1.2, "rear": 0.6}, "rotationAllowed": false, "maxAcceleration": 0.4, "maxDeceleration": 0.7},
    {"id": 5, "from": "N006", "to": "N007", "name": "弧形通道", "type": ["standard", "tight_turn"], "maxSpeed": 10, "direction": "BOTH", "avoidance": {"enabled": true, "left": 0.3, "right": 0.3, "front": 1.0, "rear": 0.5}, "rotationAllowed": false, "maxAcceleration": 0.3, "maxDeceleration": 0.5, "curve": {"points": [{"x": 0.0, "y": 0.0, "z": 0.0}, {"x": 1.0, "y": 0.5, "z": 0.0}, {"x": 2.0, "y": 1.5, "z": 0.0}, {"x": 3.0, "y": 2.0, "z": 0.0}]}}
  ]
}
```

### bindings.json

```json
{
  "bindings": [
    {"pointId": "N003", "pointName": "动作点1", "type": "ACTION", "actionRules": [{"fromNodeId": "N002", "actions": [{"type": "lift", "params": 0.20}]}, {"fromNodeId": "N004", "actions": [{"type": "lower", "params": 0.30}]}]},
    {"pointId": "N004", "pointName": "A1前置点", "type": "PRE_POINT", "boundCarports": ["A1"], "actionRules": [{"fromNodeId": "N003", "actions": [{"type": "lift", "params": 0.20}]}, {"fromNodeId": "N005", "actions": [{"type": "lower", "params": 0.20}]}]},
    {"pointId": "N005", "pointName": "停止点1", "type": "STOP", "boundVehicleIps": ["192.168.86.15"], "boundVehicleNames": ["叉车01号"]},
    {"pointId": "N007", "pointName": "充电点1", "type": "CHARGE", "geometry": {"shape": "box", "size": {"x": 0.8, "y": 0.5, "z": 1.5}, "pose": {"position": {"x": 0.4, "y": 0.0, "z": 0.75}, "yaw": 0.0}}, "chargerIp": "192.168.86.1", "boundVehicleIps": ["192.168.86.15", "192.168.86.16"], "boundVehicleNames": ["叉车01号", "叉车02号"]},
    {"pointId": "N008", "pointName": "识别点1", "type": "DETECT", "modules": [{"code": "5dfsg", "type": "sensor"}, {"code": "4dfsg", "type": "camera"}], "enabled": true, "actionType": 0, "actionMode": 1},
    {"pointId": "N009", "pointName": "电梯入口对接点", "type": "CONNECT", "modules": [{"code": "elevator_01", "type": "elevator", "connectRole": "elevator_hall", "actions": [{"fromNodeId": "N008", "action": "call", "doorMode": "front", "waitMode": "feedback", "waitSec": 0.0, "timeoutSec": 30.0, "maintainMode": "once", "maintainPeriodSec": 0.0}]}]},
    {"pointId": "N010", "pointName": "等待点1", "type": "WAIT", "walkRequest": 1},
    {"pointId": "N011", "pointName": "库位A1", "type": "STOCK", "geometry": {"shape": "box", "size": {"x": 1.5, "y": 1.2, "z": 2.0}, "pose": {"position": {"x": 0.82, "y": -0.06, "z": 1.0}, "yaw": 0.0}}, "stockProperties": {"shelfName": "A1库位", "shelfCode": "A1", "approachProfile": {"lateralDistance": 0.3, "longitudinalDistance": 1.0, "diagonalLongitudinalDistance": 0.8}, "maxLoad": 1000, "actionGroup": {"liftSpeed": 0.2, "lowerSpeed": 0.3, "liftHeight": 0.5}}}
  ]
}
```

---

## 加载方式

```python
import json
import os

class MapLoader:
    def __init__(self, map_dir):
        self.dir = map_dir
        self.load_all()

    def load_all(self):
        with open(os.path.join(self.dir, "nodes.json")) as f:
            self.nodes = {n["id"]: n for n in json.load(f)["nodes"]}
        with open(os.path.join(self.dir, "edges.json")) as f:
            self.edges = json.load(f)["edges"]
        with open(os.path.join(self.dir, "bindings.json")) as f:
            self.bindings = {b["pointId"]: b for b in json.load(f)["bindings"]}

    def get_node(self, node_id):
        return self.nodes.get(node_id)

    def get_node_binding(self, node_id):
        return self.bindings.get(node_id)

    def get_node_edges(self, node_id):
        result = []
        for edge in self.edges:
            if edge["from"] == node_id or edge["to"] == node_id:
                result.append(edge)
        return result

    def add_node(self, name, position, quaternion, floor):
        new_id = max(self.nodes.keys()) if self.nodes else -1
        new_id += 1
        node = {
            "id": new_id,
            "name": name,
            "position": position,
            "quaternion": quaternion,
            "floor": floor
        }
        self.nodes[new_id] = node
        return new_id

    def add_binding(self, node_id, binding_type, **kwargs):
        node = self.nodes.get(node_id)
        binding = {
            "pointId": node_id,
            "pointName": node["name"] if node else None,
            "type": binding_type,
            **kwargs
        }
        self.bindings[node_id] = binding

    def delete_node(self, node_id):
        if node_id in self.nodes:
            del self.nodes[node_id]
        if node_id in self.bindings:
            del self.bindings[node_id]
        self.edges = [e for e in self.edges if e["from"] != node_id and e["to"] != node_id]

    def save(self):
        with open(os.path.join(self.dir, "nodes.json"), "w") as f:
            json.dump({"nodes": list(self.nodes.values())}, f, indent=2)
        with open(os.path.join(self.dir, "edges.json"), "w") as f:
            json.dump({"edges": self.edges}, f, indent=2)
        with open(os.path.join(self.dir, "bindings.json"), "w") as f:
            json.dump({"bindings": list(self.bindings.values())}, f, indent=2)
```

---

## 版本历史

| 版本 | 日期 | 说明 |
|------|------|------|
| 1.0 | 2024-01-15 | 初版 |
| 2.0 | 2024-06-01 | 多文件结构，四元数朝向，bindings分离 |
| 2.1 | 2024-06-01 | bindings添加pointName字段 |
| 2.2 | 2024-06-01 | bindings添加boundVehicleNames字段 |
| 2.3 | 2024-06-01 | moduleCode改为modules数组，支持多模块 |
| 2.4 | 2024-06-01 | STOCK类型改为stockProperties，去除actions |
| 2.5 | 2024-06-01 | shelfId改为shelfName和shelfCode |
| 2.6 | 2024-06-01 | stockProperties增加actionGroup（抬升/下降参数） |
| 2.7 | 2024-06-01 | edges重构，字符串ID，type数组，perception等 |
| 2.8 | 2026-06-02 | 修复README示例错误，添加meta.schema.json，统一module.type命名 |
| 2.9 | 2026-06-02 | edges.avoidance改为对象（enabled/left/right/front/rear），添加maxAcceleration/maxDeceleration |
| 2.10 | 2026-06-02 | request→enabled，actionCommand→actionMode，action.params改为浮点型，新增forward/backward动作 |
| 2.11 | 2026-07-15 | 动作点增加旋转、等待和到点偏移动作，移除forward/backward动作 |
| 2.12 | 2026-07-22 | STOCK增加可选的独立完整几何，废弃stockProperties中的长宽高 |
| 2.13 | 2026-07-23 | CHARGE和CONNECT模块增加可选的独立完整几何 |
| 2.14 | 2026-07-24 | STOCK增加转弯前靠边路线三参数，废弃passageWidth路线计算语义 |
| 2.15 | 2026-07-24 | edge.type增加offset类型，用于标识由原路线横向偏移生成的边 |
| 2.16 | 2026-07-24 | edge.type增加charge类型，用于标识充电路线 |
| 2.17 | 2026-07-30 | ACTION/PRE_POINT增加actionRules，支持按直接前驱节点配置不同动作；旧actions保留兼容 |
| 2.18 | 2026-09-01 | STOCK增加可选的storageHeight，用于叉臂取放货基准高度 |
| 2.19 | 2026-12-24 | edge.type增加turn_angle_forward_reverse类型，用于标识航向自适应行驶 |
