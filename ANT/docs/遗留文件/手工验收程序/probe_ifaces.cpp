#include <QCoreApplication>
#include <QDebug>
#include <QHostAddress>
#include <QNetworkAddressEntry>
#include <QNetworkInterface>

int main(int argc, char** argv)
{
  QCoreApplication app(argc, argv);
  for (const QNetworkInterface& iface : QNetworkInterface::allInterfaces())
  {
    qInfo().noquote() << "name=" << iface.name() << "| human=" << iface.humanReadableName()
                      << "| type=" << int(iface.type()) << "| flags=" << int(iface.flags())
                      << "| index=" << iface.index();
    for (const QNetworkAddressEntry& entry : iface.addressEntries())
    {
      qInfo().noquote() << "     addr=" << entry.ip().toString()
                        << " prefix=" << entry.prefixLength();
    }
  }
  return 0;
}
