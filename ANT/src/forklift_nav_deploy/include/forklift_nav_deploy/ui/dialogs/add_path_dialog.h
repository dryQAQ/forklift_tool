#ifndef ADD_PATH_DIALOG_H
#define ADD_PATH_DIALOG_H

#include <QDialog>
#include <QSpinBox>
#include <QRadioButton>
#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QMouseEvent>

namespace forklift_nav {

class MapManager;

/**
 * @brief 添加路径对话框
 *        支持指定起点、终点站点ID，以及路径方向（双向、出去、进去）
 */
class AddPathDialog : public QDialog {
    Q_OBJECT
public:
    explicit AddPathDialog(MapManager* mapManager, QWidget* parent = nullptr);
    ~AddPathDialog() = default;

    // 获取用户选择的路径信息
    int getStartStationId() const { return startStationIdBox_->value(); }
    int getEndStationId() const { return endStationIdBox_->value(); }

    enum class PathDirection {
        BIDIRECTIONAL,  // 双向
        OUTGOING,       // 出去（起点->终点）
        INCOMING        // 进去（终点->起点）
    };
    PathDirection getPathDirection() const;

signals:
    void pathAdded(int fromId, int toId, int direction);  // direction: 0=双向, 1=出去, 2=进去

private slots:
    void onConfirmClicked();
    void onCancelClicked();
    void validateInputs();

private:
    void setupUi();
    void updateStationPositions();

    // 重写鼠标事件以支持拖拽移动
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;

    MapManager* mapManager_;
    QSpinBox* startStationIdBox_;
    QSpinBox* endStationIdBox_;
    QRadioButton* bidirectionalRadio_;
    QRadioButton* outgoingRadio_;
    QRadioButton* incomingRadio_;
    QLabel* startPositionLabel_;
    QLabel* endPositionLabel_;
    QLabel* statusLabel_;
    QPushButton* confirmBtn_;
    QPushButton* cancelBtn_;
    QPoint dragPosition_;
};

}  // namespace forklift_nav

#endif  // ADD_PATH_DIALOG_H
