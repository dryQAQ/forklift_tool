#ifndef FORKLIFT_NAV_DEPLOY_JSON_VALUE_EDITOR_H
#define FORKLIFT_NAV_DEPLOY_JSON_VALUE_EDITOR_H

#include <QJsonValue>
#include <QJsonObject>
#include <QJsonArray>
#include <QUuid>
#include <QVector>
#include <QWidget>

class QTableWidget;
class QComboBox;
class QPushButton;

namespace forklift_nav {

/**
 * @brief Structured editor for arbitrary JSON objects and arrays.
 *
 * The editor deliberately exposes JSON values through typed widgets instead
 * of a text area. Nested objects and arrays are edited in child dialogs, so
 * extension fields remain round-trip safe without allowing malformed JSON.
 */
class JsonValueEditor : public QWidget {
    Q_OBJECT

public:
    enum class RootKind { Object, Array };

    explicit JsonValueEditor(RootKind kind = RootKind::Object, QWidget* parent = nullptr);

    void setValue(const QJsonValue& value);
    bool readValue(QJsonValue* value, QString* error = nullptr) const;
    QJsonValue value() const;
    void setReadOnly(bool readOnly);
    bool isReadOnly() const { return readOnly_; }

signals:
    void valueChanged();

private:
    void rebuildRows();
    void addRow(const QJsonValue& initial = QJsonValue(QString()));
    void removeCurrentRow();
    void moveCurrentRow(int delta);
    void rebuildValueCell(int row, const QJsonValue& initial);
    void wireTypeSelector(QComboBox* type, int row);
    void editNestedValue(int row);
    void applyReadOnlyState();
    void updateMoveButtons();
    QJsonValue rowValue(int row, QString* error = nullptr) const;
    QString rowType(int row) const;
    static QString typeName(const QJsonValue& value);
    static QJsonValue defaultValue(const QString& type);
    static QWidget* scalarEditor(const QString& type, const QJsonValue& value,
                                 QWidget* parent);

    RootKind kind_;
    QTableWidget* table_ = nullptr;
    QPushButton* addButton_ = nullptr;
    QPushButton* removeButton_ = nullptr;
    QPushButton* upButton_ = nullptr;
    QPushButton* downButton_ = nullptr;
    bool readOnly_ = false;
    QVector<QJsonValue> nestedValues_;
};

class JsonActionListEditor : public QWidget {
    Q_OBJECT

public:
    explicit JsonActionListEditor(QWidget* parent = nullptr);
    void setActions(const QJsonArray& actions);
    bool readActions(QJsonArray* actions, QString* error = nullptr) const;
    QJsonArray actionsSnapshot() const;
    QVector<QUuid> actionIds() const { return actionIds_; }
    void setReadOnly(bool readOnly);

private:
    void addAction(const QJsonObject& source = QJsonObject());
    void removeCurrentAction();
    void moveCurrentAction(int delta);
    void updateMoveButtons();

    QTableWidget* table_ = nullptr;
    QPushButton* addButton_ = nullptr;
    QPushButton* removeButton_ = nullptr;
    QPushButton* upButton_ = nullptr;
    QPushButton* downButton_ = nullptr;
    bool readOnly_ = false;
    QVector<QUuid> actionIds_;
};

}  // namespace forklift_nav

#endif
