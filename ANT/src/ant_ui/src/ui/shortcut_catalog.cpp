#include "ant_ui/ui/shortcut_catalog.h"

namespace ant_ui
{
namespace ui
{
namespace
{

/** @brief 展示用键位文本：跟随平台（Windows/Linux = Ctrl，macOS = ⌘）。 */
QString nativeKey(const QKeySequence& sequence)
{
  return sequence.toString(QKeySequence::NativeText);
}

/**
 * @brief 平台主题没有给标准键位绑定时，回退到项目实际使用的组合。
 *
 * `QKeySequence::SaveAs` 在部分平台主题（例如测试用的 offscreen）没有默认绑定，
 * toString() 会返回空串，窗口和菜单就会出现空白键位列。生产环境（Windows/Linux
 * 桌面主题）有绑定，这里只在为空时兜底，保证一览表和文档口径稳定。
 */
QString nativeKeyOr(const QKeySequence& sequence, const QString& fallback)
{
  const QString text = nativeKey(sequence);
  return text.isEmpty() ? fallback : text;
}

ShortcutCatalogEntry entry(const QString& group, const QString& action,
                           const QStringList& keys, const QList<QKeySequence>& sequences,
                           const QString& context, const QString& condition)
{
  ShortcutCatalogEntry result;
  result.group = group;
  result.action = action;
  result.keys = keys;
  result.sequences = sequences;
  result.context = context;
  result.condition = condition;
  return result;
}

}  // namespace

const QVector<ShortcutCatalogEntry>& shortcutCatalog()
{
  // 顺序 = 「快捷键一览」窗口默认顺序；行数必须与 docs/shortcuts.md §7.7.4 一致。
  // 有重复键位时（Ctrl+Z / W / S / A / D），两行的 condition 都要写明让位或互斥，
  // 由 ShortcutCatalog.ConflictsAreDocumented 检查。
  static const QVector<ShortcutCatalogEntry> kEntries = {
      entry(QStringLiteral("文件"), QStringLiteral("新建地图"),
            {nativeKey(QKeySequence(QKeySequence::New))},
            {QKeySequence(QKeySequence::New)}, QStringLiteral("部署工具页"),
            QStringLiteral("编辑器会话激活（页面可见、未被 display.pages 禁用）")),
      entry(QStringLiteral("文件"), QStringLiteral("打开地图…"),
            {nativeKey(QKeySequence(QKeySequence::Open))},
            {QKeySequence(QKeySequence::Open)}, QStringLiteral("部署工具页"),
            QStringLiteral("每次先选来源（车体/本机）再选 zip 或六文件目录；"
                           "选车体但未连接时提示，不继续")),
      entry(QStringLiteral("文件"), QStringLiteral("保存"),
            {nativeKey(QKeySequence(QKeySequence::Save))},
            {QKeySequence(QKeySequence::Save)}, QStringLiteral("部署工具页 / 站点属性页"),
            QStringLiteral("焦点在站点属性页时保存站点属性，否则每次先选车体/本机与"
                           "文件名、只写一个地图 zip（双作用域）；页面隐藏时停用")),
      entry(QStringLiteral("文件"), QStringLiteral("另存为…"),
            {nativeKeyOr(QKeySequence(QKeySequence::SaveAs), QStringLiteral("Ctrl+Shift+S"))},
            {QKeySequence(QKeySequence::SaveAs)}, QStringLiteral("部署工具页"),
            QStringLiteral("已打开地图时可另存（每次先选车体/本机与文件名，"
                           "只写一个 zip）；页面隐藏时停用")),
      entry(QStringLiteral("文件"), QStringLiteral("切换文件来源"), {}, {},
            QStringLiteral("部署工具页"),
            QStringLiteral("顶栏按钮默认隐藏（deployment.show_file_scope_switch=true "
                           "才显示），无快捷键")),
      entry(QStringLiteral("文件"), QStringLiteral("退出"), {}, {},
            QStringLiteral("主窗口"), QStringLiteral("文件菜单项，无快捷键")),

      entry(QStringLiteral("编辑"), QStringLiteral("撤销"),
            {nativeKey(QKeySequence(QKeySequence::Undo))},
            {QKeySequence(QKeySequence::Undo)}, QStringLiteral("部署工具页"),
            QStringLiteral("橡皮擦激活时让位给「撤销擦除」；文本输入框内不触发")),
      entry(QStringLiteral("编辑"), QStringLiteral("重做"),
            {nativeKey(QKeySequence(Qt::CTRL | Qt::Key_Y)),
             nativeKey(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z))},
            {QKeySequence(Qt::CTRL | Qt::Key_Y),
             QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z)},
            QStringLiteral("部署工具页"),
            QStringLiteral("两个键都注册；文本输入框内不触发")),
      entry(QStringLiteral("编辑"), QStringLiteral("删除选中"),
            {nativeKey(QKeySequence(QKeySequence::Delete))},
            {QKeySequence(QKeySequence::Delete)}, QStringLiteral("画布焦点"),
            QStringLiteral("有选中站点/路径时可用；文本输入框内不触发")),
      entry(QStringLiteral("编辑"), QStringLiteral("搜索定位…"),
            {nativeKey(QKeySequence(QKeySequence::Find))},
            {QKeySequence(QKeySequence::Find)}, QStringLiteral("部署工具页"),
            QStringLiteral("打开搜索对话框")),
      entry(QStringLiteral("编辑"), QStringLiteral("微调上/下/左/右"),
            {QStringLiteral("↑"), QStringLiteral("↓"), QStringLiteral("←"), QStringLiteral("→")},
            {QKeySequence(Qt::Key_Up), QKeySequence(Qt::Key_Down), QKeySequence(Qt::Key_Left),
             QKeySequence(Qt::Key_Right)},
            QStringLiteral("画布焦点"), QStringLiteral("每步可调（默认 0.05 m）")),
      entry(QStringLiteral("编辑"), QStringLiteral("沿车头前/后/左/右"),
            {QStringLiteral("Ctrl+↑"), QStringLiteral("Ctrl+↓"), QStringLiteral("Ctrl+←"),
             QStringLiteral("Ctrl+→")},
            {QKeySequence(Qt::CTRL | Qt::Key_Up), QKeySequence(Qt::CTRL | Qt::Key_Down),
             QKeySequence(Qt::CTRL | Qt::Key_Left), QKeySequence(Qt::CTRL | Qt::Key_Right)},
            QStringLiteral("画布焦点"), QStringLiteral("每步可调（默认 0.05 m），沿车头方向")),
      entry(QStringLiteral("编辑"), QStringLiteral("逆时针/顺时针旋转"),
            {QStringLiteral("A"), QStringLiteral("D")},
            {QKeySequence(Qt::Key_A), QKeySequence(Qt::Key_D)}, QStringLiteral("画布焦点"),
            QStringLiteral("5°；控制车辆或橡皮擦激活时让位")),
      entry(QStringLiteral("编辑"), QStringLiteral("抬升/下降"),
            {QStringLiteral("W"), QStringLiteral("S")},
            {QKeySequence(Qt::Key_W), QKeySequence(Qt::Key_S)}, QStringLiteral("画布焦点"),
            QStringLiteral("默认 0.05 m（可调）；控制车辆或橡皮擦激活时让位")),

