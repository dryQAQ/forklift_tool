#include "forklift_nav_deploy/ui/json_value_editor.h"
#include "forklift_nav_deploy/ui/dialog_presenter.h"
#include "forklift_nav_deploy/ui/reorder_visibility.h"

#include <algorithm>
#include <cmath>

#include <QCheckBox>
#include <QAbstractItemView>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace forklift_nav {

namespace {

const QStringList kTypes{
    QStringLiteral("string"), QStringLiteral("number"), QStringLiteral("boolean"),
    QStringLiteral("null"), QStringLiteral("object"), QStringLiteral("array")};

QString typeLabel(const QString& type) {
    if (type == QStringLiteral("string")) return QStringLiteral("字符串");
    if (type == QStringLiteral("number")) return QStringLiteral("数字");
    if (type == QStringLiteral("boolean")) return QStringLiteral("布尔");
    if (type == QStringLiteral("null")) return QStringLiteral("空值");
    if (type == QStringLiteral("object")) return QStringLiteral("对象");
    return QStringLiteral("数组");
}

QJsonValue emptyForType(const QString& type) {
    if (type == QStringLiteral("number")) return 0.0;
    if (type == QStringLiteral("boolean")) return false;
    if (type == QStringLiteral("null")) return QJsonValue(QJsonValue::Null);
    if (type == QStringLiteral("object")) return QJsonObject();
    if (type == QStringLiteral("array")) return QJsonArray();
    return QString();
}

int rowOfCellWidget(const QTableWidget* table, const QWidget* widget) {
    if (!table || !widget) return -1;
    for (int row = 0; row < table->rowCount(); ++row)
        for (int column = 0; column < table->columnCount(); ++column)
            if (table->cellWidget(row, column) == widget) return row;
    return -1;
}

}  // namespace

JsonValueEditor::JsonValueEditor(RootKind kind, QWidget* parent)
    : QWidget(parent), kind_(kind) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    table_ = new QTableWidget(this);
    table_->setColumnCount(kind_ == RootKind::Object ? 4 : 3);
    table_->setHorizontalHeaderLabels(kind_ == RootKind::Object
        ? QStringList{QStringLiteral("属性名"), QStringLiteral("类型"),
                      QStringLiteral("值"), QStringLiteral("操作")}
        : QStringList{QStringLiteral("序号"), QStringLiteral("类型"), QStringLiteral("值")});
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    if (kind_ == RootKind::Object)
        table_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setMinimumHeight(120);
    layout->addWidget(table_);

    auto* buttons = new QHBoxLayout();
    addButton_ = new QPushButton(QStringLiteral("添加属性"), this);
    removeButton_ = new QPushButton(QStringLiteral("删除"), this);
    upButton_ = new QPushButton(QStringLiteral("上移"), this);
    downButton_ = new QPushButton(QStringLiteral("下移"), this);
    upButton_->setVisible(kShowStationReorderButtons);
    downButton_->setVisible(kShowStationReorderButtons);
    buttons->addWidget(addButton_);
    buttons->addWidget(removeButton_);
    buttons->addWidget(upButton_);
    buttons->addWidget(downButton_);
    buttons->addStretch();
    layout->addLayout(buttons);
    connect(addButton_, &QPushButton::clicked, this, [this]() { addRow(); });
    connect(removeButton_, &QPushButton::clicked, this, &JsonValueEditor::removeCurrentRow);
    connect(upButton_, &QPushButton::clicked, this, [this]() { moveCurrentRow(-1); });
    connect(downButton_, &QPushButton::clicked, this, [this]() { moveCurrentRow(1); });
    connect(table_, &QTableWidget::currentCellChanged, this,
            [this](int, int, int, int) { updateMoveButtons(); });
    updateMoveButtons();
}

