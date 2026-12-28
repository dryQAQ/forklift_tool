#include "forklift_nav_deploy/ui/dialogs/signal_config_dialog.h"
#include "forklift_nav_deploy/ui/dialogs/signal_audio_web_dialog.h"
#include "forklift_nav_deploy/ui/dialog_presenter.h"
#include "forklift_nav_deploy/ui/signal_deployment_check.h"

#include <QCheckBox>
#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QFileInfo>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPalette>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStyle>
#include <QStyleOptionButton>
#include <QTableWidget>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <functional>
#include <limits>

namespace forklift_nav {
namespace {

class SignalComboBox : public QComboBox {
public:
  explicit SignalComboBox(QWidget* parent = nullptr) : QComboBox(parent) {
    setFocusPolicy(Qt::StrongFocus);
  }

protected:
  void wheelEvent(QWheelEvent* event) override {
    event->ignore();
  }
};

template <class Base>
class SignalNumberBox : public Base {
public:
  explicit SignalNumberBox(QWidget* parent = nullptr) : Base(parent) {
    this->setFocusPolicy(Qt::StrongFocus);
  }
protected:
  void wheelEvent(QWheelEvent* event) override { event->ignore(); }
};

class SignalOutputsTable : public QTableWidget {
public:
  using QTableWidget::QTableWidget;
  std::function<void()> rowsReordered;

  void setPriorityDragEnabled(bool enabled) {
    priorityDragEnabled_ = enabled;
    setProperty("priorityDragEnabled", enabled);
    setDragEnabled(false);
    setAcceptDrops(false);
    setDropIndicatorShown(false);
    setDragDropMode(QAbstractItemView::NoDragDrop);
    viewport()->setCursor(Qt::ArrowCursor);
    if (!enabled) hideInsertionIndicator();
  }

protected:
  void mousePressEvent(QMouseEvent* event) override {
    pressRow_ = -1;
    dragging_ = false;
    hideInsertionIndicator();
    if (priorityDragEnabled_ && event->button() == Qt::LeftButton) {
      const QModelIndex index = indexAt(event->pos());
      if (index.isValid() && index.column() < 3) {
        pressRow_ = index.row();
        pressPosition_ = event->pos();
      }
    }
    QTableWidget::mousePressEvent(event);
  }

  void mouseMoveEvent(QMouseEvent* event) override {
    if (priorityDragEnabled_ && pressRow_ >= 0 &&
        (event->buttons() & Qt::LeftButton)) {
      if (!dragging_ && (event->pos() - pressPosition_).manhattanLength() >=
                           QApplication::startDragDistance()) {
        dragging_ = true;
        viewport()->setCursor(Qt::ClosedHandCursor);
      }
      if (dragging_) {
        dragInsertRow_ = insertionRowAt(event->pos());
        showInsertionIndicator(dragInsertRow_);
        event->accept();
        return;
      }
    }
    QTableWidget::mouseMoveEvent(event);
  }

  void mouseReleaseEvent(QMouseEvent* event) override {
    if (dragging_ && event->button() == Qt::LeftButton) {
      const int source = pressRow_;
      const int insertion = insertionRowAt(event->pos());
      int target = insertion;
      if (source < insertion) --target;
      {
        const QSignalBlocker blocker(this);
        if (source >= 0 && source < rowCount() && target != source) {
          const int step = source < target ? 1 : -1;
          for (int row = source; row != target; row += step) swapRows(row, row + step);
          selectRow(target);
        }
      }
      viewport()->setCursor(Qt::ArrowCursor);
      hideInsertionIndicator();
      pressRow_ = -1;
      dragging_ = false;
      dragInsertRow_ = -1;
      if (rowsReordered) rowsReordered();
      event->accept();
      return;
    }
    pressRow_ = -1;
    hideInsertionIndicator();
    QTableWidget::mouseReleaseEvent(event);
  }

private:
  int insertionRowAt(const QPoint& position) const {
    const int row = indexAt(position).row();
    if (row < 0) return position.y() < 0 ? 0 : rowCount();
    const QRect rowRect = visualRect(model()->index(row, 0));
    return position.y() < rowRect.center().y() ? row : row + 1;
  }

  void showInsertionIndicator(int row) {
    if (!insertionIndicator_) {
      insertionIndicator_ = new QFrame(viewport());
      insertionIndicator_->setObjectName(QStringLiteral("priorityDropIndicator"));
      insertionIndicator_->setAttribute(Qt::WA_TransparentForMouseEvents);
      insertionIndicator_->setStyleSheet(QStringLiteral(
          "QFrame#priorityDropIndicator { background: #4a90d9; border: 1px solid white; }"));
    }
    const int y = row >= rowCount() ? viewport()->height() - 2
                                    : visualRect(model()->index(row, 0)).top() - 1;
    insertionIndicator_->setGeometry(1, qBound(0, y, std::max(0, viewport()->height() - 3)),
                                     std::max(1, viewport()->width() - 2), 3);
    insertionIndicator_->show();
    insertionIndicator_->raise();
  }

  void hideInsertionIndicator() {
    if (insertionIndicator_) insertionIndicator_->hide();
  }

  void swapRows(int first, int second) {
    for (int column = 0; column < columnCount(); ++column) {
      QTableWidgetItem* firstItem = takeItem(first, column);
      QTableWidgetItem* secondItem = takeItem(second, column);
      setItem(first, column, secondItem);
      setItem(second, column, firstItem);
    }
  }

