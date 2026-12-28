#ifndef FORKLIFT_NAV_DEPLOY_JSON_DUPLICATE_EDGE_DIALOG_H
#define FORKLIFT_NAV_DEPLOY_JSON_DUPLICATE_EDGE_DIALOG_H

#include <QDialog>
#include <QString>
#include <QVector>

class QLabel;
class QListWidget;
class QPushButton;

namespace forklift_nav {

struct JsonDuplicateEdgeEntry {
    int index = -1;  // Index of the edge in the current document.
    QString label;   // Row text, for example "ID 9    N008 -> N009    BOTH".
};

struct JsonDuplicateEdgeGroup {
    QString title;  // Conflict description shown as a non-checkable header.
    QVector<JsonDuplicateEdgeEntry> entries;
};

/**
 * @brief Lists duplicate JSON paths as checkable rows so the user can pick the
 * copies to delete. Paths with identical endpoints overlap on the canvas, so the
 * row text carries the path ID, endpoints, direction and speed.
 */
class JsonDuplicateEdgeDialog : public QDialog {
    Q_OBJECT

public:
    explicit JsonDuplicateEdgeDialog(QWidget* parent = nullptr);

    void setSummary(const QString& text);
    void setGroups(const QVector<JsonDuplicateEdgeGroup>& groups);
    QVector<int> checkedIndices() const;

signals:
    void deleteRequested(const QVector<int>& edgeIndices);

private:
    void updateDeleteButton();

    QLabel* summary_ = nullptr;
    QListWidget* list_ = nullptr;
    QPushButton* deleteButton_ = nullptr;
};

}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_JSON_DUPLICATE_EDGE_DIALOG_H
