/**
 * @file ruler_measure_handler.cpp
 * @brief 测距功能处理器实现
 */
#include "forklift_nav_deploy/ui/handlers/ruler_measure_handler.h"
#include "forklift_nav_deploy/ui/rviz_embed_widget.h"

#include <visualization_msgs/MarkerArray.h>
#include <geometry_msgs/Point.h>

#include <cmath>

namespace forklift_nav {

RulerMeasureHandler::RulerMeasureHandler(QWidget* parent)
    : QObject(parent),
      isActive_(false),
      rulerHasSecondClick_(false),
      rulerWaitingForSecondClick_(false),
      rulerInfoLabel_(nullptr),
      rvizWidget_(nullptr) {
}

RulerMeasureHandler::~RulerMeasureHandler() {
    if (rulerInfoLabel_) {
        rulerInfoLabel_->deleteLater();
    }
}

void RulerMeasureHandler::setRvizWidget(RvizEmbedWidget* widget) {
    rvizWidget_ = widget;
    if (!rulerPub_) {
        rulerPub_ = nh_.advertise<visualization_msgs::MarkerArray>("ruler_measure_markers", 10, true);
    }
}

void RulerMeasureHandler::start() {
    clearRulerLine();
    isActive_ = true;
    rulerHasSecondClick_ = false;
    rulerWaitingForSecondClick_ = false;
    rulerStartPos_ = QPointF(std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::quiet_NaN());
    rulerEndPos_ = QPointF(std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::quiet_NaN());

    if (!rulerInfoLabel_) {
        rulerInfoLabel_ = new QLabel(rvizWidget_);
        rulerInfoLabel_->setObjectName(QStringLiteral("rulerMeasureInfo"));
        rulerInfoLabel_->setStyleSheet(QStringLiteral(
            "QLabel { background: rgba(0, 0, 0, 180); color: #00FF00; "
            "padding: 8px 12px; border-radius: 4px; font-size: 14px; font-family: monospace; }"));
        rulerInfoLabel_->setAlignment(Qt::AlignCenter);
        rulerInfoLabel_->setFixedSize(320, 118);
    }
    if (rvizWidget_) rvizWidget_->setMeasureModeActive(true);
    rulerInfoLabel_->setText(QStringLiteral("测距模式\n点击设置起点"));
    rulerInfoLabel_->move(20, 200);
    rulerInfoLabel_->show();
    rulerInfoLabel_->raise();

    emit measurementStarted();
}

void RulerMeasureHandler::finish() {
    isActive_ = false;
    rulerHasSecondClick_ = false;
    rulerWaitingForSecondClick_ = false;
    if (rvizWidget_) rvizWidget_->setMeasureModeActive(false);
    clearRulerLine();
    if (rulerInfoLabel_) {
        rulerInfoLabel_->hide();
    }
    emit measurementFinished();
}

void RulerMeasureHandler::onMouseMove(const QPointF& worldPos) {
    if (!isActive_) return;

    if (rulerWaitingForSecondClick_) {
        rulerEndPos_ = worldPos;
        double dx = rulerEndPos_.x() - rulerStartPos_.x();
        double dy = rulerEndPos_.y() - rulerStartPos_.y();
        double distance = std::sqrt(dx * dx + dy * dy);

        if (rulerInfoLabel_) {
            QString text = QString("测距模式\n"
                                  "起点: (%1, %2)\n"
                                  "当前: (%3, %4)\n"
                                  "距离: %5 米\n"
                                  "点击固定终点")
                .arg(rulerStartPos_.x(), 0, 'f', 2)
                .arg(rulerStartPos_.y(), 0, 'f', 2)
                .arg(rulerEndPos_.x(), 0, 'f', 2)
                .arg(rulerEndPos_.y(), 0, 'f', 2)
                .arg(distance, 0, 'f', 2);
            rulerInfoLabel_->setText(text);
        }

        publishRulerLine();
    }
}

void RulerMeasureHandler::onLeftClick(const QPointF& worldPos) {
    if (!isActive_) return;

    if (!rulerWaitingForSecondClick_) {
        rulerStartPos_ = worldPos;
        rulerEndPos_ = worldPos;
        rulerWaitingForSecondClick_ = true;
        rulerHasSecondClick_ = false;

        if (rulerInfoLabel_) {
            rulerInfoLabel_->setText(QStringLiteral("测距模式\n起点: (%1, %2)\n移动鼠标测距...")
                .arg(rulerStartPos_.x(), 0, 'f', 2)
                .arg(rulerStartPos_.y(), 0, 'f', 2));
        }

        publishRulerLine();
    } else {
        rulerEndPos_ = worldPos;
        rulerHasSecondClick_ = true;
        rulerWaitingForSecondClick_ = false;

        double dx = rulerEndPos_.x() - rulerStartPos_.x();
        double dy = rulerEndPos_.y() - rulerStartPos_.y();
        double distance = std::sqrt(dx * dx + dy * dy);

        if (rulerInfoLabel_) {
            QString text = QString("测距模式\n"
                                  "起点: (%1, %2)\n"
                                  "终点: (%3, %4)\n"
                                  "距离: %5 米\n"
                                  "点击继续/Esc退出")
                .arg(rulerStartPos_.x(), 0, 'f', 2)
                .arg(rulerStartPos_.y(), 0, 'f', 2)
                .arg(rulerEndPos_.x(), 0, 'f', 2)
                .arg(rulerEndPos_.y(), 0, 'f', 2)
                .arg(distance, 0, 'f', 2);
            rulerInfoLabel_->setText(text);
        }

        publishRulerLine();
        emit measurementUpdated(rulerStartPos_, rulerEndPos_, distance);
    }
}

void RulerMeasureHandler::publishRulerLine() {
    visualization_msgs::MarkerArray markerArray;

    visualization_msgs::Marker deleteAll;
    deleteAll.action = visualization_msgs::Marker::DELETEALL;
    deleteAll.ns = "ruler_line";
    markerArray.markers.push_back(deleteAll);

    if (isActive_ && !std::isnan(rulerStartPos_.x())) {
        visualization_msgs::Marker startMarker;
        startMarker.header.frame_id = "map";
        startMarker.header.stamp = ros::Time::now();
        startMarker.ns = "ruler_line";
        startMarker.id = 1;
        startMarker.type = visualization_msgs::Marker::SPHERE;
        startMarker.action = visualization_msgs::Marker::ADD;
        startMarker.pose.position.x = rulerStartPos_.x();
        startMarker.pose.position.y = rulerStartPos_.y();
        startMarker.pose.position.z = 0.1;
        startMarker.pose.orientation.w = 1.0;
        startMarker.scale.x = 0.15;
        startMarker.scale.y = 0.15;
        startMarker.scale.z = 0.15;
        startMarker.color.r = 0.0;
        startMarker.color.g = 1.0;
        startMarker.color.b = 0.0;
        startMarker.color.a = 1.0;
        markerArray.markers.push_back(startMarker);

        if (rulerWaitingForSecondClick_) {
            visualization_msgs::Marker extendLine;
            extendLine.header.frame_id = "map";
            extendLine.header.stamp = ros::Time::now();
            extendLine.ns = "ruler_line";
            extendLine.id = 4;
            extendLine.type = visualization_msgs::Marker::LINE_STRIP;
            extendLine.action = visualization_msgs::Marker::ADD;
            geometry_msgs::Point lp1, lp2;
            lp1.x = rulerStartPos_.x(); lp1.y = rulerStartPos_.y(); lp1.z = 0.1;
            lp2.x = rulerEndPos_.x(); lp2.y = rulerEndPos_.y(); lp2.z = 0.1;
            extendLine.points.push_back(lp1);
            extendLine.points.push_back(lp2);
            extendLine.scale.x = 0.03;
            extendLine.color.r = 1.0;
            extendLine.color.g = 1.0;
            extendLine.color.b = 0.0;
            extendLine.color.a = 0.7;
            markerArray.markers.push_back(extendLine);

            visualization_msgs::Marker text;
            text.header.frame_id = "map";
            text.header.stamp = ros::Time::now();
            text.ns = "ruler_line";
            text.id = 5;
            text.type = visualization_msgs::Marker::TEXT_VIEW_FACING;
            text.action = visualization_msgs::Marker::ADD;
            double dist = std::sqrt(std::pow(rulerEndPos_.x() - rulerStartPos_.x(), 2) +
                                    std::pow(rulerEndPos_.y() - rulerStartPos_.y(), 2));
            text.text = QString::number(dist, 'f', 2).toStdString() + "m";
            double midX = (rulerStartPos_.x() + rulerEndPos_.x()) / 2;
            double midY = (rulerStartPos_.y() + rulerEndPos_.y()) / 2;
            double dx = rulerEndPos_.x() - rulerStartPos_.x();
            double dy = rulerEndPos_.y() - rulerStartPos_.y();
            double len = std::sqrt(dx * dx + dy * dy);
            if (len > 0.001) {
                text.pose.position.x = midX - (dy / len) * 0.12;
                text.pose.position.y = midY + (dx / len) * 0.12;
            } else {
                text.pose.position.x = midX;
                text.pose.position.y = midY;
            }
            text.pose.position.z = 0.1;
            text.pose.orientation.w = 1.0;
            text.scale.z = 0.2;
            text.color.r = 1.0;
            text.color.g = 1.0;
            text.color.b = 0.0;
            text.color.a = 1.0;
            markerArray.markers.push_back(text);
        } else if (rulerHasSecondClick_) {
            visualization_msgs::Marker endMarker;
            endMarker.header.frame_id = "map";
            endMarker.header.stamp = ros::Time::now();
            endMarker.ns = "ruler_line";
            endMarker.id = 2;
            endMarker.type = visualization_msgs::Marker::SPHERE;
            endMarker.action = visualization_msgs::Marker::ADD;
            endMarker.pose.position.x = rulerEndPos_.x();
            endMarker.pose.position.y = rulerEndPos_.y();
            endMarker.pose.position.z = 0.1;
            endMarker.pose.orientation.w = 1.0;
            endMarker.scale.x = 0.15;
            endMarker.scale.y = 0.15;
            endMarker.scale.z = 0.15;
            endMarker.color.r = 1.0;
            endMarker.color.g = 0.0;
            endMarker.color.b = 0.0;
            endMarker.color.a = 1.0;
            markerArray.markers.push_back(endMarker);

            visualization_msgs::Marker fixedLine;
            fixedLine.header.frame_id = "map";
            fixedLine.header.stamp = ros::Time::now();
            fixedLine.ns = "ruler_line";
            fixedLine.id = 3;
            fixedLine.type = visualization_msgs::Marker::LINE_STRIP;
            fixedLine.action = visualization_msgs::Marker::ADD;
            geometry_msgs::Point fp1, fp2;
            fp1.x = rulerStartPos_.x(); fp1.y = rulerStartPos_.y(); fp1.z = 0.1;
            fp2.x = rulerEndPos_.x(); fp2.y = rulerEndPos_.y(); fp2.z = 0.1;
            fixedLine.points.push_back(fp1);
            fixedLine.points.push_back(fp2);
            fixedLine.scale.x = 0.05;
            fixedLine.color.r = 0.0;
            fixedLine.color.g = 1.0;
            fixedLine.color.b = 0.0;
            fixedLine.color.a = 1.0;
            markerArray.markers.push_back(fixedLine);

            visualization_msgs::Marker text;
            text.header.frame_id = "map";
            text.header.stamp = ros::Time::now();
            text.ns = "ruler_line";
            text.id = 5;
            text.type = visualization_msgs::Marker::TEXT_VIEW_FACING;
            text.action = visualization_msgs::Marker::ADD;
            double dist = std::sqrt(std::pow(rulerEndPos_.x() - rulerStartPos_.x(), 2) +
                                    std::pow(rulerEndPos_.y() - rulerStartPos_.y(), 2));
            text.text = QString::number(dist, 'f', 2).toStdString() + "m";
            double midX = (rulerStartPos_.x() + rulerEndPos_.x()) / 2;
            double midY = (rulerStartPos_.y() + rulerEndPos_.y()) / 2;
            double dx = rulerEndPos_.x() - rulerStartPos_.x();
            double dy = rulerEndPos_.y() - rulerStartPos_.y();
            double len = std::sqrt(dx * dx + dy * dy);
            if (len > 0.001) {
                text.pose.position.x = midX - (dy / len) * 0.12;
                text.pose.position.y = midY + (dx / len) * 0.12;
            } else {
                text.pose.position.x = midX;
                text.pose.position.y = midY;
            }
            text.pose.position.z = 0.1;
            text.pose.orientation.w = 1.0;
            text.scale.z = 0.2;
            text.color.r = 0.0;
            text.color.g = 1.0;
            text.color.b = 0.0;
            text.color.a = 1.0;
            markerArray.markers.push_back(text);
        }
    }

    rulerPub_.publish(markerArray);
}

void RulerMeasureHandler::clearRulerLine() {
    visualization_msgs::MarkerArray markerArray;
    visualization_msgs::Marker deleteAll;
    deleteAll.action = visualization_msgs::Marker::DELETEALL;
    deleteAll.ns = "ruler_line";
    markerArray.markers.push_back(deleteAll);
    rulerPub_.publish(markerArray);
}

} // namespace forklift_nav