  bool priorityDragEnabled_ = false;
  bool dragging_ = false;
  int pressRow_ = -1;
  QPoint pressPosition_;
  int dragInsertRow_ = -1;
  QFrame* insertionIndicator_ = nullptr;
};

class SignalCheckBox : public QCheckBox {
public:
  using QCheckBox::QCheckBox;

protected:
  void paintEvent(QPaintEvent* event) override {
    QCheckBox::paintEvent(event);
    QStyleOptionButton option;
    initStyleOption(&option);
    const QRectF indicator = style()->subElementRect(QStyle::SE_CheckBoxIndicator, &option, this);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(Qt::white, 1.5));
    painter.setBrush(QColor(isEnabled() && underMouse() ? "#505050" : "#383838"));
    painter.drawRoundedRect(indicator.adjusted(1, 1, -1, -1), 2, 2);
    if (checkState() == Qt::PartiallyChecked) {
      painter.drawLine(QPointF(indicator.left() + 4, indicator.center().y()),
                       QPointF(indicator.right() - 4, indicator.center().y()));
    } else if (isChecked()) {
      painter.setPen(QPen(Qt::white, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      QPolygonF tick;
      tick << QPointF(indicator.left() + indicator.width() * 0.25, indicator.top() + indicator.height() * 0.5)
           << QPointF(indicator.left() + indicator.width() * 0.43, indicator.top() + indicator.height() * 0.7)
           << QPointF(indicator.left() + indicator.width() * 0.76, indicator.top() + indicator.height() * 0.3);
      painter.drawPolyline(tick);
    }
  }
};

QString text(const YAML::Node& node) { return QString::fromStdString(node.as<std::string>()); }

QTableWidgetItem* item(const QString& value, bool editable = false) {
  auto* result = new QTableWidgetItem(value);
  result->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | (editable ? Qt::ItemIsEditable : Qt::NoItemFlags));
  result->setToolTip(value);
  return result;
}

QComboBox* choices(const YAML::Node& dictionary, int value, QWidget* parent,
                   const std::function<void(QComboBox*, int)>& changed,
                   bool defaults = false, bool manual = false) {
  auto* combo = new SignalComboBox(parent);
  combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  combo->setMinimumContentsLength(8);
  QList<int> ids;
  for (const auto& entry : dictionary) ids.append(entry.first.as<int>());
  std::sort(ids.begin(), ids.end());
  for (int id : ids) {
    if (defaults && (id == 253 || (id == 0 && !manual))) continue;
    combo->addItem(QStringLiteral("%1 · %2").arg(id).arg(text(dictionary[id])), id);
    combo->setItemData(combo->count() - 1, combo->itemText(combo->count() - 1), Qt::ToolTipRole);
  }
  combo->setCurrentIndex(combo->findData(value));
  combo->setToolTip(combo->currentText());
  QObject::connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), combo, [combo, changed](int) {
    combo->setToolTip(combo->currentText());
    changed(combo, combo->currentData().toInt());
  });
  return combo;
}

QComboBox* modes(const YAML::Node& node, QWidget* parent, const std::function<void(const QString&)>& changed) {
  auto* combo = new SignalComboBox(parent);
  combo->addItem(QStringLiteral("手动模式"), "MANUAL_ONLY");
  combo->addItem(QStringLiteral("自动无任务"), "AUTO_NO_TASK");
  combo->addItem(QStringLiteral("自动有任务"), "AUTO_WITH_TASK");
  combo->addItem(QStringLiteral("手动和自动"), "ANY");
  const int index = combo->findData(text(node));
  combo->setCurrentIndex(index >= 0 ? index : 0);
  QObject::connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), combo, [combo, changed](int) {
    changed(combo->currentData().toString());
  });
  return combo;
}

QDoubleSpinBox* number(double value, double minimum, double maximum, int decimals, QWidget* parent,
                       const std::function<void(double)>& changed) {
  auto* spin = new SignalNumberBox<QDoubleSpinBox>(parent);
  spin->setDecimals(decimals);
  spin->setRange(minimum, maximum);
  spin->setValue(value);
  spin->setKeyboardTracking(false);
  QObject::connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), spin, changed);
  return spin;
}

QWidget* formPage(QTabWidget* tabs, const QString& title, QFormLayout** form) {
  auto* scroll = new QScrollArea(tabs);
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  auto* contents = new QWidget(scroll);
  *form = new QFormLayout(contents);
  (*form)->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
  (*form)->setContentsMargins(16, 16, 16, 16);
  scroll->setWidget(contents);
  tabs->addTab(scroll, title);
  return contents;
}

}  // namespace