      entry(QStringLiteral("工具"), QStringLiteral("标尺测距"),
            {nativeKey(QKeySequence(Qt::CTRL | Qt::Key_Q))},
            {QKeySequence(Qt::CTRL | Qt::Key_Q)}, QStringLiteral("部署工具页"),
            QStringLiteral("已激活时再次按下结束测距")),
      entry(QStringLiteral("工具"), QStringLiteral("快速添加站点"), {QStringLiteral("P")},
            {QKeySequence(Qt::Key_P)}, QStringLiteral("画布焦点"),
            QStringLiteral("开关打开、页面可见、橡皮擦未激活")),
      entry(QStringLiteral("工具"), QStringLiteral("橡皮擦"), {}, {},
            QStringLiteral("部署工具页"), QStringLiteral("当前楼层有可擦除点图才可用")),
      entry(QStringLiteral("工具"), QStringLiteral("撤销擦除"),
            {nativeKey(QKeySequence(QKeySequence::Undo))},
            {QKeySequence(QKeySequence::Undo)}, QStringLiteral("橡皮擦激活时"),
            QStringLiteral("与地图撤销互斥（橡皮擦激活时页面接管 Ctrl+Z）")),
      entry(QStringLiteral("工具"), QStringLiteral("退出橡皮擦"),
            {nativeKey(QKeySequence(Qt::Key_Escape))}, {QKeySequence(Qt::Key_Escape)},
            QStringLiteral("橡皮擦激活时"),
            QStringLiteral("与工具取消互斥（橡皮擦激活时页面接管 Esc）；"
                           "控制车辆激活时让位给「紧急断开」")),
      entry(QStringLiteral("工具"), QStringLiteral("定位车体"), {}, {},
            QStringLiteral("部署工具页"), QStringLiteral("顶栏「控制车辆」与「保存」之间")),
      entry(QStringLiteral("工具"), QStringLiteral("循环虚拟路径方向"),
            {nativeKey(QKeySequence(Qt::Key_Shift))}, {QKeySequence(Qt::Key_Shift)},
            QStringLiteral("画布焦点"), QStringLiteral("有虚拟路径预览（已选 ≥2 个站点）")),
      entry(QStringLiteral("工具"), QStringLiteral("提交虚拟路径"),
            {nativeKey(QKeySequence(Qt::Key_Tab))}, {QKeySequence(Qt::Key_Tab)},
            QStringLiteral("画布焦点"),
            QStringLiteral("已选 ≥2 个站点；画布替身优先截获 Tab，避免被焦点切换吃掉")),