void JsonValueEditor::setValue(const QJsonValue& value) {
    table_->setRowCount(0);
    nestedValues_.clear();
    if ((kind_ == RootKind::Object && !value.isObject()) ||
        (kind_ == RootKind::Array && !value.isArray())) {
        rebuildRows();
        return;
    }
    if (kind_ == RootKind::Object) {
        const QJsonObject object = value.toObject();
        nestedValues_.resize(object.size());
        int row = 0;
        for (auto it = object.constBegin(); it != object.constEnd(); ++it, ++row) {
            table_->insertRow(row);
            table_->setItem(row, 0, new QTableWidgetItem(it.key()));
            auto* type = new QComboBox(table_);
            type->addItems(kTypes);
            type->setCurrentText(typeName(it.value()));
            table_->setCellWidget(row, 1, type);
            nestedValues_[row] = it.value();
            wireTypeSelector(type, row);
            rebuildValueCell(row, it.value());
        }
    } else {
        const QJsonArray array = value.toArray();
        nestedValues_.resize(array.size());
        for (int row = 0; row < array.size(); ++row) {
            table_->insertRow(row);
            table_->setItem(row, 0, new QTableWidgetItem(QString::number(row)));
            auto* type = new QComboBox(table_);
            type->addItems(kTypes);
            type->setCurrentText(typeName(array.at(row)));
            table_->setCellWidget(row, 1, type);
            nestedValues_[row] = array.at(row);
            wireTypeSelector(type, row);
            rebuildValueCell(row, array.at(row));
        }
    }
    applyReadOnlyState();
}

void JsonValueEditor::rebuildRows() {
    table_->setRowCount(0);
    nestedValues_.clear();
    applyReadOnlyState();
}

void JsonValueEditor::addRow(const QJsonValue& initial) {
    if (readOnly_) return;
    const int row = table_->rowCount();
    table_->insertRow(row);
    if (kind_ == RootKind::Object)
        table_->setItem(row, 0, new QTableWidgetItem(QString()));
    else
        table_->setItem(row, 0, new QTableWidgetItem(QString::number(row)));
    auto* type = new QComboBox(table_);
    type->addItems(kTypes);
    type->setCurrentText(typeName(initial));
    table_->setCellWidget(row, 1, type);
    nestedValues_.insert(row, initial);
    rebuildValueCell(row, initial);
    wireTypeSelector(type, row);
    table_->selectRow(row);
    emit valueChanged();
}

void JsonValueEditor::removeCurrentRow() {
    if (readOnly_ || table_->currentRow() < 0) return;
    const int row = table_->currentRow();
    table_->removeRow(row);
    nestedValues_.remove(row);
    for (int i = 0; i < table_->rowCount(); ++i)
        if (kind_ == RootKind::Array && table_->item(i, 0))
            table_->item(i, 0)->setText(QString::number(i));
    updateMoveButtons();
    emit valueChanged();
}

void JsonValueEditor::moveCurrentRow(int delta) {
    if (readOnly_) return;
    const int row = table_->currentRow();
    const int target = row + delta;
    if (row < 0 || target < 0 || target >= table_->rowCount()) return;
    auto* type = qobject_cast<QComboBox*>(table_->cellWidget(row, 1));
    auto* targetType = qobject_cast<QComboBox*>(table_->cellWidget(target, 1));
    if (!type || !targetType) return;
    // 嵌套值按行下标存储，交换前先保证下标有效（类型切换会立即写回 nestedValues_）。
    if (nestedValues_.size() < table_->rowCount()) nestedValues_.resize(table_->rowCount());
    QString error;
    const QJsonValue current = rowValue(row, &error);
    if (!error.isEmpty()) return;
    const QJsonValue other = rowValue(target, &error);
    if (!error.isEmpty()) return;
    if (kind_ == RootKind::Object) {
        QTableWidgetItem* item = table_->item(row, 0);
        QTableWidgetItem* targetItem = table_->item(target, 0);
        if (item && targetItem) {
            const QString key = item->text();
            item->setText(targetItem->text());
            targetItem->setText(key);
        }
    }
    const QString currentType = type->currentText();
    const QString otherType = targetType->currentText();
    type->setCurrentText(otherType);
    targetType->setCurrentText(currentType);
    nestedValues_[row] = other;
    nestedValues_[target] = current;
    rebuildValueCell(row, other);
    rebuildValueCell(target, current);
    table_->selectRow(target);
    emit valueChanged();
}

QString JsonValueEditor::rowType(int row) const {
    auto* type = qobject_cast<QComboBox*>(table_->cellWidget(row, 1));
    return type ? type->currentText() : QStringLiteral("string");
}

