/**
 * @file box_selection_handler.h
 * @brief 框选功能处理器
 */
#ifndef BOX_SELECTION_HANDLER_H
#define BOX_SELECTION_HANDLER_H

#include <QObject>
#include <QPoint>
#include <QPointer>
#include <QPointF>
#include <set>
#include <vector>
#include <ros/publisher.h>
#include <ros/node_handle.h>

namespace forklift_nav {

class MapManager;
class RvizEmbedWidget;

class BoxSelectionHandler : public QObject {
    Q_OBJECT

public:
    explicit BoxSelectionHandler(QObject* parent = nullptr);
    ~BoxSelectionHandler() override;

    void setMapManager(MapManager* manager);
    void setRvizWidget(RvizEmbedWidget* widget);
    void setCurrentFloor(int floor) { currentFloor_ = floor; }

    void startSelection(const QPoint& screenPos);
    void updateSelection(const QPoint& screenPos);
    void finishSelection();
    void cancelSelection();

    void addToSelection(const std::vector<int>& stationIds);
    void removeFromSelection(const std::vector<int>& stationIds);
    void clearSelection();
    bool isInSelection(int stationId) const;
    std::vector<int> getSelectedStationIds() const;
    /**
     * @brief 切换单个站点的选中状态（作为框选的补充：Ctrl+左键单击）
     * @return 切换后该站点是否仍被选中
     */
    bool toggleStation(int stationId);
    bool hasSelection() const { return !selectionContainer_.empty(); }
    int selectionCount() const { return static_cast<int>(selectionContainer_.size()); }

    // 刷新高亮点（站点位置改变后调用）
    void refreshHighlights();

    std::vector<int> getStationsInScreenRect(const QPoint& p1, const QPoint& p2) const;
    bool canFitAsCurve(const std::vector<int>& stationIds) const;

signals:
    void selectionCompleted(const std::vector<int>& stationIds);
    void selectionChanged();

private:
    void highlightStations(const std::vector<int>& stationIds);
    void clearHighlights();

    bool isSelecting_;
    QPoint startScreenPos_;
    QPoint currentScreenPos_;
    std::set<int> selectionContainer_;
    std::vector<int> highlightedIds_;
    bool hasPublishedHighlight_;  // 追踪是否已经发布过高亮，用于判断是否需要 DELETEALL
    MapManager* mapManager_;
    QPointer<RvizEmbedWidget> rvizWidget_;
    int currentFloor_;
    ros::NodeHandle nh_;
    ros::Publisher highlightPub_;
};

} // namespace forklift_nav

#endif
