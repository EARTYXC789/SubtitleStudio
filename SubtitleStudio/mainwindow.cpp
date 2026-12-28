#include "mainwindow.h"
#include "autosubtitle.h"
#include "studiotheme.h"
#include "subtitleeditor.h"
#include "subtitlemodel.h"
#include "timelinewidget.h"
#include "videoexporter.h"
#include "videopreviewwidget.h"

#ifdef SUBTITLESTUDIO_QMAKE_BUILD
#include <generated-ui/ui_exportvideodialog.h>
#include <generated-ui/ui_ffmpegconfigdialog.h>
#include <generated-ui/ui_mainwindow.h>
#include <generated-ui/ui_shifttimedialog.h>
#else
#include <ui_exportvideodialog.h>
#include <ui_ffmpegconfigdialog.h>
#include <ui_mainwindow.h>
#include <ui_shifttimedialog.h>
#endif

#include <QAction>
#include <QApplication>
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QAudioOutput>
#endif
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMediaMetaData>
#include <QMediaPlayer>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPalette>
#include <QPlainTextEdit>
#include <QProgressDialog>
#include <QPushButton>
#include <QScreen>
#include <QSettings>
#include <QSignalBlocker>
#include <QSlider>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QTextEdit>
#include <QThread>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QUndoCommand>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <climits>
#include <cmath>
#include <optional>
#include <tuple>
#include <utility>

namespace {

constexpr const char *cueClipboardMime = "application/x-subtitlestudio-cues+json";
constexpr quint64 maxAllocatableId = 9007199254740991ULL;

qint64 defaultCueEndMs(qint64 startMs, qint64 videoDurationMs)
{
    constexpr qint64 defaultDurationMs = 2000;
    constexpr qint64 latestSrtTimeMs = SubtitleTimePolicy::limit - 1;
    // 先限制起點再加上預設 2 秒長度，避免極端毫秒值相加溢位。
    const qint64 boundedStartMs = qMin(startMs, latestSrtTimeMs);
    const qint64 latestEndMs = qMin(videoDurationMs, latestSrtTimeMs);
    return qMin(boundedStartMs + defaultDurationMs, latestEndMs);
}

SubtitleStyle loadDefaultProjectStyle()
{
    SubtitleStyle style;
    style.family = SubtitleStyles::automaticFontFamily;
    style.size = SubtitleStyles::defaultCueSize;
    style.weight = SubtitleStyles::defaultCueWeight;
    bool valid = false;
    const int savedSize = QSettings().value(QStringLiteral("subtitle/fontSize1080"), style.size).toInt(&valid);
    if (valid && savedSize >= 12 && savedSize <= 96) {
        style.size = savedSize;
    }
    return style;
}

// 復原命令僅捕捉受影響的資料值與穩定 ID，不保存 QTableWidgetItem 指標，避免整表刷新後懸空。
class EditCommand final : public QUndoCommand {
public:
    EditCommand(const QString &label, std::function<void()> redoOp, std::function<void()> undoOp)
        : QUndoCommand(label)
        , forward(std::move(redoOp))
        , backward(std::move(undoOp))
    {
    }

    void redo() override { forward(); }
    void undo() override { backward(); }

private:
    std::function<void()> forward;
    std::function<void()> backward;
};

// 表格軌道欄編輯代理：下拉項目以穩定 Track ID 為值，相容 Schema 1 同名舊軌道。
class TrackDelegate final : public QStyledItemDelegate {
public:
    TrackDelegate(const QVector<SubtitleTrack> *tracks, QObject *parent)
        : QStyledItemDelegate(parent)
        , tracks(tracks)
    {
    }

    QWidget *createEditor(QWidget *parent,
                          const QStyleOptionViewItem &,
                          const QModelIndex &) const override
    {
        auto *combo = new QComboBox(parent);
        for (const SubtitleTrack &track : *tracks) {
            combo->addItem(subtitleTrackLabel(track), QVariant::fromValue(track.id));
        }
        return combo;
    }

    void setEditorData(QWidget *editor, const QModelIndex &index) const override
    {
        auto *combo = static_cast<QComboBox *>(editor);
        combo->setCurrentIndex(combo->findData(index.data(Qt::UserRole)));
    }

    void setModelData(QWidget *editor,
                      QAbstractItemModel *model,
                      const QModelIndex &index) const override
    {
        // 單次寫入 UserRole 觸發 editCell 提交軌道 ID，顯示文字由 updateCueCells 同步回填。
        const auto *combo = static_cast<QComboBox *>(editor);
        model->setData(index, combo->currentData(), Qt::UserRole);
    }

private:
    const QVector<SubtitleTrack> *tracks = nullptr;
};

} // namespace

// 背景 ffprobe 媒體探測狀態：以遞增 revision 隔離換片或串流切換前後的非同步結果。
struct MainWindow::MediaInspection {
    quint64 revision = 1;
    quint64 attemptedRevision = 0;
    bool running = false;
    std::optional<ExportVideoTrack> track;
    std::optional<ExportMediaInfo> info;
    std::optional<SourceFileSnapshot> loadedSource;
    QString requestPath;
    QString error;
};

// ============================================================================
// MainWindow 建構、工具列／選單組裝與解構清理
// ============================================================================

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
{
    qApp->setStyle(QStringLiteral("Fusion"));
    qApp->setPalette(StudioTheme::palette());
    ui->setupUi(this);
    setStyleSheet(StudioTheme::styleSheet());

    ui->previewAspectContainer->setContent(ui->videoSurface);
    ui->workspaceSplitter->setStretchFactor(0, 3);
    ui->workspaceSplitter->setStretchFactor(1, 1);
    ui->workspaceSplitter->setSizes({580, 190});
    ui->editorSplitter->setStretchFactor(0, 3);
    ui->editorSplitter->setStretchFactor(1, 2);
    ui->editorSplitter->setSizes({660, 440});

    // 建立前景輸出器與獨立執行緒的背景來源探測器
    exporter = new VideoExporter(this);
    media = std::make_unique<MediaInspection>();
    mediaProbeThread = new QThread(this);
    mediaProbe = new VideoExporter;
    mediaProbe->moveToThread(mediaProbeThread);
    connect(mediaProbeThread, &QThread::finished, mediaProbe, &QObject::deleteLater);
    qRegisterMetaType<ExportMediaInfo>();

    connect(mediaProbe, &VideoExporter::inspectionFinished, this,
            [this](quint64 revision, const ExportMediaInfo &info, const QString &error) {
        if (revision != media->attemptedRevision) {
            return;
        }
        media->running = false;

        if (revision == media->revision
            && videoReady()
            && media->requestPath == videoPath
            && player->source() == QUrl::fromLocalFile(videoPath)
            && media->track
            && currentVideoTrack() == *media->track) {
            if (!media->loadedSource
                || VideoExporter::sourceSnapshot(videoPath) != *media->loadedSource
                || (info.source.isValid() && *media->loadedSource != info.source)) {
                media->error = tr("來源檔案已變更，請重新連結影片後再輸出。");
            } else if (!info.source.isValid()) {
                media->error = error.isEmpty() ? tr("無法確認來源影片資訊。") : error;
            } else {
                media->info = info;
                preview->setDisplayAspect(info.displayAspect);
                preview->setFrameClockOrigin(info.originUs, info.hasOrigin);
            }
        }
        updateMediaInspectionUi();
        QTimer::singleShot(0, this, &MainWindow::inspectMedia);
    }, Qt::QueuedConnection);
    mediaProbeThread->start();

    ui->fileMenu->addAction(tr("設定 FFmpeg／重新讀取影片資訊…"), this, &MainWindow::configureFfmpeg);
    ui->subtitleMenu->addAction(tr("專案字幕字級…"), this, &MainWindow::editSubtitleSize);
    autoSubtitleAction = ui->subtitleMenu->addAction(tr("自動產生字幕（語音辨識）…"),
                                                      this, &MainWindow::autoSubtitle);
    autoSubtitleAction->setObjectName(QStringLiteral("actionAutoSubtitle"));
    autoSubtitleAction->setEnabled(false);
    connect(exporter, &VideoExporter::finished, this, [this]() { updatePlaybackUiState(); });

    videoExportAction = ui->fileMenu->addAction(tr("輸出影片…"));
    videoExportAction->setObjectName(QStringLiteral("actionExportVideo"));
    videoExportAction->setEnabled(false);
    connect(videoExportAction, &QAction::triggered, this, &MainWindow::exportVideo);

    mediaInspectionState = new QLabel(this);
    mediaInspectionState->setObjectName(QStringLiteral("mediaInspectionState"));
    ui->statusBar->addPermanentWidget(mediaInspectionState);
    mediaInspectionState->hide();

    setupPlayer();
    qApp->installEventFilter(this);
    setupTimeline();

    // 初始化 200 筆上限的文件復原歷史堆疊
    history = new QUndoStack(this);
    history->setUndoLimit(200);
    const auto syncDirtyFromHistory = [this]() {
        modified = !history->isClean();
        updateState();
    };
    connect(history, &QUndoStack::indexChanged, this, syncDirtyFromHistory);
    connect(history, &QUndoStack::cleanChanged, this, syncDirtyFromHistory);

    auto *saveAs = new QAction(tr("另存專案"), this);
    saveAs->setObjectName(QStringLiteral("actionSaveAs"));
    saveAs->setShortcut(QKeySequence::SaveAs);
    ui->fileMenu->addAction(saveAs);

    auto *editAction = new QAction(tr("修改多行字幕"), this);
    editAction->setObjectName(QStringLiteral("actionEditCue"));
    ui->subtitleMenu->addAction(editAction);

    auto *toolbar = addToolBar(tr("字幕工具列"));
    toolbar->setObjectName(QStringLiteral("subtitleToolBar"));

    auto *editMenu = new QMenu(tr("編輯"), menuBar());
    menuBar()->insertMenu(ui->subtitleMenu->menuAction(), editMenu);

    QAction *undo = history->createUndoAction(this, tr("復原"));
    QAction *redo = history->createRedoAction(this, tr("重做"));
    undo->setObjectName(QStringLiteral("actionUndo"));
    redo->setObjectName(QStringLiteral("actionRedo"));
    undo->setShortcut(QKeySequence::Undo);
    redo->setShortcuts({
        QKeySequence(Qt::CTRL | Qt::Key_Y),
        QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z)
    });

    editMenu->addActions({undo, redo});
    preview->addAction(undo);
    preview->addAction(redo);

    ui->actionNew->setShortcut(QKeySequence::New);
    ui->actionImport->setShortcut(QKeySequence());
    ui->actionNew->setText(tr("新增專案"));
    ui->newButton->setText(tr("新增專案"));
    ui->actionSave->setText(tr("儲存專案"));
    ui->saveButton->setText(tr("儲存專案"));
    ui->actionSave->setShortcut(QKeySequence::Save);
    ui->actionImport->setText(tr("匯入 SRT 字幕"));
    ui->importButton->setText(tr("匯入 SRT"));
    ui->actionOpen->setText(tr("開啟或重新連結影片"));
    ui->actionOpen->setShortcut(QKeySequence());

    auto *openProjectAction = new QAction(tr("開啟專案"), this);
    openProjectAction->setObjectName(QStringLiteral("actionOpenProject"));
    openProjectAction->setShortcut(QKeySequence::Open);
    ui->fileMenu->insertAction(ui->actionSave, openProjectAction);
    connect(openProjectAction, &QAction::triggered, this, &MainWindow::openProject);

    auto *exportSrtAction = new QAction(tr("匯出 SRT 字幕"), this);
    exportSrtAction->setObjectName(QStringLiteral("actionExportSrt"));
    ui->fileMenu->addAction(exportSrtAction);
    connect(exportSrtAction, &QAction::triggered, this, &MainWindow::exportFile);

    connect(ui->actionNew, &QAction::triggered, this, &MainWindow::newFile);
    connect(ui->actionImport, &QAction::triggered, this, &MainWindow::importFile);
    connect(ui->actionSave, &QAction::triggered, this, [this]() { saveFile(); });
    connect(saveAs, &QAction::triggered, this, [this]() { saveFile(true); });
    connect(ui->actionAddCue, &QAction::triggered, this, &MainWindow::addSubtitle);
    connect(ui->actionRemoveCue, &QAction::triggered, this, &MainWindow::removeSubtitle);

    connect(ui->newButton, &QPushButton::clicked, ui->actionNew, &QAction::trigger);
    connect(ui->importButton, &QPushButton::clicked, ui->actionImport, &QAction::trigger);
    connect(ui->saveButton, &QPushButton::clicked, ui->actionSave, &QAction::trigger);
    connect(ui->addCueButton, &QPushButton::clicked, ui->actionAddCue, &QAction::trigger);
    connect(ui->removeCueButton, &QPushButton::clicked, ui->actionRemoveCue, &QAction::trigger);
    connect(editAction, &QAction::triggered, this, &MainWindow::editSubtitle);

    // 設定字幕清單：邏輯欄位保留 0..4，視覺欄位透過 moveSection(4, 1) 呈現「編號 | 軌道 | 開始 | 結束 | 字幕內容」
    ui->subtitleTable->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    ui->subtitleTable->setColumnCount(5);
    ui->subtitleTable->setHorizontalHeaderItem(4, new QTableWidgetItem(tr("軌道")));
    ui->subtitleTable->setSortingEnabled(false);
    ui->subtitleTable->setItemDelegateForColumn(4, new TrackDelegate(&tracks, ui->subtitleTable));
    ui->subtitleTable->setSelectionMode(QAbstractItemView::ExtendedSelection);

    QHeaderView *tableHeader = ui->subtitleTable->horizontalHeader();
    tableHeader->setStretchLastSection(false);
    tableHeader->setSectionResizeMode(QHeaderView::Interactive);
    tableHeader->setSectionResizeMode(3, QHeaderView::Stretch);
    tableHeader->moveSection(4, 1);

    ui->subtitleTable->setColumnWidth(0, 42);
    ui->subtitleTable->setColumnWidth(4, 64);
    ui->subtitleTable->setColumnWidth(1, 114);
    ui->subtitleTable->setColumnWidth(2, 114);

    connect(ui->subtitleTable, &QTableWidget::cellChanged, this, &MainWindow::editCell);
    const auto resumeHighlightAfterEdit = [this]() {
        // 待儲存格編輯器完全關閉後再恢復播放高亮列，即使影片暫停也能即時刷新。
        QTimer::singleShot(0, this, [this]() { syncPosition(player->position()); });
    };
    connect(ui->subtitleTable->itemDelegate(), &QAbstractItemDelegate::closeEditor,
            this, resumeHighlightAfterEdit);
    connect(ui->subtitleTable->itemDelegateForColumn(4), &QAbstractItemDelegate::closeEditor,
            this, resumeHighlightAfterEdit);

    setupEditingActions();
    subtitleEditor = std::make_unique<SubtitleEditor>(*this, ui->subtitleMenu, trackMenu);

    // 組裝上方精簡圖示工具列與滑出式快捷字體樣式列
    toolbar->setToolButtonStyle(Qt::ToolButtonIconOnly);
    toolbar->setIconSize(QSize(16, 16));
    toolbar->setMovable(false);
    toolbar->clear();

    openProjectAction->setIcon(StudioIcons::icon(StudioIcons::Glyph::Open));
    ui->actionSave->setIcon(StudioIcons::icon(StudioIcons::Glyph::Save));
    ui->actionOpen->setIcon(StudioIcons::icon(StudioIcons::Glyph::Video));
    undo->setIcon(StudioIcons::icon(StudioIcons::Glyph::Undo));
    redo->setIcon(StudioIcons::icon(StudioIcons::Glyph::Redo));
    ui->actionAddCue->setIcon(StudioIcons::icon(StudioIcons::Glyph::Add));
    ui->actionRemoveCue->setIcon(StudioIcons::icon(StudioIcons::Glyph::Remove));
    if (auto *split = findChild<QAction *>(QStringLiteral("actionSplitCue"))) {
        split->setIcon(StudioIcons::icon(StudioIcons::Glyph::Split));
    }
    if (auto *cueStyle = findChild<QAction *>(QStringLiteral("actionCueStyle"))) {
        cueStyle->setIcon(StudioIcons::icon(StudioIcons::Glyph::Style));
    }
    if (auto *place = findChild<QAction *>(QStringLiteral("actionCuePlacement"))) {
        place->setIcon(StudioIcons::icon(StudioIcons::Glyph::Placement));
    }
    if (auto *snap = findChild<QAction *>(QStringLiteral("actionVisualSnapping"))) {
        snap->setIcon(StudioIcons::icon(StudioIcons::Glyph::Snap));
    }
    videoExportAction->setIcon(StudioIcons::icon(StudioIcons::Glyph::Export));

    toolbar->addAction(openProjectAction);
    toolbar->addAction(ui->actionSave);
    toolbar->addAction(ui->actionOpen);
    toolbar->addSeparator();
    toolbar->addAction(undo);
    toolbar->addAction(redo);
    toolbar->addSeparator();
    toolbar->addAction(ui->actionAddCue);
    toolbar->addAction(ui->actionRemoveCue);
    if (auto *split = findChild<QAction *>(QStringLiteral("actionSplitCue"))) {
        toolbar->addAction(split);
    }
    toolbar->addSeparator();
    if (auto *cueStyle = findChild<QAction *>(QStringLiteral("actionCueStyle"))) {
        toolbar->addAction(cueStyle);
    }
    if (auto *place = findChild<QAction *>(QStringLiteral("actionCuePlacement"))) {
        toolbar->addAction(place);
    }
    if (auto *snap = findChild<QAction *>(QStringLiteral("actionVisualSnapping"))) {
        toolbar->addAction(snap);
    }

    auto *tbSpacer = new QWidget(toolbar);
    tbSpacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    QAction *spacerAction = toolbar->addWidget(tbSpacer);
    subtitleEditor->attachQuickBar(toolbar, spacerAction);

    exportToolbarButton = new QPushButton(tr("輸出 MP4…"), toolbar);
    exportToolbarButton->setObjectName(QStringLiteral("exportToolbarButton"));
    exportToolbarButton->setProperty("emphasis", QStringLiteral("primary"));
    exportToolbarButton->setIcon(StudioIcons::icon(StudioIcons::Glyph::Export));
    exportToolbarButton->setEnabled(false);
    connect(exportToolbarButton, &QPushButton::clicked, videoExportAction, &QAction::trigger);
    toolbar->addWidget(exportToolbarButton);

    for (QAction *act : {openProjectAction, ui->actionSave, ui->actionOpen, undo, redo, ui->actionAddCue, ui->actionRemoveCue}) {
        act->setToolTip(act->text());
    }

    // 串接時間軸控制列上的軌道狀態籤至 SubtitleEditor 建立的對應選單動作
    const auto bindChipToAction = [this](QToolButton *chip, const char *actionName) {
        if (!chip) {
            return;
        }
        if (auto *action = findChild<QAction *>(QLatin1String(actionName))) {
            connect(chip, &QToolButton::clicked, action, &QAction::trigger);
        }
    };
    bindChipToAction(trackVisibleChip, "actionTrackVisible");
    bindChipToAction(trackLockedChip, "actionTrackLocked");
    bindChipToAction(trackExportChip, "actionTrackExportEnabled");
    bindChipToAction(trackStyleButton, "actionTrackStyle");

    // 設定面板最小寬度並在清單標題列加入常用快捷鈕
    ui->previewPanel->setMinimumWidth(220);
    ui->subtitlePanel->setMinimumWidth(220);
    ui->mediaState->setMinimumWidth(0);
    ui->previewHeading->setMinimumWidth(0);
    ui->tableHeading->setMinimumWidth(0);

    const auto addHeaderAction = [this](const char *actionName, const QString &label) {
        if (auto *act = findChild<QAction *>(QLatin1String(actionName))) {
            auto *btn = new QToolButton(ui->subtitleHeaderBar);
            btn->setText(label);
            btn->setToolTip(act->text());
            btn->setEnabled(act->isEnabled());
            btn->setVisible(act->isVisible());
            btn->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
            connect(btn, &QToolButton::clicked, act, &QAction::trigger);
            connect(act, &QAction::changed, btn, [btn, act]() {
                btn->setEnabled(act->isEnabled());
                btn->setVisible(act->isVisible());
            });
            ui->tableBarLayout->addWidget(btn);
        }
    };
    addHeaderAction("actionCueStyle", tr("樣式"));
    addHeaderAction("actionCuePlacement", tr("定位"));
    addHeaderAction("actionResetCuePlacement", tr("重設"));
    addHeaderAction("actionShift", tr("平移"));

    ui->commandBar->hide();
    ui->addCueButton->hide();
    ui->removeCueButton->hide();
    ui->timelineHeading->hide();

    refreshTable();
    updatePlaybackUiState();
}

