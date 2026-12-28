#pragma once
#include <QWidget>
#include "forklift_nav_deploy/ui/editor_session_page.h"
namespace forklift_nav {
class EditorModeWidget: public QWidget, public IEditorSessionPage {
 Q_OBJECT
public:
 EditorModeWidget(const QString&, QWidget* p): QWidget(p) {}
 int saves=0;
 bool isDirty() const override{return false;}
 void newDocument() override{}
 void openDocument() override{}
 SaveResult save() override{++saves;return SaveResult::Success;}
 SaveResult saveAs() override{return save();}
 void discardChanges() override{}
 void activate() override{}
 void deactivate() override{}
 void deactivateSession(){}
 void setPointCloudDisplayMode(PointCloudDisplayMode,bool) override{}
 std::optional<RenderSnapshot> savedSnapshot() const override{return std::nullopt;}
signals:
 void exitEditRequested();
 void mapDirectoryChanged(const QString&);
};
class JsonEditorWidget: public EditorModeWidget {
 Q_OBJECT
public:
 using EditorModeWidget::EditorModeWidget;
 void setAvoidancePreviewEnabled(bool){}
signals:
 void switchProtocolRequested();
};
class PointCloudManager: public QObject {
 Q_OBJECT
public:
 static PointCloudManager& instance(){static PointCloudManager m;return m;}
 bool hasData() const{return false;}
signals:
 void pointCloudLoaded(const QString&,int);
 void pointCloudRemoved(const QString&);
 void allPointCloudsCleared();
};
}
