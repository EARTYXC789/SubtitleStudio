#include "mainwindow.h"
#include "videopreviewwidget.h"

#include <QAction>
#include <QApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QMediaPlayer>
#include <QPainter>
#include <QScrollBar>
#include <QSplitter>
#include <QTableWidget>
#include <QThread>
#include <QToolButton>
#include <QUrl>
#include <QVideoSink>
#include <cstdlib>

static void check(bool ok, const char *message)
{
    if (!ok) {
        qCritical() << message;
        std::exit(1);
    }
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    MainWindow window;
    window.show();

    auto *split = window.findChild<QSplitter *>(QStringLiteral("editorSplitter"));
    auto *video = window.findChild<VideoPreviewWidget *>(QStringLiteral("videoWidget"));
    auto *table = window.findChild<QTableWidget *>(QStringLiteral("subtitleTable"));
    auto *preview = window.findChild<QWidget *>(QStringLiteral("previewPanel"));
    auto *panel = window.findChild<QWidget *>(QStringLiteral("subtitlePanel"));
    auto *timeline = window.findChild<QWidget *>(QStringLiteral("timelinePanel"));

    check(split && video && table && preview && panel && timeline, "widgets exist");
    check(split->count() == 2 && !split->childrenCollapsible(), "splitter preserves both panels");

    // 1. 驗證不同視窗解析度與分割比例下的 16:9 預覽、左右並排面板及全寬時間軸幾何關係
    const QSize testSizes[]{
        QSize(1120, 820),
        QSize(760, 640),
        QSize(1600, 900),
        QSize(900, 1100)
    };
    for (const QSize &size : testSizes) {
        window.resize(size);
        app.processEvents();
        for (const double fraction : {0.6, 0.4, 0.75}) {
            split->setSizes({int(split->width() * fraction), int(split->width() * (1.0 - fraction))});
            app.processEvents();
            check(qAbs(video->width() * 9 - video->height() * 16) <= 16, "16:9 preview rounding");
            check(preview->mapToGlobal(QPoint(preview->width(), 0)).x() <= panel->mapToGlobal(QPoint()).x(),
                  "panels side by side");
            check(timeline->geometry().top() > split->geometry().bottom(), "timeline below both panels");
            check(timeline->width() == split->width(), "full width timeline");
            check(table->height() > panel->height() / 2, "table fills right panel");
            check(video->parentWidget()->rect().contains(video->geometry()), "video fits surface");
        }
    }

    window.resize(1120, 820);
    split->setSizes({600, 400});
    app.processEvents();
    const QList<int> sizes = split->sizes();
    check(qAbs(double(sizes[0]) / (sizes[0] + sizes[1]) - 0.6) < 0.05, "60:40 available");

    // 2. 驗證合成旋轉／BottomToTop 裁切影格、非零容器起點扣除與多倍數 DPR 邏輯座標一致性
    QVideoFrameFormat format(QSize(160, 108), QVideoFrameFormat::Format_RGBA8888);
    format.setViewport(QRect(0, 4, 160, 100));
    format.setScanLineDirection(QVideoFrameFormat::BottomToTop);

    QVideoFrame frame(format);
    check(frame.map(QVideoFrame::WriteOnly), "synthetic frame maps");
    QImage pixels(frame.bits(0), frame.width(), frame.height(), frame.bytesPerLine(0),
                  QImage::Format_RGBA8888);
    pixels.fill(Qt::red);
    pixels = {};
    frame.unmap();

    constexpr qint64 originUs = 4999123;
    qint64 framePts = 1000;
#if QT_VERSION < QT_VERSION_CHECK(6, 8, 0)
    const QByteArray backend = qgetenv("QT_MEDIA_BACKEND").toLower();
    if (backend.isEmpty() || backend == "ffmpeg") {
        framePts += originUs;
    }
#endif
    frame.setStartTime(framePts);
    video->setFrameClockOrigin(originUs, true);

#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
    frame.setRotation(static_cast<QtVideo::Rotation>(90));
#else
    frame.setRotationAngle(static_cast<QVideoFrame::RotationAngle>(90));
#endif

    video->setCaptions({{QStringLiteral("字幕"), Qt::cyan}});
    video->videoSink()->setVideoFrame(frame);

    QElapsedTimer rendering;
    rendering.start();
    while (video->videoRect().isEmpty() && rendering.elapsed() < 3000) {
        app.processEvents();
        QThread::msleep(10);
    }

    const QRectF fit = video->videoRect();
    check(video->presentedPosition() == 1, "a non-zero source origin is applied at most once");
    check(!fit.isEmpty() && fit == SubtitleRenderer::fit(video->rect(), 100.0 / 160.0),
          "rotated, cropped portrait frame fits the landscape container");

    for (const qreal dpr : {1.0, 1.25, 1.5, 2.0}) {
        QImage composed(video->size() * dpr, QImage::Format_ARGB32_Premultiplied);
        composed.setDevicePixelRatio(dpr);
        QPainter painter(&composed);
        video->render(&painter);
        painter.end();

        check(composed.pixelColor(1, 1) == QColor(Qt::black)
                  && composed.pixelColor(qRound(fit.center().x() * dpr), qRound((fit.y() + 3) * dpr)) == QColor(Qt::red),
              "video and letterbox are rendered in logical coordinates at each DPR");
        check(video->videoRect() == fit
                  && video->captionLayout().boxes.size() == 1
                  && QRectF(QPointF(), video->captionLayout().reference).contains(video->captionLayout().boxes.first().rect),
              "caption geometry stays in the logical Fit rectangle at each DPR");
    }

    // 3. 驗證編輯外框開關與探測 DAR 覆寫優先級
    auto *guides = window.findChild<QToolButton *>(QStringLiteral("previewGuides"));
    check(guides && guides->isChecked(), "editing guides switch is available");
    const QRectF guideBox = video->captionLayout().boxes.first().rect;
    const QImage withGuides = video->grab().toImage();
    guides->click();
    const QImage outputOnly = video->grab().toImage();
    check(!video->showsEditingGuides()
              && video->captionLayout().boxes.first().rect == guideBox
              && withGuides != outputOnly,
          "output preview hides guides without changing subtitle layout");

    video->setDisplayAspect(4.0 / 3.0);
    check(video->videoRect() == SubtitleRenderer::fit(video->rect(), 4.0 / 3.0),
          "authoritative DAR takes precedence over the rotated raster aspect");
    video->setDisplayAspect(0.0);

    // 4. 驗證載入影片後的五欄清單新增與編輯功能
    auto *fixturePlayer = window.findChild<QMediaPlayer *>(QStringLiteral("mediaPlayer"));
    fixturePlayer->setSource(QUrl::fromLocalFile(QStringLiteral(TEST_DATA_DIR "/week2_fixture.mp4")));

    QElapsedTimer loading;
    loading.start();
    while ((!fixturePlayer->isSeekable() || fixturePlayer->duration() == 0) && loading.elapsed() < 8000) {
        app.processEvents();
        QThread::msleep(10);
    }
    app.processEvents();
    check(fixturePlayer->isSeekable(), "video prerequisite loaded");

    window.findChild<QAction *>(QStringLiteral("actionAddCue"))->trigger();
    check(table->columnCount() == 5 && table->rowCount() == 1, "existing add and columns");
    table->item(0, 3)->setText(QString::fromUtf8("GUI remake 測試字幕"));
    check(table->item(0, 3)->text().contains(QStringLiteral("GUI remake")), "editing retained");

    if (argc > 1 && QString::fromLocal8Bit(argv[1]) == QLatin1String("--screenshot")) {
        table->horizontalScrollBar()->setValue(0);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        fixturePlayer->setSource(QUrl::fromLocalFile(QStringLiteral(TEST_DATA_DIR "/week2_fixture.mp4")));
        fixturePlayer->play();
        for (int i = 0; i < 30; ++i) {
            app.processEvents();
            QThread::msleep(30);
        }
        fixturePlayer->pause();
#endif
        app.processEvents();
        QThread::msleep(300);
        app.processEvents();
        check(window.grab().save(QStringLiteral("gui-remake.png")), "screenshot saved");
    }

    qInfo() << "GUI layout checks passed";
    return 0;
}