MainWindow::~MainWindow()
{
    qApp->removeEventFilter(this);
    subtitleEditor.reset();

    disconnect(mediaProbe, nullptr, this, nullptr);
    if (media && media->running) {
        QMetaObject::invokeMethod(mediaProbe, &VideoExporter::cancel, Qt::QueuedConnection);
    }
    mediaProbeThread->quit();
    mediaProbeThread->wait();

    disconnect(preview, nullptr, this, nullptr);
    disconnect(player, nullptr, this, nullptr);
    player->setVideoSink(nullptr);
    disconnect(timeline, nullptr, this, nullptr);

    if (fullscreenWindow) {
        toggleFullscreen();
    }

    // QUndoStack 析構清空命令時可能發出 cleanChanged / indexChanged，須先斷開訊號再刪除 UI。
    disconnect(history, nullptr, this, nullptr);
    delete history;
    history = nullptr;
    delete ui;
}

// ============================================================================
// 檢視層排序映射、狀態列／警示列同步與表格刷新
// ============================================================================

int MainWindow::cueIndexAtTableRow(int tableRow) const
{
    if (tableRow < 0 || tableRow >= tableRowsToModel.size()) {
        return -1;
    }
    const int modelRow = tableRowsToModel.at(tableRow);
    return (modelRow >= 0 && modelRow < subtitles.size()) ? modelRow : -1;
}

int MainWindow::tableRowForCueId(quint64 id) const
{
    return (id != 0) ? cueToTableRow.value(id, -1) : -1;
}

int MainWindow::cueRow(quint64 id) const
{
    if (id == 0) {
        return -1;
    }
    // 優先使用檢視映射表做 O(1) 查找並核對穩定 ID；若正處於整表刷新前的交易中繼期則安全退回線性搜尋。
    const int mappedRow = cueIndexAtTableRow(cueToTableRow.value(id, -1));
    if (mappedRow >= 0 && subtitles.at(mappedRow).id == id) {
        return mappedRow;
    }
    for (int row = 0; row < subtitles.size(); ++row) {
        if (subtitles.at(row).id == id) {
            return row;
        }
    }
    return -1;
}

QVector<int> MainWindow::sortedModelOrder() const
{
    QVector<int> order(subtitles.size());
    for (int i = 0; i < subtitles.size(); ++i) {
        order[i] = i;
    }
    const QHash<quint64, int> trackRank = subtitleTrackRanks(tracks);
    std::stable_sort(order.begin(), order.end(), [this, &trackRank](int a, int b) {
        const SubtitleItem &ca = subtitles.at(a);
        const SubtitleItem &cb = subtitles.at(b);
        return std::make_tuple(ca.startMs, ca.endMs, trackRank.value(ca.trackId, INT_MAX), ca.id)
             < std::make_tuple(cb.startMs, cb.endMs, trackRank.value(cb.trackId, INT_MAX), cb.id);
    });
    return order;
}

bool MainWindow::tableOrderMatchesModel() const
{
    return tableRowsToModel == sortedModelOrder();
}

void MainWindow::updateTrackFlagChips()
{
    if (!trackSelector) {
        return;
    }
    const int index = subtitleTrackIndex(tracks, trackSelector->currentData().toULongLong());
    const bool valid = (index >= 0 && index < tracks.size());
    const SubtitleTrack track = valid ? tracks[index] : SubtitleTrack{};

    if (trackVisibleChip) {
        const QSignalBlocker block(trackVisibleChip);
        trackVisibleChip->setEnabled(valid);
        trackVisibleChip->setChecked(valid && track.visible);
        trackVisibleChip->setText(track.visible ? tr("顯示") : tr("隱藏"));
        trackVisibleChip->setIcon(StudioIcons::icon(
            track.visible ? StudioIcons::Glyph::EyeOn : StudioIcons::Glyph::EyeOff, 14));
    }
    if (trackLockedChip) {
        const QSignalBlocker block(trackLockedChip);
        trackLockedChip->setEnabled(valid);
        trackLockedChip->setChecked(valid && track.locked);
        trackLockedChip->setText(track.locked ? tr("已鎖定") : tr("未鎖定"));
        trackLockedChip->setIcon(StudioIcons::icon(
            track.locked ? StudioIcons::Glyph::LockOn : StudioIcons::Glyph::LockOff, 14));
    }
    if (trackExportChip) {
        const QSignalBlocker block(trackExportChip);
        trackExportChip->setEnabled(valid);
        trackExportChip->setChecked(valid && track.exportEnabled);
        trackExportChip->setText(track.exportEnabled ? tr("輸出") : tr("不輸出"));
        trackExportChip->setIcon(StudioIcons::icon(
            track.exportEnabled ? StudioIcons::Glyph::ExportOn : StudioIcons::Glyph::ExportOff, 14));
    }
    if (trackStyleButton) {
        trackStyleButton->setEnabled(valid && !track.locked);
    }
}

void MainWindow::updatePreviewEmptyMessage()
{
    if (!preview) {
        return;
    }
    if (videoReady()) {
        preview->setEmptyMessage(QString());
        return;
    }
    if (!videoPath.isEmpty() && !QFileInfo::exists(videoPath)) {
        preview->setEmptyMessage(
            tr("影片來源不存在：%1\n請點擊下方「重新連結影片」或從「檔案 → 開啟或重新連結影片」重新指定。")
                .arg(QFileInfo(videoPath).fileName()));
    } else if (player && player->mediaStatus() == QMediaPlayer::LoadingMedia) {
        preview->setEmptyMessage(tr("正在載入影片…"));
    } else if (player && player->mediaStatus() == QMediaPlayer::InvalidMedia) {
        preview->setEmptyMessage(tr("無法播放影片：%1").arg(player->errorString()));
    } else {
        preview->setEmptyMessage(
            tr("尚未開啟影片\n請從「檔案 → 開啟或重新連結影片」載入影片以進行預覽與視覺定位。"));
    }
}

void MainWindow::updateMediaAlertBar()
{
    if (!mediaAlertBar || !mediaAlertLabel) {
        return;
    }
    const bool missingFile = !videoPath.isEmpty() && !QFileInfo::exists(videoPath);
    const bool mediaError = player && (player->mediaStatus() == QMediaPlayer::InvalidMedia);
    const bool probeError = videoReady() && media && !media->error.isEmpty();
    const bool show = missingFile || mediaError || probeError;

    mediaAlertBar->setVisible(show);
    if (!show) {
        return;
    }

    if (missingFile) {
        mediaAlertLabel->setText(
            tr("找不到來源影片「%1」，已保留所有字幕與軌道。").arg(QFileInfo(videoPath).fileName()));
        mediaAlertRelinkButton->setVisible(true);
        mediaAlertFfmpegButton->setVisible(false);
    } else if (mediaError) {
        mediaAlertLabel->setText(tr("影片播放失敗：%1").arg(player->errorString()));
        mediaAlertRelinkButton->setVisible(true);
        mediaAlertFfmpegButton->setVisible(false);
    } else {
        mediaAlertLabel->setText(tr("無法準備影片輸出：%1").arg(media->error));
        mediaAlertRelinkButton->setVisible(media->error.contains(tr("重新連結")));
        mediaAlertFfmpegButton->setVisible(true);
    }
}

void MainWindow::updateState()
{
    setWindowTitle(
        tr("Subtitle Studio %1 — %2[*]").arg(QString::fromLatin1(StudioVersion::display), projectName));
    setWindowModified(modified);
    ui->subtitleCount->setText(tr("%1 筆").arg(subtitles.size()));
    ui->statusBar->showMessage(
        tr("%1 ｜ 共 %2 筆字幕 ｜ UTF-8 編碼")
            .arg(currentPath.isEmpty() ? tr("未命名") : currentPath)
            .arg(subtitles.size()));

    const QModelIndexList rows = ui->subtitleTable->selectionModel()->selectedRows();
    const bool hasSelection = !rows.isEmpty();
    const bool selectionEditable = hasSelection && std::all_of(rows.begin(), rows.end(),
                                                               [this](const QModelIndex &index) {
        const int modelRow = cueIndexAtTableRow(index.row());
        return modelRow >= 0 && trackEditable(subtitles.at(modelRow).trackId);
    });

    const int currentModelRow = cueIndexAtTableRow(ui->subtitleTable->currentRow());
    const bool currentEditable = (currentModelRow >= 0) && trackEditable(subtitles[currentModelRow].trackId);

    ui->actionRemoveCue->setEnabled(selectionEditable);
    ui->removeCueButton->setEnabled(selectionEditable);
    if (auto *editAction = findChild<QAction *>(QStringLiteral("actionEditCue"))) {
        editAction->setEnabled(currentEditable);
    }
    ui->actionShift->setEnabled(!subtitles.isEmpty());
    ui->shiftButton->setEnabled(!subtitles.isEmpty());
    autoSubtitleAction->setEnabled(videoReady());

    const quint64 activeTrackId = trackSelector ? trackSelector->currentData().toULongLong() : 0;
    const bool canSplitCurrent = videoReady()
        && currentEditable
        && player->position() > subtitles.value(currentModelRow).startMs
        && player->position() < subtitles.value(currentModelRow).endMs;

    const QPair<const char *, bool> actionStates[]{
        {"actionCopyCues", hasSelection},
        {"actionCutCues", selectionEditable && videoReady()},
        {"actionPasteCues", canPasteSubtitles(player->position(), activeTrackId)},
        {"actionSplitCue", canSplitCurrent}
    };
    for (const auto &[actionName, enabled] : actionStates) {
        if (auto *action = findChild<QAction *>(QLatin1String(actionName))) {
            action->setEnabled(enabled);
        }
    }

    if (trackSelector) {
        const int index = subtitleTrackIndex(tracks, activeTrackId);
        const bool unlocked = (index >= 0) && !tracks[index].locked;
        const bool canAddCue = unlocked && videoReady();

        ui->actionAddCue->setEnabled(canAddCue);
        ui->addCueButton->setEnabled(canAddCue);
        if (auto *markEndAction = findChild<QAction *>(QStringLiteral("actionMarkEnd"))) {
            markEndAction->setEnabled(canAddCue && player->isSeekable());
        }

        const QPair<const char *, bool> buttonStates[]{
            {"deleteTrackButton", index >= 0 && canDeleteTrack(tracks[index].id)},
            {"renameTrackButton", unlocked},
            {"raiseTrackButton", unlocked && index > 0 && !tracks[index - 1].locked},
            {"lowerTrackButton", unlocked && index < tracks.size() - 1 && !tracks[index + 1].locked}
        };
        for (const auto &[buttonName, enabled] : buttonStates) {
            if (auto *btn = findChild<QPushButton *>(QLatin1String(buttonName))) {
                btn->setEnabled(enabled);
            }
        }
        updateTrackFlagChips();
    }

    if (subtitleEditor) {
        subtitleEditor->updateActions();
    }
}

void MainWindow::refreshTable()
{
    ensureCueIds();

    QSet<quint64> selectedIds;
    for (const QModelIndex &index : ui->subtitleTable->selectionModel()->selectedRows()) {
        if (const QTableWidgetItem *cell = ui->subtitleTable->item(index.row(), 0)) {
            selectedIds.insert(cell->data(Qt::UserRole).toULongLong());
        }
    }

    const int oldCurrentRow = ui->subtitleTable->currentRow();
    const quint64 currentId = (oldCurrentRow >= 0 && ui->subtitleTable->item(oldCurrentRow, 0))
        ? ui->subtitleTable->item(oldCurrentRow, 0)->data(Qt::UserRole).toULongLong()
        : 0;

    activeRows.clear();
    tableRowsToModel = sortedModelOrder();
    cueToTableRow.clear();
    cueToTableRow.reserve(tableRowsToModel.size());

    const QFont monoFont(QStringLiteral("Consolas"));
    const SubtitleTrack fallbackTrack;
    const QHash<quint64, int> trackRanks = subtitleTrackRanks(tracks);

    // 阻擋程式填表觸發的 cellChanged / selection 訊號，防止誤判為使用者編輯。
    QSignalBlocker blocker(ui->subtitleTable);
    ui->subtitleTable->setRowCount(int(tableRowsToModel.size()));

    for (int tableRow = 0; tableRow < tableRowsToModel.size(); ++tableRow) {
        const int modelRow = tableRowsToModel.at(tableRow);
        SubtitleItem &item = subtitles[modelRow];
        item.number = tableRow + 1;
        cueToTableRow.insert(item.id, tableRow);

        const int trackIdx = trackRanks.value(item.trackId, 0);
        const SubtitleTrack &track = tracks.isEmpty() ? fallbackTrack : tracks.at(trackIdx);
        const QString trackDisplay = track.locked ? (track.name + tr(" [鎖]")) : track.name;
        const QString values[5]{
            QString::number(item.number),
            SubtitleItem::formatTime(item.startMs),
            SubtitleItem::formatTime(item.endMs),
            item.text,
            trackDisplay
        };

        for (int col = 0; col < 5; ++col) {
            auto *cell = new QTableWidgetItem(values[col]);
            if (col == 0) {
                cell->setFlags(cell->flags() & ~Qt::ItemIsEditable);
                cell->setData(Qt::UserRole, QVariant::fromValue(item.id));
            }
            if (col == 1 || col == 2) {
                cell->setFont(monoFont);
            }
            if (track.locked) {
                cell->setFlags(cell->flags() & ~Qt::ItemIsEditable);
                if (col != 4) {
                    cell->setForeground(QColor(StudioTheme::kTextDim));
                }
            }
            if (col == 4) {
                cell->setToolTip(subtitleTrackLabel(track));
                cell->setData(Qt::UserRole, QVariant::fromValue(item.trackId));
                cell->setForeground(subtitleTrackColor(item.trackId));
            }
            ui->subtitleTable->setItem(tableRow, col, cell);
        }
    }

    ui->subtitleTable->clearSelection();
    if (!selectedIds.isEmpty()) {
        for (int tableRow = 0; tableRow < tableRowsToModel.size(); ++tableRow) {
            if (selectedIds.contains(subtitles[tableRowsToModel[tableRow]].id)) {
                ui->subtitleTable->selectionModel()->select(
                    ui->subtitleTable->model()->index(tableRow, 0),
                    QItemSelectionModel::Select | QItemSelectionModel::Rows);
            }
        }
    }

    const int currentTableRow = tableRowForCueId(currentId);
    if (currentTableRow >= 0) {
        ui->subtitleTable->selectionModel()->setCurrentIndex(
            ui->subtitleTable->model()->index(currentTableRow, 3),
            QItemSelectionModel::NoUpdate);
    } else {
        ui->subtitleTable->selectionModel()->setCurrentIndex(
            QModelIndex(),
            QItemSelectionModel::NoUpdate);
    }

    ui->subtitleTable->resizeRowsToContents();
    clickTimer->stop();
    activeRow = -1;
    previewDirty = true;
    lookup.rebuild(subtitles, tracks);

    if (timeline) {
        timeline->dataChanged();
    }
    if (subtitleEditor) {
        subtitleEditor->cancelGesture();
    }
    syncPreviewSelection();
    syncPosition(player->position());
    updateState();
}

void MainWindow::editCell(int tableRow, int column)
{
    const int row = cueIndexAtTableRow(tableRow);
    if (row < 0 || row >= subtitles.size() || column < 1 || column > 4) {
        return;
    }
    const QTableWidgetItem *cell = ui->subtitleTable->item(tableRow, column);
    if (!cell) {
        return;
    }

    SubtitleItem candidate = subtitles[row];
    if (!trackEditable(candidate.trackId)) {
        updateCueCells(row);
        return;
    }

    const QString value = cell->text();
    bool valid = true;

    if (column == 1) {
        valid = SubtitleItem::parseTime(value, candidate.startMs);
    } else if (column == 2) {
        valid = SubtitleItem::parseTime(value, candidate.endMs);
    } else if (column == 4) {
        candidate.trackId = ui->subtitleTable->item(tableRow, 4)->data(Qt::UserRole).toULongLong();
        if (!trackEditable(candidate.trackId)) {
            updateCueCells(row);
            return;
        }
    } else if (column == 3) {
        candidate.text = value;
        if (value.size() > 65536 || value.contains(QLatin1Char('\r'))) {
            valid = false;
        }
        for (const QString &line : value.split(QLatin1Char('\n'))) {
            if (line.trimmed().isEmpty()) {
                valid = false;
            }
        }
    }

    const qint64 mediaLimit = videoReady() ? player->duration() : -1;
    if (!valid
        || !SubtitleTimePolicy::editAllowed(candidate.startMs,
                                            candidate.endMs,
                                            subtitles[row].startMs,
                                            subtitles[row].endMs,
                                            mediaLimit)) {
        updateCueCells(row);
        QMessageBox::warning(
            this,
            tr("字幕格式錯誤"),
            tr("時間格式請輸入「時:分:秒,毫秒」（例如 00:01:23,450），結束時間須晚於開始時間且不可超出影片總長度，字幕內容不可包含空白行。"));
    } else if (candidate.startMs != subtitles[row].startMs
               || candidate.endMs != subtitles[row].endMs
               || candidate.text != subtitles[row].text
               || candidate.trackId != subtitles[row].trackId) {
        changeCues(tr("修改字幕"), {subtitles[row]}, {candidate});
    } else if (column == 1 || column == 2 || column == 4) {
        updateCueCells(row);
    }
}

