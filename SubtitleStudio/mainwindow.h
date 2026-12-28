#pragma once

#include "projectfile.h"
#include "subtitlemodel.h"

#include <QHash>
#include <QMainWindow>
#include <QPoint>
#include <QSet>
#include <QUndoStack>
#include <QVector>
#include <functional>
#include <memory>

class QAction;
class QCloseEvent;
class QComboBox;
class QEvent;
class QFrame;
class QLabel;
class QMediaPlayer;
class QMenu;
class QPushButton;
class QThread;
class QTimer;
class QToolButton;
class SubtitleEditor;
class TimelineWidget;
class VideoExporter;
class VideoPreviewWidget;
struct ExportVideoTrack;

QT_BEGIN_NAMESPACE
namespace Ui {
class MainWindow;
}
QT_END_NAMESPACE

// ============================================================================
// MainWindow：字幕與軌道模型擁有者，協調檢視排序、播放、時間軸、復原歷史與影音匯出
// ============================================================================

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private:
    friend class SubtitleEditor;
    friend struct UndoChecks;
    friend struct ProjectChecks;
    friend struct TrackChecks;
    friend struct PlayerChecks;
    friend struct Week2Checks;
    friend struct Week3Checks;
    friend struct Week4Checks;

    enum class CaptionView {
        Playhead,
        EditingPreview,
        OutputPreview
    };

    struct MediaInspection;

    // ------------------------------------------------------------------------
    // 初始化與介面狀態同步
    // ------------------------------------------------------------------------
    void setupPlayer();
    void setupTimeline();
    void setupEditingActions();
    void updateState();
    void updatePlaybackUiState();
    void updateTrackFlagChips();
    void updateMediaAlertBar();
    void updatePreviewEmptyMessage();

    // ------------------------------------------------------------------------
    // 專案持久化、SRT 匯入匯出與影片來源連結
    // ------------------------------------------------------------------------
    bool confirmChanges();
    bool saveFile(bool saveAs = false);
    void newFile();
    void openProject();
    void importFile();
    void exportFile();
    void openVideo();

    StudioProject projectData() const;
    bool saveProjectTo(const QString &path, QString &error);
    bool loadProjectFrom(const QString &path, QString &error);
    void applyProject(StudioProject project, const QString &path);
    bool importSrtFrom(const QString &path, bool replace, QString &error);
    bool exportSrtTo(const QString &path, QString &error) const;

    void applyVideoSource(const QString &path, qint64 position = 0, bool resume = false);
    void relinkVideo(const QString &path);
    void restorePlaybackPosition();

    // ------------------------------------------------------------------------
    // 檢視層時間排序映射、表格更新與字幕增刪修
    // ------------------------------------------------------------------------
    void refreshTable();
    void updateCueCells(int row);
    int cueRow(quint64 id) const;
    int cueIndexAtTableRow(int tableRow) const;
    int tableRowForCueId(quint64 id) const;
    QVector<int> sortedModelOrder() const;
    bool tableOrderMatchesModel() const;

    void ensureCueIds();
    void executeEdit(const QString &label, std::function<void()> redo, std::function<void()> undo);
    void changeCues(const QString &label,
                    const QVector<SubtitleItem> &before,
                    const QVector<SubtitleItem> &after);
    bool insertCue(SubtitleItem cue);
    bool commitCueEdit(int row, qint64 start, qint64 end, quint64 trackId);

    void addSubtitle();
    void addSubtitleAt(qint64 startMs, quint64 trackId);
    void removeSubtitle();
    void editCell(int row, int column);
    void editSubtitle();
    void editSubtitleById(quint64 id);
    void splitSubtitle(int row);

    // ------------------------------------------------------------------------
    // 多區域穩定 ID 選取同步、剪貼簿與快速打軸／批次平移
    // ------------------------------------------------------------------------
    QVector<quint64> selectedCueIds() const;
    void selectCueId(quint64 id, bool toggle = false, bool keepSelection = false);
    void syncSelection();
    void syncPreviewSelection();

    void copySubtitles(bool cut = false);
    void refreshClipboard();
    QVector<SubtitleItem> clipboardCues() const;
    bool canPasteSubtitles(qint64 time, quint64 track) const;
    void pasteSubtitles(qint64 time, quint64 track);
    void showTimelineMenu(const QPoint &global, int row, qint64 time, quint64 track);

    void markStart();
    void markEnd();
    void shiftDialog();
    bool shiftTimes(qint64 delta, bool selectedOnly, QString &error);

    // ------------------------------------------------------------------------
    // 軌道管理與專案字幕樣式
    // ------------------------------------------------------------------------
    bool trackEditable(quint64 id) const;
    bool canDeleteTrack(quint64 id) const;
    void refreshTracks();
    void addTrack();
    bool deleteTrack(quint64 id);
    bool moveTrack(quint64 id, int delta);
    bool renameTrack(quint64 id, const QString &name);
    void changeTrack(const QString &label, const SubtitleTrack &track);

    void applySubtitleStyle(const SubtitleStyle &style);
    void changeSubtitleStyle(const SubtitleStyle &style);
    void editSubtitleSize();

    // ------------------------------------------------------------------------
    // 播放同步、雙模式預覽組裝與全螢幕切換
    // ------------------------------------------------------------------------
    bool videoReady() const;
    bool followsFrameTimestamp() const;
    void syncPosition(qint64 position);
    void seek(qint64 position);
    QSet<int> captionRowsAt(qint64 positionMs, CaptionView view);
    bool cueBefore(int a, int b, const QHash<quint64, int> &trackRanks, bool useDragProposal) const;
    void updatePreviews(qint64 position);
    void toggleFullscreen();

    // ------------------------------------------------------------------------
    // 背景媒體探測與 MP4 影片輸出
    // ------------------------------------------------------------------------
    ExportVideoTrack currentVideoTrack() const;
    void resetMediaInspection();
    void inspectMedia();
    void updateMediaInspectionUi();
    bool verifyLoadedSource();
    void configureFfmpeg();
    void autoSubtitle();
    void exportVideo();

    // ------------------------------------------------------------------------
    // 成員資料（模型、歷史堆疊、查找索引與介面元件指標）
    // ------------------------------------------------------------------------
    Ui::MainWindow *ui = nullptr;
    std::unique_ptr<SubtitleEditor> subtitleEditor;
    QUndoStack *history = nullptr;

    QString projectName = QStringLiteral("未命名");
    QString currentPath;
    QString videoPath;
    QString createdWith = QString::fromLatin1(StudioVersion::display);
    mutable QSet<QString> exportProtectedPaths;
    bool modified = false;

    QVector<SubtitleItem> subtitles;
    QVector<SubtitleTrack> tracks{{1, QStringLiteral("S1")}};
    SubtitleStyle projectStyle;
    quint64 nextCueId = 1;
    quint64 nextTrackId = 2;

    QVector<int> tableRowsToModel;
    QHash<quint64, int> cueToTableRow;
    SubtitleLookup lookup;
    SubtitleLookup::ActiveCursor frameCursor;

    QSet<int> activeRows;
    QSet<int> previewRows;
    bool previewDirty = true;
    bool previewCachedEditing = true;
    int previewCachedDraftRow = -1;
    qint64 previewCachedDraftStart = 0;
    quint64 previewCachedDraftTrack = 0;

    int previewRow = -1;
    qint64 dragStart = 0;
    qint64 dragEnd = 0;
    quint64 dragTrack = 1;

    qint64 clipboardEnd = 0;
    int clipboardTracks = 0;
    QVector<SubtitleItem> clipboardItems;

    QMediaPlayer *player = nullptr;
    QTimer *clickTimer = nullptr;
    int pendingRow = -1;
    int activeRow = -1;
    qint64 pendingStart = -1;
    qint64 restorePosition = -1;
    bool settingSource = false;
    bool resumeAfterRelink = false;

    VideoPreviewWidget *preview = nullptr;
    TimelineWidget *timeline = nullptr;
    QWidget *fullscreenWindow = nullptr;
    QLabel *fullscreenTimeLabel = nullptr;
    QLabel *previewOverflow = nullptr;
    QToolButton *previewGuides = nullptr;
    QLabel *timingStatus = nullptr;

    QMenu *trackMenu = nullptr;
    QComboBox *trackSelector = nullptr;
    QToolButton *trackVisibleChip = nullptr;
    QToolButton *trackLockedChip = nullptr;
    QToolButton *trackExportChip = nullptr;
    QToolButton *trackStyleButton = nullptr;
    QPushButton *exportToolbarButton = nullptr;

    QFrame *mediaAlertBar = nullptr;
    QLabel *mediaAlertLabel = nullptr;
    QPushButton *mediaAlertRelinkButton = nullptr;
    QPushButton *mediaAlertFfmpegButton = nullptr;

    VideoExporter *exporter = nullptr;
    VideoExporter *mediaProbe = nullptr;
    QThread *mediaProbeThread = nullptr;
    std::unique_ptr<MediaInspection> media;
    QLabel *mediaInspectionState = nullptr;
    QAction *videoExportAction = nullptr;
    QAction *autoSubtitleAction = nullptr;
};
