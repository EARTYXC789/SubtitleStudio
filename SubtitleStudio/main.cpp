#include "mainwindow.h"

#include <QApplication>
#include <QLibraryInfo>
#include <QTranslator>

int main(int argc, char *argv[])
{
    // 先初始化 QApplication，確保離開事件迴圈後由其最後統一釋放 Qt 資源。
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Subtitle Studio"));
    app.setApplicationVersion(QString::fromLatin1(StudioVersion::display));

    // 載入 Qt 內建繁體中文翻譯，使色盤、字型選擇器、訊息框按鈕與文字輸入右鍵選單皆以中文顯示。
    QTranslator qtTranslator;
    const QString qtTranslationsDir = QLibraryInfo::path(QLibraryInfo::TranslationsPath);
    if (qtTranslator.load(QStringLiteral("qtbase_zh_TW"), qtTranslationsDir)
        || qtTranslator.load(QStringLiteral("qtbase_zh_TW"),
                             QCoreApplication::applicationDirPath() + QStringLiteral("/translations"))) {
        app.installTranslator(&qtTranslator);
    }

    MainWindow window;
    window.show();
    return app.exec();
}
