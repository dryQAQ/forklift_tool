# 现场高延迟稳定方案（RTT 100–300 ms）

> 适用：笔记本 ping 车体平均 100–300 ms、偶发 600 ms 尖峰、通常 0% 丢包；
> 上位机 `ant_ui` 需要在这种链路上稳定运行。
>
> 实测日期：2026-11-23。实测机：`192.168.1.103` → 车体 `192.168.1.185`，SSID `agvtest`。

## 1. 结论先行

1. **这不是带宽/信道拥塞问题**：信号 -47 dBm、信道利用率只有 10%，但 ping 呈现“2–10 ms 基线 + 100–630 ms 尖峰”的双峰分布。
2. **头号原因是 Wi‑Fi 客户端省电**：笔记本在用电池，电池计划下无线节能是“中等节能”；MIMO 节能是“自动 SMPS”。空闲时网卡睡眠，下一包要等唤醒，正好是 100–600 ms。
3. **2.4GHz AP 中继放大了尖峰**：`agvtest` 只广播 2.4GHz（信道 10），笔记本 ping AP 本身就有 159 ms 尖峰。
4. 因此：**先做阶段 1（电源/5GHz/有线），阶段 2 的上位机改动只是兜底**；软件无法把 600 ms 尖峰变没。
5. 复测时 `192.168.1.185:9100` 拒绝连接：先确认车体网关在跑，见阶段 0。

## 2. 实测数据（本现场）

| 测量 | 结果 |
|---|---|
| Wi‑Fi | `agvtest`，2.4GHz / 信道 10 / 802.11n，52/72 Mbps，RSSI **-47 dBm**，利用率 **10%** |
| 电源 | 电池供电；交流无线节能=最高性能，**电池=中等节能**；MIMO=**自动 SMPS**；U‑APSD=禁用 |
| ping 车体 32B × 50 | min **2** / avg **106** / max **630** ms，丢包 **0%** |
| ping AP 32B × 30 | min **2** / avg **34** / max **159** ms，丢包 0% |
| ping 车体 1400B × 30 | min 3 / avg **22** / max **153** ms |
| ping 车体 100ms 间隔 × 100 | min 7 / avg **47** / p95 **86** / max **180** ms |
| 插电后复测（`link_check.ps1 -Count 20`） | 车体 32B：avg **16.6** / p95 33 / max **47** ms；车体 1400B：avg 46.6 / max **636** ms；AP：avg 27.9 / p95 **68** / max **104** ms；100ms×50：avg 30.2 / max 102（**5 次超时**） |
| TCP 9100 | 复测拒绝连接（网关未启动/防火墙，需确认） |

判读：

- 小包 1 s 间隔最容易触发省电，尖峰最大；大包/连续包会让网卡保持唤醒，尖峰反而小——这是典型的客户端省电特征。
- ping AP 也尖峰，说明**至少笔记本这一跳**有问题；ping 车体尖峰更大，说明 AP 到车体这一跳/中继还有叠加。
- 0% 丢包说明链路本身没有明显错误，主要是**延迟**，不是重传丢包。
- **插电后** 32B 的 avg/max 从 106/630 ms 降到 16.6/47 ms，印证省电是大尖峰的主因；但 1400B 仍有 **636 ms**、AP p95 仍有 **68 ms**、100ms 间隔还有 5 次超时，说明 **2.4GHz AP 侧也确实是瓶颈**。因此插电只解决“笔记本省电”这一半，5GHz/有线/换 AP 仍要做（见 4.2）。
- 数据会随 AP 负载和 2.4GHz 干扰波动，单次 5 个样本可能偏乐观；现场以 `link_check.ps1` 的 20–50 次统计为准。

## 3. 阶段 0：先确认网关（否则谈不上稳定）

在车体上：

```bash
ps aux | grep windows_bus_gateway
ss -lntp | grep 9100
# 没起就起（车体只装网关时；一键脚本会自己拉起 roscore）：
./tools/windows_bus_gateway_ctl.sh start
# 仓库内开发版（本机联调）才是：
# roslaunch forklift_nav_deploy bus_gateway.launch
```

