/**
 * @file editor_search_dialog.h
 * @brief 编辑器搜索对话框
 * 
 * 提供站点搜索功能，支持按站点 ID、名称、点类型（全部属性绑定类型）搜索；
 * 结果只显示这三项。
 * 搜索结果点击后高亮对应站点并移动视角。
 */
#ifndef EDITOR_SEARCH_DIALOG_H
#define EDITOR_SEARCH_DIALOG_H

#include <QDialog>
#include <QString>
#include <QVector>

class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

namespace forklift_nav {

class IMapService;
class RvizEmbedWidget;

struct EditorSearchRecord {
    QString id;
    QString name;
    QString category;
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double yawDegrees = 0.0;
};

/**
 * @brief 编辑器搜索对话框
 * 
 * 提供站点搜索功能，支持：
 * - 按站点 ID 搜索
 * - 按站点名称搜索
 * - 按点类型（全部属性绑定类型）搜索
 * 
 * 搜索结果点击后：
 * - 在RViz中高亮对应站点
 * - 移动视角到该站点
 */
class EditorSearchDialog : public QDialog {
    Q_OBJECT

public:
    explicit EditorSearchDialog(RvizEmbedWidget* rvizWidget,
                                const QVector<EditorSearchRecord>& records,
                                QWidget* parent = nullptr);
    ~EditorSearchDialog() override;
    void setRecords(const QVector<EditorSearchRecord>& records);

signals:
    void recordSelected(const QString& id, double x, double y, double z, double yawDegrees);

public slots:
    void onSearchTextChanged(const QString& text);
    void onSearchResultClicked(int row, int column);
    void onClose();

private:
    void performSearch(const QString& keyword);
    /** @brief 让整个窗体宽度跟随三列内容（受屏幕宽度约束）。 */
    void adjustWidthToContent();

    RvizEmbedWidget* rvizWidget_;
    QLineEdit* searchLineEdit_;
    QTableWidget* searchResultList_;
    QVector<EditorSearchRecord> records_;
    QString selectedRecordId_;
};

} // namespace forklift_nav

#endif // EDITOR_SEARCH_DIALOG_H