SignalConfigDialog::SignalConfigDialog(const QString& signalPath, const QString& constraintsPath,
                                       QWidget* parent, const SignalConfigFileAccess& access)
    : QDialog(parent), signalPathEdit_(new QLineEdit(signalPath, this)),
      constraintsPathEdit_(new QLineEdit(constraintsPath, this)), search_(new QLineEdit(this)),
      editing_(new SignalCheckBox(QStringLiteral("编辑"), this)), tabs_(new QTabWidget(this)),
      status_(new QLabel(this)), open_(new QPushButton(QStringLiteral("打开配置"), this)),
      save_(new QPushButton(QStringLiteral("保存"), this)),
      up_(new QPushButton(this)), down_(new QPushButton(this)),
      import_(new QPushButton(QStringLiteral("导入"), this)), export_(new QPushButton(QStringLiteral("导出"), this)),
      reset_(new QPushButton(QStringLiteral("还原"), this)),
      deploymentButton_(new QPushButton(QStringLiteral("部署校验"), this)),
      deployment_(new SignalDeploymentCheck(this)) {
  remote_ = access.valid();
  document_.setFileAccess(access);
  setWindowTitle(remote_ ? QStringLiteral("声光配置（车体）") : QStringLiteral("声光配置"));
  resize(1140, 760);
  setMinimumSize(640, 420);
  setObjectName(QStringLiteral("signalConfigDialog"));
  QPalette colors = palette();
  colors.setColor(QPalette::Window, QColor("#303030"));
  colors.setColor(QPalette::WindowText, Qt::white);
  colors.setColor(QPalette::Base, QColor("#383838"));
  colors.setColor(QPalette::AlternateBase, QColor("#343434"));
  colors.setColor(QPalette::Text, Qt::white);
  colors.setColor(QPalette::Button, QColor("#303030"));
  colors.setColor(QPalette::ButtonText, Qt::white);
  colors.setColor(QPalette::Highlight, QColor("#4a90d9"));
  colors.setColor(QPalette::HighlightedText, Qt::white);
  colors.setColor(QPalette::ToolTipBase, QColor("#404040"));
  colors.setColor(QPalette::ToolTipText, Qt::white);
  for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
    colors.setColor(QPalette::Disabled, role, QColor("#cccccc"));
  setPalette(colors);
  setStyleSheet(QStringLiteral(
      "QDialog { background: #303030; color: white; }"
      "QWidget { background: #303030; color: white; }"
      "QLabel, QCheckBox { background: transparent; }"
      "QCheckBox { spacing: 6px; }"
      "QCheckBox::indicator { width: 16px; height: 16px; }"
      "QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox {"
      "  background: #383838; color: white; border: 1px solid #666666;"
      "  border-radius: 3px; padding: 3px; min-height: 22px; selection-background-color: #4a90d9;"
      "  selection-color: white; }"
      "QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus { border-color: #4a90d9; }"
      "QLineEdit:read-only { color: #e0e0e0; }"
      "QComboBox:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled {"
      "  background: #343434; color: #cccccc; border-color: #555555; }"
      "QComboBox QAbstractItemView { background: #383838; color: white;"
      "  border: 1px solid #666666; selection-background-color: #4a90d9; selection-color: white; }"
      "QPushButton, QToolButton { background: #303030; color: white; border: 1px solid #707070;"
      "  border-radius: 3px; padding: 5px 10px; min-height: 22px; }"
      "QPushButton#signalPriorityUp, QPushButton#signalPriorityDown { padding: 0; min-height: 0; }"
      "QPushButton:hover, QToolButton:hover { background: #404040; }"
      "QPushButton:pressed, QToolButton:pressed { background: #202020; }"
      "QPushButton:disabled, QToolButton:disabled { color: #888888; border-color: #555555; }"
      "QTableWidget { background: #383838; alternate-background-color: #343434; color: white;"
      "  border: 1px solid #666666; gridline-color: #555555;"
      "  selection-background-color: #4a90d9; selection-color: white; }"
      "QHeaderView { background: #404040; }"
      "QHeaderView::section { background: #404040; color: white; padding: 5px;"
      "  border: none; border-right: 1px solid #555555; border-bottom: 1px solid #666666; }"
      "QTableCornerButton::section { background: #404040; border: 1px solid #666666; }"
      "QTabWidget::pane { background: #303030; border: 1px solid #666666; }"
      "QTabBar::tab { background: #383838; color: #e0e0e0; padding: 6px 10px;"
      "  border: 1px solid #555555; }"
      "QTabBar::tab:selected { background: #505050; color: white; border-bottom-color: #4a90d9; }"
      "QTabBar::tab:hover:!selected { background: #404040; }"
      "QScrollArea { background: #303030; border: none; }"
      "QScrollBar:vertical { background: #303030; width: 14px; margin: 0; }"
      "QScrollBar:horizontal { background: #303030; height: 14px; margin: 0; }"
      "QScrollBar::handle { background: #666666; border-radius: 3px; }"
      "QScrollBar::handle:vertical { min-height: 24px; }"
      "QScrollBar::handle:horizontal { min-width: 24px; }"
      "QScrollBar::handle:hover { background: #808080; }"
      "QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }"
      "QScrollBar::add-page, QScrollBar::sub-page { background: #303030; }"
      "QToolTip { background: #404040; color: white; border: 1px solid #707070; padding: 4px; }"));
  search_->setObjectName(QStringLiteral("signalSearch"));
  search_->setPlaceholderText(QStringLiteral("状态码 / 状态描述"));
  editing_->setObjectName(QStringLiteral("signalEditing"));
  status_->setWordWrap(true);
  status_->setTextFormat(Qt::PlainText);
  signalPathEdit_->setReadOnly(true);
  constraintsPathEdit_->setReadOnly(true);
  auto* files = new QFormLayout();
  files->addRow(QStringLiteral("声光输出"), signalPathEdit_);
  files->addRow(QStringLiteral("业务约束"), constraintsPathEdit_);
  if (remote_) {
    // 车体模式：路径由网关提供，不能在本机重新选择；「打开配置」改为重新读取。
    open_->setText(QStringLiteral("重新读取"));
    open_->setToolTip(QStringLiteral("从车体重新读取两份配置"));
    open_->setIcon(style()->standardIcon(QStyle::SP_BrowserReload));
    import_->hide();
    import_->setToolTip(QString());
    deploymentButton_->setToolTip(QStringLiteral("车体模式下部署校验不可用（需在车体本机运行）"));
  } else {
    open_->setIcon(style()->standardIcon(QStyle::SP_DialogOpenButton));
  }
  save_->setIcon(style()->standardIcon(QStyle::SP_DialogSaveButton));
  up_->setIcon(style()->standardIcon(QStyle::SP_ArrowUp));
  down_->setIcon(style()->standardIcon(QStyle::SP_ArrowDown));
  up_->setToolTip(QStringLiteral("提高优先级"));
  down_->setToolTip(QStringLiteral("降低优先级"));
  up_->setObjectName(QStringLiteral("signalPriorityUp"));
  down_->setObjectName(QStringLiteral("signalPriorityDown"));
  up_->setFixedSize(30, 30);
  down_->setFixedSize(30, 30);
  auto* toolbar = new QHBoxLayout();
  toolbar->addWidget(open_);
  toolbar->addWidget(editing_);
  toolbar->addWidget(search_, 1);
  toolbar->addWidget(up_);
  toolbar->addWidget(down_);
  toolbar->addWidget(reset_);
  toolbar->addWidget(import_);
  toolbar->addWidget(export_);
  auto* close = new QPushButton(QStringLiteral("关闭"), this);
  auto* bottom = new QHBoxLayout();
  bottom->addWidget(status_, 1);
  deploymentButton_->setObjectName(QStringLiteral("signalDeploymentCheck"));
  deploymentButton_->setIcon(style()->standardIcon(QStyle::SP_DialogApplyButton));
  bottom->addWidget(deploymentButton_);
  bottom->addWidget(save_);
  bottom->addWidget(close);
  auto* layout = new QVBoxLayout(this);
  layout->addLayout(files);
  layout->addLayout(toolbar);
  layout->addWidget(tabs_, 1);
  layout->addLayout(bottom);
  connect(open_, &QPushButton::clicked, this, [this]() { openFiles(false); });
  connect(import_, &QPushButton::clicked, this, [this]() { openFiles(true); });
  connect(export_, &QPushButton::clicked, this, [this]() {
    // 车体模式下配置路径是车体路径，不能拿它当本机初始目录。
    const QString initial = remote_ ? QString() : QFileInfo(document_.signalPath()).absolutePath();
    const QString directory = DialogPresenter::existingDirectory(this, QStringLiteral("导出声光配置"),
        initial);
    if (directory.isEmpty()) return;
    QString error;
    const bool exported = document_.exportFiles(directory, &error, [this]() {
      return QMessageBox::question(this, QStringLiteral("导出"), QStringLiteral("覆盖目录中的配置文件？"),
          QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes;
    });
    if (!exported && !error.isEmpty()) QMessageBox::warning(this, QStringLiteral("导出失败"), error);
    else if (exported) status_->setText(QStringLiteral("已导出：%1").arg(directory));
  });
  connect(reset_, &QPushButton::clicked, this, [this]() {
    if (!confirmDiscard()) return;
    document_.reset();
    rebuild();
  });
  connect(editing_, &QCheckBox::toggled, this, [this]() {
    updateEditingState();
    refreshStatus();
  });
  connect(search_, &QLineEdit::textChanged, this, [this]() {
    filterRows();
    updateEditingState();
    refreshStatus();
  });
  connect(tabs_, &QTabWidget::currentChanged, this, [this]() { if (!rebuilding_) refreshStatus(); });
  connect(up_, &QPushButton::clicked, this, [this]() { moveSelected(-1); });
  connect(down_, &QPushButton::clicked, this, [this]() { moveSelected(1); });
  connect(save_, &QPushButton::clicked, this, [this]() { save(); });
  connect(close, &QPushButton::clicked, this, &SignalConfigDialog::reject);
  connect(deploymentButton_, &QPushButton::clicked, this, [this]() {
    QString error;
    if (!deployment_->start(document_, &error)) status_->setText(error);
    else {
      deploymentButton_->setEnabled(false);
      status_->setText(QStringLiteral("正在校验目标运行版本"));
    }
  });
  connect(deployment_, &SignalDeploymentCheck::completed, this, [this](bool, const QString&) { refreshStatus(); });
  connect(deployment_, &SignalDeploymentCheck::resultInvalidated, this, &SignalConfigDialog::refreshStatus);
  QString error;
  if (!document_.load(signalPath, constraintsPath, &error)) {
    rebuild();
    status_->setText(error);
  } else rebuild();
}

QTableWidget* SignalConfigDialog::createTable(const QStringList& headers, const QString& objectName) {
  QTableWidget* table = objectName == QStringLiteral("signalOutputsTable")
      ? static_cast<QTableWidget*>(new SignalOutputsTable(tabs_))
      : new QTableWidget(tabs_);
  table->setObjectName(objectName);
  table->setColumnCount(headers.size());
  table->setHorizontalHeaderLabels(headers);
  table->setSelectionBehavior(QAbstractItemView::SelectRows);
  table->setSelectionMode(QAbstractItemView::SingleSelection);
  table->setAlternatingRowColors(true);
  table->verticalHeader()->setVisible(false);
  table->verticalHeader()->setDefaultSectionSize(34);
  table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
  table->horizontalHeader()->setMinimumSectionSize(70);
  table->setEditTriggers(editing_->isChecked() ? QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed
                                              : QAbstractItemView::NoEditTriggers);
  return table;
}

void SignalConfigDialog::rebuild() {
  rebuilding_ = true;
  const int currentTab = tabs_->currentIndex();
  while (tabs_->count()) {
    QWidget* page = tabs_->widget(0);
    tabs_->removeTab(0);
    // An editor signal can request a rebuild, so its sender must outlive the callback.
    page->deleteLater();
  }
  outputs_ = states_ = sounds_ = nullptr;
  if (document_.isLoaded()) {
    signalPathEdit_->setText(document_.signalPath());
    constraintsPathEdit_->setText(document_.constraintsPath());
    buildOutputs();
    buildStates();
    buildSignalSettings();
    buildBusinessSettings();
    buildDictionaries();
    tabs_->setCurrentIndex(std::max(0, currentTab));
  }
  rebuilding_ = false;
  filterRows();
  updateEditingState();
  refreshStatus();
}

void SignalConfigDialog::buildOutputs() {
  outputs_ = createTable({QStringLiteral("状态码"), QStringLiteral("状态描述"), QStringLiteral("优先级"),
      QStringLiteral("灯光模式"), QStringLiteral("音频编号")}, "signalOutputsTable");
  tabs_->addTab(outputs_, QStringLiteral("声光输出"));
  const QStringList codes = document_.orderedCodes();
  outputs_->setRowCount(codes.size());
  for (int row = 0; row < codes.size(); ++row) {
    const QString code = codes[row];
    const auto output = document_.signal()["outputs"][code.toStdString()];
    outputs_->setItem(row, 0, item(code));
    outputs_->setItem(row, 1, item(text(output["description"]), true));
    outputs_->setItem(row, 2, item(QString::number(output["rank"].as<int>())));
    for (int column = 3; column <= 4; ++column) {
      const QString field = column == 3 ? "light_mode" : "horn_sound";
      auto* combo = choices(document_.signal()[column == 3 ? "light_modes" : "horn_sounds"],
          output[field.toStdString()].as<int>(), outputs_, [this, field](QComboBox* combo, int value) {
            const QString code = combo->property("signalCode").toString();
            document_.setSignalValue({"outputs", code, field}, YAML::Node(value));
            refreshStatus();
          });
      combo->setProperty("signalCode", code);
      combo->setEnabled(editing_->isChecked());
      outputs_->setCellWidget(row, column, combo);
    }
  }
  outputs_->setColumnWidth(0, 110);
  outputs_->setColumnWidth(1, 300);
  outputs_->setColumnWidth(2, 80);
  outputs_->setColumnWidth(3, 220);
  outputs_->setColumnWidth(4, 260);
  outputs_->setToolTip(QStringLiteral("开启编辑后，可拖拽行调整优先级"));
  if (auto* draggable = dynamic_cast<SignalOutputsTable*>(outputs_)) {
    draggable->setPriorityDragEnabled(editing_->isChecked());
    draggable->rowsReordered = [this]() { syncPriorityOrder(); };
  }
  connect(outputs_, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* changed) {
    if (changed->column() != 1) return;
    const QString code = outputs_->item(changed->row(), 0)->text();
    document_.setSignalValue({"outputs", code, "description"}, YAML::Node(changed->text().toStdString()));
    changed->setToolTip(changed->text());
    filterRows();
    refreshStatus();
  });
  connect(outputs_, &QTableWidget::itemSelectionChanged, this, &SignalConfigDialog::refreshStatus);
}

