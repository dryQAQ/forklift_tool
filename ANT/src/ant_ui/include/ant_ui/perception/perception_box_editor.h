/**
 * @file perception_box_editor.h
 * @brief 区域/路线共用的减速框、停车框编辑器。
 */
#ifndef ANT_UI_PERCEPTION_PERCEPTION_BOX_EDITOR_H
#define ANT_UI_PERCEPTION_PERCEPTION_BOX_EDITOR_H

#include "ant_ui/perception/perception_types.h"

#include <QWidget>
#include <QVector>

class QCheckBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTreeWidget;

namespace ant_ui
{
namespace perception
{

class PerceptionBoxEditor final : public QWidget
{
  Q_OBJECT

public:
  explicit PerceptionBoxEditor(QWidget* parent = nullptr);

  void setBoxes(const QVector<BoxSpec>& decelBoxes, const QVector<BoxSpec>& stopBoxes);
  QVector<BoxSpec> decelBoxes() const { return decelBoxes_; }
  QVector<BoxSpec> stopBoxes() const { return stopBoxes_; }
  void setReadOnly(bool readOnly);
  bool isReadOnly() const { return readOnly_; }
  /** @brief 路线区只有一组框：隐藏“停车框”入口，类型列统一显示为“区域”。 */
  void setSingleKind(bool singleKind);

signals:
  void boxesEdited(const QVector<BoxSpec>& decelBoxes, const QVector<BoxSpec>& stopBoxes);

private slots:
  void onSelectionChanged();
  void onFormChanged();
  void addDecelBox();
  void addStopBox();
  void removeSelected();

private:
  void rebuildTree(int selectKind = -1, int selectIndex = -1);
  void fillForm();
  void setFormEnabled(bool enabled);
  BoxSpec* selectedBox();
  QString uniqueId(const QString& prefix) const;

  QVector<BoxSpec> decelBoxes_;
  QVector<BoxSpec> stopBoxes_;
  bool readOnly_{true};
  bool singleKind_{false};
  bool updating_{false};
  QTreeWidget* tree_{nullptr};
  QLineEdit* idEdit_{nullptr};
  QCheckBox* enabledCheck_{nullptr};
  QDoubleSpinBox* xSpin_{nullptr};
  QDoubleSpinBox* ySpin_{nullptr};
  QDoubleSpinBox* zSpin_{nullptr};
  QDoubleSpinBox* lengthSpin_{nullptr};
  QDoubleSpinBox* widthSpin_{nullptr};
  QDoubleSpinBox* heightSpin_{nullptr};
  QDoubleSpinBox* speedSpin_{nullptr};
  QPushButton* addDecelButton_{nullptr};
  QPushButton* addStopButton_{nullptr};
  QPushButton* removeButton_{nullptr};
  QLabel* emptyHint_{nullptr};
};

}  // namespace perception
}  // namespace ant_ui

#endif  // ANT_UI_PERCEPTION_PERCEPTION_BOX_EDITOR_H
