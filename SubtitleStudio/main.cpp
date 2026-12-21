#include "mainwindow.h"

#include <QApplication>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Subtitle Studio"));
    app.setApplicationVersion(QString::fromLatin1(StudioVersion::display));
    MainWindow window;
    window.show();
    return app.exec();
}