void JsonValueEditor::wireTypeSelector(QComboBox* type, int row) {
    Q_UNUSED(row);
    if (!type || type->property("jsonValueEditorWired").toBool()) return;
    type->setProperty("jsonValueEditorWired", true);
    connect(type, &QComboBox::currentTextChanged, this, [this, type](const QString& text) {
        // 行号不缓存：控件可能随行交换移动，按控件指针实时定位。
        const int currentRow = rowOfCellWidget(table_, type);
        if (currentRow < 0 || currentRow >= table_->rowCount()) return;
        nestedValues_[currentRow] = defaultValue(text);
        rebuildValueCell(currentRow, nestedValues_.at(currentRow));
        emit valueChanged();
    });
}

QJsonValue JsonValueEditor::rowValue(int row, QString* error) const {
    if (error) error->clear();
    const QString type = rowType(row);
    QWidget* widget = table_->cellWidget(row, 2);
    if (type == QStringLiteral("string"))
        return widget && qobject_cast<QLineEdit*>(widget) ? qobject_cast<QLineEdit*>(widget)->text() : QString();
    if (type == QStringLiteral("number")) {
        auto* spin = qobject_cast<QDoubleSpinBox*>(widget);
        if (!spin || !std::isfinite(spin->value())) {
            if (error) *error = QStringLiteral("数字必须是有限值");
            return QJsonValue();
        }
        return spin->value();
    }
    if (type == QStringLiteral("boolean"))
        return widget && qobject_cast<QCheckBox*>(widget) && qobject_cast<QCheckBox*>(widget)->isChecked();
    if (type == QStringLiteral("null")) return QJsonValue(QJsonValue::Null);
    return row < nestedValues_.size() ? nestedValues_.at(row) : defaultValue(type);
}

void JsonValueEditor::rebuildValueCell(int row, const QJsonValue& initial) {
    if (table_->cellWidget(row, 2)) table_->removeCellWidget(row, 2);
    const QString type = rowType(row);
    if (type == QStringLiteral("object") || type == QStringLiteral("array")) {
        auto* button = new QPushButton(type == QStringLiteral("object")
            ? QStringLiteral("编辑对象") : QStringLiteral("编辑数组"), table_);
        table_->setCellWidget(row, 2, button);
        connect(button, &QPushButton::clicked, this, [this, button]() {
            editNestedValue(rowOfCellWidget(table_, button));
        });
    } else {
        table_->setCellWidget(row, 2, scalarEditor(type, initial, table_));
    }
    if (kind_ == RootKind::Object) {
        auto* remove = new QPushButton(QStringLiteral("删除"), table_);
        table_->setCellWidget(row, 3, remove);
        connect(remove, &QPushButton::clicked, this, [this, remove]() {
            const int current = rowOfCellWidget(table_, remove);
            if (current < 0) return;
            table_->selectRow(current);
            removeCurrentRow();
        });
    }
    applyReadOnlyState();
}

void JsonValueEditor::editNestedValue(int row) {
    if (readOnly_ || row < 0 || row >= table_->rowCount()) return;
    const QString type = rowType(row);
    if (type != QStringLiteral("object") && type != QStringLiteral("array")) return;
    QDialog dialog(this);
    dialog.setWindowTitle(type == QStringLiteral("object") ? QStringLiteral("编辑对象属性")
                                                             : QStringLiteral("编辑数组元素"));
    auto* layout = new QVBoxLayout(&dialog);
    auto* editor = new JsonValueEditor(type == QStringLiteral("object")
        ? RootKind::Object : RootKind::Array, &dialog);
    editor->setValue(nestedValues_.value(row, defaultValue(type)));
    layout->addWidget(editor);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&]() {
        QJsonValue value;
        QString error;
        if (!editor->readValue(&value, &error)) {
            QMessageBox::warning(&dialog, QStringLiteral("属性无效"), error);
            return;
        }
        nestedValues_[row] = value;
        emit valueChanged();
        dialog.accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    DialogPresenter::exec(&dialog, this);
}