确认 `bus.yaml` 的 `bind: 0.0.0.0`、`port: 9100`；防火墙放行 9100（如 `sudo ufw allow 9100/tcp`）。
笔记本复测：

```powershell
Test-NetConnection 192.168.1.185 -Port 9100
```

能连上后，以上位机状态栏的 RTT 为准（TCP 路径），不要只看 ICMP。

## 4. 阶段 1：现场链路整改（优先做，不需要改代码）

### 4.1 笔记本电源 / 无线网卡

```powershell
# 1) 最快验证：插电。交流计划下无线节能已经是“最高性能”。
# 2) 必须用电池时，把电池下无线节能改成最高性能（当前用户可改则不需要管理员）：
powercfg /setdcvalueindex SCHEME_CURRENT 19cbb8fa-5279-450e-9fac-8a3d5fedd0c1 12bbebe6-58d6-4636-95bb-3217ef867c1a 0
powercfg /setacvalueindex SCHEME_CURRENT 19cbb8fa-5279-450e-9fac-8a3d5fedd0c1 12bbebe6-58d6-4636-95bb-3217ef867c1a 0
powercfg /setactive SCHEME_CURRENT
# 想恢复默认（电池=中等节能）时把最后一条的 0 改成 2 再执行：
# powercfg /setdcvalueindex SCHEME_CURRENT 19cbb8fa-5279-450e-9fac-8a3d5fedd0c1 12bbebe6-58d6-4636-95bb-3217ef867c1a 2

# 3) 关闭 MIMO 省电（管理员；网卡会短暂重连）：
#    自动 SMPS -> 无 SMPS。注册值 0=自动、1=静态、2=动态、3=无。
Set-NetAdapterAdvancedProperty -Name WLAN -RegistryKeyword MIMOPowerSaveMode -RegistryValue 3

# 4) 设备管理器 -> 网络适配器 -> Intel AX210 -> 属性 -> 电源管理
#    取消勾选“允许计算机关闭此设备以节约电源”
```

复测：

```powershell
ping -n 50 192.168.1.1
ping -n 50 192.168.1.185
```

**判据**：ping AP 的 p95 应从 30 ms 级降到 10 ms 以内；若没降，问题在 AP 侧，直接做 4.2。
本次实测插电后 32B 的 avg/max 从 106/630 ms 降到 16.6/47 ms，说明插电本身就能验证省电判断；
但 1400B 仍出现 636 ms、AP p95 仍 68 ms，所以**不要只插电就收工**，4.2 仍要做。
现场必须用电池时，把上面的 DC 设置固化，再跑 `tools/link_check.ps1` 对比。

### 4.2 AP / 物理链路

当前扫描只看到 2.4GHz 的 `agvtest`，没有 5GHz。按优先级：

1. **5GHz**：登录 `192.168.1.1`，启用 5GHz SSID（信道 36/149、80MHz），笔记本连 5GHz；适配器“首选频带”设为 5GHz。
2. **有线**：笔记本网线接 AP/交换机；或车体网线接 AP，去掉一跳无线中继。
3. **只能 2.4GHz**：信道改 1/6/11、20MHz（当前信道 10 是非标准重叠信道）；关闭 AP 的绿色节能/WMM 省电；升级固件。
4. AP 若是 4G 路由/便携路由，Wi‑Fi 转发能力可能本身就是瓶颈：换 5GHz AP 或改有线。

### 4.3 车体侧

若车体也走 Wi‑Fi：

```bash
iw dev wlan0 get power_save
sudo iw dev wlan0 set power_save off
# NetworkManager 持久化（/etc/NetworkManager/conf.d/wifi-powersave.conf）：
# [connection]
# wifi.powersave = 2
sudo systemctl restart NetworkManager
```

同时看 `top`/`uptime` 是否长期满载；满载会放大 ping 尖峰。车体走网线则跳过本节。

### 4.4 复测与分支