void MainWindow::updateCueCells(int row)
{
    if (row < 0 || row >= subtitles.size()) {
        return;
    }
    const int tableRow = tableRowForCueId(subtitles[row].id);
    if (tableRow < 0 || tableRow >= ui->subtitleTable->rowCount()) {
        return;
    }

    QSignalBlocker blocker(ui->subtitleTable);
    const SubtitleItem &saved = subtitles[row];
    ui->subtitleTable->item(tableRow, 1)->setText(SubtitleItem::formatTime(saved.startMs));
    ui->subtitleTable->item(tableRow, 2)->setText(SubtitleItem::formatTime(saved.endMs));
    ui->subtitleTable->item(tableRow, 3)->setText(saved.text);

    const SubtitleTrack fallbackTrack;
    const SubtitleTrack &track = tracks.isEmpty()
        ? fallbackTrack
        : tracks.at(qMax(0, subtitleTrackIndex(tracks, saved.trackId)));

    QTableWidgetItem *trackCell = ui->subtitleTable->item(tableRow, 4);
    trackCell->setToolTip(subtitleTrackLabel(track));
    trackCell->setText(track.locked ? (track.name + tr(" [鎖]")) : track.name);
    trackCell->setData(Qt::UserRole, QVariant::fromValue(saved.trackId));
    trackCell->setForeground(subtitleTrackColor(saved.trackId));

    for (int column = 1; column < ui->subtitleTable->columnCount(); ++column) {
        QTableWidgetItem *item = ui->subtitleTable->item(tableRow, column);
        item->setFlags(item->flags().setFlag(Qt::ItemIsEditable, !track.locked));
        if (column != 4) {
            item->setForeground(track.locked ? QBrush(QColor(StudioTheme::kTextDim)) : QBrush());
        }
    }
    ui->subtitleTable->resizeRowToContents(tableRow);
}

// ============================================================================
// 專案新建／開啟／儲存、SRT 匯入匯出與關閉確認
// ============================================================================