bool JsonValueEditor::readValue(QJsonValue* value, QString* error) const {
    if (error) error->clear();
    if (!value) return false;
    if (kind_ == RootKind::Object) {
        QJsonObject object;
        QSet<QString> keys;
        for (int row = 0; row < table_->rowCount(); ++row) {
            const QString key = table_->item(row, 0) ? table_->item(row, 0)->text().trimmed() : QString();
            if (key.isEmpty() || keys.contains(key)) {
                if (error) *error = QStringLiteral("属性名不能为空且不能重复");
                return false;
            }
            keys.insert(key);
            QString rowError;
            const QJsonValue rowJson = rowValue(row, &rowError);
            if (!rowError.isEmpty()) {
                if (error) *error = rowError;
                return false;
            }
            if (rowType(row) == QStringLiteral("string") && rowJson.toString().isEmpty()) continue;
            if (rowType(row) == QStringLiteral("array") && rowJson.toArray().isEmpty()) continue;
            object[key] = rowJson;
        }
        *value = object;
    } else {
        QJsonArray array;
        for (int row = 0; row < table_->rowCount(); ++row) {
            QString rowError;
            const QJsonValue rowJson = rowValue(row, &rowError);
            if (!rowError.isEmpty()) {
                if (error) *error = rowError;
                return false;
            }
            array.append(rowJson);
        }
        *value = array;
    }
    return true;
}

QJsonValue JsonValueEditor::value() const {
    QJsonValue result;
    return readValue(&result) ? result : QJsonValue();
}

void JsonValueEditor::setReadOnly(bool readOnly) {
    readOnly_ = readOnly;
    applyReadOnlyState();
}

QString JsonValueEditor::typeName(const QJsonValue& value) {
    if (value.isString()) return QStringLiteral("string");
    if (value.isDouble()) return QStringLiteral("number");
    if (value.isBool()) return QStringLiteral("boolean");
    if (value.isNull() || value.isUndefined()) return QStringLiteral("null");
    if (value.isObject()) return QStringLiteral("object");
    return QStringLiteral("array");
}

QJsonValue JsonValueEditor::defaultValue(const QString& type) { return emptyForType(type); }

QWidget* JsonValueEditor::scalarEditor(const QString& type, const QJsonValue& value,
                                       QWidget* parent) {
    if (type == QStringLiteral("number")) {
        auto* spin = new QDoubleSpinBox(parent);
        spin->setDecimals(6);
        spin->setRange(-1000000000.0, 1000000000.0);
        spin->setValue(value.toDouble());
        return spin;
    }
    if (type == QStringLiteral("boolean")) {
        auto* check = new QCheckBox(QStringLiteral("是"), parent);
        check->setChecked(value.toBool());
        return check;
    }
    if (type == QStringLiteral("null")) return new QLabel(QStringLiteral("null"), parent);
    auto* edit = new QLineEdit(parent);
    edit->setText(value.toString());
    return edit;
}