| 复测结果 | 结论 / 下一步 |
|---|---|
| ping AP 仍 >10 ms p95 | 笔记本无线/AP 本身：换 5GHz、有线或换 AP |
| ping AP 正常、车体仍 >50 ms p95 | AP 到车体这一跳、车体 Wi‑Fi 省电或 CPU |
| 两者都正常（p95 ≤10/50 ms、0% 丢包） | 阶段 1 完成；`ant_ui` 默认配置即可稳定 |
| 现场无法改电源/AP | 进入阶段 2，用高延迟配置兜底 |

## 5. 阶段 2：上位机兜底（代码/配置，默认行为不变）

> 线缆协议、帧格式、pong 字段全部不变；默认仍是 2 s 周期 / 6 s 判失联。
> 只有高延迟现场才需要启用下面的放宽值。

### 5.1 高延迟配置

编辑程序目录（或当前目录/用户配置目录）的 `ant_ui.json`，把 `protocol` 模块里的
`heartbeat` / `file` 改成下面的取值；`ant_ui.json` 的 protocol 段里本来就带这段
“高延迟参考值”注释，取消注释并替换即可：

```json
"protocol": {
  "version": 1,
  "mode": "v2",
  "heartbeat_enabled": true,
  "heartbeat": {
    "period_ms": 2000,
    "lost_after_ms": 12000,
    "degraded_after_ms": 4000
  },
  "file": {
    "chunk_bytes": 262144,
    "window": 4,
    "request_timeout_ms": 15000,
    "total_timeout_ms": 180000
  }
}
```

- `lost_after_ms: 12000`：偶发 1–2 s 尖峰不误判断链；真断网最长 12 s 发现（可调回 6000）。
- `request_timeout_ms: 15000` / `total_timeout_ms: 180000`：高延迟下地图/文件导入不因单次尖峰失败。
- `chunk_bytes: 262144`：大帧占用时间更短，减少连续发送把心跳顶住的时间。

> **现场先看配置文件**：优先级是 `--protocol-config` > `--config` >
> 程序目录 > 当前目录 > 用户配置目录的 `ant_ui.json`（`protocol` 段）> 内置默认值。
> 旧的 `protocol.json` 已不再读取（启动时若发现会提示删除）。
>
> **临时对比**：把上面的 `"protocol": { ... }` 连同外层键单独存成
> `protocol.high.json`（必须是统一格式：`{"protocol": {...}}`），用
> `--protocol-config protocol.high.json` 启动对比，不用改现场的 `ant_ui.json`。
>
> **先确认网关回 pong**：用上面的 `--protocol-config` 方式临时连一次，状态栏出现
> `RTT/抖动` 就说明网关支持心跳；若 12 s 后仍没有 RTT（一直是“等待心跳”），
> 说明网关不回 pong，这时应保持 `heartbeat_enabled: false`，**不要套用本模板**，
> 只能靠 TCP 断开事件发现半开连接。


### 5.2 状态栏与日志

上线后状态栏显示：

```
192.168.1.185:9100 · 正常 · RTT 106/630 ms · 抖动 78 ms
```

- RTT：平滑值/最大值；抖动：相邻 RTT 差的平滑；丢包/网关丢不占状态栏，只在控制台「链路统计」里。
- 鼠标悬停有字段解释和当前心跳窗口。
- 控制台每 30 个 pong（默认约 1 分钟）打一条“链路统计”（含丢=未应答/已发 ping、网关丢=`pong.dropped`）；判失联时把 RTT/抖动一起打出来，现场只贴日志也能定位。

### 5.3 诊断脚本