bool MainWindow::confirmChanges()
{
    if (!modified) {
        return true;
    }
    const QMessageBox::StandardButton answer = QMessageBox::question(
        this,
        tr("尚未儲存"),
        tr("要儲存目前的修改嗎？"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
        QMessageBox::Save);
    return (answer == QMessageBox::Discard) || (answer == QMessageBox::Save && saveFile());
}

bool MainWindow::saveFile(bool saveAs)
{
    QString path = currentPath;
    if (saveAs || path.isEmpty()) {
        path = QFileDialog::getSaveFileName(this, tr("儲存專案"), path,
                                            tr("Subtitle Studio 專案檔 (*.ssp)"));
        if (path.isEmpty()) {
            return false;
        }
        if (!path.endsWith(QLatin1String(".ssp"), Qt::CaseInsensitive)) {
            path += QStringLiteral(".ssp");
            if (QFileInfo::exists(path)
                && QMessageBox::question(this,
                                         tr("確認覆寫"),
                                         tr("%1 已存在，要覆寫嗎？").arg(path),
                                         QMessageBox::Yes | QMessageBox::Cancel,
                                         QMessageBox::Cancel) != QMessageBox::Yes) {
                return false;
            }
        }
    }

    QString error;
    if (!saveProjectTo(path, error)) {
        QMessageBox::warning(this, tr("儲存失敗"), error);
        return false;
    }
    return true;
}

void MainWindow::newFile()
{
    if (!confirmChanges()) {
        return;
    }
    pendingStart = -1;
    restorePosition = -1;
    previewRow = -1;
    applySubtitleStyle(loadDefaultProjectStyle());

    subtitles.clear();
    tracks = {{1, QStringLiteral("S1")}};
    nextCueId = 1;
    nextTrackId = 2;
    currentPath.clear();
    projectName = tr("未命名");
    createdWith = QString::fromLatin1(StudioVersion::display);

    applyVideoSource(QString());
    history->clear();
    modified = false;
    refreshTracks();
    refreshTable();
    timingStatus->setText(tr("F1 記錄開始 / F2 建立字幕"));
}

void MainWindow::openProject()
{
    const QString path = QFileDialog::getOpenFileName(this, tr("開啟專案"), {},
                                                      tr("Subtitle Studio 專案檔 (*.ssp)"));
    if (path.isEmpty()) {
        return;
    }

    // 先在暫存物件內完整驗證目標專案，確認無誤後才詢問是否放棄或儲存目前文件。
    StudioProject candidate;
    QString error;
    if (!ProjectFile::load(path, candidate, error)) {
        QMessageBox::warning(this, tr("開啟失敗"), error);
        return;
    }
    if (!confirmChanges()) {
        return;
    }
    if (VideoExporter::sameFile(path, currentPath)) {
        // 若使用者剛在未儲存提示中就地覆寫了同一個檔案，重新讀取最新磁碟內容。
        if (!ProjectFile::load(path, candidate, error)) {
            QMessageBox::warning(this, tr("開啟失敗"), error);
            return;
        }
    }

    const bool legacySchema1 = (candidate.sourceSchema == 1);
    applyProject(std::move(candidate), path);

    if (legacySchema1) {
        QMessageBox::information(
            this,
            tr("舊版專案格式提醒"),
            tr("此檔案為舊版專案格式（Schema 1），儲存時將自動升級為新版格式（Schema 2）。若需保留給舊版程式開啟，建議先使用「另存專案」另存新檔。"));
    }
    if (!videoPath.isEmpty() && !QFileInfo::exists(videoPath)) {
        QMessageBox::information(
            this,
            tr("影片不存在"),
            tr("已保留所有字幕與軌道。請使用「開啟或重新連結影片」指定影片：\n%1").arg(videoPath));
    }
}

void MainWindow::importFile()
{
    const QString path = QFileDialog::getOpenFileName(this, tr("匯入 SRT 字幕"), {},
                                                      tr("SRT 字幕 (*.srt)"));
    if (path.isEmpty()) {
        return;
    }

    bool replaceAll = false;
    if (!subtitles.isEmpty()) {
        QMessageBox choice(QMessageBox::Question,
                           tr("匯入 SRT"),
                           tr("合併到目前編輯軌道，或替換全部字幕？軌道設定會保留。"),
                           QMessageBox::Cancel,
                           this);
        QPushButton *mergeBtn = choice.addButton(tr("合併"), QMessageBox::AcceptRole);
        QPushButton *replaceBtn = choice.addButton(tr("替換全部字幕"), QMessageBox::DestructiveRole);
        choice.exec();
        if (choice.clickedButton() != mergeBtn && choice.clickedButton() != replaceBtn) {
            return;
        }
        replaceAll = (choice.clickedButton() == replaceBtn);
        if (replaceAll
            && QMessageBox::question(this,
                                     tr("確認替換"),
                                     tr("替換目前全部字幕？此操作可復原。"),
                                     QMessageBox::Yes | QMessageBox::Cancel,
                                     QMessageBox::Cancel) != QMessageBox::Yes) {
            return;
        }
    }

    QString error;
    if (!importSrtFrom(path, replaceAll, error)) {
        QMessageBox::warning(this, tr("匯入失敗"), error);
    }
}

void MainWindow::exportFile()
{
    if (QMessageBox::warning(
            this,
            tr("SRT 格式限制"),
            tr("SRT 格式僅能保存文字與時間（不包含樣式、位置與軌道分層）。系統將依時間與軌道順序匯出全部軌道的字幕，包含未勾選影片輸出的軌道。"),
            QMessageBox::Save | QMessageBox::Cancel,
            QMessageBox::Cancel) != QMessageBox::Save) {
        return;
    }

    QString path = QFileDialog::getSaveFileName(this, tr("匯出 SRT 字幕"), {}, tr("SRT 字幕 (*.srt)"));
    if (path.isEmpty()) {
        return;
    }
    if (!path.endsWith(QLatin1String(".srt"), Qt::CaseInsensitive)) {
        path += QStringLiteral(".srt");
        if (QFileInfo::exists(path)
            && QMessageBox::question(this,
                                     tr("確認覆寫"),
                                     tr("%1 已存在，要覆寫嗎？").arg(path),
                                     QMessageBox::Yes | QMessageBox::Cancel,
                                     QMessageBox::Cancel) != QMessageBox::Yes) {
            return;
        }
    }

    QString error;
    if (!exportSrtTo(path, error)) {
        QMessageBox::warning(this, tr("匯出失敗"), error);
    }
}

void MainWindow::addSubtitle()
{
    if (!videoReady() || tracks.isEmpty()) {
        return;
    }
    SubtitleItem item;
    item.startMs = player->position();
    if (item.startMs >= player->duration()) {
        timingStatus->setText(tr("播放位置已到影片結尾，無法新增字幕。"));
        return;
    }
    item.endMs = defaultCueEndMs(item.startMs, player->duration());
    if (!SubtitleTimePolicy::valid(item.startMs, item.endMs)) {
        return;
    }
    item.trackId = trackSelector ? trackSelector->currentData().toULongLong() : tracks.first().id;
    item.text = tr("新字幕");
    if (!insertCue(item)) {
        return;
    }
    const int tableRow = tableRowForCueId(subtitles.last().id);
    if (tableRow >= 0) {
        ui->subtitleTable->setCurrentCell(tableRow, 3);
    }
}

void MainWindow::removeSubtitle()
{
    const QModelIndexList selectedTableRows = ui->subtitleTable->selectionModel()->selectedRows();
    if (selectedTableRows.isEmpty()) {
        return;
    }

    QVector<int> modelRows;
    modelRows.reserve(selectedTableRows.size());
    for (const QModelIndex &index : selectedTableRows) {
        const int modelRow = cueIndexAtTableRow(index.row());
        if (modelRow < 0 || !trackEditable(subtitles[modelRow].trackId)) {
            return;
        }
        modelRows.append(modelRow);
    }

    ensureCueIds();
    std::sort(modelRows.begin(), modelRows.end());

    QVector<QPair<int, SubtitleItem>> removed;
    removed.reserve(modelRows.size());
    for (const int modelRow : modelRows) {
        removed.append({modelRow, subtitles[modelRow]});
    }

    executeEdit(
        tr("刪除字幕"),
        [this, removed]() {
            QSet<quint64> ids;
            ids.reserve(removed.size());
            for (const auto &entry : removed) {
                ids.insert(entry.second.id);
            }
            subtitles.erase(
                std::remove_if(subtitles.begin(), subtitles.end(),
                               [&ids](const SubtitleItem &cue) { return ids.contains(cue.id); }),
                subtitles.end());
        },
        [this, removed]() {
            for (const auto &entry : removed) {
                subtitles.insert(qMin(entry.first, int(subtitles.size())), entry.second);
            }
        });
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (exporter && exporter->busy()) {
        if (QMessageBox::question(this, tr("正在輸出影片"), tr("目前正在輸出影片，要中止輸出嗎？待暫存檔清理完成後再關閉視窗。"))
            == QMessageBox::Yes) {
            exporter->cancel();
        }
        event->ignore();
        return;
    }
    if (!confirmChanges()) {
        event->ignore();
        return;
    }
    if (fullscreenWindow) {
        toggleFullscreen();
    }
    event->accept();
}

// ============================================================================
// 播放器控制、雙模式預覽同步與全螢幕預覽容器轉移
// ============================================================================

void MainWindow::setupPlayer()
{
    player = new QMediaPlayer(this);
    player->setObjectName(QStringLiteral("mediaPlayer"));

    preview = new VideoPreviewWidget(ui->videoSurface);
    preview->setObjectName(QStringLiteral("videoWidget"));
    ui->previewSymbol->hide();
    ui->previewMessage->hide();
    while (QLayoutItem *item = ui->videoLayout->takeAt(0)) {
        delete item;
    }
    ui->videoLayout->addWidget(preview, 1);

    player->setVideoSink(preview->videoSink());
    applySubtitleStyle(loadDefaultProjectStyle());

    auto *volume = new QSlider(Qt::Horizontal, this);
    volume->setObjectName(QStringLiteral("volumeSlider"));
    volume->setRange(0, 100);
    volume->setValue(70);
    volume->setMaximumWidth(100);
    volume->setAccessibleName(tr("音量"));

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    auto *audio = new QAudioOutput(this);
    player->setAudioOutput(audio);
    audio->setVolume(0.7f);
    connect(volume, &QSlider::valueChanged, audio,
            [audio](int value) { audio->setVolume(float(value) / 100.0f); });
#else
    player->setVolume(70);
    connect(volume, &QSlider::valueChanged, player, &QMediaPlayer::setVolume);
#endif

    auto *stopButton = new QPushButton(tr("停止"), this);
    stopButton->setObjectName(QStringLiteral("stopButton"));
    ui->playbackButtonsLayout->insertWidget(1, stopButton);
    ui->playbackButtonsLayout->addStretch();
    ui->playbackButtonsLayout->addWidget(new QLabel(tr("音量"), this));
    ui->playbackButtonsLayout->addWidget(volume);

    previewOverflow = new QLabel(tr("字幕超出安全範圍"), this);
    previewOverflow->setObjectName(QStringLiteral("previewOverflow"));
    previewOverflow->setTextFormat(Qt::PlainText);
    previewOverflow->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    ui->previewPanelLayout->insertWidget(2, previewOverflow);
    previewOverflow->hide();

    mediaAlertBar = new QFrame(ui->previewPanel);
    mediaAlertBar->setObjectName(QStringLiteral("previewMediaAlertBar"));
    auto *alertLayout = new QHBoxLayout(mediaAlertBar);
    alertLayout->setContentsMargins(8, 4, 8, 4);
    alertLayout->setSpacing(6);

    mediaAlertLabel = new QLabel(mediaAlertBar);
    mediaAlertLabel->setWordWrap(false);
    mediaAlertLabel->setStyleSheet(QStringLiteral("color:#FCA5A5;font-size:12px;"));
    mediaAlertRelinkButton = new QPushButton(tr("重新連結影片…"), mediaAlertBar);
    mediaAlertFfmpegButton = new QPushButton(tr("設定 FFmpeg／重試…"), mediaAlertBar);
    connect(mediaAlertRelinkButton, &QPushButton::clicked, this, &MainWindow::openVideo);
    connect(mediaAlertFfmpegButton, &QPushButton::clicked, this, &MainWindow::configureFfmpeg);
    alertLayout->addWidget(mediaAlertLabel, 1);
    alertLayout->addWidget(mediaAlertFfmpegButton);
    alertLayout->addWidget(mediaAlertRelinkButton);
    ui->previewPanelLayout->insertWidget(3, mediaAlertBar);
    mediaAlertBar->hide();

    const auto showRenderStatus = [this]() {
        const SubtitleLayout &layout = preview->captionLayout();
        QStringList details;
        if (layout.overflow) {
            details.append(tr("字幕超出可用範圍"));
        }
        if (layout.positionClamped) {
            details.append(tr("部分字幕已限制在影片內"));
        }
        if (!layout.fontSubstitutions.isEmpty()) {
            details.append(tr("字型替代：%1").arg(layout.fontSubstitutions.join(QStringLiteral("、"))));
        }
        previewOverflow->setText(details.join(QStringLiteral(" · ")));
        previewOverflow->setToolTip(
            QStringLiteral("<qt>%1</qt>").arg(previewOverflow->text().toHtmlEscaped()));
        previewOverflow->setVisible(!details.isEmpty());
    };
    connect(preview, &VideoPreviewWidget::renderStatusChanged, previewOverflow, showRenderStatus);

    previewGuides = new QToolButton(this);
    previewGuides->setObjectName(QStringLiteral("previewGuides"));
    previewGuides->setText(tr("編輯外框"));
    previewGuides->setToolTip(tr("取消勾選即可切換為「純輸出預覽」，檢視實際壓製到影片中的最終畫面"));
    previewGuides->setCheckable(true);
    previewGuides->setChecked(true);
    ui->playbackButtonsLayout->addWidget(previewGuides);
    connect(previewGuides, &QToolButton::toggled, preview, &VideoPreviewWidget::setEditingGuides);

    connect(preview, &VideoPreviewWidget::framePresented, this, [this]() {
        if (!settingSource && followsFrameTimestamp()) {
            updatePreviews(player->position());
        }
    });
    connect(preview, &VideoPreviewWidget::guidesChanged, this, [this]() {
        ui->previewHeading->setText(preview->showsEditingGuides() ? tr("編輯預覽") : tr("純輸出預覽"));
        // 空字幕狀態下保留外部測試寫入的合成字幕，有正式字幕時立即依新模式重組預覽。
        if (!subtitles.isEmpty()) {
            previewDirty = true;
            updatePreviews(player->position());
        }
    });

    auto *fullscreenBtn = new QToolButton(this);
    fullscreenBtn->setObjectName(QStringLiteral("fullscreenButton"));
    fullscreenBtn->setIcon(StudioIcons::icon(StudioIcons::Glyph::Fullscreen));
    fullscreenBtn->setToolTip(tr("全螢幕預覽"));
    fullscreenBtn->setAccessibleName(fullscreenBtn->toolTip());
    ui->previewHeadingLayout->addWidget(fullscreenBtn);
    connect(fullscreenBtn, &QToolButton::clicked, this, &MainWindow::toggleFullscreen);

    ui->playPauseButton->setMinimumSize(32, 26);
    ui->playPauseButton->setText(QString());
    ui->playPauseButton->setIcon(StudioIcons::icon(StudioIcons::Glyph::Play));
    ui->playPauseButton->setToolTip(tr("播放"));

    stopButton->setMinimumSize(30, 26);
    stopButton->setText(QString());
    stopButton->setIcon(StudioIcons::icon(StudioIcons::Glyph::Stop));
    stopButton->setToolTip(tr("停止"));

    ui->previewHeading->setText(tr("編輯預覽"));
    ui->mediaState->setTextFormat(Qt::PlainText);
    ui->mediaState->setText(tr("尚未開啟影片"));
    ui->playPauseButton->setEnabled(false);
    stopButton->setEnabled(false);
    ui->positionSlider->setEnabled(false);
    ui->positionSlider->setRange(0, 0);
    updatePreviewEmptyMessage();

    connect(ui->actionOpen, &QAction::triggered, this, &MainWindow::openVideo);
    connect(ui->openVideoButton, &QPushButton::clicked, this, &MainWindow::openVideo);

    connect(stopButton, &QPushButton::clicked, this, [this]() {
        if (!videoReady()) {
            return;
        }
        preview->setFramesEnabled(false);
        player->stop();
        syncPosition(player->position());
    });

    const auto isPlaying = [this]() {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        return player->playbackState() == QMediaPlayer::PlayingState;
#else
        return player->state() == QMediaPlayer::PlayingState;
#endif
    };

    connect(ui->playPauseButton, &QPushButton::clicked, this, [this, isPlaying]() {
        if (!videoReady()) {
            return;
        }
        if (isPlaying()) {
            player->pause();
        } else {
            player->play();
        }
        syncPosition(player->position());
    });

    const auto onPlaybackStateChanged = [this, isPlaying]() {
        if (player->playbackState() != QMediaPlayer::StoppedState) {
            preview->setFramesEnabled(true);
        }
        ui->playPauseButton->setIcon(
            StudioIcons::icon(isPlaying() ? StudioIcons::Glyph::Pause : StudioIcons::Glyph::Play));
        ui->playPauseButton->setToolTip(isPlaying() ? tr("暫停") : tr("播放"));
        syncPosition(player->position());
    };

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    connect(player, &QMediaPlayer::playbackStateChanged, this, onPlaybackStateChanged);
    connect(player, &QMediaPlayer::errorOccurred, this,
            [this](QMediaPlayer::Error, const QString &message) {
        updatePlaybackUiState();
        ui->mediaState->setText(tr("播放失敗：%1").arg(message));
    });
#else
    connect(player, &QMediaPlayer::stateChanged, this, onPlaybackStateChanged);
    connect(player, QOverload<QMediaPlayer::Error>::of(&QMediaPlayer::error), this, [this]() {
        ui->mediaState->setText(tr("播放失敗：%1").arg(player->errorString()));
    });
#endif

    const auto queueInspection = [this]() {
        QTimer::singleShot(0, this, &MainWindow::inspectMedia);
    };
    connect(player, &QMediaPlayer::tracksChanged, this, queueInspection);
    connect(player, &QMediaPlayer::activeTracksChanged, this, queueInspection);

    connect(player, &QMediaPlayer::mediaStatusChanged, this,
            [this, queueInspection](QMediaPlayer::MediaStatus status) {
        queueInspection();
        if (status == QMediaPlayer::InvalidMedia || status == QMediaPlayer::NoMedia) {
            preview->clearFrame();
        }
        if (status == QMediaPlayer::LoadingMedia
            || status == QMediaPlayer::InvalidMedia
            || status == QMediaPlayer::NoMedia) {
            clickTimer->stop();
            pendingRow = -1;
        }

        if (status == QMediaPlayer::LoadingMedia) {
            ui->mediaState->setText(tr("載入中…"));
        } else if (status == QMediaPlayer::InvalidMedia) {
            ui->mediaState->setText(tr("無法播放：%1").arg(player->errorString()));
        } else if (status == QMediaPlayer::EndOfMedia) {
            ui->mediaState->setText(tr("播放結束"));
        } else if (videoReady()) {
            ui->mediaState->setText(tr("影片已載入"));
        } else {
            ui->mediaState->setText(tr("尚未開啟影片"));
        }

        updatePlaybackUiState();
        if (videoReady()) {
            previewDirty = true;
            restorePlaybackPosition();
            syncPosition(player->position());
        }
    });

    connect(player, &QMediaPlayer::positionChanged, this, [this](qint64 position) {
        if (!timeline || !timeline->isScrubbing()) {
            syncPosition(position);
        }
    });

    connect(player, &QMediaPlayer::durationChanged, this, [this](qint64 duration) {
        updatePlaybackUiState();
        if (timeline) {
            timeline->setDuration(duration);
        }
        QSignalBlocker blocker(ui->positionSlider);
        ui->positionSlider->setRange(0, int(qMin(duration, qint64(INT_MAX))));
        restorePlaybackPosition();
        syncPosition(player->position());
    });

    connect(player, &QMediaPlayer::seekableChanged, this, [this]() {
        updatePlaybackUiState();
        restorePlaybackPosition();
    });

    connect(player, &QMediaPlayer::hasVideoChanged, this, [this, queueInspection]() {
        queueInspection();
        updatePlaybackUiState();
        restorePlaybackPosition();
    });

    connect(ui->positionSlider, &QSlider::sliderMoved, this, [this](int value) { seek(value); });
    connect(ui->positionSlider, &QSlider::valueChanged, this, [this](int value) {
        if (!ui->positionSlider->isSliderDown()) {
            seek(value);
        }
    });

    // 清單單擊延遲跳轉、雙擊取消跳轉並進入文字編輯，避免兩種手勢互相干擾
    clickTimer = new QTimer(this);
    clickTimer->setSingleShot(true);
    connect(ui->subtitleTable, &QTableWidget::cellClicked, this, [this](int tableRow, int) {
        if (!videoReady() || !player->isSeekable()) {
            return;
        }
        pendingRow = cueIndexAtTableRow(tableRow);
        clickTimer->start(QApplication::doubleClickInterval());
    });
    connect(ui->subtitleTable, &QTableWidget::cellDoubleClicked, clickTimer, &QTimer::stop);
    connect(clickTimer, &QTimer::timeout, this, [this]() {
        if (pendingRow >= 0 && pendingRow < subtitles.size()) {
            seek(subtitles[pendingRow].startMs);
        }
    });

    syncPosition(0);
}

void MainWindow::openVideo()
{
    const QString path = QFileDialog::getOpenFileName(
        this,
        tr("開啟影片"),
        {},
        tr("影片 (*.mp4 *.mkv *.avi *.mov *.webm *.wmv);;所有檔案 (*)"));
    if (path.isEmpty()) {
        return;
    }
    relinkVideo(path);
}

void MainWindow::seek(qint64 position)
{
    if (subtitleEditor) {
        subtitleEditor->cancelGesture();
    }
    if (!videoReady() || !player->isSeekable()) {
        return;
    }

    // 停止狀態下直接定位未必觸發畫面解碼，先切入暫停態再跳轉以呈現目標影格。
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    if (player->playbackState() == QMediaPlayer::StoppedState) {
        player->pause();
    }
#else
    if (player->state() == QMediaPlayer::StoppedState) {
        player->pause();
    }
#endif
    const qint64 target = qBound(qint64(0), position, player->duration());
    if (target != player->position()) {
        player->setPosition(target);
    }
}

void MainWindow::syncPosition(qint64 position)
{
    if (timeline) {
        timeline->setPosition(position);
    }

    {
        QSignalBlocker sliderBlocker(ui->positionSlider);
        if (!ui->positionSlider->isSliderDown()) {
            ui->positionSlider->setValue(int(qMin(position, qint64(INT_MAX))));
        }
    }

    const QString timeDisplay = SubtitleItem::formatTime(position)
        + QStringLiteral(" / ")
        + SubtitleItem::formatTime(player->duration());
    ui->playbackTime->setText(timeDisplay);
    if (fullscreenTimeLabel) {
        fullscreenTimeLabel->setText(timeDisplay);
    }

    updatePreviews(position);

    const QSet<int> rows = captionRowsAt(position, CaptionView::Playhead);
    int row = (previewRow < 0) ? lookup.find(position) : -1;
    if (previewRow >= 0 && !rows.isEmpty()) {
        // 若拖曳列未覆蓋目前播放位置且活動集合與上一幀完全一致，直接沿用已算出的最優先列號。
        if (rows == activeRows
            && !rows.contains(previewRow)
            && activeRow >= 0
            && rows.contains(activeRow)) {
            row = activeRow;
        } else {
            const QHash<quint64, int> trackRanks = subtitleTrackRanks(tracks);
            for (const int candidate : rows) {
                if (candidate < 0 || candidate >= subtitles.size()) {
                    continue;
                }
                if (row < 0 || cueBefore(candidate, row, trackRanks, true)) {
                    row = candidate;
                }
            }
        }
    }
    if (row >= subtitles.size()) {
        row = -1;
    }

    const int currentModelRow = cueIndexAtTableRow(ui->subtitleTable->currentRow());
    if (auto *splitAction = findChild<QAction *>(QStringLiteral("actionSplitCue"))) {
        splitAction->setEnabled(videoReady()
                                && currentModelRow >= 0
                                && currentModelRow < subtitles.size()
                                && trackEditable(subtitles[currentModelRow].trackId)
                                && player->position() > subtitles[currentModelRow].startMs
                                && player->position() < subtitles[currentModelRow].endMs);
    }
    if (auto *pasteAction = findChild<QAction *>(QStringLiteral("actionPasteCues"))) {
        const quint64 targetTrack = trackSelector ? trackSelector->currentData().toULongLong() : 0;
        pasteAction->setEnabled(canPasteSubtitles(player->position(), targetTrack));
    }

    // 表格行內編輯器開啟時暫緩背景底色刷新與捲動，防止 delegate 重設使用者輸入中的游標位置。
    if (const auto *lineEditor = ui->subtitleTable->findChild<QLineEdit *>()) {
        if (lineEditor->isVisible()) {
            return;
        }
    }
    for (const QComboBox *comboEditor : ui->subtitleTable->findChildren<QComboBox *>()) {
        if (comboEditor->isVisible()) {
            return;
        }
    }

    if (rows == activeRows && row == activeRow) {
        return;
    }

    QSignalBlocker tableBlocker(ui->subtitleTable);
    const auto paintRowBackground = [this](int modelRow, const QBrush &brush) {
        if (modelRow < 0 || modelRow >= subtitles.size()) {
            return;
        }
        const int tRow = tableRowForCueId(subtitles[modelRow].id);
        if (tRow < 0 || tRow >= ui->subtitleTable->rowCount()) {
            return;
        }
        for (int c = 0; c < ui->subtitleTable->columnCount(); ++c) {
            if (QTableWidgetItem *cell = ui->subtitleTable->item(tRow, c)) {
                cell->setBackground(brush);
            }
        }
    };

    for (const int oldRow : activeRows) {
        paintRowBackground(oldRow, QBrush());
    }
    for (const int newRow : rows) {
        paintRowBackground(newRow, QBrush(StudioTheme::playRowColor()));
    }
    activeRows = rows;
    activeRow = row;

    // 僅以底色標示播放活動列而不改動使用者多選狀態。
    QWidget *focused = QApplication::focusWidget();
    const bool childEditorFocused = focused
        && ui->subtitleTable->isAncestorOf(focused)
        && (focused != ui->subtitleTable);
    if (row >= 0 && !childEditorFocused) {
        const int tRow = tableRowForCueId(subtitles[row].id);
        if (tRow >= 0) {
            ui->subtitleTable->scrollToItem(ui->subtitleTable->item(tRow, 0),
                                            QAbstractItemView::EnsureVisible);
        }
    }
}

QSet<int> MainWindow::captionRowsAt(qint64 positionMs, CaptionView view)
{
    QSet<int> rows = (view == CaptionView::Playhead)
        ? lookup.findAll(positionMs)
        : lookup.findAll(positionMs, frameCursor);

    if (previewRow < 0 || previewRow >= subtitles.size()) {
        return rows;
    }

    // 播放線與編輯預覽套用時間軸拖曳提案區間；純輸出預覽則維持已提交的正式時間。
    const SubtitleItem &saved = subtitles.at(previewRow);
    const bool useSavedTiming = (view == CaptionView::OutputPreview);
    const qint64 startMs = useSavedTiming ? saved.startMs : dragStart;
    const qint64 endMs = useSavedTiming ? saved.endMs : dragEnd;
    const bool activeInView = (positionMs >= startMs && positionMs < endMs);

    // 僅在活動狀態確實改變時才寫入集合，避免無謂觸發 Qt 隱式共享容器的深拷貝分離。
    if (activeInView != rows.contains(previewRow)) {
        if (activeInView) {
            rows.insert(previewRow);
        } else {
            rows.remove(previewRow);
        }
    }
    return rows;
}

bool MainWindow::cueBefore(int a,
                           int b,
                           const QHash<quint64, int> &trackRanks,
                           bool useDragProposal) const
{
    const SubtitleItem &first = subtitles.at(a);
    const SubtitleItem &second = subtitles.at(b);
    const bool firstUsesDraft = useDragProposal && (a == previewRow);
    const bool secondUsesDraft = useDragProposal && (b == previewRow);

    const int firstRank = trackRanks.value(firstUsesDraft ? dragTrack : first.trackId, -1);
    const int secondRank = trackRanks.value(secondUsesDraft ? dragTrack : second.trackId, -1);
    return subtitlePriorityBefore(firstRank, firstUsesDraft ? dragStart : first.startMs, a,
                                  secondRank, secondUsesDraft ? dragStart : second.startMs, b);
}

bool MainWindow::followsFrameTimestamp() const
{
    if (!preview->showsEditingGuides()) {
        return true;
    }
    return player->playbackState() == QMediaPlayer::PlayingState
        && previewRow < 0
        && !(timeline && timeline->isScrubbing());
}

void MainWindow::updatePreviews(qint64 position)
{
    // 純輸出預覽與播放中畫面跟隨已呈現影格 PTS（與 FFmpeg 合成對齊）；暫停編輯時允許逐毫秒即時預覽。
    const qint64 framePos = preview->presentedPosition();
    const bool editing = preview->showsEditingGuides();
    const qint64 frozenTime = subtitleEditor ? subtitleEditor->previewTime() : -1;

    if (editing && frozenTime >= 0) {
        position = frozenTime;
    } else if (framePos >= 0 && followsFrameTimestamp()) {
        position = framePos;
    }

    const QSet<int> rows =
        captionRowsAt(position, editing ? CaptionView::EditingPreview : CaptionView::OutputPreview);

    // 記錄本次實際落入預覽畫面的拖曳提案狀態；若拖曳中的字幕未出現於目前畫面且活動集合未變，直接略過重組。
    const int activeDraftRow = (editing && previewRow >= 0 && rows.contains(previewRow)) ? previewRow : -1;
    const qint64 activeDraftStart = (activeDraftRow >= 0) ? dragStart : 0;
    const quint64 activeDraftTrack = (activeDraftRow >= 0) ? dragTrack : 0;

    if (!previewDirty
        && editing == previewCachedEditing
        && activeDraftRow == previewCachedDraftRow
        && activeDraftStart == previewCachedDraftStart
        && activeDraftTrack == previewCachedDraftTrack
        && rows == previewRows) {
        return;
    }

    previewDirty = false;
    previewRows = rows;
    previewCachedEditing = editing;
    previewCachedDraftRow = activeDraftRow;
    previewCachedDraftStart = activeDraftStart;
    previewCachedDraftTrack = activeDraftTrack;

    QVector<int> ordered;
    ordered.reserve(rows.size());
    for (const int row : rows) {
        if (row >= 0 && row < subtitles.size()) {
            ordered.append(row);
        }
    }
    if (ordered.isEmpty()) {
        preview->setCaptions({});
        return;
    }

    // 排序與組裝共用同一份軌道順位查表，避免重複線性搜尋軌道陣列。
    const QHash<quint64, int> trackRanks = subtitleTrackRanks(tracks);
    std::sort(ordered.begin(), ordered.end(), [this, &trackRanks, editing](int a, int b) {
        return cueBefore(a, b, trackRanks, editing);
    });

    QVector<RenderCaption> captions;
    captions.reserve(ordered.size());
    for (const int r : ordered) {
        const SubtitleItem &cue = subtitles.at(r);
        const quint64 trackId = (editing && r == previewRow) ? dragTrack : cue.trackId;
        const int trackIndex = trackRanks.value(trackId, -1);
        if (trackIndex < 0) {
            continue;
        }
        const SubtitleTrack &track = tracks.at(trackIndex);
        if (editing ? !track.visible : !track.exportEnabled) {
            continue;
        }
        if (editing && subtitleEditor) {
            captions.append(subtitleEditor->caption(cue, track));
        } else {
            captions.append(SubtitleRenderer::resolve(
                cue, track, projectStyle, editing ? subtitleTrackColor(trackId) : QColor{}));
        }
    }
    preview->setCaptions(captions);
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    const QEvent::Type type = event->type();
    auto *eventWidget = qobject_cast<QWidget *>(watched);

    const bool closeFullscreenByWindow = (watched == fullscreenWindow && type == QEvent::Close);
    const bool closeFullscreenByEsc = (type == QEvent::KeyPress)
        && eventWidget
        && fullscreenWindow
        && (eventWidget == fullscreenWindow || fullscreenWindow->isAncestorOf(eventWidget))
        && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape
        && !(subtitleEditor && subtitleEditor->gestureActive())
        && !(timeline && timeline->isInteracting());

    if (fullscreenWindow && (closeFullscreenByWindow || closeFullscreenByEsc)) {
        if (type == QEvent::Close) {
            event->ignore();
        }
        toggleFullscreen();
        return true;
    }

    // 文字輸入元件聚焦時，優先保留其原生的復原、剪貼、刪除與打軸鍵，避免誤觸主視窗全域快捷鍵。
    if (type == QEvent::ShortcutOverride
        && (qobject_cast<QLineEdit *>(watched)
            || qobject_cast<QTextEdit *>(watched)
            || qobject_cast<QPlainTextEdit *>(watched))) {
        const auto *key = static_cast<QKeyEvent *>(event);
        const bool isReservedTextKey =
            key->key() == Qt::Key_F1
            || key->key() == Qt::Key_F2
            || key->key() == Qt::Key_Delete
            || key->key() == Qt::Key_Backspace
            || (key->modifiers().testFlag(Qt::ControlModifier)
                && (key->key() == Qt::Key_Z
                    || key->key() == Qt::Key_Y
                    || key->key() == Qt::Key_C
                    || key->key() == Qt::Key_X
                    || key->key() == Qt::Key_V));
        if (isReservedTextKey) {
            event->accept();
            return true;
        }
    }

    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::toggleFullscreen()
{
    if (subtitleEditor) {
        subtitleEditor->cancelGesture();
    }
    if (!fullscreenWindow && !videoReady()) {
        return;
    }

    if (!fullscreenWindow) {
        fullscreenWindow = new QWidget(this, Qt::Window);
        fullscreenWindow->setObjectName(QStringLiteral("previewFullscreen"));
        fullscreenWindow->setStyleSheet(
            StudioTheme::styleSheet() + QStringLiteral("QWidget#previewFullscreen { background:#000000; }"));

        auto *layout = new QVBoxLayout(fullscreenWindow);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);

        auto *hudBar = new QFrame(fullscreenWindow);
        hudBar->setStyleSheet(QStringLiteral("QFrame { background:#1B1B1B; border-bottom:1px solid #333333; }"));
        auto *controls = new QHBoxLayout(hudBar);
        controls->setContentsMargins(10, 4, 8, 4);
        controls->setSpacing(8);

        fullscreenTimeLabel = new QLabel(ui->playbackTime->text(), hudBar);
        fullscreenTimeLabel->setStyleSheet(
            QStringLiteral("font-family:'Cascadia Mono','Consolas',monospace;color:#DCDCDC;font-size:12px;"));

        auto *restoreBtn = new QToolButton(hudBar);
        restoreBtn->setIcon(StudioIcons::icon(StudioIcons::Glyph::Restore));
        restoreBtn->setText(tr("退出全螢幕 (Esc)"));
        restoreBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        restoreBtn->setToolTip(tr("退出全螢幕預覽 (Esc)"));
        restoreBtn->setAccessibleName(restoreBtn->toolTip());

        controls->addWidget(fullscreenTimeLabel);
        controls->addWidget(previewOverflow, 1);
        controls->addWidget(previewGuides);
        controls->addWidget(restoreBtn);
        layout->addWidget(hudBar);
        connect(restoreBtn, &QToolButton::clicked, this, &MainWindow::toggleFullscreen);

        ui->previewPanelLayout->removeWidget(ui->previewAspectContainer);
        layout->addWidget(ui->previewAspectContainer, 1);

        if (QScreen *previewScreen = screen()) {
            fullscreenWindow->setScreen(previewScreen);
            fullscreenWindow->setGeometry(previewScreen->geometry());
        }
        fullscreenWindow->showFullScreen();
        fullscreenWindow->setFocus();
    } else {
        QWidget *window = fullscreenWindow;
        fullscreenWindow = nullptr;
        fullscreenTimeLabel = nullptr;

        window->layout()->removeWidget(ui->previewAspectContainer);
        ui->previewAspectContainer->setParent(ui->previewPanel);

        // 先插回索引 1 的影片預覽容器，再插回索引 2 的溢位提示列，確保其維持在媒體警示列（索引 3）上方不對調。
        ui->previewPanelLayout->insertWidget(1, ui->previewAspectContainer, 1);
        ui->previewPanelLayout->insertWidget(2, previewOverflow);
        ui->playbackButtonsLayout->addWidget(previewGuides);
        ui->previewAspectContainer->show();

        window->hide();
        window->deleteLater();
        preview->setFocus();
    }
}

// ============================================================================
// 時間軸控制列、選取同步、快速打軸（F1/F2）與時間平移
// ============================================================================

void MainWindow::setupTimeline()
{
    ui->ruler->hide();
    ui->track->hide();
    ui->timelineHeading->setText(tr("時間軸（拖曳移動；邊緣調整；Esc 取消）"));

    auto *controlBar = new QFrame(ui->timelinePanel);
    controlBar->setObjectName(QStringLiteral("timelineControlBar"));
    auto *timelineOptions = new QHBoxLayout(controlBar);
    timelineOptions->setContentsMargins(8, 3, 8, 3);
    timelineOptions->setSpacing(5);

    trackSelector = new QComboBox(controlBar);
    trackSelector->setObjectName(QStringLiteral("trackSelector"));
    trackSelector->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    trackSelector->setMinimumContentsLength(6);
    trackSelector->setMinimumWidth(86);
    timelineOptions->addWidget(trackSelector);
    connect(trackSelector, &QComboBox::currentIndexChanged, this, [this]() {
        if (history) {
            updateState();
        }
    });

    const auto makeFlagChip = [&](const char *objName,
                                  const QString &text,
                                  const char *tone,
                                  const QString &tip) {
        auto *btn = new QToolButton(controlBar);
        btn->setObjectName(QLatin1String(objName));
        btn->setText(text);
        btn->setToolTip(tip);
        btn->setCheckable(true);
        btn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        btn->setProperty("flagChip", true);
        btn->setProperty("flagTone", QLatin1String(tone));
        timelineOptions->addWidget(btn);
        return btn;
    };
    trackVisibleChip = makeFlagChip("trackFlagVisible", tr("顯示"), "on", tr("切換是否在預覽畫面中顯示此軌道"));
    trackLockedChip  = makeFlagChip("trackFlagLocked", tr("未鎖定"), "lock", tr("鎖定此軌道，防止誤改或誤刪字幕"));
    trackExportChip  = makeFlagChip("trackFlagExport", tr("輸出"), "export", tr("切換輸出 MP4 影片時是否包含此軌道字幕"));

    trackStyleButton = new QToolButton(controlBar);
    trackStyleButton->setObjectName(QStringLiteral("trackStyleButton"));
    trackStyleButton->setText(tr("軌道樣式"));
    trackStyleButton->setIcon(StudioIcons::icon(StudioIcons::Glyph::Style, 14));
    trackStyleButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    trackStyleButton->setToolTip(tr("自訂目前軌道的專屬字型與外觀樣式"));
    timelineOptions->addWidget(trackStyleButton);

    trackMenu = menuBar()->addMenu(tr("軌道"));
    const auto addTrackButton = [&](const QString &text,
                                    const QString &name,
                                    StudioIcons::Glyph glyph,
                                    auto callback) {
        auto *btn = new QPushButton(controlBar);
        btn->setObjectName(name);
        btn->setIcon(StudioIcons::icon(glyph, 14));
        btn->setToolTip(text);
        btn->setAccessibleName(text);
        btn->setFixedHeight(24);
        btn->setMinimumWidth(26);
        timelineOptions->addWidget(btn);
        connect(btn, &QPushButton::clicked, this, callback);

        QAction *action = trackMenu->addAction(text);
        connect(action, &QAction::triggered, btn, &QPushButton::click);
        connect(trackMenu, &QMenu::aboutToShow, action,
                [action, btn]() { action->setEnabled(btn->isEnabled()); });
    };

    addTrackButton(tr("新增軌道"), QStringLiteral("addTrackButton"), StudioIcons::Glyph::Add,
                   [this]() { addTrack(); });
    addTrackButton(tr("軌道上移"), QStringLiteral("raiseTrackButton"), StudioIcons::Glyph::Up,
                   [this]() { moveTrack(trackSelector->currentData().toULongLong(), -1); });
    addTrackButton(tr("軌道下移"), QStringLiteral("lowerTrackButton"), StudioIcons::Glyph::Down,
                   [this]() { moveTrack(trackSelector->currentData().toULongLong(), 1); });

    addTrackButton(tr("重新命名"), QStringLiteral("renameTrackButton"), StudioIcons::Glyph::Rename, [this]() {
        const int index = subtitleTrackIndex(tracks, trackSelector->currentData().toULongLong());
        if (index < 0) {
            return;
        }
        bool ok = false;
        const QString name = QInputDialog::getText(this,
                                                   tr("軌道名稱"),
                                                   tr("名稱"),
                                                   QLineEdit::Normal,
                                                   tracks[index].name,
                                                   &ok).trimmed();
        if (!ok || name.isEmpty() || name == tracks[index].name) {
            return;
        }
        if (!subtitleTrackNameValid(tracks, name, tracks[index].id)) {
            QMessageBox::warning(this, tr("軌道名稱"), tr("軌道名稱不得空白或重複。"));
            return;
        }
        renameTrack(tracks[index].id, name);
    });

    addTrackButton(tr("刪除軌道"), QStringLiteral("deleteTrackButton"), StudioIcons::Glyph::Remove, [this]() {
        const quint64 trackId = trackSelector->currentData().toULongLong();
        if (!canDeleteTrack(trackId)) {
            return;
        }
        if (QMessageBox::question(this,
                                  tr("刪除軌道"),
                                  tr("刪除此軌道？字幕將保留並移至相鄰軌道。"),
                                  QMessageBox::Yes | QMessageBox::Cancel,
                                  QMessageBox::Cancel) == QMessageBox::Yes) {
            deleteTrack(trackId);
        }
    });
    refreshTracks();

    timelineOptions->addStretch(1);

    auto *snapCheck = new QCheckBox(tr("時間吸附"), controlBar);
    snapCheck->setObjectName(QStringLiteral("snapping"));
    snapCheck->setChecked(true);
    timelineOptions->addWidget(snapCheck);

    auto *followCheck = new QCheckBox(tr("自動跟隨"), controlBar);
    followCheck->setObjectName(QStringLiteral("autoFollow"));
    followCheck->setChecked(true);
    timelineOptions->addWidget(followCheck);

    auto *zoomCombo = new QComboBox(controlBar);
    zoomCombo->setObjectName(QStringLiteral("timelineZoom"));
    zoomCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    zoomCombo->setMinimumContentsLength(8);
    zoomCombo->setMinimumWidth(96);
    zoomCombo->addItem(tr("精細檢視（10 毫秒/像素）"), 10);
    zoomCombo->addItem(tr("標準檢視（50 毫秒/像素）"), 50);
    zoomCombo->addItem(tr("寬廣檢視（200 毫秒/像素）"), 200);
    zoomCombo->addItem(tr("全景總覽（1000 毫秒/像素）"), 1000);
    zoomCombo->setCurrentIndex(1);
    zoomCombo->setToolTip(tr("滾輪縮放時間軸；Shift＋滾輪左右捲動；於左側軌道區或 Alt＋滾輪上下捲動"));
    timelineOptions->addWidget(zoomCombo);

    ui->timelinePanelLayout->addWidget(controlBar);

    timeline = new TimelineWidget(&subtitles, this);
    timeline->setTracks(&tracks);
    ui->timelinePanelLayout->addWidget(timeline, 1);

    connect(timeline, &TimelineWidget::zoomChanged, zoomCombo, [zoomCombo](int value) {
        QSignalBlocker blocker(zoomCombo);
        int index = zoomCombo->findData(value);
        if (index < 0) {
            while (zoomCombo->count() > 4) {
                zoomCombo->removeItem(4);
            }
            zoomCombo->addItem(QObject::tr("自訂縮放（%1 毫秒/像素）").arg(value), value);
            index = zoomCombo->count() - 1;
        }
        zoomCombo->setCurrentIndex(index);
    });

    connect(snapCheck, &QCheckBox::toggled, timeline, &TimelineWidget::setSnapping);
    connect(timeline, &TimelineWidget::cueEditRequested, this,
            [this](quint64 cueId, qint64 start, qint64 end, quint64 trackId) {
        commitCueEdit(cueRow(cueId), start, end, trackId);
    });

    connect(timeline, &TimelineWidget::cuePreviewRequested, this,
            [this](quint64 cueId, qint64 start, qint64 end, quint64 trackId) {
        const int row = cueRow(cueId);
        if (row < 0 || row >= subtitles.size()) {
            return;
        }
        if (previewRow != row || dragTrack != trackId) {
            previewDirty = true;
        }
        previewRow = row;
        dragStart = start;
        dragEnd = end;
        dragTrack = trackId;
        syncPosition(player->position());
        timingStatus->setText(SubtitleItem::formatTime(start)
                              + QStringLiteral(" – ")
                              + SubtitleItem::formatTime(end));
    });

    connect(timeline, &TimelineWidget::editCancelled, this, [this]() {
        if (previewRow >= 0) {
            previewDirty = true;
        }
        previewRow = -1;
        syncPosition(player->position());
        if (pendingStart < 0) {
            timingStatus->setText(tr("F1 記錄開始 / F2 建立字幕"));
        }
    });

    connect(zoomCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this, zoomCombo]() { timeline->setZoom(zoomCombo->currentData().toInt()); });
    connect(followCheck, &QCheckBox::toggled, timeline, &TimelineWidget::setAutoFollow);
    connect(timeline, &TimelineWidget::autoFollowChanged, followCheck, &QCheckBox::setChecked);
    connect(timeline, &TimelineWidget::previewRequested, this, &MainWindow::syncPosition);
    connect(timeline, &TimelineWidget::seekRequested, this, &MainWindow::seek);

    connect(timeline, &TimelineWidget::selectionRequested, this, [this](quint64 id, bool toggle) {
        clickTimer->stop();
        selectCueId(id, toggle);
    });
    connect(timeline, &TimelineWidget::contextRequested, this,
            [this](const QPoint &global, quint64 id, qint64 time, quint64 trackId) {
        showTimelineMenu(global, cueRow(id), time, trackId);
    });
    connect(timeline, &TimelineWidget::editRequested, this, &MainWindow::editSubtitleById);

    connect(ui->subtitleTable, &QTableWidget::itemSelectionChanged, this, &MainWindow::syncSelection);
    connect(ui->subtitleTable, &QTableWidget::currentCellChanged, this, [this]() { syncSelection(); });

    timingStatus = new QLabel(tr("F1 記錄開始 / F2 建立字幕"), this);
    timingStatus->setObjectName(QStringLiteral("timingStatus"));
    ui->timelinePanelLayout->addWidget(timingStatus);

    auto *markStartAction = new QAction(tr("記錄開始 (F1)"), this);
    auto *markEndAction = new QAction(tr("建立字幕 (F2)"), this);
    markStartAction->setObjectName(QStringLiteral("actionMarkStart"));
    markEndAction->setObjectName(QStringLiteral("actionMarkEnd"));
    markStartAction->setShortcut(QKeySequence(Qt::Key_F1));
    markEndAction->setShortcut(QKeySequence(Qt::Key_F2));
    ui->subtitleMenu->addActions({markStartAction, markEndAction});
    connect(markStartAction, &QAction::triggered, this, &MainWindow::markStart);
    connect(markEndAction, &QAction::triggered, this, &MainWindow::markEnd);

    ui->actionShift->setEnabled(true);
    connect(ui->actionShift, &QAction::triggered, this, &MainWindow::shiftDialog);
    connect(ui->shiftButton, &QPushButton::clicked, ui->actionShift, &QAction::trigger);
}