void SignalConfigDialog::buildStates() {
  states_ = createTable({QStringLiteral("状态码"), QStringLiteral("状态描述"), QStringLiteral("使能"),
      QStringLiteral("驾驶模式"), QStringLiteral("确认样本数"), QStringLiteral("窗口大小"),
      QStringLiteral("解除阈值"), QStringLiteral("最短保持 / ms")}, "signalStatesTable");
  tabs_->addTab(states_, QStringLiteral("业务状态"));
  const QStringList codes = document_.orderedCodes();
  states_->setRowCount(codes.size());
  const QStringList fields{"required_consecutive_samples", "sample_window_size", "sample_window_clear_threshold", "min_active_ms"};
  for (int row = 0; row < codes.size(); ++row) {
    const QString code = codes[row];
    const auto constraint = document_.constraints()["states"][code.toStdString()];
    states_->setItem(row, 0, item(code));
    states_->setItem(row, 1, item(text(document_.signal()["outputs"][code.toStdString()]["description"])));
    auto* enabled = new SignalCheckBox(states_);
    enabled->setChecked(constraint["enabled"].as<bool>(true));
    enabled->setEnabled(editing_->isChecked());
    states_->setCellWidget(row, 2, enabled);
    connect(enabled, &QCheckBox::toggled, this, [this, code](bool value) {
      document_.setConstraintValue({"states", code, "enabled"}, YAML::Node(value));
      refreshStatus();
    });
    auto* mode = modes(constraint["mode_filter"], states_, [this, code](const QString& value) {
      document_.setConstraintValue({"states", code, "mode_filter"}, YAML::Node(value.toStdString()));
      refreshStatus();
    });
    mode->setEnabled(editing_->isChecked());
    states_->setCellWidget(row, 3, mode);
    for (int column = 4; column < 8; ++column) {
      const QString field = fields[column - 4];
      auto* spin = number(constraint[field.toStdString()].as<double>(0), column == 4 ? 1 : 0,
          std::numeric_limits<uint32_t>::max(), 0, states_, [this, code, field](double value) {
            document_.setConstraintValue({"states", code, field}, YAML::Node(static_cast<uint32_t>(value)));
            refreshStatus();
          });
      spin->setEnabled(editing_->isChecked());
      states_->setCellWidget(row, column, spin);
    }
  }
  states_->setColumnWidth(0, 110);
  states_->setColumnWidth(1, 260);
  states_->setColumnWidth(2, 70);
  states_->setColumnWidth(3, 140);
  for (int column = 4; column < 8; ++column) states_->setColumnWidth(column, 130);
}