void JsonValueEditor::applyReadOnlyState() {
    if (!table_) return;
    table_->setEditTriggers(readOnly_ ? QAbstractItemView::NoEditTriggers
                                      : QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    for (int row = 0; row < table_->rowCount(); ++row) {
        if (table_->item(row, 0)) table_->item(row, 0)->setFlags(readOnly_
            ? table_->item(row, 0)->flags() & ~Qt::ItemIsEditable
            : table_->item(row, 0)->flags() | Qt::ItemIsEditable);
        if (auto* type = qobject_cast<QComboBox*>(table_->cellWidget(row, 1))) type->setEnabled(!readOnly_);
        if (auto* button = qobject_cast<QPushButton*>(table_->cellWidget(row, 2))) button->setEnabled(!readOnly_);
        if (auto* edit = qobject_cast<QLineEdit*>(table_->cellWidget(row, 2))) edit->setReadOnly(readOnly_);
        if (auto* spin = qobject_cast<QDoubleSpinBox*>(table_->cellWidget(row, 2))) spin->setReadOnly(readOnly_);
        if (auto* check = qobject_cast<QCheckBox*>(table_->cellWidget(row, 2))) check->setEnabled(!readOnly_);
        if (kind_ == RootKind::Object && table_->cellWidget(row, 3))
            table_->cellWidget(row, 3)->setEnabled(!readOnly_);
    }
    if (addButton_) addButton_->setEnabled(!readOnly_);
    updateMoveButtons();
}

void JsonValueEditor::updateMoveButtons() {
    if (!table_) return;
    const int row = table_->currentRow();
    const int count = table_->rowCount();
    if (upButton_) upButton_->setEnabled(!readOnly_ && row > 0);
    if (downButton_) downButton_->setEnabled(!readOnly_ && row >= 0 && row + 1 < count);
    if (removeButton_) removeButton_->setEnabled(!readOnly_ && row >= 0);
}

JsonActionListEditor::JsonActionListEditor(QWidget* parent) : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    table_ = new QTableWidget(this);
    table_->setColumnCount(3);
    table_->setHorizontalHeaderLabels({QStringLiteral("动作类型"), QStringLiteral("参数"), QStringLiteral("操作")});
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    layout->addWidget(table_);
    auto* buttons = new QHBoxLayout();
    addButton_ = new QPushButton(QStringLiteral("添加动作"), this);
    removeButton_ = new QPushButton(QStringLiteral("删除"), this);
    upButton_ = new QPushButton(QStringLiteral("上移"), this);
    downButton_ = new QPushButton(QStringLiteral("下移"), this);
    upButton_->setVisible(kShowStationReorderButtons);
    downButton_->setVisible(kShowStationReorderButtons);
    buttons->addWidget(addButton_);
    buttons->addWidget(removeButton_);
    buttons->addWidget(upButton_);
    buttons->addWidget(downButton_);
    buttons->addStretch();
    layout->addLayout(buttons);
    connect(addButton_, &QPushButton::clicked, this, [this]() { addAction(); });
    connect(removeButton_, &QPushButton::clicked, this, &JsonActionListEditor::removeCurrentAction);
    connect(upButton_, &QPushButton::clicked, this, [this]() { moveCurrentAction(-1); });
    connect(downButton_, &QPushButton::clicked, this, [this]() { moveCurrentAction(1); });
    connect(table_, &QTableWidget::currentCellChanged, this,
            [this](int, int, int, int) { updateMoveButtons(); });
    updateMoveButtons();
}

void JsonActionListEditor::setActions(const QJsonArray& actions) {
    table_->setRowCount(0);
    actionIds_.clear();
    for (const QJsonValue& value : actions) addAction(value.toObject());
    setReadOnly(readOnly_);
}

void JsonActionListEditor::addAction(const QJsonObject& source) {
    const int row = table_->rowCount();
    table_->insertRow(row);
    auto* type = new QComboBox(table_);
    type->addItems({QStringLiteral("lift"), QStringLiteral("lower"),
                    QStringLiteral("free_rotate"), QStringLiteral("rotate_left"),
                    QStringLiteral("rotate_right"), QStringLiteral("stop"),
                    QStringLiteral("wait"), QStringLiteral("arrivalOffset")});
    const QString sourceType = source.value(QStringLiteral("type")).toString();
    if (!sourceType.isEmpty()) {
        // 保留未知类型原值，是否合法交由 schema 校验判断，避免静默改写成 lift。
        if (type->findText(sourceType) < 0) type->insertItem(0, sourceType);
        type->setCurrentText(sourceType);
    }
    table_->setCellWidget(row, 0, type);
    auto* params = new QDoubleSpinBox(table_);
    params->setRange(-1000000000.0, 1000000000.0);
    params->setDecimals(6);
    params->setValue(source.value(QStringLiteral("params")).toDouble());
    table_->setCellWidget(row, 1, params);
    auto* remove = new QPushButton(QStringLiteral("删除"), table_);
    table_->setCellWidget(row, 2, remove);
    connect(remove, &QPushButton::clicked, this, [this, remove]() {
        const int current = rowOfCellWidget(table_, remove);
        if (current < 0) return;
        table_->selectRow(current);
        removeCurrentAction();
    });
    actionIds_.insert(row, QUuid::createUuid());
    table_->selectRow(row);
}