void MainWindow::syncSelection()
{
    syncPreviewSelection();
    const int modelRow = cueIndexAtTableRow(ui->subtitleTable->currentRow());
    if (trackSelector && modelRow >= 0 && modelRow < subtitles.size()) {
        trackSelector->setCurrentIndex(subtitleTrackIndex(tracks, subtitles[modelRow].trackId));
    }
    if (subtitleEditor) {
        subtitleEditor->selectionChanged();
    }
    if (history) {
        updateState();
    }
}

void MainWindow::syncPreviewSelection()
{
    const QVector<quint64> ids = selectedCueIds();
    timeline->setSelection(QSet<quint64>(ids.cbegin(), ids.cend()));
    preview->setSelectedCaptions(ids);
}

QVector<quint64> MainWindow::selectedCueIds() const
{
    QVector<quint64> selection;
    for (const QModelIndex &index : ui->subtitleTable->selectionModel()->selectedRows()) {
        if (const QTableWidgetItem *item = ui->subtitleTable->item(index.row(), 0)) {
            selection.append(item->data(Qt::UserRole).toULongLong());
        }
    }
    std::sort(selection.begin(), selection.end());
    return selection;
}

void MainWindow::selectCueId(quint64 id, bool toggle, bool keepSelection)
{
    QItemSelectionModel *selection = ui->subtitleTable->selectionModel();
    const int tableRow = tableRowForCueId(id);
    {
        const QSignalBlocker block(ui->subtitleTable);
        if (tableRow < 0) {
            selection->clear();
        } else {
            const QModelIndex index = ui->subtitleTable->model()->index(tableRow, 0);
            if (toggle || !keepSelection || !selection->isRowSelected(tableRow, {})) {
                const QItemSelectionModel::SelectionFlags flags =
                    (toggle ? QItemSelectionModel::Toggle : QItemSelectionModel::ClearAndSelect)
                    | QItemSelectionModel::Rows;
                selection->select(index, flags);
            }
            selection->setCurrentIndex(index.siblingAtColumn(3), QItemSelectionModel::NoUpdate);
        }
    }
    syncSelection();
}

void MainWindow::markStart()
{
    if (!videoReady()) {
        return;
    }
    if (player->duration() <= 0 || !player->isSeekable()) {
        timingStatus->setText(tr("請先載入可調整進度的影片。"));
        return;
    }
    pendingStart = player->position();
    timingStatus->setText(
        tr("已記錄開始：%1；按 F2 建立字幕").arg(SubtitleItem::formatTime(pendingStart)));
}

void MainWindow::markEnd()
{
    if (!videoReady() || !player->isSeekable()) {
        return;
    }
    if (pendingStart < 0) {
        QMessageBox::warning(this, tr("快速打軸"), tr("請先按 F1 記錄開始時間。"));
        return;
    }
    const qint64 end = qMin(player->position(), player->duration());
    if (!SubtitleTimePolicy::valid(pendingStart, end)) {
        QMessageBox::warning(this,
                             tr("快速打軸"),
                             tr("結束時間必須晚於開始時間，且不可超出字幕格式支援的時間上限。"));
        return;
    }

    const quint64 trackId = trackSelector
        ? trackSelector->currentData().toULongLong()
        : (tracks.isEmpty() ? 0 : tracks.first().id);
    if (!insertCue({int(subtitles.size()) + 1, pendingStart, end, tr("新字幕"), trackId})) {
        return;
    }

    pendingStart = -1;
    const int tRow = tableRowForCueId(subtitles.last().id);
    if (tRow >= 0) {
        ui->subtitleTable->setCurrentCell(tRow, 3);
        ui->subtitleTable->setFocus();
        ui->subtitleTable->editItem(ui->subtitleTable->item(tRow, 3));
    }
    timingStatus->setText(tr("已建立字幕；F1 記錄下一筆開始"));
}

bool MainWindow::shiftTimes(qint64 delta, bool selectedOnly, QString &error)
{
    error.clear();
    if (delta == 0) {
        return true;
    }

    QSet<int> targetRows;
    if (selectedOnly) {
        for (const QModelIndex &index : ui->subtitleTable->selectionModel()->selectedRows()) {
            const int modelRow = cueIndexAtTableRow(index.row());
            if (modelRow >= 0) {
                targetRows.insert(modelRow);
            }
        }
    } else {
        targetRows.reserve(subtitles.size());
        for (int i = 0; i < subtitles.size(); ++i) {
            targetRows.insert(i);
        }
    }

    if (targetRows.isEmpty()) {
        error = tr("作用範圍內沒有字幕。");
        return false;
    }

    const qint64 mediaDuration = videoReady() ? player->duration() : -1;
    for (const int row : targetRows) {
        const SubtitleItem &cue = subtitles[row];
        if (!trackEditable(cue.trackId)) {
            error = tr("範圍包含鎖定軌道，未平移字幕。");
            return false;
        }
        if (!SubtitleTimePolicy::valid(cue.startMs, cue.endMs)
            || delta < -cue.startMs
            || delta >= SubtitleTimePolicy::limit - cue.endMs
            || !SubtitleTimePolicy::editAllowed(cue.startMs + delta,
                                                cue.endMs + delta,
                                                cue.startMs,
                                                cue.endMs,
                                                mediaDuration)) {
            error = tr("無法平移：調整後的時間不可早於 0 秒，也不可超出影片總長度或字幕格式上限，所有字幕均未變動。");
            return false;
        }
    }

    ensureCueIds();
    QVector<SubtitleItem> before;
    QVector<SubtitleItem> after;
    before.reserve(targetRows.size());
    after.reserve(targetRows.size());

    for (const int row : targetRows) {
        before.append(subtitles[row]);
        SubtitleItem shifted = subtitles[row];
        shifted.startMs += delta;
        shifted.endMs += delta;
        after.append(std::move(shifted));
    }
    changeCues(tr("字幕時間平移"), before, after);
    return true;
}

