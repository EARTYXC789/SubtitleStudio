#include "mainwindow.h"

#include <QApplication>

int main(int argc, char *argv[])
{
    // 先建立 QApplication，離開事件迴圈後也由它最後釋放 Qt 應用程式資源。
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Subtitle Studio"));
    app.setApplicationVersion(QString::fromLatin1(StudioVersion::display));
    MainWindow window;
    window.show();
    return app.exec();
}
