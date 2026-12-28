#include "ant_ui/ui/operation_log_dialog.h"

#include "ant_ui/ui/ant_button.h"
#include "ant_ui/ui/ant_combo_box.h"
#include "ant_ui/ui/ant_input.h"
#include "forklift_nav_deploy/ui/editor_log_widget.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QShortcut>
#include <QShowEvent>
#include <QTextEdit>
#include <QTimer>
#include <QVBoxLayout>

namespace ant_ui
{
namespace ui
{

namespace
{

constexpr int kAutoScrollDelayMs = 2400;

}  // namespace

OperationLogDialog::OperationLogDialog(forklift_nav::EditorLogWidget* logWidget,
                                       QWidget* parent)
  : AntDialog(parent)
  , logWidget_(logWidget)
{
  setObjectName(QStringLiteral("operationLogDialog"));
  setDialogTitle(QStringLiteral("操作日志"));
  setDialogSubtitle(QStringLiteral(
      "地图编辑、文件导入与车体回写记录 · 最多保留最近 500 条，关闭窗口不会清空"));
  setCardSize(QSize(920, 600));
  setMinimumCardSize(QSize(680, 440));
  setResizable(true);
  // 非模态 + 无遮罩：日志窗口可以拖到画布旁边对照查看，不阻塞编辑操作。
  setOverlayEnabled(false);
  setModal(false);
  setAttribute(Qt::WA_DeleteOnClose, false);
  // 与设置/快捷键窗口同一套浅色正文样式。
  setStyleSheet(QStringLiteral(
      "QWidget#antDialogBody QLabel { color:#35475a; background:transparent; }"
      "QWidget#antDialogBody QCheckBox { color:#526274; background:transparent;"
      "  spacing:6px; }"));

  if (logWidget_ != nullptr)
  {
    logWidget_->setObjectName(QStringLiteral("operationLogPanel"));
    logWidget_->setFocusPolicy(Qt::NoFocus);
    logWidget_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    // 浅色窗口内使用浅色主题；外层已有标题，隐藏控件自带的标题栏。
    logWidget_->setLightTheme(true);
    logWidget_->setHeaderVisible(false);
    logWidget_->setDisplayMode(forklift_nav::EditorLogWidget::EXPANDED);
    if (QTextEdit* view = logWidget_->logView())
    {
      view->setFocusPolicy(Qt::NoFocus);
    }
    for (QPushButton* button : logWidget_->findChildren<QPushButton*>())
    {
      button->setFocusPolicy(Qt::NoFocus);
    }
  }

  buildUi();
  updateSummary();
}

OperationLogDialog::~OperationLogDialog() = default;

void OperationLogDialog::buildUi()
{
  auto* bodyContainer = new QWidget(bodyWidget());
  auto* body = new QVBoxLayout(bodyContainer);
  body->setContentsMargins(0, 0, 0, 0);
  body->setSpacing(10);

  auto* toolbar = new QHBoxLayout();
  toolbar->setContentsMargins(0, 0, 0, 0);
  toolbar->setSpacing(8);

  // 搜索框用 AntInput（带放大镜按钮的开源组件，见 ant_input.h）。
  searchInput_ = new AntInput(bodyContainer);
  searchInput_->setObjectName(QStringLiteral("operationLogSearchInput"));
  searchInput_->setPlaceholderText(QStringLiteral("搜索操作类型、描述或详情…"));
  searchInput_->setClearButtonEnabled(true);
  searchInput_->setSearchButtonToolTip(QStringLiteral("按关键字过滤操作日志"));
  toolbar->addWidget(searchInput_, 1);

  typeFilter_ = new AntComboBox(bodyContainer);
  typeFilter_->setObjectName(QStringLiteral("operationLogTypeFilter"));
  typeFilter_->addItem(QStringLiteral("全部类型"), -1);
  for (int value = static_cast<int>(forklift_nav::ELogOperation::STATION_ADD);
       value <= static_cast<int>(forklift_nav::ELogOperation::OTHER); ++value)
  {
    const auto operation = static_cast<forklift_nav::ELogOperation>(value);
    typeFilter_->addItem(forklift_nav::EditorLogWidget::operationName(operation), value);
  }
  typeFilter_->setMinimumWidth(140);
  toolbar->addWidget(typeFilter_);

  autoScrollCheck_ = new QCheckBox(QStringLiteral("自动滚动"), bodyContainer);
  autoScrollCheck_->setObjectName(QStringLiteral("operationLogAutoScroll"));
  autoScrollCheck_->setChecked(true);
  toolbar->addWidget(autoScrollCheck_);
  body->addLayout(toolbar);

  if (logWidget_ != nullptr)
  {
    body->addWidget(logWidget_, 1);
  }
  else
  {
    auto* empty = new QLabel(QStringLiteral("操作日志控件不可用"), bodyContainer);
    empty->setAlignment(Qt::AlignCenter);
    empty->setMinimumHeight(160);
    body->addWidget(empty, 1);
  }
  contentLayout()->addWidget(bodyContainer, 1);

  defaultHint_ = QStringLiteral("关闭窗口不会清空日志历史");
  hintLabel_ = new QLabel(defaultHint_, footerWidget());
  hintLabel_->setObjectName(QStringLiteral("operationLogHintLabel"));
  hintLabel_->setStyleSheet(QStringLiteral("color:#7a8795; background:transparent;"));
  actionLayout()->addWidget(hintLabel_);
  actionLayout()->addStretch(1);

  countLabel_ = new QLabel(footerWidget());
  countLabel_->setObjectName(QStringLiteral("operationLogCountLabel"));
  countLabel_->setStyleSheet(QStringLiteral("color:#526274; background:transparent;"));
  actionLayout()->addWidget(countLabel_);
  actionLayout()->addSpacing(8);

  clearButton_ = new AntButton(QStringLiteral("清空日志"), footerWidget());
  clearButton_->setObjectName(QStringLiteral("operationLogClearButton"));
  clearButton_->setVariant(AntButton::Variant::Secondary);
  addFooterButton(clearButton_);
  // 需求 5：只隐藏入口，不删除按钮、连接与清空能力。
  clearButton_->hide();

  copyButton_ = new AntButton(QStringLiteral("复制"), footerWidget());
  copyButton_->setObjectName(QStringLiteral("operationLogCopyButton"));
  copyButton_->setVariant(AntButton::Variant::Secondary);
  addFooterButton(copyButton_);

  closeButton_ = new AntButton(QStringLiteral("关闭"), footerWidget());
  closeButton_->setObjectName(QStringLiteral("operationLogCloseButton"));
  closeButton_->setVariant(AntButton::Variant::Primary);
  addFooterButton(closeButton_);

  if (logWidget_ != nullptr)
  {
    connect(searchInput_, &QLineEdit::textChanged, this, [this](const QString& text) {
      if (logWidget_ != nullptr)
      {
        logWidget_->setFilterText(text);
      }
      updateSummary();
    });
    // 放大镜/回车：立即按当前文本过滤，焦点留在输入框。
    connect(searchInput_, &AntInput::searchTriggered, this, [this]() {
      if (logWidget_ != nullptr)
      {
        logWidget_->setFilterText(searchInput_->text());
      }
      updateSummary();
      searchInput_->setFocus(Qt::OtherFocusReason);
    });
    connect(typeFilter_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) {
              if (logWidget_ != nullptr)
              {
                logWidget_->setOperationFilter(typeFilter_->currentData().toInt());
              }
              updateSummary();
            });
    connect(autoScrollCheck_, &QCheckBox::toggled, this, [this](bool checked) {
      if (logWidget_ != nullptr)
      {
        logWidget_->setAutoScroll(checked);
      }
    });
    connect(logWidget_, &forklift_nav::EditorLogWidget::logAdded, this,
            [this](const forklift_nav::LogEntry&) { updateSummary(); });
    connect(logWidget_, &forklift_nav::EditorLogWidget::logCleared, this,
            &OperationLogDialog::updateSummary);
    connect(clearButton_, &QPushButton::clicked, logWidget_,
            &forklift_nav::EditorLogWidget::clearLog);
  }
  connect(copyButton_, &QPushButton::clicked, this, &OperationLogDialog::copyVisibleText);
  connect(closeButton_, &QPushButton::clicked, this, &QDialog::hide);