void MainWindow::shiftDialog()
{
    QDialog dialog(this);
    Ui::ShiftTimeDialog dlgUi;
    dlgUi.setupUi(&dialog);
    dlgUi.shiftErrorLabel->hide();
    dlgUi.buttonBox->button(QDialogButtonBox::Ok)->setText(tr("確定"));
    dlgUi.buttonBox->button(QDialogButtonBox::Cancel)->setText(tr("取消"));

    connect(dlgUi.buttonBox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(dlgUi.buttonBox, &QDialogButtonBox::accepted, &dialog, [&]() {
        bool ok = false;
        const qint64 delta = dlgUi.shiftMilliseconds->text().trimmed().toLongLong(&ok);
        QString error;
        if (!ok) {
            error = tr("請輸入有效的整數毫秒（例如 -500 表示提前半秒，1000 表示延後 1 秒）。");
        } else if (shiftTimes(delta, dlgUi.shiftScope->currentIndex() == 1, error)) {
            dialog.accept();
            return;
        }
        dlgUi.shiftErrorLabel->setText(error);
        dlgUi.shiftErrorLabel->show();
    });
    dialog.exec();
}

// ============================================================================
// 媒體就緒檢查、軌道增刪重排與歷史命令核心（executeEdit / changeCues）
// ============================================================================

bool MainWindow::videoReady() const
{
    const QMediaPlayer::MediaStatus status = player->mediaStatus();
    return !settingSource
        && player->hasVideo()
        && player->error() == QMediaPlayer::NoError
        && (status == QMediaPlayer::LoadedMedia
            || status == QMediaPlayer::BufferedMedia
            || status == QMediaPlayer::BufferingMedia
            || status == QMediaPlayer::StalledMedia
            || status == QMediaPlayer::EndOfMedia);
}

void MainWindow::updatePlaybackUiState()
{
    const bool ready = videoReady();
    updateMediaInspectionUi();
    updatePreviewEmptyMessage();
    updateMediaAlertBar();

    if (auto *fsBtn = findChild<QToolButton *>(QStringLiteral("fullscreenButton"))) {
        fsBtn->setEnabled(ready);
    }
    ui->actionAddCue->setEnabled(ready);
    ui->addCueButton->setEnabled(ready);
    ui->playPauseButton->setEnabled(ready);
    if (auto *stopBtn = findChild<QPushButton *>(QStringLiteral("stopButton"))) {
        stopBtn->setEnabled(ready);
    }
    ui->positionSlider->setEnabled(ready && player->isSeekable());

    for (const char *name : {"actionMarkStart", "actionMarkEnd"}) {
        if (auto *act = findChild<QAction *>(QLatin1String(name))) {
            act->setEnabled(ready && player->isSeekable());
        }
    }

    if (timeline) {
        const QString mediaFileName = ready
            ? QFileInfo(player->source().toLocalFile()).fileName()
            : QString();
        timeline->setMedia(ready && player->isSeekable(), mediaFileName);
    }

    if (!ready) {
        clickTimer->stop();
        pendingRow = -1;
        pendingStart = -1;
        if (timingStatus) {
            timingStatus->setText(tr("F1 記錄開始 / F2 建立字幕"));
        }
        if (player->error() != QMediaPlayer::NoError) {
            preview->clearFrame();
        }
        if (fullscreenWindow) {
            toggleFullscreen();
        }
    }
    updateState();
}

void MainWindow::refreshTracks()
{
    if (!trackSelector) {
        return;
    }
    const quint64 currentId = trackSelector->currentData().toULongLong();
    QSignalBlocker block(trackSelector);
    trackSelector->clear();

    for (const SubtitleTrack &track : tracks) {
        QString label = subtitleTrackLabel(track);
        if (track.locked) {
            label += tr(" · 鎖定");
        }
        if (!track.visible) {
            label += tr(" · 隱藏");
        }
        if (!track.exportEnabled) {
            label += tr(" · 不輸出");
        }
        trackSelector->addItem(label, QVariant::fromValue(track.id));
    }
    trackSelector->setCurrentIndex(qMax(0, subtitleTrackIndex(tracks, currentId)));
}

void MainWindow::addTrack()
{
    if (nextTrackId >= maxAllocatableId) {
        timingStatus->setText(tr("軌道編號已達上限，無法再新增軌道。"));
        return;
    }
    const quint64 id = nextTrackId++;
    QString name = QStringLiteral("S%1").arg(id);
    while (!subtitleTrackNameValid(tracks, name)) {
        name += QStringLiteral("_");
    }
    const quint64 selectedTrackId = trackSelector->currentData().toULongLong();

    executeEdit(
        tr("新增軌道"),
        [this, id, name, selectedTrackId]() {
            tracks.append({id, name});
            refreshTracks();
            trackSelector->setCurrentIndex(subtitleTrackIndex(tracks, selectedTrackId));
        },
        [this, id, selectedTrackId]() {
            const int index = subtitleTrackIndex(tracks, id);
            if (index >= 0) {
                tracks.removeAt(index);
            }
            refreshTracks();
            trackSelector->setCurrentIndex(qMax(0, subtitleTrackIndex(tracks, selectedTrackId)));
        });
}

bool MainWindow::trackEditable(quint64 id) const
{
    const int index = subtitleTrackIndex(tracks, id);
    return index >= 0 && !tracks[index].locked;
}

bool MainWindow::canDeleteTrack(quint64 id) const
{
    const int index = subtitleTrackIndex(tracks, id);
    return index >= 0
        && tracks.size() > 1
        && !tracks[index].locked
        && !tracks[index == 0 ? 1 : index - 1].locked;
}

void MainWindow::changeTrack(const QString &label, const SubtitleTrack &track)
{
    const int index = subtitleTrackIndex(tracks, track.id);
    if (index < 0) {
        return;
    }
    const SubtitleTrack oldTrack = tracks[index];
    if (oldTrack.visible == track.visible
        && oldTrack.locked == track.locked
        && oldTrack.exportEnabled == track.exportEnabled
        && oldTrack.styleOverride == track.styleOverride) {
        return;
    }

    const auto applyTrack = [this](const SubtitleTrack &value) {
        const int row = subtitleTrackIndex(tracks, value.id);
        if (row >= 0) {
            tracks[row] = value;
        }
        refreshTracks();
    };
    executeEdit(label,
                [applyTrack, track]() { applyTrack(track); },
                [applyTrack, oldTrack]() { applyTrack(oldTrack); });
}

bool MainWindow::deleteTrack(quint64 id)
{
    if (!canDeleteTrack(id)) {
        return false;
    }
    const int index = subtitleTrackIndex(tracks, id);
    const SubtitleTrack &destination = tracks[index == 0 ? 1 : index - 1];
    const quint64 targetTrackId = destination.id;

    ensureCueIds();

    // 刪除軌道並把字幕併入相鄰軌道時，將兩軌有效樣式的差異寫入字幕覆寫，確保既有字幕視覺外觀不突變。
    const SubtitleStyle oldStyle = SubtitleStyles::resolve(projectStyle, tracks[index].styleOverride);
    const SubtitleStyle newStyle = SubtitleStyles::resolve(projectStyle, destination.styleOverride);
    SubtitleStyleOverride preserveDiff;
    for (const SubtitleStyles::Property &property : SubtitleStyles::properties()) {
        const QVariant val = property.read(oldStyle);
        if (val != property.read(newStyle)) {
            preserveDiff.insert(QLatin1String(property.key), val);
        }
    }

    QHash<quint64, SubtitleStyleOverride> affectedOriginalOverrides;
    for (const SubtitleItem &cue : subtitles) {
        if (cue.trackId == id) {
            affectedOriginalOverrides.insert(cue.id, cue.styleOverride);
        }
    }

    const SubtitleTrack removedTrack = tracks[index];
    const quint64 selectedTrackId = trackSelector->currentData().toULongLong();

    executeEdit(
        tr("刪除軌道"),
        [this, id, targetTrackId, affectedOriginalOverrides, selectedTrackId, preserveDiff]() {
            for (SubtitleItem &cue : subtitles) {
                if (affectedOriginalOverrides.contains(cue.id)) {
                    cue.trackId = targetTrackId;
                    for (auto it = preserveDiff.cbegin(); it != preserveDiff.cend(); ++it) {
                        if (!cue.styleOverride.contains(it.key())) {
                            cue.styleOverride.insert(it.key(), it.value());
                        }
                    }
                }
            }
            const int removeIdx = subtitleTrackIndex(tracks, id);
            if (removeIdx >= 0) {
                tracks.removeAt(removeIdx);
            }
            refreshTracks();
            const quint64 nextSelected = (selectedTrackId == id) ? targetTrackId : selectedTrackId;
            trackSelector->setCurrentIndex(subtitleTrackIndex(tracks, nextSelected));
        },
        [this, index, removedTrack, affectedOriginalOverrides, selectedTrackId]() {
            tracks.insert(index, removedTrack);
            for (SubtitleItem &cue : subtitles) {
                if (affectedOriginalOverrides.contains(cue.id)) {
                    cue.trackId = removedTrack.id;
                    cue.styleOverride = affectedOriginalOverrides.value(cue.id);
                }
            }
            refreshTracks();
            trackSelector->setCurrentIndex(qMax(0, subtitleTrackIndex(tracks, selectedTrackId)));
        });
    return true;
}

bool MainWindow::moveTrack(quint64 id, int delta)
{
    const int index = subtitleTrackIndex(tracks, id);
    const int target = index + delta;
    if (index < 0
        || target < 0
        || target >= tracks.size()
        || target == index
        || tracks[index].locked
        || tracks[target].locked) {
        return false;
    }

    executeEdit(
        tr("排列軌道"),
        [this, id, target]() {
            tracks.move(subtitleTrackIndex(tracks, id), target);
            refreshTracks();
        },
        [this, id, index]() {
            tracks.move(subtitleTrackIndex(tracks, id), index);
            refreshTracks();
        });
    return true;
}

bool MainWindow::renameTrack(quint64 id, const QString &name)
{
    const int index = subtitleTrackIndex(tracks, id);
    if (index < 0
        || tracks[index].locked
        || name == tracks[index].name
        || !subtitleTrackNameValid(tracks, name, id)) {
        return false;
    }

    const QString beforeName = tracks[index].name;
    const auto applyName = [this, id](const QString &value) {
        const int idx = subtitleTrackIndex(tracks, id);
        if (idx >= 0) {
            tracks[idx].name = value;
        }
        refreshTracks();
    };
    executeEdit(tr("重新命名軌道"),
                [applyName, name]() { applyName(name); },
                [applyName, beforeName]() { applyName(beforeName); });
    return true;
}

bool MainWindow::commitCueEdit(int row, qint64 start, qint64 end, quint64 trackId)
{
    if (row < 0
        || row >= subtitles.size()
        || !trackEditable(trackId)
        || !trackEditable(subtitles[row].trackId)) {
        return false;
    }
    const SubtitleItem cue = subtitles[row];
    if (cue.startMs == start && cue.endMs == end && cue.trackId == trackId) {
        return false;
    }
    const qint64 mediaLimit = videoReady() ? player->duration() : -1;
    if (!SubtitleTimePolicy::editAllowed(start, end, cue.startMs, cue.endMs, mediaLimit)) {
        return false;
    }

    SubtitleItem candidate = cue;
    candidate.startMs = start;
    candidate.endMs = end;
    candidate.trackId = trackId;
    changeCues(tr("移動或裁切字幕"), {cue}, {candidate});
    return true;
}

void MainWindow::ensureCueIds()
{
    // 相容外部匯入或測試直接填入的無 ID 字幕；正常編輯流程中穩定 ID 永不變動。
    for (const SubtitleItem &cue : subtitles) {
        nextCueId = qMax(nextCueId, cue.id + 1);
    }
    QSet<quint64> used;
    used.reserve(subtitles.size());
    for (SubtitleItem &cue : subtitles) {
        if (!cue.id || used.contains(cue.id)) {
            cue.id = nextCueId++;
        }
        used.insert(cue.id);
    }
}

void MainWindow::executeEdit(const QString &label,
                             std::function<void()> redo,
                             std::function<void()> undo)
{
    const auto wrap = [this](std::function<void()> operation) {
        return [this, op = std::move(operation)]() {
            if (subtitleEditor) {
                subtitleEditor->cancelGesture();
            }
            op();
            refreshTable();
        };
    };
    history->push(new EditCommand(label, wrap(std::move(redo)), wrap(std::move(undo))));
}

void MainWindow::changeCues(const QString &label,
                            const QVector<SubtitleItem> &before,
                            const QVector<SubtitleItem> &after)
{
    if (before.isEmpty() || before.size() != after.size()) {
        return;
    }

    const auto applyChanges = [this](const QVector<SubtitleItem> &values) {
        if (subtitleEditor) {
            subtitleEditor->cancelGesture();
        }

        QHash<quint64, int> rowLookup;
        if (values.size() > 1) {
            rowLookup.reserve(subtitles.size());
            for (int row = 0; row < subtitles.size(); ++row) {
                rowLookup.insert(subtitles[row].id, row);
            }
        }

        bool indexChanged = false;
        bool repaintTimeline = false;
        QVector<int> updatedRows;
        updatedRows.reserve(values.size());

        for (const SubtitleItem &cue : values) {
            const int row = (values.size() == 1) ? cueRow(cue.id) : rowLookup.value(cue.id, -1);
            if (row < 0) {
                continue;
            }
            const SubtitleItem &old = subtitles.at(row);
            const bool trackChanged = (old.trackId != cue.trackId);
            const bool timingChanged = (old.startMs != cue.startMs || old.endMs != cue.endMs);
            const bool textChanged = (old.text != cue.text);

            // 保留檢視層目前排定的顯示編號，若時間／軌道變動導致列序改變則於下方交由 refreshTable 重算。
            const int preservedNumber = old.number;
            subtitles[row] = cue;
            subtitles[row].number = preservedNumber;

            if (timingChanged || textChanged || trackChanged) {
                updatedRows.append(row);
            }
            indexChanged |= (timingChanged || trackChanged);
            repaintTimeline |= textChanged;
        }

        if (indexChanged && !tableOrderMatchesModel()) {
            refreshTable();
            return;
        }

        for (const int row : updatedRows) {
            updateCueCells(row);
            const int tRow = tableRowForCueId(subtitles[row].id);
            if (tRow >= 0 && ui->subtitleTable->currentRow() == tRow) {
                trackSelector->setCurrentIndex(subtitleTrackIndex(tracks, subtitles[row].trackId));
            }
        }

        if (indexChanged) {
            activeRow = -1;
            lookup.rebuild(subtitles, tracks);
            timeline->dataChanged();
        } else if (repaintTimeline) {
            timeline->viewport()->update();
        }

        clickTimer->stop();
        previewDirty = true;
        syncPosition(player->position());
    };

    history->push(new EditCommand(label,
                                  [applyChanges, after]() { applyChanges(after); },
                                  [applyChanges, before]() { applyChanges(before); }));
}

bool MainWindow::insertCue(SubtitleItem cue)
{
    if (!videoReady()
        || !SubtitleTimePolicy::valid(cue.startMs, cue.endMs)
        || cue.endMs > player->duration()
        || !trackEditable(cue.trackId)) {
        return false;
    }
    if (nextCueId >= maxAllocatableId) {
        timingStatus->setText(tr("字幕編號已達上限，無法再新增字幕。"));
        return false;
    }
    cue.id = nextCueId++;
    executeEdit(
        tr("新增字幕"),
        [this, cue]() { subtitles.append(cue); },
        [this, id = cue.id]() {
            const int row = cueRow(id);
            if (row >= 0) {
                subtitles.removeAt(row);
            }
        });
    return true;
}

// ============================================================================
// 專案資料轉換、媒體來源套用與剪貼簿／分割／右鍵選單
// ============================================================================

StudioProject MainWindow::projectData() const
{
    StudioProject p;
    p.appVersion = createdWith;
    p.name = projectName;
    p.videoPath = videoPath;
    p.tracks = tracks;
    p.cues = subtitles;
    p.subtitleStyle = projectStyle;
    p.nextCueId = nextCueId;
    p.nextTrackId = nextTrackId;
    p.selectedTrack = trackSelector->currentData().toULongLong();
    p.position = (restorePosition >= 0) ? restorePosition : player->position();
    p.zoom = timeline->zoomValue();
    p.snapping = timeline->snappingEnabled();
    p.autoFollow = timeline->autoFollowEnabled();
    return p;
}

bool MainWindow::saveProjectTo(const QString &path, QString &error)
{
    if (VideoExporter::sameFile(path, videoPath)) {
        error = tr("專案不可覆寫來源影片。");
        return false;
    }
    ensureCueIds();
    StudioProject p = projectData();
    p.appVersion = QString::fromLatin1(StudioVersion::display);
    if (currentPath.isEmpty() && projectName == tr("未命名")) {
        p.name = QFileInfo(path).completeBaseName();
    }
    if (!ProjectFile::save(path, p, error)) {
        return false;
    }
    currentPath = QFileInfo(path).absoluteFilePath();
    projectName = p.name;
    createdWith = p.appVersion;
    history->setClean();
    modified = false;
    updateState();
    return true;
}

bool MainWindow::loadProjectFrom(const QString &path, QString &error)
{
    StudioProject p;
    if (!ProjectFile::load(path, p, error)) {
        return false;
    }
    applyProject(std::move(p), path);
    return true;
}

void MainWindow::applyProject(StudioProject p, const QString &path)
{
    timeline->setMedia(false, QString());
    previewRow = -1;
    pendingStart = -1;
    ui->subtitleTable->selectionModel()->clear();

    subtitles = std::move(p.cues);
    tracks = std::move(p.tracks);
    nextCueId = p.nextCueId;
    nextTrackId = p.nextTrackId;
    createdWith = p.appVersion;
    projectName = p.name;
    currentPath = QFileInfo(path).absoluteFilePath();

    refreshTracks();
    trackSelector->setCurrentIndex(subtitleTrackIndex(tracks, p.selectedTrack));

    bool hasDuplicateLegacyNames = false;
    for (const SubtitleTrack &track : tracks) {
        if (!subtitleTrackNameValid(tracks, track.name, track.id)) {
            hasDuplicateLegacyNames = true;
        }
    }

    findChild<QCheckBox *>(QStringLiteral("snapping"))->setChecked(p.snapping);
    findChild<QCheckBox *>(QStringLiteral("autoFollow"))->setChecked(p.autoFollow);
    applySubtitleStyle(p.subtitleStyle);
    applyVideoSource(p.videoPath, p.position);
    timeline->setZoom(p.zoom);

    history->clear();
    history->setClean();
    modified = false;
    refreshTable();

    if (hasDuplicateLegacyNames) {
        QMessageBox::information(
            this,
            tr("舊專案軌道名稱重複提醒"),
            tr("此專案包含重複的軌道名稱。系統已保留原有字幕所屬的軌道對應（選單中以 #編號 區分），建議稍後透過「軌道 → 重新命名」加以區分。"));
    }
}

bool MainWindow::importSrtFrom(const QString &path, bool replace, QString &error)
{
    const quint64 targetTrackId = trackSelector->currentData().toULongLong();
    const bool anyLockedInExisting = replace
        && std::any_of(subtitles.cbegin(), subtitles.cend(),
                       [this](const SubtitleItem &cue) { return !trackEditable(cue.trackId); });
    if (!trackEditable(targetTrackId) || anyLockedInExisting) {
        error = tr("匯入範圍包含鎖定軌道，未修改字幕。");
        return false;
    }

    QVector<SubtitleItem> loaded;
    if (!SrtFileHandler::load(path, loaded, error)) {
        return false;
    }
    exportProtectedPaths.insert(QFileInfo(path).absoluteFilePath());

    if (quint64(loaded.size()) > maxAllocatableId - nextCueId) {
        error = tr("字幕編號已達上限，無法再匯入更多字幕。");
        return false;
    }

    ensureCueIds();
    for (SubtitleItem &cue : loaded) {
        cue.id = nextCueId++;
        cue.trackId = targetTrackId;
    }
    if (loaded.isEmpty() && (!replace || subtitles.isEmpty())) {
        return true;
    }

    const QVector<SubtitleItem> previousSubtitles = replace ? subtitles : QVector<SubtitleItem>{};
    executeEdit(
        replace ? tr("替換 SRT 字幕") : tr("合併 SRT 字幕"),
        [this, loaded, replace]() {
            if (replace) {
                subtitles.clear();
            }
            subtitles += loaded;
        },
        [this, previousSubtitles, loaded, replace]() {
            if (replace) {
                subtitles = previousSubtitles;
            } else {
                QSet<quint64> addedIds;
                addedIds.reserve(loaded.size());
                for (const SubtitleItem &cue : loaded) {
                    addedIds.insert(cue.id);
                }
                subtitles.erase(
                    std::remove_if(subtitles.begin(), subtitles.end(),
                                   [&addedIds](const SubtitleItem &cue) {
                                       return addedIds.contains(cue.id);
                                   }),
                    subtitles.end());
            }
        });
    return true;
}

bool MainWindow::exportSrtTo(const QString &path, QString &error) const
{
    if (VideoExporter::sameFile(path, videoPath) || VideoExporter::sameFile(path, currentPath)) {
        error = tr("SRT 不可覆寫來源影片或目前專案。");
        return false;
    }

    QVector<SubtitleItem> sorted = subtitles;
    const QHash<quint64, int> trackRank = subtitleTrackRanks(tracks);
    // SRT 匯出排序：開始時間由早到晚 → 軌道由上到下 → 穩定 ID 由小到大。
    std::stable_sort(sorted.begin(), sorted.end(),
                     [&trackRank](const SubtitleItem &a, const SubtitleItem &b) {
        return std::make_tuple(a.startMs, trackRank.value(a.trackId), a.id)
             < std::make_tuple(b.startMs, trackRank.value(b.trackId), b.id);
    });

    if (!SrtFileHandler::save(path, sorted, error)) {
        return false;
    }
    exportProtectedPaths.insert(QFileInfo(path).absoluteFilePath());
    return true;
}

void MainWindow::applyVideoSource(const QString &path, qint64 position, bool resume)
{
    if (subtitleEditor) {
        subtitleEditor->cancelGesture();
    }
    settingSource = true;
    media->loadedSource.reset();
    resetMediaInspection();

    player->setVideoSink(nullptr);
    preview->replaceSink();
    resumeAfterRelink = resume;
    videoPath = path;
    restorePosition = path.isEmpty() ? -1 : position;
    previewRow = -1;
    pendingStart = -1;
    previewDirty = true;
    lookup.rebuild(subtitles, tracks);
    activeRow = -1;
    clickTimer->stop();
    player->stop();
    if (timeline) {
        timeline->setMedia(false, QString());
    }

    const QUrl sourceUrl = (!path.isEmpty() && QFileInfo::exists(path))
        ? QUrl::fromLocalFile(path)
        : QUrl();
    if (!sourceUrl.isEmpty()) {
        const SourceFileSnapshot captured = VideoExporter::sourceSnapshot(path);
        if (captured.isValid()) {
            media->loadedSource = captured;
        } else {
            media->error = tr("無法確認影片檔案狀態，請重新連結影片。");
        }
    }

    // 同路徑重新載入時先清空來源再設定，強制播放器重新開啟檔案並刷新媒體狀態。
    if (!sourceUrl.isEmpty() && player->source() == sourceUrl) {
        player->setSource(QUrl());
    }
    player->setSource(sourceUrl);
    player->setVideoSink(preview->videoSink());
    settingSource = false;
    previewDirty = true;
    updatePlaybackUiState();

    if (!path.isEmpty() && !QFileInfo::exists(path)) {
        ui->mediaState->setText(tr("影片不存在，請重新連結：%1").arg(QFileInfo(path).fileName()));
    }
    restorePlaybackPosition();
    syncPosition(player->position());
    QTimer::singleShot(0, this, &MainWindow::inspectMedia);
}

void MainWindow::relinkVideo(const QString &path)
{
    if (path.isEmpty()) {
        return;
    }
    const QString absolute = QFileInfo(path).absoluteFilePath();
    if (absolute == videoPath) {
        const bool wasPlaying = (player->playbackState() == QMediaPlayer::PlayingState);
        const qint64 targetPos = (restorePosition >= 0) ? restorePosition : player->position();
        applyVideoSource(absolute, targetPos, wasPlaying);
        return;
    }

    const QString beforePath = videoPath;
    const qint64 previousPosition = (restorePosition >= 0) ? restorePosition : player->position();
    executeEdit(tr("重新連結影片"),
                [this, absolute]() { applyVideoSource(absolute); },
                [this, beforePath, previousPosition]() { applyVideoSource(beforePath, previousPosition); });
}

void MainWindow::restorePlaybackPosition()
{
    if (settingSource
        || restorePosition < 0
        || !videoReady()
        || !player->isSeekable()
        || player->duration() <= 0) {
        return;
    }
    const qint64 target = qBound(qint64(0), restorePosition, player->duration());
    restorePosition = -1;
    seek(target);
    if (resumeAfterRelink && videoReady()) {
        resumeAfterRelink = false;
        player->play();
    }
}

void MainWindow::setupEditingActions()
{
    const auto addScopedAction = [this](const QString &name,
                                        const QString &text,
                                        const QKeySequence &key,
                                        auto callback) {
        auto *a = new QAction(text, this);
        a->setObjectName(name);
        a->setShortcut(key);
        a->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        ui->subtitleTable->addAction(a);
        timeline->addAction(a);
        ui->subtitleMenu->addAction(a);
        connect(a, &QAction::triggered, this, callback);
        return a;
    };

    // 將剪貼與刪除快捷鍵作用範圍限制在清單與時間軸元件內，確保行內文字輸入框保有原生快捷鍵。
    ui->actionRemoveCue->setShortcut(QKeySequence::Delete);
    ui->actionRemoveCue->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    ui->subtitleTable->addAction(ui->actionRemoveCue);
    timeline->addAction(ui->actionRemoveCue);

    addScopedAction(QStringLiteral("actionCopyCues"), tr("複製字幕"), QKeySequence::Copy,
                    [this]() { copySubtitles(); });
    addScopedAction(QStringLiteral("actionCutCues"), tr("剪下字幕"), QKeySequence::Cut,
                    [this]() { copySubtitles(true); });
    addScopedAction(QStringLiteral("actionPasteCues"), tr("貼上字幕"), QKeySequence::Paste, [this]() {
        pasteSubtitles(player->position(), trackSelector->currentData().toULongLong());
    });
    addScopedAction(QStringLiteral("actionSplitCue"), tr("在目前播放位置分割字幕"), QKeySequence(), [this]() {
        splitSubtitle(cueIndexAtTableRow(ui->subtitleTable->currentRow()));
    });

    refreshClipboard();
    connect(QApplication::clipboard(), &QClipboard::dataChanged, this, [this]() {
        refreshClipboard();
        updateState();
    });

    ui->subtitleTable->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(ui->subtitleTable, &QWidget::customContextMenuRequested, this, [this](const QPoint &point) {
        const int row = cueIndexAtTableRow(ui->subtitleTable->rowAt(point.y()));
        // 右鍵點擊在特定字幕列上時，直接採用該列所屬軌道作為右鍵選單目標軌道，避免沿用舊選取軌道。
        const quint64 targetTrack = (row >= 0 && row < subtitles.size())
            ? subtitles.at(row).trackId
            : (trackSelector ? trackSelector->currentData().toULongLong() : 0);
        showTimelineMenu(ui->subtitleTable->viewport()->mapToGlobal(point),
                         row,
                         player->position(),
                         targetTrack);
    });
}

void MainWindow::editSubtitle()
{
    const int row = cueIndexAtTableRow(ui->subtitleTable->currentRow());
    if (row < 0 || row >= subtitles.size()) {
        return;
    }
    editSubtitleById(subtitles[row].id);
}

void MainWindow::editSubtitleById(quint64 id)
{
    const int row = cueRow(id);
    if (row < 0 || !trackEditable(subtitles[row].trackId)) {
        return;
    }
    if (player->playbackState() == QMediaPlayer::PlayingState) {
        player->pause();
    }

    bool ok = false;
    QString text = QInputDialog::getMultiLineText(
        this,
        tr("修改字幕"),
        tr("每行顯示一行字幕；不可包含空白分隔行。"),
        subtitles[row].text,
        &ok);
    if (!ok) {
        return;
    }

    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));

    const int editedRow = cueRow(id);
    const int tRow = (editedRow >= 0) ? tableRowForCueId(id) : -1;
    if (editedRow >= 0 && tRow >= 0 && trackEditable(subtitles[editedRow].trackId)) {
        ui->subtitleTable->item(tRow, 3)->setText(text);
    }
}