void SignalConfigDialog::buildSignalSettings() {
  QFormLayout* form;
  QWidget* page = formPage(tabs_, QStringLiteral("默认输出与硬件"), &form);
  auto addChoice = [this, form, page](const QString& label, const QStringList& keys, const char* dictionary,
                                     bool defaults = false, bool manual = false) {
    YAML::Node node = document_.signal();
    for (const auto& key : keys) node.reset(node[key.toStdString()]);
    auto* combo = choices(document_.signal()[dictionary], node.as<int>(), page, [this, keys](QComboBox*, int value) {
      document_.setSignalValue(keys, YAML::Node(value));
      refreshStatus();
    }, defaults, manual);
    combo->setEnabled(editing_->isChecked());
    form->addRow(label, combo);
    return combo;
  };
  auto addNumber = [this, form, page](const QString& label, const QStringList& keys, int minimum, int maximum) {
    YAML::Node node = document_.signal();
    for (const auto& key : keys) node.reset(node[key.toStdString()]);
    auto* spin = number(node.as<double>(), minimum, maximum, 0, page, [this, keys](double value) {
      document_.setSignalValue(keys, YAML::Node(static_cast<int>(value)));
      refreshStatus();
    });
    spin->setEnabled(editing_->isChecked());
    form->addRow(label, spin);
  };
  auto* lightModel = new SignalComboBox(page);
  lightModel->setObjectName(QStringLiteral("signalLightModel"));
  lightModel->addItem(QStringLiteral("灯条（0–16）"), QStringLiteral("light_strip"));
  lightModel->addItem(QStringLiteral("瑞博特（1–6）"), QStringLiteral("ruibote"));
  const YAML::Node lightNode = document_.signal()["hardware"]["light"];
  const QString currentModel = QString::fromStdString(lightNode["model"].as<std::string>());
  lightModel->setCurrentIndex(std::max(0, lightModel->findData(currentModel)));
  lightModel->setEnabled(editing_->isChecked());
  connect(lightModel, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, lightModel](int) {
    document_.setSignalValue({"hardware", "light", "model"},
                             YAML::Node(lightModel->currentData().toString().toStdString()));
    QTimer::singleShot(0, this, [this]() { rebuild(); });
    refreshStatus();
  });
  lightModel->setToolTip(QStringLiteral(
      "灯条使用 0–16 号灯光模式；瑞博特只使用 1–6 号模式。\n"
      "切换型号后需把 light_modes、默认灯光和各状态灯光改到该型号范围内才能保存。"));
  form->addRow(QStringLiteral("灯光型号"), lightModel);
  auto* idleLight = addChoice(QStringLiteral("无激活状态默认灯光"), {"idle", "light_mode"}, "light_modes");
  form->labelForField(idleLight)->setToolTip(QStringLiteral(
      "没有激活状态时使用；有激活状态时使用其中优先级最高的灯光配置。\n"
      "启动时尚未收到状态快照，或快照超时清空缓存后，也会使用此默认灯光。\n"
      "默认灯光亮起不代表车辆故障已恢复。"));
  addChoice(QStringLiteral("手动默认音频"), {"audio", "default_horn_sound", "manual"}, "horn_sounds", true, true);
  addChoice(QStringLiteral("自动默认音频"), {"audio", "default_horn_sound", "auto"}, "horn_sounds", true);
  addNumber(QStringLiteral("启动音量 / %"), {"hardware", "horn", "startup_volume_percent"}, 0, 100);
  addNumber(QStringLiteral("命令重发周期 / ms"), {"transport", "command_repeat_period_ms"}, 100, 1000);
  addNumber(QStringLiteral("快照超时 / ms"), {"transport", "snapshot_stale_timeout_ms"}, 1000, 60000);
  const auto hardware = document_.signal()["hardware"];
  for (const QString device : {QString("light"), QString("horn")}) {
    const YAML::Node settings = hardware[device.toStdString()] ? hardware[device.toStdString()]
                                                              : YAML::Node(YAML::NodeType::Map);
    auto* enabled = new SignalCheckBox(page);
    enabled->setChecked(settings["enabled"].as<bool>(device == "horn"));
    enabled->setEnabled(editing_->isChecked());
    connect(enabled, &QCheckBox::toggled, this, [this, device](bool value) {
      document_.setSignalValue({"hardware", device, "enabled"}, YAML::Node(value));
      refreshStatus();
    });
    form->addRow(device == "light" ? QStringLiteral("灯光硬件使能") : QStringLiteral("喇叭硬件使能"), enabled);
  }
  const YAML::Node light = hardware["light"] ? hardware["light"] : YAML::Node(YAML::NodeType::Map);
  auto* port = new QLineEdit(QString::fromStdString(light["serial_port"].as<std::string>("")), page);
  port->setProperty("signalEditor", true);
  port->setReadOnly(!editing_->isChecked());
  connect(port, &QLineEdit::textChanged, this, [this](const QString& value) {
    document_.setSignalValue({"hardware", "light", "serial_port"}, YAML::Node(value.toStdString()));
    refreshStatus();
  });
  form->addRow(QStringLiteral("灯光串口"), port);
  auto* baud = new SignalComboBox(page);
  baud->addItem("57600", 57600);
  baud->addItem("115200", 115200);
  baud->setCurrentIndex(baud->findData(light["baud_rate"].as<int>(115200)));
  baud->setEnabled(editing_->isChecked());
  connect(baud, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, baud](int) {
    document_.setSignalValue({"hardware", "light", "baud_rate"}, YAML::Node(baud->currentData().toInt()));
    refreshStatus();
  });
  form->addRow(QStringLiteral("串口波特率"), baud);
  auto* address = number(light["device_address"].as<double>(0), 0, 255, 0, page, [this](double value) {
    document_.setSignalValue({"hardware", "light", "device_address"}, YAML::Node(static_cast<int>(value)));
    refreshStatus();
  });
  address->setEnabled(editing_->isChecked());
  form->addRow(QStringLiteral("RS485 设备地址"), address);
}

