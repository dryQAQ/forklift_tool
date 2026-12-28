/**
 * @file json_text.h
 * @brief 读取"给人改"的 JSON 配置文件时用的小工具。
 *
 * Qt 的 QJsonDocument 只接受严格 JSON；统一配置 ant_ui.json 允许双斜杠行注释
 * 和斜杠星块注释，现场可以直接写说明。所有配置读取共用这一份实现，
 * 避免各处注释语义不一致。
 */
#ifndef ANT_UI_PROTOCOL_JSON_TEXT_H
#define ANT_UI_PROTOCOL_JSON_TEXT_H

#include <QByteArray>

namespace ant_ui
{
namespace protocol
{

/**
 * @brief 去掉 JSON 的两种注释（双斜杠行注释、斜杠星块注释），保留字符串内的双斜杠。
 *
 * 字符串状态和转义会正确跳过；块注释替换成一个空格，避免把两侧 token 粘连。
 * 注释未闭合时按"注释到文末"处理，交给 JSON 解析器报错。
 */
QByteArray stripJsonComments(const QByteArray& input);

}  // namespace protocol
}  // namespace ant_ui

#endif  // ANT_UI_PROTOCOL_JSON_TEXT_H