void MainWindow::addSubtitleAt(qint64 startMs, quint64 trackId)
{
    if (!videoReady()
        || subtitleTrackIndex(tracks, trackId) < 0
        || startMs < 0
        || startMs >= player->duration()) {
        return;
    }
    const qint64 endMs = defaultCueEndMs(startMs, player->duration());
    if (!SubtitleTimePolicy::valid(startMs, endMs)) {
        return;
    }
    if (!insertCue({int(subtitles.size()) + 1, startMs, endMs, tr("新字幕"), trackId})) {
        return;
    }

    const int tableRow = tableRowForCueId(subtitles.last().id);
    if (tableRow < 0) {
        return;
    }
    ui->subtitleTable->selectRow(tableRow);
    ui->subtitleTable->setCurrentCell(tableRow, 3);
}

void MainWindow::copySubtitles(bool cut)
{
    if (cut && !videoReady()) {
        return;
    }
    const QModelIndexList selectedTableRows = ui->subtitleTable->selectionModel()->selectedRows();
    if (selectedTableRows.isEmpty()) {
        return;
    }

    QVector<int> rows;
    rows.reserve(selectedTableRows.size());
    for (const QModelIndex &index : selectedTableRows) {
        const int modelRow = cueIndexAtTableRow(index.row());
        if (modelRow < 0) {
            continue;
        }
        if (cut && !trackEditable(subtitles[modelRow].trackId)) {
            return;
        }
        rows.append(modelRow);
    }
    if (rows.isEmpty()) {
        return;
    }
    std::sort(rows.begin(), rows.end());

    const QHash<quint64, int> trackRanks = subtitleTrackRanks(tracks);
    qint64 originTimeMs = SubtitleTimePolicy::limit;
    int firstLane = int(tracks.size());
    for (const int r : rows) {
        originTimeMs = qMin(originTimeMs, subtitles[r].startMs);
        firstLane = qMin(firstLane, trackRanks.value(subtitles[r].trackId, 0));
    }

    QJsonArray cuesJson;
    QStringList plainTexts;
    for (const int r : rows) {
        const SubtitleItem &cue = subtitles[r];
        QJsonObject encoded{
            {QStringLiteral("start"), cue.startMs - originTimeMs},
            {QStringLiteral("end"), cue.endMs - originTimeMs},
            {QStringLiteral("lane"), trackRanks.value(cue.trackId, 0) - firstLane},
            {QStringLiteral("text"), cue.text}
        };
        ProjectFile::encodeCueAppearance(encoded, cue);
        cuesJson.append(encoded);
        plainTexts.append(cue.text);
    }

    auto *mime = new QMimeData;
    const QByteArray payload =
        QJsonDocument(QJsonObject{{QStringLiteral("version"), 2}, {QStringLiteral("cues"), cuesJson}})
            .toJson(QJsonDocument::Compact);
    mime->setData(QLatin1String(cueClipboardMime), payload);
    mime->setText(plainTexts.join(QLatin1Char('\n')));
    QApplication::clipboard()->setMimeData(mime);
    refreshClipboard();

    // 剪下操作必須先確認系統剪貼簿已完整寫入且回讀驗證成功後才執行刪除，避免資料遺失。
    const QMimeData *stored = QApplication::clipboard()->mimeData();
    if (cut
        && stored
        && stored->data(QLatin1String(cueClipboardMime)) == payload
        && clipboardItems.size() == rows.size()) {
        removeSubtitle();
    }
}

void MainWindow::refreshClipboard()
{
    clipboardItems = clipboardCues();
    clipboardEnd = 0;
    clipboardTracks = 0;
    for (const SubtitleItem &cue : clipboardItems) {
        clipboardEnd = qMax(clipboardEnd, cue.endMs);
        clipboardTracks = qMax(clipboardTracks, int(cue.trackId));
    }
}

QVector<SubtitleItem> MainWindow::clipboardCues() const
{
    const QMimeData *mime = QApplication::clipboard()->mimeData();
    if (!mime || !mime->hasFormat(QLatin1String(cueClipboardMime))) {
        return {};
    }

    QJsonParseError parseError;
    const QJsonDocument doc =
        QJsonDocument::fromJson(mime->data(QLatin1String(cueClipboardMime)), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        return {};
    }

    const QJsonObject root = doc.object();
    const QJsonValue version = root[QStringLiteral("version")];
    if ((version != QJsonValue(1) && version != QJsonValue(2))
        || !root[QStringLiteral("cues")].isArray()) {
        return {};
    }

    const auto readNonNegativeInt = [](const QJsonValue &value, qint64 maxVal, qint64 &out) {
        if (!value.isDouble()) {
            return false;
        }
        const double n = value.toDouble();
        if (!std::isfinite(n) || n < 0.0 || n > double(maxVal) || std::floor(n) != n) {
            return false;
        }
        out = qint64(n);
        return true;
    };

    QVector<SubtitleItem> result;
    const QJsonArray cueArray = root[QStringLiteral("cues")].toArray();
    result.reserve(cueArray.size());

    for (const QJsonValue value : cueArray) {
        if (!value.isObject()) {
            return {};
        }
        const QJsonObject c = value.toObject();
        SubtitleItem cue;
        qint64 relativeLane = 0;
        if (!readNonNegativeInt(c[QStringLiteral("start")], SubtitleTimePolicy::limit - 1, cue.startMs)
            || !readNonNegativeInt(c[QStringLiteral("end")], SubtitleTimePolicy::limit - 1, cue.endMs)
            || !readNonNegativeInt(c[QStringLiteral("lane")], INT_MAX - 1, relativeLane)
            || !c[QStringLiteral("text")].isString()
            || !SubtitleTimePolicy::valid(cue.startMs, cue.endMs)) {
            return {};
        }
        cue.text = c[QStringLiteral("text")].toString();
        if (version == QJsonValue(2) && !ProjectFile::decodeCueAppearance(c, cue)) {
            return {};
        }
        // 以 1 起算暫存相對軌道跨度（lane + 1），貼上時再對應回目的軌道起點。
        cue.trackId = quint64(relativeLane) + 1;
        result.append(std::move(cue));
    }
    return result;
}

bool MainWindow::canPasteSubtitles(qint64 time, quint64 track) const
{
    if (!videoReady() || clipboardItems.isEmpty()) {
        return false;
    }
    const int targetIdx = subtitleTrackIndex(tracks, track);
    if (targetIdx < 0 || clipboardTracks > tracks.size() - targetIdx) {
        return false;
    }
    for (const SubtitleItem &cue : clipboardItems) {
        if (tracks[targetIdx + int(cue.trackId) - 1].locked) {
            return false;
        }
    }
    return quint64(clipboardItems.size()) <= maxAllocatableId - nextCueId
        && time >= 0
        && time < SubtitleTimePolicy::limit - clipboardEnd
        && time + clipboardEnd <= player->duration();
}

