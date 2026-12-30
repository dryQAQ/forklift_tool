/**
 * @file editor_search_dialog.h
 * @brief 编辑器搜索对话框
 * 
 * 提供站点搜索功能，支持按ID、库位名称、站点名称搜索。
 * 搜索结果点击后高亮对应站点并移动视角。
 */
#ifndef EDITOR_SEARCH_DIALOG_H
#define EDITOR_SEARCH_DIALOG_H

#include <QDialog>
#include <QString>
#include <QVector>

class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPushButton;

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
 * - 按站点ID搜索
 * - 按库位名称搜索
 * - 按站点名称搜索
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
    void onSearchResultClicked(QListWidgetItem* item);
    void onClose();

private:
    void performSearch(const QString& keyword);

    RvizEmbedWidget* rvizWidget_;
    QLineEdit* searchLineEdit_;
    QListWidget* searchResultList_;
    QVector<EditorSearchRecord> records_;
    QString selectedRecordId_;
};

} // namespace forklift_nav

#endif // EDITOR_SEARCH_DIALOG_H