  auto* findShortcut = new QShortcut(QKeySequence::Find, this);
  findShortcut->setObjectName(QStringLiteral("operationLogFindShortcut"));
  connect(findShortcut, &QShortcut::activated, this, [this]() {
    searchInput_->setFocus(Qt::ShortcutFocusReason);
    searchInput_->selectAll();
  });
}

void OperationLogDialog::showEvent(QShowEvent* event)
{
  AntDialog::showEvent(event);
  if (hintLabel_ != nullptr)
  {
    hintLabel_->setText(defaultHint_);
  }
  updateSummary();
}

void OperationLogDialog::updateSummary()
{
  const int total = logWidget_ != nullptr ? logWidget_->getLogCount() : 0;
  const int visible = logWidget_ != nullptr ? logWidget_->visibleLogCount() : 0;
  const bool filtered =
      (searchInput_ != nullptr && !searchInput_->text().trimmed().isEmpty()) ||
      (typeFilter_ != nullptr && typeFilter_->currentData().toInt() >= 0);
  if (countLabel_ != nullptr)
  {
    countLabel_->setText(filtered
                             ? QStringLiteral("显示 %1 / 共 %2 条").arg(visible).arg(total)
                             : QStringLiteral("共 %1 条").arg(total));
  }
  if (clearButton_ != nullptr)
  {
    clearButton_->setEnabled(total > 0);
  }
  if (copyButton_ != nullptr)
  {
    copyButton_->setEnabled(visible > 0);
  }
}

void OperationLogDialog::copyVisibleText()
{
  if (logWidget_ == nullptr || logWidget_->logView() == nullptr)
  {
    return;
  }
  const QString text = logWidget_->logView()->toPlainText().trimmed();
  if (text.isEmpty())
  {
    return;
  }
  QApplication::clipboard()->setText(text);
  showTemporaryHint(QStringLiteral("已复制 %1 条到剪贴板").arg(logWidget_->visibleLogCount()));
}

void OperationLogDialog::showTemporaryHint(const QString& text)
{
  if (hintLabel_ == nullptr)
  {
    return;
  }
  hintLabel_->setText(text);
  if (hintTimer_ == nullptr)
  {
    hintTimer_ = new QTimer(this);
    hintTimer_->setSingleShot(true);
    hintTimer_->setInterval(kAutoScrollDelayMs);
    connect(hintTimer_, &QTimer::timeout, this, [this]() {
      if (hintLabel_ != nullptr)
      {
        hintLabel_->setText(defaultHint_);
      }
    });
  }
  hintTimer_->start();
}

}  // namespace ui
}  // namespace ant_ui