void MainWindow::pasteSubtitles(qint64 time, quint64 track)
{
    if (!canPasteSubtitles(time, track)) {
        return;
    }

    QVector<SubtitleItem> cues = clipboardItems;
    const int targetIdx = subtitleTrackIndex(tracks, track);
    QSet<quint64> pastedIds;
    pastedIds.reserve(cues.size());

    for (SubtitleItem &cue : cues) {
        cue.startMs += time;
        cue.endMs += time;
        const int lane = targetIdx + (int(cue.trackId) - 1);
        cue.trackId = tracks[lane].id;
        cue.id = nextCueId++;
        pastedIds.insert(cue.id);
    }

    executeEdit(
        tr("貼上字幕"),
        [this, cues]() { subtitles += cues; },
        [this, pastedIds]() {
            subtitles.erase(
                std::remove_if(subtitles.begin(), subtitles.end(),
                               [&pastedIds](const SubtitleItem &cue) {
                                   return pastedIds.contains(cue.id);
                               }),
                subtitles.end());
        });

    {
        QSignalBlocker blocker(ui->subtitleTable);
        QItemSelection selection;
        int firstTableRow = -1;
        for (int tRow = 0; tRow < tableRowsToModel.size(); ++tRow) {
            if (pastedIds.contains(subtitles[tableRowsToModel[tRow]].id)) {
                const QModelIndex index = ui->subtitleTable->model()->index(tRow, 0);
                selection.select(index, index);
                if (firstTableRow < 0) {
                    firstTableRow = tRow;
                }
            }
        }
        QItemSelectionModel *selModel = ui->subtitleTable->selectionModel();
        selModel->select(selection, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        if (firstTableRow >= 0) {
            selModel->setCurrentIndex(ui->subtitleTable->model()->index(firstTableRow, 3),
                                      QItemSelectionModel::NoUpdate);
        }
    }
    syncSelection();
}

void MainWindow::splitSubtitle(int row)
{
    if (!videoReady()
        || row < 0
        || row >= subtitles.size()
        || nextCueId >= maxAllocatableId - 1) {
        return;
    }
    const SubtitleItem cue = subtitles[row];
    const qint64 splitTime = player->position();
    if (splitTime <= cue.startMs || splitTime >= cue.endMs || !trackEditable(cue.trackId)) {
        return;
    }

    SubtitleItem left = cue;
    SubtitleItem right = cue;
    left.endMs = splitTime;
    right.startMs = splitTime;
    left.id = nextCueId++;
    right.id = nextCueId++;

    executeEdit(
        tr("分割字幕"),
        [this, cue, left, right]() {
            const int currentRow = cueRow(cue.id);
            if (currentRow < 0) {
                return;
            }
            subtitles[currentRow] = left;
            subtitles.insert(currentRow + 1, right);
        },
        [this, cue, left, right, row]() {
            int r = cueRow(right.id);
            if (r >= 0) {
                subtitles.removeAt(r);
            }
            r = cueRow(left.id);
            if (r >= 0) {
                subtitles[r] = cue;
            } else {
                subtitles.insert(qMin(row, int(subtitles.size())), cue);
            }
        });
}

void MainWindow::showTimelineMenu(const QPoint &global, int row, qint64 time, quint64 track)
{
    if (row >= 0 && row < subtitles.size()) {
        const int tRow = tableRowForCueId(subtitles[row].id);
        if (tRow >= 0) {
            if (!ui->subtitleTable->selectionModel()->isRowSelected(tRow, QModelIndex())) {
                ui->subtitleTable->selectRow(tRow);
            }
            ui->subtitleTable->selectionModel()->setCurrentIndex(
                ui->subtitleTable->model()->index(tRow, 3),
                QItemSelectionModel::NoUpdate);
            syncSelection();
        }
    }

    QMenu menu(this);
    QAction *addAction = menu.addAction(tr("新增字幕"));
    connect(addAction, &QAction::triggered, this,
            [this, time, track]() { addSubtitleAt(time, track); });

    if (row >= 0) {
        menu.addAction(findChild<QAction *>(QStringLiteral("actionEditCue")));
        menu.addAction(ui->actionRemoveCue);
        menu.addSeparator();
        menu.addAction(findChild<QAction *>(QStringLiteral("actionCopyCues")));
        menu.addAction(findChild<QAction *>(QStringLiteral("actionCutCues")));
    }

    const int targetTrackIdx = subtitleTrackIndex(tracks, track);
    const bool insufficientTracks = (targetTrackIdx >= 0)
        && (clipboardTracks > tracks.size() - targetTrackIdx);
    QAction *pasteAction = menu.addAction(
        insufficientTracks ? tr("貼上字幕（下方可用軌道不足，請先新增軌道）") : tr("貼上字幕"));
    connect(pasteAction, &QAction::triggered, this,
            [this, time, track]() { pasteSubtitles(time, track); });

    const auto updateMenuActions = [this, addAction, pasteAction, time, track]() {
        addAction->setEnabled(videoReady()
                              && trackEditable(track)
                              && time >= 0
                              && time < player->duration());
        pasteAction->setEnabled(canPasteSubtitles(time, track));
    };

    connect(player, &QMediaPlayer::mediaStatusChanged, &menu, updateMenuActions);
    connect(player, &QMediaPlayer::hasVideoChanged, &menu, updateMenuActions);
    connect(player, &QMediaPlayer::errorOccurred, &menu, updateMenuActions);
    connect(player, &QMediaPlayer::durationChanged, &menu, updateMenuActions);
    connect(QApplication::clipboard(), &QClipboard::dataChanged, &menu, updateMenuActions);
    updateMenuActions();

    if (row >= 0) {
        menu.addAction(findChild<QAction *>(QStringLiteral("actionSplitCue")));
    }
    menu.exec(global);
}

// ============================================================================
// 專案字幕樣式、背景 ffprobe 媒體探測與 MP4 影片輸出流程
// ============================================================================

void MainWindow::applySubtitleStyle(const SubtitleStyle &style)
{
    projectStyle = style;
    preview->setSubtitleStyle(projectStyle);
    previewDirty = true;
    updatePreviews(player->position());
}

void MainWindow::changeSubtitleStyle(const SubtitleStyle &style)
{
    if (style == projectStyle) {
        return;
    }
    const SubtitleStyle previous = projectStyle;
    history->push(new EditCommand(
        tr("調整專案字幕樣式"),
        [this, style]() { applySubtitleStyle(style); },
        [this, previous]() { applySubtitleStyle(previous); }));
}

void MainWindow::editSubtitleSize()
{
    bool accepted = false;
    SubtitleStyle style = projectStyle;
    style.size = QInputDialog::getInt(this,
                                      tr("專案字幕字級"),
                                      tr("字幕大小（以 1080p 畫面為基準，範圍 12–96）"),
                                      style.size, 12, 96, 1, &accepted);
    if (accepted) {
        changeSubtitleStyle(style);
    }
}

ExportVideoTrack MainWindow::currentVideoTrack() const
{
    const QList<QMediaMetaData> videoTracks = player->videoTracks();
    const int active = player->activeVideoTrack();
    return {
        active,
        int(videoTracks.size()),
        videoTracks.value(active).value(QMediaMetaData::Resolution).toSize()
    };
}

void MainWindow::resetMediaInspection()
{
    ++media->revision;
    media->track.reset();
    media->info.reset();
    media->error.clear();
    if (media->running) {
        QMetaObject::invokeMethod(mediaProbe, [probe = mediaProbe]() { probe->cancel(); },
                                  Qt::QueuedConnection);
    }
    preview->setDisplayAspect(0.0);
    preview->setFrameClockOrigin(0, false);
}

void MainWindow::inspectMedia()
{
    if (!videoReady() || videoPath.isEmpty() || player->source() != QUrl::fromLocalFile(videoPath)) {
        return;
    }
    const ExportVideoTrack track = currentVideoTrack();
    if (media->track && !(track == *media->track)) {
        resetMediaInspection();
    }
    media->track = track;
    if (media->running || media->attemptedRevision == media->revision) {
        return;
    }
    if (!verifyLoadedSource()) {
        return;
    }
    if (track.count < 1 || track.ordinal < 0 || track.ordinal >= track.count) {
        media->error = tr("播放器尚未讀取到有效的視訊畫面，請稍候或重新載入影片。");
        updateMediaInspectionUi();
        return;
    }

    media->requestPath = videoPath;
    media->attemptedRevision = media->revision;
    media->running = true;
    media->error.clear();
    updateMediaInspectionUi();

    const QString customFfmpeg = QSettings().value(QStringLiteral("export/ffmpeg")).toString();
    QMetaObject::invokeMethod(
        mediaProbe,
        [probe = mediaProbe,
         path = videoPath,
         customFfmpeg,
         track,
         loaded = *media->loadedSource,
         revision = media->revision]() {
            probe->inspect(path, customFfmpeg, track, loaded, revision);
        },
        Qt::QueuedConnection);
}

bool MainWindow::verifyLoadedSource()
{
    if (media->loadedSource && VideoExporter::sourceSnapshot(videoPath) == *media->loadedSource) {
        return true;
    }
    media->info.reset();
    media->error = tr("無法確認影片檔案狀態（檔案可能已被移動或修改），請重新連結影片。");
    updateMediaInspectionUi();
    return false;
}

void MainWindow::updateMediaInspectionUi()
{
    if (!mediaInspectionState || !player) {
        return;
    }
    const bool ready = videoReady();
    const bool inspected = ready && media->info && media->track && (currentVideoTrack() == *media->track);

    QString detail;
    if (exporter->busy()) {
        detail = tr("正在輸出影片。");
    } else if (!media->error.isEmpty()) {
        detail = media->error;
    } else if (ready && !inspected) {
        detail = tr("正在讀取影片輸出資訊…");
    } else if (!ready) {
        detail = tr("請先載入影片。");
    }

    const bool canExport = inspected && !exporter->busy();
    videoExportAction->setEnabled(canExport);
    if (exportToolbarButton) {
        exportToolbarButton->setEnabled(canExport);
        exportToolbarButton->setToolTip(detail.isEmpty() ? tr("輸出 MP4 影片") : detail);
    }

    const QString tooltip = detail.isEmpty()
        ? QString()
        : QStringLiteral("<qt>%1</qt>").arg(detail.toHtmlEscaped());
    videoExportAction->setToolTip(tooltip);
    videoExportAction->setStatusTip(detail);

    mediaInspectionState->setVisible(exporter->busy() || (ready && !inspected));
    mediaInspectionState->setText(exporter->busy()
        ? tr("輸出中")
        : (!media->error.isEmpty() ? tr("無法讀取影片輸出資訊") : tr("正在讀取影片資訊…")));
    mediaInspectionState->setToolTip(tooltip);
    mediaInspectionState->setAccessibleDescription(detail);
    updateMediaAlertBar();
}

void MainWindow::configureFfmpeg()
{
    QSettings preferences;
    QDialog dialog(this);
    Ui::FfmpegConfigDialog dlgUi;
    dlgUi.setupUi(&dialog);
    dlgUi.executableEdit->setText(preferences.value(QStringLiteral("export/ffmpeg")).toString());
    dlgUi.buttonBox->button(QDialogButtonBox::Ok)->setText(tr("套用並重新檢查影片"));
    dlgUi.buttonBox->button(QDialogButtonBox::Cancel)->setText(tr("取消"));

    const auto updateDetected = [&]() {
        const QString custom = dlgUi.executableEdit->text().trimmed();
        const QString ffmpeg = VideoExporter::resolveExecutable(custom);
        const QString ffprobe = VideoExporter::resolveProbe(custom);
        if (!ffmpeg.isEmpty() && !ffprobe.isEmpty()) {
            dlgUi.detectedStatusLabel->setStyleSheet(QStringLiteral("color:#86EFAC;font-size:12px;"));
            dlgUi.detectedStatusLabel->setText(tr("已找到 FFmpeg：%1\n媒體檢查工具（ffprobe）：%2").arg(ffmpeg, ffprobe));
        } else {
            dlgUi.detectedStatusLabel->setStyleSheet(QStringLiteral("color:#FCA5A5;font-size:12px;"));
            dlgUi.detectedStatusLabel->setText(
                tr("尚未找到完整的 FFmpeg 與 ffprobe 元件，請手動指定執行檔路徑或加入系統環境變數（PATH）。"));
        }
    };

    connect(dlgUi.executableEdit, &QLineEdit::textChanged, &dialog, updateDetected);
    connect(dlgUi.browseButton, &QPushButton::clicked, &dialog, [&]() {
        const QString path = QFileDialog::getOpenFileName(&dialog, tr("選擇 FFmpeg 執行檔"));
        if (!path.isEmpty()) {
            dlgUi.executableEdit->setText(path);
        }
    });
    connect(dlgUi.buttonBox, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(dlgUi.buttonBox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    updateDetected();
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    const QString path = dlgUi.executableEdit->text().trimmed();
    if (!path.isEmpty() && VideoExporter::resolveExecutable(path).isEmpty()) {
        QMessageBox::warning(this, tr("無法讀取 FFmpeg"), tr("請指定有效的 FFmpeg 執行檔。"));
        return;
    }
    preferences.setValue(QStringLiteral("export/ffmpeg"), path);
    resetMediaInspection();
    inspectMedia();
}

void MainWindow::autoSubtitle()
{
    if (!videoReady()) {
        return;
    }

    player->pause();
    AutoSubtitleDialog dialog(videoPath, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    QVector<SubtitleItem> recognized = dialog.cues();
    const qint64 duration = player->duration();
    if (duration > 0) {
        for (SubtitleItem &cue : recognized) {
            cue.endMs = qMin(cue.endMs, duration);
        }
        recognized.erase(std::remove_if(recognized.begin(), recognized.end(), [](const SubtitleItem &cue) {
            return cue.startMs >= cue.endMs;
        }), recognized.end());
    }
    if (recognized.isEmpty()) {
        timingStatus->setText(tr("影片範圍內沒有可用的辨識字幕。"));
        return;
    }

    ensureCueIds();
    if (nextTrackId >= maxAllocatableId || nextCueId >= maxAllocatableId
        || quint64(recognized.size()) > maxAllocatableId - nextCueId) {
        timingStatus->setText(tr("字幕或軌道編號已達上限。"));
        return;
    }

    const quint64 trackId = nextTrackId++;
    const QString baseName = tr("語音辨識");
    QString name = baseName;
    for (int suffix = 2; !subtitleTrackNameValid(tracks, name); ++suffix) {
        name = QStringLiteral("%1 %2").arg(baseName).arg(suffix);
    }
    SubtitleTrack speechTrack{trackId, name};
    speechTrack.styleOverride.insert("textColor", QColor(Qt::white));
    speechTrack.styleOverride.insert("family", SubtitleStyles::automaticFontFamily);
    speechTrack.styleOverride.insert("size", SubtitleStyles::defaultCueSize);
    speechTrack.styleOverride.insert("weight", int(SubtitleStyles::defaultCueWeight));
    for (SubtitleItem &cue : recognized) {
        cue.id = nextCueId++;
        cue.trackId = trackId;
    }

    const quint64 previousTrackId = trackSelector->currentData().toULongLong();
    executeEdit(
        tr("自動產生字幕"),
        [this, speechTrack, recognized]() {
            tracks.append(speechTrack);
            subtitles += recognized;
            refreshTracks();
            trackSelector->setCurrentIndex(subtitleTrackIndex(tracks, speechTrack.id));
        },
        [this, trackId, previousTrackId]() {
            subtitles.erase(std::remove_if(subtitles.begin(), subtitles.end(), [trackId](const SubtitleItem &cue) {
                return cue.trackId == trackId;
            }), subtitles.end());
            const int index = subtitleTrackIndex(tracks, trackId);
            if (index >= 0) {
                tracks.removeAt(index);
            }
            refreshTracks();
            trackSelector->setCurrentIndex(qMax(0, subtitleTrackIndex(tracks, previousTrackId)));
        });
    timingStatus->setText(tr("已產生 %1 筆字幕，請播放檢查並修正。").arg(recognized.size()));
}

void MainWindow::exportVideo()
{
    if (!videoReady() || exporter->busy()) {
        return;
    }
    if (!verifyLoadedSource()) {
        QMessageBox::warning(this, tr("無法輸出"), media->error);
        return;
    }
    if (!media->info || !media->track || !(currentVideoTrack() == *media->track)) {
        const QString reason = media->error.isEmpty() ? tr("來源資訊尚未讀取完成。") : media->error;
        QMessageBox::warning(
            this,
            tr("無法輸出"),
            reason + tr("\n請確認 FFmpeg／ffprobe，必要時使用「設定 FFmpeg／重新讀取影片資訊」。"));
        return;
    }

    ExportSettings s;
    s.source = videoPath;
    s.executable = QSettings().value(QStringLiteral("export/ffmpeg")).toString();
    s.confirmedMedia = *media->info;
    s.previewTrack = *media->track;
    s.style = projectStyle;
    s.duration = player->duration();
    s.protectedPaths = exportProtectedPaths.values();
    s.protectedPaths << currentPath;

    const quint64 revision = media->revision;
    const QVector<SubtitleItem> cuesSnapshot = subtitles;
    const QVector<SubtitleTrack> tracksSnapshot = tracks;

    QDialog dialog(this);
    Ui::ExportVideoDialog dlgUi;
    dlgUi.setupUi(&dialog);

    int enabledTracks = 0;
    QStringList excludedNames;
    for (const SubtitleTrack &trItem : tracksSnapshot) {
        if (trItem.exportEnabled) {
            ++enabledTracks;
        } else {
            excludedNames.append(trItem.name);
        }
    }

    dlgUi.sourceLabel->setText(
        tr("來源影片：%1（已鎖定檔案狀態，防止輸出期間被更動）").arg(QFileInfo(s.source).fileName()));
    dlgUi.videoSpecLabel->setText(
        tr("影像規格：%1×%2 · 顯示比例 %3 · 旋轉 %4°")
            .arg(s.confirmedMedia.resolution.width())
            .arg(s.confirmedMedia.resolution.height())
            .arg(s.confirmedMedia.displayAspect > 0.0
                     ? QString::number(s.confirmedMedia.displayAspect, 'f', 2)
                     : tr("自動"))
            .arg(s.confirmedMedia.rotation));
    dlgUi.fontSizeLabel->setText(
        tr("專案預設字級：%1（1080p 基準）· 編輯外框與輔助線不會輸出至影片").arg(s.style.size));
    dlgUi.trackSummaryLabel->setText(
        tr("輸出軌道：%1 / %2 軌").arg(enabledTracks).arg(tracksSnapshot.size()));

    if (excludedNames.isEmpty()) {
        dlgUi.excludedTracksLabel->hide();
    } else {
        dlgUi.excludedTracksLabel->setText(
            tr("未勾選輸出的軌道（不會寫入影片）：%1").arg(excludedNames.join(QStringLiteral("、"))));
        dlgUi.excludedTracksLabel->show();
    }
    dlgUi.unknownDurationLabel->setVisible(!s.confirmedMedia.hasVideoDuration);

    const QFileInfo sourceInfo(s.source);
    dlgUi.targetEdit->setText(sourceInfo.absolutePath()
                              + QLatin1Char('/')
                              + sourceInfo.completeBaseName()
                              + QStringLiteral("-subtitled.mp4"));

    connect(dlgUi.browseButton, &QPushButton::clicked, &dialog, [&]() {
        const QString picked = QFileDialog::getSaveFileName(
            &dialog, tr("選擇輸出影片位置"), dlgUi.targetEdit->text(), tr("MP4 影片 (*.mp4)"));
        if (!picked.isEmpty()) {
            dlgUi.targetEdit->setText(picked);
        }
    });

    dlgUi.qualityCombo->addItem(tr("高畫質・檔案較大（CRF 18）"), exportQualityCrfs[0]);
    dlgUi.qualityCombo->addItem(tr("標準畫質・建議預設（CRF 23）"), exportQualityCrfs[1]);
    dlgUi.qualityCombo->addItem(tr("高壓縮・檔案較小（CRF 28）"), exportQualityCrfs[2]);
    dlgUi.qualityCombo->setCurrentIndex(1);

    dlgUi.audioCombo->addItem(tr("自動選擇第一條有效音訊"), -1);
    dlgUi.audioCombo->addItem(tr("無音訊／靜音"), -2);
    for (const ExportAudioInfo &audioTrack : s.confirmedMedia.audioDetails) {
        QStringList meta;
        if (!audioTrack.language.trimmed().isEmpty()) {
            meta.append(audioTrack.language.trimmed());
        }
        if (!audioTrack.title.trimmed().isEmpty()) {
            meta.append(audioTrack.title.trimmed());
        }
        const QString label = meta.isEmpty()
            ? tr("音軌 #%1").arg(audioTrack.index)
            : tr("音軌 #%1（%2）").arg(audioTrack.index).arg(meta.join(QStringLiteral(" · ")));
        dlgUi.audioCombo->addItem(label, audioTrack.index);
    }

    QPushButton *okBtn = dlgUi.buttonBox->button(QDialogButtonBox::Ok);
    okBtn->setText(tr("開始輸出"));
    okBtn->setProperty("emphasis", QStringLiteral("primary"));
    dlgUi.buttonBox->button(QDialogButtonBox::Cancel)->setText(tr("取消"));

    const auto validateTarget = [&]() {
        ExportSettings check = s;
        check.target = VideoExporter::normalizedTarget(dlgUi.targetEdit->text());
        check.overwrite = true;
        const QString err = VideoExporter::targetError(check);
        dlgUi.targetWarningLabel->setVisible(!err.isEmpty());
        dlgUi.targetWarningLabel->setStyleSheet(err.isEmpty()
            ? QString()
            : QStringLiteral("background:#3E1919;border:1px solid #993333;color:#FCA5A5;padding:3px 6px;font-size:12px;"));
        dlgUi.targetWarningLabel->setText(err);
    };
    connect(dlgUi.targetEdit, &QLineEdit::textChanged, &dialog, validateTarget);
    validateTarget();

    connect(dlgUi.configureFfmpegButton, &QPushButton::clicked, &dialog, [&]() {
        dialog.reject();
        configureFfmpeg();
    });
    connect(dlgUi.buttonBox, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(dlgUi.buttonBox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    if (revision != media->revision
        || !videoReady()
        || !(currentVideoTrack() == s.previewTrack)
        || !verifyLoadedSource()) {
        QMessageBox::warning(this, tr("來源已變更"), tr("請等待目前影片資訊讀取完成後再輸出。"));
        return;
    }

    s.target = VideoExporter::normalizedTarget(dlgUi.targetEdit->text());
    s.crf = dlgUi.qualityCombo->currentData().toInt();
    s.selectedAudioStream = dlgUi.audioCombo->currentData().toInt();

    ExportSettings check = s;
    check.overwrite = true;
    const QString error = VideoExporter::targetError(check);
    if (!error.isEmpty()) {
        QMessageBox::warning(this, tr("無法輸出"), error);
        return;
    }
    if (QFileInfo::exists(s.target)) {
        if (QMessageBox::question(this, tr("覆寫確認"), tr("目標檔案已存在，確定要覆蓋原檔案嗎？")) != QMessageBox::Yes) {
            return;
        }
        s.overwrite = true;
    }
    if (revision != media->revision
        || !videoReady()
        || !(currentVideoTrack() == s.previewTrack)
        || !verifyLoadedSource()) {
        QMessageBox::warning(this, tr("來源已變更"), tr("請重新開啟輸出設定。"));
        return;
    }

    auto *progressDialog =
        new QProgressDialog(tr("正在檢查 FFmpeg 並準備輸出影片…"), tr("取消輸出"), 0, 100, this);
    progressDialog->setWindowModality(Qt::WindowModal);
    progressDialog->setAutoClose(false);
    progressDialog->setAutoReset(false);
    progressDialog->show();

    connect(progressDialog, &QProgressDialog::canceled, exporter, &VideoExporter::cancel);
    connect(exporter, &VideoExporter::progress, progressDialog, &QProgressDialog::setValue);
    connect(exporter, &VideoExporter::statusChanged, progressDialog, &QProgressDialog::setLabelText);

    connect(exporter, &VideoExporter::finished, progressDialog,
            [this, progressDialog, outputPath = s.target](bool ok, const QString &message) {
        disconnect(exporter, nullptr, progressDialog, nullptr);
        progressDialog->close();
        progressDialog->deleteLater();
        updatePlaybackUiState();

        if (!ok) {
            QMessageBox::warning(this, tr("影片輸出"), message);
            return;
        }

        QMessageBox resultBox(QMessageBox::Information, tr("影片輸出"), message, QMessageBox::Ok, this);
        QPushButton *openVideoBtn = resultBox.addButton(tr("開啟影片"), QMessageBox::ActionRole);
        QPushButton *openFolderBtn = resultBox.addButton(tr("開啟所在資料夾"), QMessageBox::ActionRole);
        resultBox.exec();

        if (resultBox.clickedButton() == openVideoBtn) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(outputPath));
        } else if (resultBox.clickedButton() == openFolderBtn) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(outputPath).absolutePath()));
        }
    });

    videoExportAction->setEnabled(false);
    exporter->start(s, cuesSnapshot, tracksSnapshot);
    updateMediaInspectionUi();
}
