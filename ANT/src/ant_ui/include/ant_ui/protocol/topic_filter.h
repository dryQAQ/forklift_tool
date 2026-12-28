/**
 * @file topic_filter.h
 * @brief 软件侧话题订阅配置（ant_ui.json 的 topics 模块）
 *
 * 这是方案 3 的软件侧入口：网关负责发现与接收所有话题，本文件只描述
 * "我要哪些"。支持精确话题名与 `/前缀/` 后接 `*` 的模式；`mode:"all"` 表示全收。
 *
 * 旧 topics.json 不再读取。软件侧不提供任何话题操作界面，
 * 本配置只在启动与重连时读取一次。
 */
#ifndef ANT_UI_PROTOCOL_TOPIC_FILTER_H
#define ANT_UI_PROTOCOL_TOPIC_FILTER_H

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>

namespace ant_ui
{
namespace protocol
{

struct TopicRule
{
  QString name;   // 精确名，或 `/task/` 后接 `*` 的前缀模式
  int rateHz{0};  // 0 = 用网关默认频率
};

class TopicFilter
{
public:
  enum class Mode
  {
    All,   // 不发送订阅，收网关发来的一切
    List,  // 只收规则命中的话题
  };

  /**
   * @brief 从 JSON 文本解析。
   *
   * 结构：
   * {
   *   "version": 1,
   *   "mode": "list",                    // list（默认）/ all
   *   "topics": [                        // mode=all 时可省略
   *     {"name": "/task/\u002a", "rate_hz": 5},
   *     {"name": "/current_pose"},
   *     "/chassis/\u002a"                // 也接受纯字符串
   *   ]
   * }
   */
  static bool parseJson(const QByteArray& json, TopicFilter* out, QString* error);

  /** @brief 解析文件：只认统一配置的 topics 段（旧 topics.json 会被拒绝）。 */
  static bool loadFile(const QString& path, TopicFilter* out, QString* error);

  /**
   * @brief 解析配置文件路径：
   *   --topics-config > --config > 程序目录/当前目录/用户目录的 ant_ui.json（topics 段）。
   * @return 找到的路径；都没有返回空（含义是"全收"）。
   */
  static QString resolvePath(const QStringList& arguments);

  Mode mode() const { return mode_; }
  bool isList() const { return mode_ == Mode::List; }
  const QVector<TopicRule>& rules() const { return rules_; }
  QStringList entries() const;
  /** @brief 只有显式给了 rate_hz 的条目；网关按名字匹配。 */
  QHash<QString, int> rates() const;
  /**
   * @brief 复制一份并只保留 keep 返回 true 的规则。
   *
   * 页面被禁用时用它去掉该页专属的订阅规则；保留 mode/sourcePath/规则顺序/rate_hz。
   * list 模式下所有规则都被过滤掉时补一条永不匹配的占位规则，避免网关把
   * “空列表”当成“全收”，也避免 subscribeTopics() 因空列表报错后反复重试。
   */
  TopicFilter filtered(const std::function<bool(const TopicRule&)>& keep) const;

  QString sourcePath() const { return sourcePath_; }
  void setSourcePath(const QString& path) { sourcePath_ = path; }

private:
  Mode mode_{Mode::All};
  QVector<TopicRule> rules_;
  QString sourcePath_;
};

/** @brief 与网关一致的条目校验：精确名或 `/x/` 后接 `*` 的模式。 */
bool validateTopicPattern(const QString& entry, QString* error);

}  // namespace protocol
}  // namespace ant_ui

#endif  // ANT_UI_PROTOCOL_TOPIC_FILTER_H


