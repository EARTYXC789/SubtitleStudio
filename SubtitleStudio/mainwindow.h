#ifndef MAINWINDOW_H
#define MAINWINDOW_H
#include <QPoint>

#include <QMainWindow>
#include "subtitlemodel.h"
#include <QVector>
#include <QUndoStack>
#include <functional>
#include <memory>
#include <QHash>
#include <QSet>
#include "projectfile.h"
class VideoExporter;
struct ExportVideoTrack;
class QAction;
class QMediaPlayer;
class QTimer;
class QThread;
class TimelineWidget;
class QLabel;
class QComboBox;
class QToolButton;
class QPushButton;
class QFrame;
class QMenu;
class SubtitleEditor;

QT_BEGIN_NAMESPACE
namespace Ui {
class MainWindow;
}
QT_END_NAMESPACE

class VideoPreviewWidget;

// 主視窗擁有字幕與軌道模型，協調選取、播放、復原及專案切換。
class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

private:
    friend class SubtitleEditor;
    std::unique_ptr<SubtitleEditor> subtitleEditor;
    QMenu *trackMenu = nullptr;
    bool trackEditable(quint64 id) const;
    bool canDeleteTrack(quint64 id) const;
    void changeTrack(const QString &label, const SubtitleTrack &track);
    QVector<quint64> selectedCueIds() const;
    void selectCueId(quint64 id, bool toggle = false, bool keepSelection = false);
    friend struct UndoChecks;
    friend struct ProjectChecks;
    QString projectName = QStringLiteral("未命名"), videoPath;
    QString createdWith = QString::fromLatin1(StudioVersion::display);
    qint64 restorePosition = -1;
    bool settingSource = false;
    bool resumeAfterRelink = false;
    SubtitleStyle projectStyle;
    void applySubtitleStyle(const SubtitleStyle &style);
    void changeSubtitleStyle(const SubtitleStyle &style);
    void editSubtitleSize();
    StudioProject projectData() const;
    bool saveProjectTo(const QString &path, QString &error);
    bool loadProjectFrom(const QString &path, QString &error);
    void applyProject(StudioProject project, const QString &path);
    bool importSrtFrom(const QString &path, bool replace, QString &error);
    bool exportSrtTo(const QString &path, QString &error) const;
    void openProject();
    void exportFile();
    void applyVideoSource(const QString &path, qint64 position = 0, bool resume = false);
    void relinkVideo(const QString &path);
    void restorePlaybackPosition();
    QUndoStack *history = nullptr;
    quint64 nextCueId = 1;
    void ensureCueIds();
    void executeEdit(const QString &label, std::function<void()> redo,
                     std::function<void()> undo);
    int cueRow(quint64 id) const;
    void changeCues(const QString &label, const QVector<SubtitleItem> &before,
                    const QVector<SubtitleItem> &after);
    bool insertCue(SubtitleItem cue);
    bool renameTrack(quint64 id, const QString &name);
    friend struct TrackChecks;
    QVector<SubtitleTrack> tracks{{1, QStringLiteral("S1")}};
    quint64 nextTrackId = 2;
    QComboBox *trackSelector = nullptr;
    void refreshTracks();
    void addTrack();
    bool deleteTrack(quint64 id);
    bool moveTrack(quint64 id, int delta);
    bool commitCueEdit(int row, qint64 start, qint64 end, quint64 trackId);
    friend struct PlayerChecks; friend struct Week2Checks;
    friend struct Week3Checks;
    friend struct Week4Checks;
    QSet<int> activeRows, previewRows;
    bool previewDirty = true;
    SubtitleLookup::ActiveCursor frameCursor;
    enum class CaptionView { Playhead, EditingPreview, OutputPreview };
    QSet<int> captionRowsAt(qint64 positionMs, CaptionView view);
    bool cueBefore(int a, int b, const QHash<quint64, int> &trackRanks, bool useDragProposal) const;
    bool followsFrameTimestamp() const;
    void updatePreviews(qint64 position);
    QWidget *fullscreenWindow = nullptr;
    VideoPreviewWidget *preview = nullptr;
    QLabel *previewOverflow = nullptr;
    QToolButton *previewGuides = nullptr;
    void toggleFullscreen();
    void setupEditingActions();
    void editSubtitle();
    void editSubtitleById(quint64 id);
    void addSubtitleAt(qint64 startMs, quint64 trackId);
    void copySubtitles(bool cut = false);
    void refreshClipboard();
    qint64 clipboardEnd = 0;
    int clipboardTracks = 0;
    QVector<SubtitleItem> clipboardItems;
    QVector<SubtitleItem> clipboardCues() const;
    bool canPasteSubtitles(qint64 time, quint64 track) const;
    void pasteSubtitles(qint64 time, quint64 track);
    void splitSubtitle(int row);
    void showTimelineMenu(const QPoint &global, int row, qint64 time, quint64 track);
    int previewRow = -1;
    qint64 dragStart = 0, dragEnd = 0;
    quint64 dragTrack = 1;
    bool videoReady() const;
    void updatePlaybackUiState();
    void setupTimeline();
    void markStart();
    void markEnd();
    void shiftDialog();
    bool shiftTimes(qint64 delta, bool selectedOnly, QString &error);
    void syncSelection();
    void syncPreviewSelection();
    TimelineWidget *timeline = nullptr;
    QLabel *timingStatus = nullptr;
    qint64 pendingStart = -1;
    bool eventFilter(QObject *watched, QEvent *event) override;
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
    void updateCueCells(int row);
    int cueIndexAtTableRow(int tableRow) const;
    int tableRowForCueId(quint64 id) const;
    QVector<int> sortedModelOrder() const;
    bool tableOrderMatchesModel() const;
    QVector<int> tableRowsToModel;
    QHash<quint64, int> cueToTableRow;
    QFrame *mediaAlertBar = nullptr;
    QLabel *mediaAlertLabel = nullptr;
    QPushButton *mediaAlertRelinkButton = nullptr;
    QPushButton *mediaAlertFfmpegButton = nullptr;
    QLabel *fullscreenTimeLabel = nullptr;
    QToolButton *trackVisibleChip = nullptr;
    QToolButton *trackLockedChip = nullptr;
    QToolButton *trackExportChip = nullptr;
    QToolButton *trackStyleButton = nullptr;
    QPushButton *exportToolbarButton = nullptr;
    void updateTrackFlagChips();
    void updateMediaAlertBar();
    void updatePreviewEmptyMessage();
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
    mutable QSet<QString> exportProtectedPaths;
    bool modified = false;
    VideoExporter *exporter = nullptr;
    VideoExporter *mediaProbe = nullptr;
    QThread *mediaProbeThread = nullptr;
    struct MediaInspection;
    std::unique_ptr<MediaInspection> media;
    ExportVideoTrack currentVideoTrack() const;
    void resetMediaInspection();
    void inspectMedia();
    void updateMediaInspectionUi();
    bool verifyLoadedSource();
    QLabel *mediaInspectionState = nullptr;
    void configureFfmpeg();
    QAction *videoExportAction = nullptr;
    void exportVideo();
    Ui::MainWindow *ui;
};

#endif
