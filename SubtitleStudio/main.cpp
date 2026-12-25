#include "mainwindow.h"

#include <QApplication>

int main(int argc, char *argv[])
{
    // 先初始化 QApplication，確保離開事件迴圈後由其最後統一釋放 Qt 資源。
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Subtitle Studio"));
    app.setApplicationVersion(QString::fromLatin1(StudioVersion::display));

    MainWindow window;
    window.show();
    return app.exec();
}
