# JSON V2 地图保存断电安全修复（2026-11-11）

## 1. 现象

部署工具打开一个已有的 JSON V2 地图目录，不做任何修改，点击“保存”后不关闭软件直接断电。重启后地图目录里的 `.json` 文件变成 **0 字节**。

## 2. 根因

旧实现位于 `src/json/json_map_workspace.cpp` 的 `JsonMapWorkspace::writeDocument`：

1. 写 `.<name>.<uuid>.tmp` 后直接 `close()`。`close()` 只把数据交给操作系统页缓存，**没有 `fsync` 文件**；
2. 用 `rename` 把临时文件改名为目标文件，**没有 `fsync` 目录**；
3. 六个文件逐个提交，最后立即删除 `.bak`。

因此存在“目录项的改名已经落盘、文件数据还在页缓存”的窗口：断电重启后目标文件就是 0 字节；旧版本又已被删除，无法恢复。若断电发生在六个文件提交之间，还会留下新旧混合的地图。

使用真实地图（261 节点 / 312 边 / 104 绑定）验证过：不改动直接保存时，序列化结果与源文件一致（只有 `meta.updated` 日期变化），说明问题只在落盘持久性。

## 3. 修复

### 3.1 事务式保存

新增 `json_durable_io.h` / `json_durable_io.cpp`（加入 `json_core_lib`），保存流程改为：

```
写 .<name>.savetmp → fsync(文件)
写 .forklift_save.journal（state=prepared）→ fsync(目录)
rename(目标 → .<name>.savebak) → fsync(目录)
rename(savetmp → 目标) → fsync(目录)
写 journal（state=committed）→ fsync(目录)
删除 .savebak / journal → fsync(目录)
```

- 每个临时文件在改名之前都已 `fsync`，不会再把“未落盘的数据”改名成正式文件。
- 六个文件的备份先统一落盘，再统一替换，避免新旧混合。
- `prepared` 是回滚点，`committed` 是提交点。
- 所有 `rename` 使用同一目录内的 POSIX `::rename`，保证原子替换。

### 3.2 打开时自动恢复

`JsonMapWorkspace::loadDirectory` 在读取六文件之前调用 `recoverInterruptedSave`：

| 现场 | 处理 |
| --- | --- |
| journal = `prepared` | 用 `.savebak` 整体回滚到上一次完整版本 |
| journal = `committed` | 保留新版本，清理备份和日志 |
| journal 损坏 | 逐个文件恢复 |
| 目标缺失 / 0 字节 / JSON 解析失败 | 优先从 `.savebak` 恢复，其次从合法的 `.savetmp` 恢复 |
| 恢复成功且目录读取成功 | 清理残留的 `.savetmp` / `.savebak` / journal |
| 恢复失败 | 保留全部备份（可能是唯一副本），仅记录警告 |

恢复信息通过 `qWarning()` 和编辑器日志面板的“保存恢复”条目输出，正常地图的打开流程不受影响。

### 3.3 未修改的保存不写盘

`save()` 在更新 `meta.updated` 之前，同时校验两件事：

1. 规范化后的文档编码结果与上次加载/保存的内容一致；
2. 磁盘上六个文件的原始字节与加载/保存时记录的快照一致（`diskSnapshot_`）。

两者都满足 → 直接返回成功，不创建、不改名、不删除任何文件；任一不满足（包括文件已被其他程序替换）→ 执行 3.1 的事务保存，避免「界面显示保存成功、磁盘却是别人的内容」。

`saveAs()` 保存到新目录，仍然照常写入。

### 3.4 恢复失败时保留备份

打开地图时，只有恢复流程完整成功才删除 `.savebak` 与 journal；恢复失败时保留全部备份，因为此时备份可能是唯一可用的数据副本，并记录警告。

## 4. 验证

- `catkin_make --pkg forklift_nav_deploy` 构建通过。
- 独立测试程序加载真实地图并执行以下场景，全部通过：

| 场景 | 结果 |
| --- | --- |
| 未修改保存 | 六个文件 inode 和字节内容均未变化，无临时文件/日志残留 |
| 修改后保存 | 重新打开后修改内容仍在，无残留 |
| `prepared` 中断现场 | 回滚到旧地图，六文件逐字节一致，残留清理 |
| `committed` 中断现场 | 保留新地图，备份和日志清理 |
| `nodes.json` 被清零 + `.savebak` 存在 | 自动恢复原有节点 |
| 地图目录只读导致保存失败 | 返回失败、保持未保存状态，原文件逐字节不变 |
| 保存前文件被外部程序改写 | 检测到磁盘字节与快照不一致，正常执行事务写入 |

- `strace -y -e trace=fsync` 确认保存时对每个 `.savetmp`、journal 临时文件以及地图目录本身都执行了 `fsync`。

## 5. 残留风险

- TXT 地图保存（`TxtLoader::saveToDirectory`）使用 `std::ofstream` 直接截断写入，存在同类断电风险；本次未改动该链路。
- 多实例同时保存同一地图目录不在本次范围内；journal 恢复按单实例使用设计。
- 已经被历史版本写成 0 字节、且没有 `.savebak` 的文件无法自动恢复，需要从其他备份找回；本次修复保证今后不再产生新的 0 字节文件。