void SignalConfigDialog::buildBusinessSettings() {
  QFormLayout* form;
  QWidget* page = formPage(tabs_, QStringLiteral("全局约束"), &form);
  const QHash<QString, QString> labels{
    {"evaluation_period_ms", QStringLiteral("规则检查周期 / ms")},
    {"active_snapshot_period_ms", QStringLiteral("快照发布周期 / ms")},
    {"complete_status_stale_timeout_ms", QStringLiteral("完整车况超时 / ms")},
    {"lqr_state_stale_timeout_ms", QStringLiteral("轨迹控制状态超时 / ms")},
    {"execution_status_stale_timeout_ms", QStringLiteral("执行状态超时 / ms")},
    {"safety_input_stale_timeout_ms", QStringLiteral("安全输入超时 / ms")},
    {"safety_input_startup_grace_ms", QStringLiteral("安全输入启动宽限 / ms")},
    {"can_info_stale_timeout_ms", QStringLiteral("CAN 车况超时 / ms")},
    {"stationary_speed_kmh", QStringLiteral("静止速度阈值 / km/h")},
    {"moving_speed_kmh", QStringLiteral("起步确认阈值 / km/h")},
    {"turn_angle_min_rad", QStringLiteral("转向角度阈值 / rad")},
    {"spot_turn_angle_min_rad", QStringLiteral("原地转向阈值 / rad")},
    {"low_soc_percent", QStringLiteral("低电量阈值 / %")},
    {"fork_status_stale_timeout_ms", QStringLiteral("货叉反馈超时 / ms")},
    {"fork_motion_min_delta_mm", QStringLiteral("货叉运动阈值 / mm")},
    {"localization_lost_input_value", QStringLiteral("定位丢失输入值")}};
  const QHash<QString, QString> tips{
    {"safety_input_stale_timeout_ms", QStringLiteral(
        "总安全命令 /safety/detailed_command 或感知报告 /safe/perceptions 超过该时间未更新时，"
        "触发安全输入中断；已判定的区域状态保留至明确恢复。")},
    {"safety_input_startup_grace_ms", QStringLiteral(
        "启动后两路安全输入尚未同时收到时不报输入中断；超过宽限时间后按安全输入超时判断。")}};
  for (const auto& entry : document_.constraints()["global"]) {
    const QString field = text(entry.first);
    QWidget* editor;
    if (field == "localization_lost_input_value") {
      auto* check = new SignalCheckBox(page);
      check->setChecked(entry.second.as<bool>());
      connect(check, &QCheckBox::toggled, this, [this, field](bool value) {
        document_.setConstraintValue({"global", field}, YAML::Node(value));
        refreshStatus();
      });
      editor = check;
    } else {
      const bool integer = field.endsWith("_ms");
      const double value = entry.second.as<double>();
      editor = number(value, 0, integer ? std::numeric_limits<uint32_t>::max() : std::max(1000000.0, value),
          integer ? 0 : 6, page, [this, field, integer](double changed) {
            document_.setConstraintValue({"global", field}, integer ? YAML::Node(static_cast<uint32_t>(changed)) : YAML::Node(changed));
            refreshStatus();
          });
    }
    editor->setEnabled(editing_->isChecked());
    editor->setToolTip(tips.value(field, field));
    form->addRow(labels.value(field, field), editor);
  }

  auto* topics = createTable({QStringLiteral("输入话题"), QStringLiteral("消息行为"), QStringLiteral("固定保持 / ms")}, "signalTopicsTable");
  topics->setToolTip(QStringLiteral(
      "两路安全输入按总安全动作与感知方向联合判断 3D 及路线防撞状态；"
      "车体配置固定为 CONTINUOUS（无固定保持时间）。"));
  tabs_->addTab(topics, QStringLiteral("输入话题"));
  const auto topicNodes = document_.constraints()["topics"];
  topics->setRowCount(static_cast<int>(topicNodes.size()));
  int row = 0;
  for (const auto& entry : topicNodes) {
    const QString topic = text(entry.first);
    const bool continuous = text(entry.second["behavior"]) == "CONTINUOUS";
    topics->setItem(row, 0, item(topic));
    auto* behavior = new SignalComboBox(topics);
    behavior->addItems({"CONTINUOUS", "ERROR_ONLY", "ERROR_AND_NORMAL"});
    behavior->setCurrentText(text(entry.second["behavior"]));
    behavior->setEnabled(editing_->isChecked());
    auto* hold = number(entry.second["non_continuous_hold_ms"].as<double>(5000), 1,
        std::numeric_limits<uint32_t>::max(), 0, topics, [this, topic](double value) {
          document_.setConstraintValue({"topics", topic, "non_continuous_hold_ms"}, YAML::Node(static_cast<uint32_t>(value)));
          refreshStatus();
        });
    hold->setEnabled(editing_->isChecked() && !continuous);
    hold->setProperty("signalContinuous", continuous);
    connect(behavior, &QComboBox::currentTextChanged, this, [this, topic, hold](const QString& value) {
      document_.setTopicBehavior(topic, value, static_cast<uint32_t>(hold->value()));
      const bool continuous = value == "CONTINUOUS";
      hold->setProperty("signalContinuous", continuous);
      hold->setEnabled(editing_->isChecked() && !continuous);
      hold->setVisible(!continuous);
      refreshStatus();
    });
    topics->setCellWidget(row, 1, behavior);
    topics->setCellWidget(row, 2, hold);
    // setCellWidget 会按父控件状态重新显示控件，CONTINUOUS 的保持时间必须在入表后再隐藏。
    hold->setVisible(!continuous);
    ++row;
  }
  topics->setColumnWidth(0, 410);
  topics->setColumnWidth(1, 230);
  topics->setColumnWidth(2, 180);
}

