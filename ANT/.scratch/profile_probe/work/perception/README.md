# 新版配置组织

```text
perception/
├── profile_index.yaml
├── runtime.yaml
├── calibration/sensors.yaml
├── templates/profile_num_test/{profile.yaml,forklift_perception_filter.yaml,forklift_3d_protection.yaml}
└── profiles/<profile_id>_v<version>/{profile.yaml,forklift_perception_filter.yaml,forklift_3d_protection.yaml}
```

`profile_index.yaml` 是唯一选择入口。一个方案目录包含身份、预处理和安全框三个文件；
全局只有一份标定文件。方案目录中的 `calibration_version` 必须和全局标定快照匹配。
写入使用临时文件、fsync、原子 rename；inotify 只触发 debounce 后的完整重扫与校验。
只有预处理和安全检测均报告同一 `profile_id/version/calibration_version/hash` 才是 APPLIED。
候选、校验通过、切换中、已生效、切换失败是 UI 状态，不代表同一文件状态。
切换部分失败、超时、版本不一致时安全状态为 `FAULT + STOP`，支持显式重试或回滚。

模板和 `example_only` 方案不可作为生产配置。固定 wiring 的 topic/frame 变化必须重启，而不是热切换。