`tools/link_check.ps1` 一次性采集 ping 分布、Wi‑Fi 信息、无线节能、电量和 9100 连通性，输出 `link_report.txt`：

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\link_check.ps1 -Target 192.168.1.185 -Ap 192.168.1.1
```

脚本只读，不改任何设置；建议在阶段 1 前后各跑一次，对比 p95/max/丢包。

## 6. 验收

| # | 项 | 判据 |
|---|---|---|
| 1 | 网关 | 9100 可连接；状态栏出现 RTT |
| 2 | 阶段 1 链路 | ping AP p95 ≤10 ms；ping 车体 p95 ≤50 ms、max ≤200 ms、0% 丢包 |
| 3 | 应用 30 min | 无“链路中断”、无自动重连；RTT/抖动持续刷新 |
| 4 | 地图/文件 | 300 ms 级链路下导入、保存、重连补传成功 |
| 5 | 兜底配置 | 12 s 窗口下模拟 100–300 ms + 1 s 尖峰，不误断 |
| 6 | 回归 | `ant_ui.exe --selftest`=0；link_health/protocol_config 单测全过；默认配置行为不变 |

## 7. 常见问题

| 现象 | 处理 |
|---|---|
| ping 车体 100–300 ms、偶发 600 ms | 先插电；再改电池无线节能/无 SMPS；再 5GHz/有线 |
| ping AP 也高 | 笔记本无线或 AP 本身；换 5GHz/AP，别先改软件 |
| ping 高但状态栏 RTT 正常 | ICMP 可能被主机/AP 降优先级；以状态栏 TCP RTT 为准 |
| 9100 拒绝连接 | 网关未启动、端口被占或防火墙；见阶段 0 |
| 只有车体 ping 高、AP 正常 | AP 到车体这一跳/车体 Wi‑Fi 省电/CPU |
| 5GHz 开不出来 | 换 5GHz AP 或用网线；2.4GHz 只能尽量调信道/关省电 |
| 改完仍偶发尖峰 | 用 `ant_ui.json` 的 `protocol` 高延迟参考值兜底，并按状态栏统计确认是否误断 |
| `link_check.ps1` 报找不到 `Get-NetAdapterAdvancedProperty` | 系统较旧；脚本其余部分仍可用，网卡高级属性在设备管理器里看 |

## 8. 2026-11-25 保存车体 10 s 超时修复

现场现象：保存车体文件失败，`meta.json：[1005] 等待车体响应超时（10000 ms）`，但状态栏 RTT 仍然正常。

根因不是网络：非阻塞收帧启用后 `VehicleClient` 只把帧推进 `FrameQueue`，不再 emit `frameReceived`；而 `RemoteVehicleFs` 的同步请求仍只监听该信号，响应虽已由 `FrameDispatcher` 解码并投递，同步等待方却没有注册到请求表。

修复：
- 同步 `request/read/write/list` 统一走 `FileServiceClient` 的请求表，响应由 `FrameDispatcher` 解码后经 `deliverDecodedResponse()` 投递；
- `writeAtomically()` 的分块大小和写超时改读 `ant_ui.json` 的 `file` 段，不再写死 384 KiB / 10 s；
- 超时错误显示实际生效的毫秒数。

现场确认：
- 保存后状态栏显示「保存车体文件」，不再出现固定 10000 ms；
- `pending-upload.json` 清空，车体文件 mtime 更新；
- 回归用例：`RemoteVehicleFs.SyncWriteWorksWithDecodedPipeline`、`RemoteVehicleFs.SyncReadWorksWithDecodedPipeline`、`JsonEditorPage.CtrlSWritesBackToVehicle`。

## 9. 2026-11-25 工作订阅与高延迟默认值

`ant_ui.json` 的 `topics` 已改为 `mode: list`，只收 ant_ui 实际消费的两条：

- `/current_pose`
- `/signal_controller/active_code`

这样车体网关不会把全部动态话题都推上来，减少 Wi‑Fi 高延迟下的发送队列积压。协议调试台需要看全部原始帧时，用独立配置启动：

```powershell
ant_ui.exe --topics-config topics.all.json
```

高延迟参数已写入同一份 `ant_ui.json`：心跳 12 s、单块 15 s、整文件 180 s、256 KiB 分块。

网关侧若实测 `pendingBytes` 仍持续接近 `backpressure_bytes`，再改车体实际生效的 `~/.config/windows_bus_gateway/bus.yaml`：

```yaml
bus:
  backpressure_bytes: 524288   # 8 MiB -> 512 KiB，限制单连接积压
discovery:
  budget_fps: 30
  budget_bytes_per_s: 262144
```

重启网关后用 `./tools/windows_bus_gateway_ctl.sh status` 确认配置来源。控制台「链路统计」里的「网关丢」是 latest 语义下的话题帧丢弃计数，不等于文件传输失败；文件服务响应不受该计数影响。