void SignalConfigDialog::buildDictionaries() {
  for (const QString dictionary : {QString("light_modes"), QString("horn_sounds")}) {
    auto* page = new QWidget(tabs_);
    auto* layout = new QVBoxLayout(page);
    auto* table = createTable({QStringLiteral("编号"), QStringLiteral("说明")}, dictionary == "horn_sounds" ? "signalSoundsTable" : "signalLightsTable");
    QList<int> ids;
    for (const auto& entry : document_.signal()[dictionary.toStdString()]) ids.append(entry.first.as<int>());
    std::sort(ids.begin(), ids.end());
    table->setRowCount(ids.size());
    for (int row = 0; row < ids.size(); ++row) {
      table->setItem(row, 0, item(QString::number(ids[row])));
      table->setItem(row, 1, item(text(document_.signal()[dictionary.toStdString()][ids[row]]), true));
    }
    table->setColumnWidth(0, 90);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    layout->addWidget(table);
    connect(table, &QTableWidget::itemChanged, this, [this, table, dictionary](QTableWidgetItem* changed) {
      if (changed->column() != 1) return;
      const int id = table->item(changed->row(), 0)->text().toInt();
      document_.setDictionaryDescription(dictionary, id, changed->text());
      QTimer::singleShot(0, this, [this]() { rebuild(); });
    });
    if (dictionary == "horn_sounds") {
      sounds_ = table;
      auto* add = new QPushButton(QStringLiteral("新增音频"), page);
      auto* remove = new QPushButton(QStringLiteral("删除音频"), page);
      auto* generate = new QPushButton(QStringLiteral("网页配音 / 导出 MP3"), page);
      generate->setObjectName(QStringLiteral("signalAudioGenerate"));
      generate->setIcon(style()->standardIcon(QStyle::SP_DriveNetIcon));
      generate->setEnabled(false);
      add->setProperty("signalEditor", true);
      add->setObjectName(QStringLiteral("signalSoundAdd"));
      remove->setProperty("signalEditor", true);
      add->setEnabled(editing_->isChecked());
      remove->setEnabled(editing_->isChecked());
      auto* buttons = new QHBoxLayout();
      buttons->addWidget(add);
      buttons->addWidget(remove);
      buttons->addWidget(generate);
      if (!document_.signal()["horn_sounds"][254]) {
        auto* restore = new QPushButton(QStringLiteral("恢复默认 BGM"), page);
        restore->setObjectName(QStringLiteral("signalSoundRestoreBgm"));
        restore->setProperty("signalEditor", true);
        restore->setIcon(style()->standardIcon(QStyle::SP_BrowserReload));
        restore->setEnabled(editing_->isChecked());
        buttons->addWidget(restore);
        connect(restore, &QPushButton::clicked, this, [this]() {
          QString error;
          if (!document_.setSound(254, QStringLiteral("默认背景音乐"), &error))
            QMessageBox::warning(this, QStringLiteral("恢复失败"), error);
          else rebuild();
        });
      }
      buttons->addStretch();
      layout->addLayout(buttons);
      connect(table, &QTableWidget::itemSelectionChanged, generate, [table, generate]() {
        const int row = table->currentRow();
        const int id = row < 0 ? 0 : table->item(row, 0)->text().toInt();
        generate->setEnabled(row >= 0 && id != 0 && id != 253);
      });
      connect(generate, &QPushButton::clicked, this, [this, table]() {
        const int row = table->currentRow();
        if (row < 0) return;
        const int id = table->item(row, 0)->text().toInt();
        SignalAudioWebDialog dialog(id, table->item(row, 1)->text(),
                                   QFileInfo(document_.signalPath()).absolutePath(), this);
        DialogPresenter::exec(&dialog, this);
      });
      connect(add, &QPushButton::clicked, this, [this]() {
        QDialog dialog(this);
        dialog.setWindowTitle(QStringLiteral("新增音频"));
        auto* form = new QFormLayout(&dialog);
        auto* id = new SignalNumberBox<QSpinBox>(&dialog);
        id->setObjectName(QStringLiteral("newSoundId"));
        id->setRange(1, 252);
        int nextId = 1;
        const YAML::Node sounds = document_.signal()["horn_sounds"];
        while (nextId <= 252 && sounds[nextId]) ++nextId;
        if (nextId > 252) {
          QMessageBox::information(this, QStringLiteral("新增音频"), QStringLiteral("音频编号 1–252 已全部使用"));
          return;
        }
        id->setValue(nextId);
        auto* description = new QLineEdit(&dialog);
        description->setObjectName(QStringLiteral("newSoundDescription"));
        description->setPlaceholderText(QStringLiteral("请输入中文音频说明"));
        description->setAttribute(Qt::WA_InputMethodEnabled, true);
        form->addRow(QStringLiteral("编号"), id);
        form->addRow(QStringLiteral("说明"), description);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        buttons->button(QDialogButtonBox::Ok)->setAutoDefault(false);
        buttons->button(QDialogButtonBox::Ok)->setDefault(false);
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, [&dialog, description]() {
          if (description->text().trimmed().isEmpty()) {
            description->setFocus(Qt::OtherFocusReason);
            return;
          }
          dialog.accept();
        });
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        description->setFocus(Qt::OtherFocusReason);
        QTimer::singleShot(0, &dialog, [description]() {
          description->setFocus(Qt::OtherFocusReason);
          if (QGuiApplication::inputMethod()) QGuiApplication::inputMethod()->show();
        });
        if (DialogPresenter::exec(&dialog, this) != QDialog::Accepted) return;
        QString error;
        if (document_.signal()["horn_sounds"][id->value()]) error = QStringLiteral("编号已存在");
        else document_.setSound(id->value(), description->text(), &error);
        if (!error.isEmpty()) QMessageBox::warning(this, QStringLiteral("新增失败"), error);
        else rebuild();
      });
      connect(remove, &QPushButton::clicked, this, [this]() {
        const int row = sounds_->currentRow();
        if (row < 0) return;
        QString error;
        if (!document_.removeSound(sounds_->item(row, 0)->text().toInt(), &error))
          QMessageBox::warning(this, QStringLiteral("删除失败"), error);
        else rebuild();
      });
    }
    tabs_->addTab(page, dictionary == "horn_sounds" ? QStringLiteral("音频说明") : QStringLiteral("灯光说明"));
  }
}

void SignalConfigDialog::filterRows() {
  const QString query = search_->text().trimmed();
  for (auto* table : {outputs_, states_}) {
    if (!table) continue;
    for (int row = 0; row < table->rowCount(); ++row) {
      const QString code = table->item(row, 0)->text();
      const QString description = text(document_.signal()["outputs"][code.toStdString()]["description"]);
      table->setRowHidden(row, !code.contains(query, Qt::CaseInsensitive) && !description.contains(query, Qt::CaseInsensitive));
      if (table == states_) table->item(row, 1)->setText(description);
    }
  }
}