      entry(QStringLiteral("视图"), QStringLiteral("平面旋转画布"),
            {QStringLiteral("Alt+左键拖动")}, {}, QStringLiteral("画布"),
            QStringLiteral("只改相机，不进撤销栈")),
      entry(QStringLiteral("视图"), QStringLiteral("框选"),
            {QStringLiteral("Ctrl+左键拖动")}, {}, QStringLiteral("画布"),
            QStringLiteral("曲线路径面板打开时改为拖拽控制点")),
      entry(QStringLiteral("视图"), QStringLiteral("逐个多选/切换"),
            {QStringLiteral("Ctrl+左键单击")}, {}, QStringLiteral("画布"),
            QStringLiteral("路径编辑期间仍保留")),

      entry(QStringLiteral("控制"), QStringLiteral("前进/后退"),
            {QStringLiteral("W"), QStringLiteral("S")},
            {QKeySequence(Qt::Key_W), QKeySequence(Qt::Key_S)},
            QStringLiteral("控制车辆激活"),
            QStringLiteral("固定速度发送、按住不递增；与站点编辑的 W/S 互斥"
                           "（控制态下工具快捷键让位）")),
      entry(QStringLiteral("控制"), QStringLiteral("转向 +90°/-90°"),
            {QStringLiteral("A"), QStringLiteral("D")},
            {QKeySequence(Qt::Key_A), QKeySequence(Qt::Key_D)},
            QStringLiteral("控制车辆激活"),
            QStringLiteral("松开回 0°；与站点旋转的 A/D 互斥（控制态下工具快捷键让位）")),
      entry(QStringLiteral("控制"), QStringLiteral("起升上升/下降"),
            {QStringLiteral("1"), QStringLiteral("2")},
            {QKeySequence(Qt::Key_1), QKeySequence(Qt::Key_2)},
            QStringLiteral("控制车辆激活"), QStringLiteral("松开保持（HOLD）")),
      entry(QStringLiteral("控制"), QStringLiteral("倾斜后倾/前倾"),
            {QStringLiteral("3"), QStringLiteral("4")},
            {QKeySequence(Qt::Key_3), QKeySequence(Qt::Key_4)},
            QStringLiteral("控制车辆激活"), QStringLiteral("松开停止（STOP）")),
      entry(QStringLiteral("控制"), QStringLiteral("门架回零"),
            {QStringLiteral("0"), QStringLiteral("5")},
            {QKeySequence(Qt::Key_0), QKeySequence(Qt::Key_5)},
            QStringLiteral("控制车辆激活"), QStringLiteral("松开固定当前角度（STOP）")),
      entry(QStringLiteral("控制"), QStringLiteral("紧急断开（Esc）"),
            {nativeKey(QKeySequence(Qt::Key_Escape))}, {QKeySequence(Qt::Key_Escape)},
            QStringLiteral("控制车辆激活（含设置编辑暂停）"),
            QStringLiteral("立即退出控制、补 mode=0 零速帧并断开与车体的连接；"
                           "与工具取消/退出橡皮擦互斥（控制态优先级最高）")),
  };
  return kEntries;
}

QStringList shortcutCatalogGroups()
{
  return {QStringLiteral("文件"), QStringLiteral("编辑"), QStringLiteral("工具"),
          QStringLiteral("视图"), QStringLiteral("控制")};
}

}  // namespace ui
}  // namespace ant_ui
