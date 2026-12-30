#ifndef FORKLIFT_NAV_DEPLOY_ZONE_STATION_DIALOG_H
#define FORKLIFT_NAV_DEPLOY_ZONE_STATION_DIALOG_H

#include <QDialog>
#include <QVector>
#include <QPoint>

#include "forklift_nav_deploy/ui/zone_station_data.h"

class QComboBox;
class QLabel;
class QLineEdit;
class QShowEvent;
class QHideEvent;
class QMouseEvent;
class QObject;
class QEvent;
class QTableWidget;

namespace forklift_nav {

class ZoneStationDialog : public QDialog {
    Q_OBJECT

public:
    explicit ZoneStationDialog(QWidget* parent = nullptr);

    void setStations(const QVector<ZoneStation>& stations, int floor);
    QStringList highlightedStationIds() const;

signals:
    void highlightChanged(bool enabled, const QStringList& stationIds);

protected:
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct ZoneGroup {
        QString key;
        QString id;
        QString name;
        QString type;
        QStringList subTypes;
        QVector<ZoneStation> members;
    };

    void resetFilters();
    void rebuildRows();
    void updateFooter();
    bool groupMatches(const ZoneGroup& group, const QString& search,
                      const QString& typeFilter, const QString& subTypeFilter) const;
    void updateSelection(int row);
    static QString zoneTypeLabel(const QString& type);
    static QString zoneSubTypeLabel(const QString& subType);
    static QString displayName(const ZoneGroup& group);

    QVector<ZoneGroup> groups_;
    QVector<ZoneGroup> visibleGroups_;
    QString selectedZoneKey_;
    int floor_ = 1;
    QLineEdit* searchEdit_ = nullptr;
    QComboBox* typeFilter_ = nullptr;
    QComboBox* subTypeFilter_ = nullptr;
    QTableWidget* table_ = nullptr;
    QLabel* subtitle_ = nullptr;
    QLabel* emptyState_ = nullptr;
    QLabel* countLabel_ = nullptr;
    QLabel* statusLabel_ = nullptr;
    bool dragging_ = false;
    QPoint dragOffset_;
};

}  // namespace forklift_nav

#endif
