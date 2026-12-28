#include "mock.h"
#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <QTimer>
#include <QDialog>
#include <cstdio>
#include "forklift_nav_deploy/ui/editor_protocol_host.h"
#include "forklift_nav_deploy/version.h"
using namespace forklift_nav;
int main(int argc, char** argv) {
 QApplication app(argc,argv);
 QTemporaryDir temp;
 app.setOrganizationName("test");
 app.setApplicationName("editor-host");
 QSettings::setDefaultFormat(QSettings::IniFormat);
 QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp.path());
 EditorProtocolHost host;
 host.resize(1200,700);
 host.show();
 for(int i=0;i<2;i++){
   auto* b=host.findChild<QPushButton*>("protocolVersionHelp");
   auto* save=host.findChild<QPushButton*>("protocolSave");
   if(b||!save||!save->isVisible()) return 2;
   auto protocol=host.activeProtocol();
   if((protocol==EditorProtocolHost::Protocol::Txt)!=(i==0))return 3;
   auto* page=i?static_cast<EditorModeWidget*>(host.findChild<JsonEditorWidget*>()):host.findChild<EditorModeWidget*>();
   if(!page||page->saves!=0)return 7;
   save->click();
   if(page->saves!=1)return 8;
   host.findChild<QPushButton*>("protocolSwitch")->click();
 }
 std::puts("editor_protocol_host both modes: OK (test doubles for ROS pages and point cloud manager)");
}
