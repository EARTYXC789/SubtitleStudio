#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include "subtitleitem.hpp"
#include <QVector>
#include "subtitlelookup.hpp"
class QMediaPlayer;
class QTimer;
class TimelineWidget;
class QLabel;

QT_BEGIN_NAMESPACE
namespace Ui {
class MainWindow;
}
QT_END_NAMESPACE

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

private:
    friend struct PlayerChecks; friend struct Week2Checks;
    friend struct Week3Checks;
    friend struct Week4Checks;
    bool videoReady() const;
    void updatePlaybackUiState();
    void setupTimeline();
    void markStart();
    void markEnd();
    void shiftDialog();
    bool shiftTimes(qint64 delta, bool selectedOnly, QString &error);
    void syncSelection();
    TimelineWidget *timeline = nullptr;
    QLabel *timingStatus = nullptr;
    qint64 pendingStart = -1;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void positionSubtitle();
    void setupPlayer();
    void openVideo();
    void syncPosition(qint64 position);
    void seek(qint64 position);
    QMediaPlayer *player = nullptr;
    QTimer *clickTimer = nullptr;
    int pendingRow = -1;
    int activeRow = -1;
    SubtitleLookup lookup;
    void refreshTable();
    void updateState();
    bool confirmChanges();
    bool saveFile(bool saveAs = false);
    void newFile();
    void importFile();
    void addSubtitle();
    void removeSubtitle();
    void editCell(int row, int column);
    void closeEvent(QCloseEvent *event) override;
    QVector<SubtitleItem> subtitles;
    QString currentPath;
    bool modified = false;
    Ui::MainWindow *ui;
};

#endif