void SignalConfigDialog::syncPriorityOrder() {
  if (!outputs_ || !editing_->isChecked()) return;
  const QSignalBlocker blocker(outputs_);
  const int count = outputs_->rowCount();
  for (int row = 0; row < count; ++row) {
    QTableWidgetItem* codeItem = outputs_->item(row, 0);
    if (!codeItem) continue;
    const int rank = count - row;
    document_.setSignalValue({"outputs", codeItem->text(), "rank"}, YAML::Node(rank));
    if (QTableWidgetItem* rankItem = outputs_->item(row, 2)) rankItem->setText(QString::number(rank));
    const auto output = document_.signal()["outputs"][codeItem->text().toStdString()];
    for (int column = 3; column <= 4; ++column) {
      auto* combo = qobject_cast<QComboBox*>(outputs_->cellWidget(row, column));
      if (!combo) continue;
      const QString field = column == 3 ? QStringLiteral("light_mode") : QStringLiteral("horn_sound");
      combo->setProperty("signalCode", codeItem->text());
      const QSignalBlocker comboBlocker(combo);
      combo->setCurrentIndex(combo->findData(output[field.toStdString()].as<int>()));
      combo->setToolTip(combo->currentText());
    }
  }
  refreshStatus();
}

void SignalConfigDialog::updateEditingState() {
  const bool editable = editing_->isChecked();
  const bool dragEnabled = editable && search_->text().trimmed().isEmpty();
  for (int index = 0; index < tabs_->count(); ++index) {
    QWidget* page = tabs_->widget(index);
    for (auto* combo : page->findChildren<QComboBox*>()) combo->setEnabled(editable);
    for (auto* spin : page->findChildren<QDoubleSpinBox*>())
      spin->setEnabled(editable && !spin->property("signalContinuous").toBool());
    for (auto* check : page->findChildren<QCheckBox*>()) check->setEnabled(editable);
    for (auto* line : page->findChildren<QLineEdit*>()) {
      if (line->property("signalEditor").toBool()) line->setReadOnly(!editable);
    }
    for (auto* button : page->findChildren<QPushButton*>()) {
      if (button->property("signalEditor").toBool()) button->setEnabled(editable);
    }
    auto tables = page->findChildren<QTableWidget*>();
    if (auto* table = qobject_cast<QTableWidget*>(page)) tables.append(table);
    for (auto* table : tables) {
      table->setEditTriggers(editable ? QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed
                                      : QAbstractItemView::NoEditTriggers);
      if (table->objectName() == QStringLiteral("signalOutputsTable")) {
        if (auto* draggable = dynamic_cast<SignalOutputsTable*>(table))
          draggable->setPriorityDragEnabled(dragEnabled);
      }
    }
  }
}

void SignalConfigDialog::refreshStatus() {
  if (rebuilding_) return;
  const bool loaded = document_.isLoaded();
  const bool dirty = document_.isDirty();
  deploymentButton_->setEnabled(loaded && !deployment_->isRunning() && !remote_);
  editing_->setEnabled(loaded);
  import_->setEnabled(loaded && editing_->isChecked());
  export_->setEnabled(loaded);
  reset_->setEnabled(dirty);
  save_->setEnabled(dirty);
  const bool movable = loaded && editing_->isChecked() && tabs_->currentWidget() == outputs_ &&
      search_->text().trimmed().isEmpty() && outputs_->currentRow() >= 0;
  up_->setEnabled(movable && outputs_->currentRow() > 0);
  down_->setEnabled(movable && outputs_->currentRow() + 1 < outputs_->rowCount());
  const QString scope = remote_ ? QStringLiteral("车体 · ") : QString();
  status_->setText(loaded ? QStringLiteral("%1%2 项状态 · %3").arg(scope).arg(document_.orderedCodes().size())
      .arg(dirty ? QStringLiteral("有未保存修改") : QStringLiteral("已加载")) : QStringLiteral("请选择声光输出和业务约束配置"));
  if (deployment_->isRunning()) status_->setText(QStringLiteral("正在校验目标运行版本"));
  else if (deployment_->hasResult()) status_->setText(deployment_->isCurrent(document_)
      ? deployment_->resultMessage() : QStringLiteral("部署校验结果已过期"));
}

void SignalConfigDialog::moveSelected(int offset) {
  if (!outputs_ || outputs_->currentRow() < 0) return;
  const QString code = outputs_->item(outputs_->currentRow(), 0)->text();
  if (!document_.moveCode(code, offset)) return;
  rebuild();
  const int row = document_.orderedCodes().indexOf(code);
  outputs_->selectRow(row);
  outputs_->scrollToItem(outputs_->item(row, 0));
}

bool SignalConfigDialog::confirmDiscard() {
  return !document_.isDirty() || QMessageBox::question(this, QStringLiteral("未保存修改"),
      QStringLiteral("放弃当前修改？"), QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Discard;
}

void SignalConfigDialog::openFiles(bool importing) {
  if (remote_) {
    // 车体模式：路径由网关提供，重新从车体读取（可修掉临时断链/文件被替换）。
    if (!importing) reloadFiles();
    return;
  }
  const QString output = DialogPresenter::openFileName(this,
      QStringLiteral("选择声光输出配置（signal_outputs_light_strip.yaml 或 signal_outputs_ruibote.yaml）"),
      signalPathEdit_->text(), QStringLiteral("YAML (*.yaml *.yml)"));
  if (output.isEmpty()) return;
  const QString business = DialogPresenter::openFileName(this,
      QStringLiteral("选择业务状态约束（legacy_state_constraints.yaml）"),
      constraintsPathEdit_->text(), QStringLiteral("YAML (*.yaml *.yml)"));
  if (business.isEmpty() || !confirmDiscard()) return;
  QString error;
  const bool success = importing ? document_.importFiles(output, business, &error) : document_.load(output, business, &error);
  if (!success) QMessageBox::warning(this, QStringLiteral("配置加载失败"), error);
  else rebuild();
}

void SignalConfigDialog::reloadFiles() {
  if (!confirmDiscard()) return;
  QString error;
  if (!document_.load(signalPathEdit_->text().trimmed(), constraintsPathEdit_->text().trimmed(), &error)) {
    status_->setText(error);
    return;
  }
  rebuild();
  status_->setText(QStringLiteral("已从车体重新读取"));
}

bool SignalConfigDialog::save() {
  // Commit an active description editor before collecting the document.
  save_->setFocus();
  QString error;
  if (!document_.save(&error)) {
    QMessageBox::warning(this, QStringLiteral("保存失败"), error);
    return false;
  }
  refreshStatus();
  status_->setText(remote_
      ? QStringLiteral("已保存到车体（车体侧已备份）；重启 business_status 和 signal_controller 后生效")
      : QStringLiteral("已保存并备份；重启 business_status 和 signal_controller 后生效"));
  return true;
}

void SignalConfigDialog::reject() {
  if (confirmDiscard()) QDialog::reject();
}

void SignalConfigDialog::closeEvent(QCloseEvent* event) {
  if (confirmDiscard()) {
    QDialog::reject();
    event->accept();
  } else event->ignore();
}

}  // namespace forklift_nav
