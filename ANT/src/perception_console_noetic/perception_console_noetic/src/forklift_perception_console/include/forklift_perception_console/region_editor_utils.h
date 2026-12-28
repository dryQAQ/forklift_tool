#pragma once

#include "forklift_perception_console/profile_model.h"

#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QMessageBox>
#include <QSignalBlocker>

namespace forklift_perception_console {

// Refresh a selected box, or clear an absent category. / 显示选中框或清空缺失类别。
inline void updateSafetyBoxEditor(const NamedBox* box, bool editing,
                                 QCheckBox* enabled, QDoubleSpinBox* const* fields) {
  const QSignalBlocker blocker(enabled);
  enabled->setChecked(box && box->enabled);
  enabled->setEnabled(editing && box);
  const BoxConfig values = box ? box->box : BoxConfig{};
  const double numbers[6] = {values.length, values.width, values.height,
                             values.x, values.y, values.z};
  for (int index = 0; index < 6; ++index) {
    const QSignalBlocker spinBlocker(fields[index]);
    fields[index]->setEnabled(box != nullptr);
    fields[index]->setReadOnly(!editing || !box);
    if (box) fields[index]->setValue(numbers[index]);
    else fields[index]->clear();
  }
}

// Ask only during persistence; never change the draft. / 仅保存时确认，不修改草稿。
inline bool confirmMissingSafetyBoxes(const Profile& profile, QWidget* parent) {
  const QStringList warnings = ProfileModel::missingSafetyBoxWarnings(profile);
  if (warnings.isEmpty()) return true;
  QMessageBox dialog(QMessageBox::Warning, QStringLiteral("区域框缺失提示"),
      warnings.join('\n') + QStringLiteral("\n\n是否继续保存？"),
      QMessageBox::Yes | QMessageBox::Cancel, parent);
  dialog.setButtonText(QMessageBox::Yes, QStringLiteral("继续保存"));
  dialog.setDefaultButton(QMessageBox::Cancel);
  return dialog.exec() == QMessageBox::Yes;
}

}  // namespace forklift_perception_console
