#include "ant_ui/perception/perception_box_editor.h"

#include <QBrush>
#include <QCheckBox>
#include <QColor>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace ant_ui
{
namespace perception
{
namespace
{

enum
{
  KindRole = Qt::UserRole,
  IndexRole = Qt::UserRole + 1,
};

QDoubleSpinBox* makeLengthSpin(double minimum, double maximum)
{
  QDoubleSpinBox* spin = new QDoubleSpinBox();
  spin->setDecimals(2);
  spin->setRange(minimum, maximum);
  spin->setSingleStep(0.1);
  spin->setSuffix(QStringLiteral(" m"));
  return spin;
}

QLabel* makeFieldLabel(const QString& text)
{
  QLabel* label = new QLabel(text);
  label->setObjectName(QStringLiteral("percFieldLabel"));
  return label;
}

}  // namespace

PerceptionBoxEditor::PerceptionBoxEditor(QWidget* parent)
  : QWidget(parent)
{
  QVBoxLayout* layout = new QVBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(6);

  QHBoxLayout* tools = new QHBoxLayout();
  tools->setSpacing(6);
  addDecelButton_ = new QPushButton(QStringLiteral("＋ 减速框"));
  addDecelButton_->setObjectName(QStringLiteral("percSmallButton"));
  addStopButton_ = new QPushButton(QStringLiteral("＋ 停车框"));
  addStopButton_->setObjectName(QStringLiteral("percSmallButton"));
  removeButton_ = new QPushButton(QStringLiteral("删除选中"));
  removeButton_->setObjectName(QStringLiteral("percSmallDangerButton"));
  tools->addWidget(addDecelButton_);
  tools->addWidget(addStopButton_);
  tools->addStretch(1);
  tools->addWidget(removeButton_);
  layout->addLayout(tools);

  tree_ = new QTreeWidget();
  tree_->setColumnCount(3);
  tree_->setHeaderLabels(QStringList() << QStringLiteral("类型") << QStringLiteral("框 ID")
                                       << QStringLiteral("状态"));
  tree_->setRootIsDecorated(false);
  tree_->setAlternatingRowColors(true);
  tree_->setSelectionMode(QAbstractItemView::SingleSelection);
  tree_->setMinimumHeight(104);
  tree_->setMaximumHeight(148);
  tree_->setColumnWidth(0, 58);
  tree_->setColumnWidth(1, 128);
  layout->addWidget(tree_);

  emptyHint_ = new QLabel(QStringLiteral("当前区域还没有框。没有停车框或减速框仍可保存，但提交前会给出非阻断提醒。"));
  emptyHint_->setObjectName(QStringLiteral("percHint"));
  emptyHint_->setWordWrap(true);
  layout->addWidget(emptyHint_);

  QGridLayout* form = new QGridLayout();
  form->setHorizontalSpacing(8);
  form->setVerticalSpacing(6);
  form->setColumnStretch(1, 1);
  form->setColumnStretch(3, 1);
  idEdit_ = new QLineEdit();
  idEdit_->setPlaceholderText(QStringLiteral("框 id"));
  form->addWidget(makeFieldLabel(QStringLiteral("框 ID")), 0, 0);
  form->addWidget(idEdit_, 0, 1, 1, 3);
  enabledCheck_ = new QCheckBox(QStringLiteral("启用这个框"));
  form->addWidget(enabledCheck_, 1, 0, 1, 4);

  xSpin_ = makeLengthSpin(-30.0, 30.0);
  ySpin_ = makeLengthSpin(-30.0, 30.0);
  zSpin_ = makeLengthSpin(-10.0, 30.0);
  lengthSpin_ = makeLengthSpin(0.01, 30.0);
  widthSpin_ = makeLengthSpin(0.01, 30.0);
  heightSpin_ = makeLengthSpin(0.01, 20.0);
  speedSpin_ = new QDoubleSpinBox();
  speedSpin_->setDecimals(1);
  speedSpin_->setRange(0.0, 30.0);
  speedSpin_->setSingleStep(0.5);
  speedSpin_->setSuffix(QStringLiteral(" km/h"));

  const struct
  {
    const char* label;
    QDoubleSpinBox* spin;
  } twoColumnFields[] = {
      {"中心 X", xSpin_}, {"中心 Y", ySpin_}, {"中心 Z", zSpin_}, {"长度", lengthSpin_},
      {"宽度", widthSpin_}, {"高度", heightSpin_}, {"建议速度", speedSpin_},
  };
  int fieldIndex = 0;
  for (const auto& field : twoColumnFields)
  {
    const int row = 2 + fieldIndex;
    auto* label = makeFieldLabel(QString::fromUtf8(field.label));
    form->addWidget(label, row, 0);
    form->addWidget(field.spin, row, 1);
    label->setBuddy(field.spin);
    ++fieldIndex;
  }
  form->setColumnStretch(1, 1);
  layout->addLayout(form);

  QLabel* note = new QLabel(QStringLiteral("坐标与尺寸均在 base_link 下，单位为米；建议速度仅对减速框生效。"));
  note->setObjectName(QStringLiteral("percHint"));
  note->setWordWrap(true);
  layout->addWidget(note);

  connect(tree_, &QTreeWidget::itemSelectionChanged, this,
          &PerceptionBoxEditor::onSelectionChanged);
  connect(addDecelButton_, &QPushButton::clicked, this, &PerceptionBoxEditor::addDecelBox);
  connect(addStopButton_, &QPushButton::clicked, this, &PerceptionBoxEditor::addStopBox);
  connect(removeButton_, &QPushButton::clicked, this, &PerceptionBoxEditor::removeSelected);
  connect(idEdit_, &QLineEdit::editingFinished, this, &PerceptionBoxEditor::onFormChanged);
  connect(enabledCheck_, &QCheckBox::toggled, this,
          [this](bool) { onFormChanged(); });
  const QDoubleSpinBox* spins[] = {xSpin_, ySpin_, zSpin_, lengthSpin_, widthSpin_,
                                   heightSpin_, speedSpin_};
  for (const QDoubleSpinBox* spin : spins)
  {
    connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
            [this](double) { onFormChanged(); });
  }
  setReadOnly(true);
}

void PerceptionBoxEditor::setBoxes(const QVector<BoxSpec>& decelBoxes,
                                   const QVector<BoxSpec>& stopBoxes)
{
  decelBoxes_ = decelBoxes;
  stopBoxes_ = stopBoxes;
  rebuildTree();
}

void PerceptionBoxEditor::setReadOnly(bool readOnly)
{
  readOnly_ = readOnly;
  addDecelButton_->setEnabled(!readOnly_);
  addStopButton_->setEnabled(!readOnly_);
  removeButton_->setEnabled(!readOnly_ && selectedBox() != nullptr);
  fillForm();
}

void PerceptionBoxEditor::setSingleKind(bool singleKind)
{
  singleKind_ = singleKind;
  addDecelButton_->setText(singleKind_ ? QStringLiteral("＋ 添加区域框")
                                      : QStringLiteral("＋ 减速框"));
  addStopButton_->setVisible(!singleKind_);
  if (singleKind_)
  {
    stopBoxes_.clear();
  }
  rebuildTree();
}

void PerceptionBoxEditor::rebuildTree(int selectKind, int selectIndex)
{
  const QSignalBlocker blocker(tree_);
  tree_->clear();
  auto appendKind = [this](const QVector<BoxSpec>& boxes, int kind, const QString& kindText) {
    for (int i = 0; i < boxes.size(); ++i)
    {
      const BoxSpec& box = boxes.at(i);
      QTreeWidgetItem* item = new QTreeWidgetItem(tree_);
      item->setText(0, kindText);
      item->setText(1, box.id);
      item->setText(2, box.enabled ? QStringLiteral("启用") : QStringLiteral("禁用"));
      item->setData(0, KindRole, kind);
      item->setData(0, IndexRole, i);
      item->setForeground(0, QBrush(kind == 0 ? QColor(184, 111, 22) : QColor(190, 55, 55)));
    }
  };
  appendKind(decelBoxes_, 0, singleKind_ ? QStringLiteral("区域") : QStringLiteral("减速"));
  if (!singleKind_)
  {
    appendKind(stopBoxes_, 1, QStringLiteral("停车"));
  }

  QTreeWidgetItem* selected = nullptr;
  if (selectKind >= 0)
  {
    for (int i = 0; i < tree_->topLevelItemCount(); ++i)
    {
      QTreeWidgetItem* item = tree_->topLevelItem(i);
      if (item->data(0, KindRole).toInt() == selectKind &&
          item->data(0, IndexRole).toInt() == selectIndex)
      {
        selected = item;
        break;
      }
    }
  }
  if (selected == nullptr && tree_->topLevelItemCount() > 0)
  {
    selected = tree_->topLevelItem(0);
  }
  if (selected != nullptr)
  {
    tree_->setCurrentItem(selected);
  }
  emptyHint_->setVisible(tree_->topLevelItemCount() == 0);
  fillForm();
}

BoxSpec* PerceptionBoxEditor::selectedBox()
{
  QTreeWidgetItem* item = tree_->currentItem();
  if (item == nullptr)
  {
    return nullptr;
  }
  QVector<BoxSpec>* boxes =
      item->data(0, KindRole).toInt() == 0 ? &decelBoxes_ : &stopBoxes_;
  const int index = item->data(0, IndexRole).toInt();
  if (index < 0 || index >= boxes->size())
  {
    return nullptr;
  }
  return &(*boxes)[index];
}

void PerceptionBoxEditor::fillForm()
{
  const BoxSpec* box = selectedBox();
  updating_ = true;
  const bool editable = box != nullptr && !readOnly_;
  idEdit_->setEnabled(editable);
  enabledCheck_->setEnabled(editable);
  xSpin_->setEnabled(editable);
  ySpin_->setEnabled(editable);
  zSpin_->setEnabled(editable);
  lengthSpin_->setEnabled(editable);
  widthSpin_->setEnabled(editable);
  heightSpin_->setEnabled(editable);
  speedSpin_->setEnabled(editable);
  if (box == nullptr)
  {
    idEdit_->clear();
    enabledCheck_->setChecked(false);
    xSpin_->setValue(0.0);
    ySpin_->setValue(0.0);
    zSpin_->setValue(0.0);
    lengthSpin_->setValue(1.0);
    widthSpin_->setValue(1.0);
    heightSpin_->setValue(1.0);
    speedSpin_->setValue(1.0);
    updating_ = false;
    removeButton_->setEnabled(false);
    return;
  }
  idEdit_->setText(box->id);
  enabledCheck_->setChecked(box->enabled);
  xSpin_->setValue(box->centerX);
  ySpin_->setValue(box->centerY);
  zSpin_->setValue(box->centerZ);
  lengthSpin_->setValue(box->length);
  widthSpin_->setValue(box->width);
  heightSpin_->setValue(box->height);
  speedSpin_->setValue(box->recommendedSpeedKmh);
  updating_ = false;
  removeButton_->setEnabled(!readOnly_);
}

void PerceptionBoxEditor::onSelectionChanged()
{
  fillForm();
}

void PerceptionBoxEditor::onFormChanged()
{
  if (updating_ || readOnly_)
  {
    return;
  }
  BoxSpec* box = selectedBox();
  QTreeWidgetItem* item = tree_->currentItem();
  if (box == nullptr || item == nullptr)
  {
    return;
  }
  box->id = idEdit_->text().trimmed();
  box->enabled = enabledCheck_->isChecked();
  box->centerX = xSpin_->value();
  box->centerY = ySpin_->value();
  box->centerZ = zSpin_->value();
  box->length = lengthSpin_->value();
  box->width = widthSpin_->value();
  box->height = heightSpin_->value();
  box->recommendedSpeedKmh = speedSpin_->value();
  item->setText(1, box->id);
  item->setText(2, box->enabled ? QStringLiteral("启用") : QStringLiteral("禁用"));
  emit boxesEdited(decelBoxes_, stopBoxes_);
}

QString PerceptionBoxEditor::uniqueId(const QString& prefix) const
{
  for (int suffix = 1; suffix < 10000; ++suffix)
  {
    const QString candidate = QStringLiteral("%1_%2").arg(prefix).arg(suffix);
    bool exists = false;
    for (const BoxSpec& box : decelBoxes_)
    {
      exists = exists || box.id == candidate;
    }
    for (const BoxSpec& box : stopBoxes_)
    {
      exists = exists || box.id == candidate;
    }
    if (!exists)
    {
      return candidate;
    }
  }
  return prefix + QStringLiteral("_new");
}

void PerceptionBoxEditor::addDecelBox()
{
  if (readOnly_)
  {
    return;
  }
  BoxSpec box;
  box.id = uniqueId(singleKind_ ? QStringLiteral("zone") : QStringLiteral("decel"));
  box.centerZ = 0.75;
  decelBoxes_.append(box);
  rebuildTree(0, decelBoxes_.size() - 1);
  emit boxesEdited(decelBoxes_, stopBoxes_);
}

void PerceptionBoxEditor::addStopBox()
{
  if (readOnly_)
  {
    return;
  }
  BoxSpec box;
  box.id = uniqueId(QStringLiteral("stop"));
  box.centerZ = 0.7;
  box.length = 0.7;
  box.width = 0.8;
  stopBoxes_.append(box);
  rebuildTree(1, stopBoxes_.size() - 1);
  emit boxesEdited(decelBoxes_, stopBoxes_);
}

void PerceptionBoxEditor::removeSelected()
{
  if (readOnly_)
  {
    return;
  }
  QTreeWidgetItem* item = tree_->currentItem();
  if (item == nullptr)
  {
    return;
  }
  const int kind = item->data(0, KindRole).toInt();
  const int index = item->data(0, IndexRole).toInt();
  QVector<BoxSpec>* boxes = kind == 0 ? &decelBoxes_ : &stopBoxes_;
  if (index < 0 || index >= boxes->size())
  {
    return;
  }
  boxes->removeAt(index);
  rebuildTree(kind, qMin(index, boxes->size() - 1));
  emit boxesEdited(decelBoxes_, stopBoxes_);
}

}  // namespace perception
}  // namespace ant_ui
