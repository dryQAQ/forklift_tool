/**
 * @file topic_table.h
 * @brief 从 YAML 加载话题表并做启动期校验
 */
#ifndef FORKLIFT_NAV_DEPLOY_BUS_TOPIC_TABLE_H
#define FORKLIFT_NAV_DEPLOY_BUS_TOPIC_TABLE_H

#include <QString>
#include <QStringList>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "forklift_nav_deploy/bus/topic_spec.h"

namespace forklift_nav {
namespace bus {

class TopicTable {
 public:
  /**
   * @brief 解析配置文本。
   * @param yamlText bus.yaml 全文
   * @param error 失败原因（含行内字段名）
   */
  bool loadFromText(const std::string& yamlText, QString* error);

  bool loadFromFile(const std::string& path, QString* error);

  const std::vector<TopicSpec>& topics() const { return topics_; }
  const BusConfig& config() const { return config_; }

  const TopicSpec* findByTid(std::uint16_t tid) const;
  const TopicSpec* findByName(const std::string& name) const;

  /** @brief 用当前内存配置生成 YAML 文本（供设置页保存）。 */
  std::string toYamlText() const;

  /** @brief 替换内存配置（设置页编辑后应用，不落盘）。 */
  void setTopics(std::vector<TopicSpec> topics) { topics_ = std::move(topics); }
  void setConfig(const BusConfig& config) { config_ = config; }

 private:
  std::vector<TopicSpec> topics_;
  BusConfig config_;
};

/** @brief 校验配置文件中 bus 段的取值，失败时返回 false 并写入 error。 */
bool validateBusConfig(const BusConfig& config, QString* error);

/**
 * @brief 文件服务白名单：完整 signal_config 两份 + 非空 perception_config 一份。
 *
 * 路径已在解析期展开 `~/`；函数只收集非空项（配对不全的 signal_config 不加入）。
 */
QStringList allowedBusFiles(const BusConfig& config);

/** @brief 校验字段路径：非空、无首尾点、无连续点。 */
bool validateFieldPaths(const std::vector<std::string>& fields, QString* error);

}  // namespace bus
}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_BUS_TOPIC_TABLE_H