void JsonActionListEditor::removeCurrentAction() {
    if (readOnly_ || table_->currentRow() < 0) return;
    const int row = table_->currentRow();
    table_->removeRow(row);
    if (row < actionIds_.size()) actionIds_.remove(row);
    updateMoveButtons();
}

void JsonActionListEditor::moveCurrentAction(int delta) {
    if (readOnly_) return;
    const int row = table_->currentRow();
    const int target = row + delta;
    if (row < 0 || target < 0 || target >= table_->rowCount()) return;
    auto* type = qobject_cast<QComboBox*>(table_->cellWidget(row, 0));
    auto* params = qobject_cast<QDoubleSpinBox*>(table_->cellWidget(row, 1));
    auto* targetType = qobject_cast<QComboBox*>(table_->cellWidget(target, 0));
    auto* targetParams = qobject_cast<QDoubleSpinBox*>(table_->cellWidget(target, 1));
    if (!type || !params || !targetType || !targetParams) return;
    const QString typeText = type->currentText();
    const double paramsValue = params->value();
    type->setCurrentText(targetType->currentText());
    params->setValue(targetParams->value());
    targetType->setCurrentText(typeText);
    targetParams->setValue(paramsValue);
    if (row < actionIds_.size() && target < actionIds_.size())
        std::swap(actionIds_[row], actionIds_[target]);
    table_->selectRow(target);
    updateMoveButtons();
}

bool JsonActionListEditor::readActions(QJsonArray* actions, QString* error) const {
    if (error) error->clear();
    if (!actions) return false;
    QJsonArray result;
    for (int row = 0; row < table_->rowCount(); ++row) {
        auto* type = qobject_cast<QComboBox*>(table_->cellWidget(row, 0));
        auto* params = qobject_cast<QDoubleSpinBox*>(table_->cellWidget(row, 1));
        if (!type || !params || type->currentText().isEmpty()) {
            if (error) *error = QStringLiteral("动作类型不能为空");
            return false;
        }
        QJsonObject action;
        action[QStringLiteral("type")] = type->currentText();
        if (type->currentText() == QStringLiteral("arrivalOffset") || params->value() != 0.0)
            action[QStringLiteral("params")] = params->value();
        result.append(action);
    }
    if (result.isEmpty()) {
        if (error) *error = QStringLiteral("每条规则至少需要一个动作");
        return false;
    }
    *actions = result;
    return true;
}

QJsonArray JsonActionListEditor::actionsSnapshot() const {
    QJsonArray result;
    if (!table_) return result;
    for (int row = 0; row < table_->rowCount(); ++row) {
        auto* type = qobject_cast<QComboBox*>(table_->cellWidget(row, 0));
        auto* params = qobject_cast<QDoubleSpinBox*>(table_->cellWidget(row, 1));
        if (!type || !params) continue;
        QJsonObject action;
        action[QStringLiteral("type")] = type->currentText();
        if (type->currentText() == QStringLiteral("arrivalOffset") || params->value() != 0.0)
            action[QStringLiteral("params")] = params->value();
        result.append(action);
    }
    return result;
}

void JsonActionListEditor::setReadOnly(bool readOnly) {
    readOnly_ = readOnly;
    for (int row = 0; row < table_->rowCount(); ++row) {
        if (auto* type = qobject_cast<QComboBox*>(table_->cellWidget(row, 0))) type->setEnabled(!readOnly_);
        if (auto* params = qobject_cast<QDoubleSpinBox*>(table_->cellWidget(row, 1))) params->setReadOnly(readOnly_);
        if (table_->cellWidget(row, 2)) table_->cellWidget(row, 2)->setEnabled(!readOnly_);
    }
    if (addButton_) addButton_->setEnabled(!readOnly_);
    updateMoveButtons();
}

void JsonActionListEditor::updateMoveButtons() {
    if (!table_) return;
    const int row = table_->currentRow();
    const int count = table_->rowCount();
    if (upButton_) upButton_->setEnabled(!readOnly_ && row > 0);
    if (downButton_) downButton_->setEnabled(!readOnly_ && row >= 0 && row + 1 < count);
    if (removeButton_) removeButton_->setEnabled(!readOnly_ && row >= 0);
}

}  // namespace forklift_nav
