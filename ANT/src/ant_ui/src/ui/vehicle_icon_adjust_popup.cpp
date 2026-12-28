#include "ant_ui/ui/vehicle_icon_adjust_popup.h"

#include <QCursor>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPoint>
#include <QPushButton>
#include <QScreen>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cmath>

namespace ant_ui
{
namespace ui
{
namespace
{

bool isDefaultAdjust(const ant_ui::view::VehicleImageAdjust& adjust)
{
  return adjust.rotationDeg == 0.0 && adjust.offsetForwardMeters == 0.0 &&
         adjust.offsetLeftMeters == 0.0;
}

}  // namespace

VehicleIconAdjustPopup::VehicleIconAdjustPopup(QWidget* parent)
  : QFrame(parent, Qt::Popup | Qt::FramelessWindowHint)
{
  setObjectName(QStringLiteral("vehicleIconAdjustPopup"));
  setAttribute(Qt::WA_DeleteOnClose, false);
  setFocusPolicy(Qt::StrongFocus);
  setStyleSheet(QStringLiteral(
      "QFrame#vehicleIconAdjustPopup { background:#2f3336; border:1px solid #626a6f;"
      "  border-radius:6px; }"
      "QFrame#vehicleIconAdjustPopup QLabel { color:#e6edf2; background:transparent; }"
      "QFrame#vehicleIconAdjustPopup QLabel#vehicleIconAdjustHint { color:#9fb0bd;"
      "  font-size:11px; }"
      "QFrame#vehicleIconAdjustPopup QPushButton { color:#f0f4f7; background:#3b4247;"
      "  border:1px solid #5b666d; border-radius:4px; padding:5px 10px; min-width:36px;"
      "  min-height:26px; }"
      "QFrame#vehicleIconAdjustPopup QPushButton:hover { background:#49545b; }"
      "QFrame#vehicleIconAdjustPopup QPushButton:pressed { background:#283035; }"
      "QFrame#vehicleIconAdjustPopup QPushButton:disabled { color:#7c878e;"
      "  background:#34393d; }"));
  buildUi();
  setAdjust(ant_ui::view::VehicleImageAdjust());
}

void VehicleIconAdjustPopup::buildUi()
{
  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(14, 12, 14, 12);
  layout->setSpacing(8);

  auto* title = new QLabel(QStringLiteral("调整车体图标"), this);
  title->setObjectName(QStringLiteral("vehicleIconAdjustTitle"));
  title->setStyleSheet(QStringLiteral("font-weight:600; font-size:14px;"));
  layout->addWidget(title);

  auto* rotationRow = new QHBoxLayout();
  rotationRow->setSpacing(6);
  rotationRow->addWidget(new QLabel(QStringLiteral("旋转"), this));
  QPushButton* left = makeButton(
      QStringLiteral("↺"), QStringLiteral("vehicleIconRotateLeftButton"), this,
      QStringLiteral("逆时针旋转 %1°").arg(ant_ui::view::kVehicleIconRotateStepDegrees));
  QPushButton* right = makeButton(
      QStringLiteral("↻"), QStringLiteral("vehicleIconRotateRightButton"), this,
      QStringLiteral("顺时针旋转 %1°").arg(ant_ui::view::kVehicleIconRotateStepDegrees));
  rotationRow->addWidget(left);
  rotationRow->addWidget(right);
  rotationLabel_ = new QLabel(this);
  rotationLabel_->setObjectName(QStringLiteral("vehicleIconRotationLabel"));
  rotationLabel_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  rotationRow->addWidget(rotationLabel_, 1);
  layout->addLayout(rotationRow);

  auto* grid = new QGridLayout();
  grid->setHorizontalSpacing(6);
  grid->setVerticalSpacing(6);
  QPushButton* forward =
      makeButton(QStringLiteral("↑"), QStringLiteral("vehicleIconMoveForwardButton"), this,
                 QStringLiteral("向前（车头方向）移动 %1 m")
                     .arg(ant_ui::view::kVehicleIconMoveStepMeters));
  QPushButton* backward =
      makeButton(QStringLiteral("↓"), QStringLiteral("vehicleIconMoveBackwardButton"), this,
                 QStringLiteral("向后（车尾方向）移动 %1 m")
                     .arg(ant_ui::view::kVehicleIconMoveStepMeters));
  QPushButton* leftMove =
      makeButton(QStringLiteral("←"), QStringLiteral("vehicleIconMoveLeftButton"), this,
                 QStringLiteral("向左（车体左侧）移动 %1 m")
                     .arg(ant_ui::view::kVehicleIconMoveStepMeters));
  QPushButton* rightMove =
      makeButton(QStringLiteral("→"), QStringLiteral("vehicleIconMoveRightButton"), this,
                 QStringLiteral("向右（车体右侧）移动 %1 m")
                     .arg(ant_ui::view::kVehicleIconMoveStepMeters));
  resetButton_ = makeButton(QStringLiteral("重置"), QStringLiteral("vehicleIconResetButton"),
                            this, QStringLiteral("回到默认锚点并清零旋转和偏移"));
  grid->addWidget(forward, 0, 1);
  grid->addWidget(leftMove, 1, 0);
  grid->addWidget(resetButton_, 1, 1);
  grid->addWidget(rightMove, 1, 2);
  grid->addWidget(backward, 2, 1);
  grid->setColumnStretch(0, 1);
  grid->setColumnStretch(2, 1);
  layout->addLayout(grid);

  auto* hint =
      new QLabel(QStringLiteral("方向以车头为基准 · 仅影响显示，不改变 base_link"), this);
  hint->setObjectName(QStringLiteral("vehicleIconAdjustHint"));
  hint->setWordWrap(true);
  layout->addWidget(hint);

  positionLabel_ = new QLabel(this);
  positionLabel_->setObjectName(QStringLiteral("vehicleIconPositionLabel"));
  layout->addWidget(positionLabel_);

  connect(left, &QPushButton::clicked, this, [this]() {
    emit rotateRequested(-ant_ui::view::kVehicleIconRotateStepDegrees);
  });
  connect(right, &QPushButton::clicked, this, [this]() {
    emit rotateRequested(ant_ui::view::kVehicleIconRotateStepDegrees);
  });
  connect(forward, &QPushButton::clicked, this, [this]() {
    emit moveRequested(ant_ui::view::kVehicleIconMoveStepMeters, 0.0);
  });
  connect(backward, &QPushButton::clicked, this, [this]() {
    emit moveRequested(-ant_ui::view::kVehicleIconMoveStepMeters, 0.0);
  });
  connect(leftMove, &QPushButton::clicked, this, [this]() {
    emit moveRequested(0.0, ant_ui::view::kVehicleIconMoveStepMeters);
  });
  connect(rightMove, &QPushButton::clicked, this, [this]() {
    emit moveRequested(0.0, -ant_ui::view::kVehicleIconMoveStepMeters);
  });
  connect(resetButton_, &QPushButton::clicked, this, &VehicleIconAdjustPopup::resetRequested);
}

QPushButton* VehicleIconAdjustPopup::makeButton(const QString& text, const QString& objectName,
                                                QWidget* parent, const QString& tooltip)
{
  auto* button = new QPushButton(text, parent);
  button->setObjectName(objectName);
  button->setToolTip(tooltip);
  button->setAutoDefault(false);
  return button;
}

void VehicleIconAdjustPopup::setAdjust(const ant_ui::view::VehicleImageAdjust& adjust)
{
  rotationLabel_->setText(QStringLiteral("%1°").arg(adjust.rotationDeg, 0, 'f', 1));
  positionLabel_->setText(QStringLiteral("前向 %1 m · 左向 %2 m")
                              .arg(adjust.offsetForwardMeters, 0, 'f', 2)
                              .arg(adjust.offsetLeftMeters, 0, 'f', 2));
  resetButton_->setEnabled(!isDefaultAdjust(adjust));
}

void VehicleIconAdjustPopup::showAnchoredTo(QWidget* anchor)
{
  adjustSize();
  QPoint topLeft;
  if (anchor != nullptr)
  {
    const QPoint anchorTopLeft = anchor->mapToGlobal(QPoint(0, 0));
    topLeft = QPoint(anchorTopLeft.x(), anchorTopLeft.y() + anchor->height() + 4);
  }
  else
  {
    topLeft = QCursor::pos();
  }

  QScreen* screen = QGuiApplication::screenAt(topLeft);
  if (screen == nullptr)
  {
    screen = QGuiApplication::primaryScreen();
  }
  if (screen != nullptr)
  {
    const QRect available = screen->availableGeometry();
    const QSize own = sizeHint().expandedTo(minimumSizeHint());
    if (topLeft.x() + own.width() > available.right() + 1)
    {
      topLeft.setX(available.right() + 1 - own.width());
    }
    if (topLeft.x() < available.left())
    {
      topLeft.setX(available.left());
    }
    if (topLeft.y() + own.height() > available.bottom() + 1)
    {
      const int above = anchor != nullptr ? anchor->mapToGlobal(QPoint(0, 0)).y() - own.height() - 4
                                          : available.top();
      topLeft.setY(std::max(available.top(), above));
    }
  }
  move(topLeft);
  show();
  raise();
  activateWindow();
}

void VehicleIconAdjustPopup::keyPressEvent(QKeyEvent* event)
{
  if (event->key() == Qt::Key_Escape)
  {
    hide();
    event->accept();
    return;
  }
  QFrame::keyPressEvent(event);
}

}  // namespace ui
}  // namespace ant_ui
