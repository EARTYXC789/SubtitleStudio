#include <QDateTime>
#include <QJsonParseError>
#include <QJsonValue>
#include <QDesktopServices>
#include "videoexporter.h"
#include <optional>
#include <QThread>
#include <QSettings>
#include <QProgressDialog>
#include <QMediaPlayer>
#include <QMediaMetaData>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <QAction>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include "version.h"
#include "videopreviewwidget.h"
#include "subtitleeditor.h"
#include <QApplication>
#include <QPalette>
#include <QTimer>
#include <QLineEdit>
#include <QEvent>
#include "mainwindow.h"
#ifdef SUBTITLESTUDIO_QMAKE_BUILD
#include <generated-ui/ui_mainwindow.h>
#else
#include <ui_mainwindow.h>
#endif
#include "srtfilehandler.h"
#include <QCloseEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QSignalBlocker>
#include <QToolBar>
#include <QHeaderView>
#include <QInputDialog>
#include <algorithm>
#include "timelinewidget.h"
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QComboBox>
#include <QCheckBox>
#include <QScreen>
#include <QHBoxLayout>
#include <QHash>
#include <tuple>
#include <QUndoCommand>
#include <utility>
namespace {




// Callbacks own affected model values and stable IDs, never table-item pointers.
class EditCommand final : public QUndoCommand {
public:
    EditCommand(const QString &label, std::function<void()> redo,
                std::function<void()> undo)
        : QUndoCommand(label), forward(std::move(redo)), backward(std::move(undo)) {}
    void redo() override { forward(); }
    void undo() override { backward(); }
private:
    std::function<void()> forward, backward;
};

}

#include "subtitlemodel.h"
#include <QKeyEvent>
#include <QTextEdit>
#include <QPlainTextEdit>
#include <QToolButton>
#include <QStyle>
#include <QClipboard>
#include <QMimeData>
#include <QMenu>
#include <QStyledItemDelegate>
#include <QItemSelectionModel>
#include "trackcolor.h"
#include <cmath>
#include <climits>

// Track editors bind to IDs, including legacy projects with duplicate display names.
class TrackDelegate : public QStyledItemDelegate {
public:
    TrackDelegate(const QVector<SubtitleTrack> *tracks, QObject *parent)
        : QStyledItemDelegate(parent), tracks(tracks) {}
    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &, const QModelIndex &) const override {
        auto *box=new QComboBox(parent);
        for(const auto &t:*tracks)box->addItem(QString("%1 [#%2]").arg(t.name).arg(t.id),QVariant::fromValue(t.id));
        return box;
    }
    void setEditorData(QWidget *editor,const QModelIndex &index) const override {
        auto *box=static_cast<QComboBox*>(editor);box->setCurrentIndex(box->findData(index.data(Qt::UserRole)));
    }
    void setModelData(QWidget *editor,QAbstractItemModel *model,const QModelIndex &index) const override {
        // One data notification commits the ID; display text is restored by editCell.
        model->setData(index,static_cast<QComboBox*>(editor)->currentData(),Qt::UserRole);
    }
private:
    const QVector<SubtitleTrack> *tracks;
};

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

static SubtitleStyle newProjectStyle()
{
    SubtitleStyle style;
    bool valid = false;
    const int size = QSettings().value("subtitle/fontSize1080",style.size).toInt(&valid);
    if (valid && size >= 12 && size <= 96) style.size = size;
    return style;
}

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent), ui(new Ui::MainWindow)
{
    qApp->setStyle(QStringLiteral("Fusion"));
    QPalette dark;
    dark.setColor(QPalette::Window, QColor("#202733"));
    dark.setColor(QPalette::WindowText, QColor("#e1e8f0"));
    dark.setColor(QPalette::Base, QColor("#1b222d"));
    dark.setColor(QPalette::AlternateBase, QColor("#263244"));
    dark.setColor(QPalette::Text, QColor("#e1e8f0"));
    dark.setColor(QPalette::Button, QColor("#303a49"));
    dark.setColor(QPalette::ButtonText, QColor("#e1e8f0"));
    dark.setColor(QPalette::Highlight, QColor("#315f9c"));
    dark.setColor(QPalette::HighlightedText, Qt::white);
    dark.setColor(QPalette::ToolTipBase, QColor("#303a49"));
    dark.setColor(QPalette::ToolTipText, QColor("#edf1f7"));
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        dark.setColor(QPalette::Disabled, role, QColor("#8390a3"));
    qApp->setPalette(dark);
    ui->setupUi(this);
    ui->previewAspectContainer->setContent(ui->videoSurface);
    ui->editorSplitter->setStretchFactor(0, 3);
    ui->editorSplitter->setStretchFactor(1, 2);
    ui->editorSplitter->setSizes({600, 400});
    // Keep dialogs, editors and native-style controls consistent with the dark panels.
    setStyleSheet(styleSheet() + QStringLiteral(
        "QDialog, QMessageBox { background:#202733; color:#e1e8f0; }"
        "QDialog QLabel { color:#e1e8f0; background:transparent; }"
        "QLineEdit, QTextEdit, QPlainTextEdit, QComboBox { background:#263244; color:#e1e8f0;"
        " selection-background-color:#315f9c; selection-color:#ffffff; border:1px solid #46556a; }"
        "QTableWidget { color:#e1e8f0; selection-background-color:#315f9c; selection-color:#ffffff; }"
        "QToolBar { background:#202733; border-bottom:1px solid #394657; spacing:4px; }"
        "QToolButton { color:#e1e8f0; padding:5px; border-radius:4px; }"
        "QToolButton:disabled, QMenu::item:disabled { color:#8390a3; }"
        "QToolButton:hover { background:#34465e; }"
        "QPushButton:disabled { color:#8390a3; background:#252d39; border-color:#394657; }"
        "QSplitter::handle { background:#394657; }"
        "QSplitter::handle:hover { background:#60a5fa; }"
        "QToolTip { color:#edf1f7; background:#303a49; border:1px solid #46556a; }"));
    exporter = new VideoExporter(this);
    media = std::make_unique<MediaInspection>();
    mediaProbeThread = new QThread(this);
    mediaProbe = new VideoExporter;
    mediaProbe->moveToThread(mediaProbeThread);
    connect(mediaProbeThread, &QThread::finished, mediaProbe, &QObject::deleteLater);
    qRegisterMetaType<ExportMediaInfo>();
    connect(mediaProbe, &VideoExporter::inspectionFinished, this,
            [this](quint64 revision, const ExportMediaInfo &info, const QString &error) {
        if (revision != media->attemptedRevision) return;
        media->running = false;
        if (revision == media->revision && videoReady() && media->requestPath == videoPath
            && player->source() == QUrl::fromLocalFile(videoPath) && media->track
            && currentVideoTrack() == *media->track) {
            if (!media->loadedSource || VideoExporter::sourceSnapshot(videoPath) != *media->loadedSource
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
    connect(exporter,&VideoExporter::finished,this,[this]{updatePlaybackUiState();});
    videoExportAction = ui->fileMenu->addAction(tr("輸出影片…"));
    videoExportAction->setObjectName("actionExportVideo");
    videoExportAction->setEnabled(false);
    mediaInspectionState = new QLabel(this);
    mediaInspectionState->setObjectName("mediaInspectionState");
    ui->statusBar->addPermanentWidget(mediaInspectionState);
    mediaInspectionState->hide();
    connect(videoExportAction, &QAction::triggered, this, &MainWindow::exportVideo);
    setupPlayer();
    qApp->installEventFilter(this);

    setupTimeline();
    history = new QUndoStack(this);
    history->setUndoLimit(200);
    connect(history, &QUndoStack::indexChanged, this, [this] {
        modified = !history->isClean(); updateState();
    });
    connect(history, &QUndoStack::cleanChanged, this, [this] {
        modified = !history->isClean(); updateState();
    });
    auto *saveAs = new QAction(tr("另存新檔"), this);
    saveAs->setObjectName("actionSaveAs");
    saveAs->setShortcut(QKeySequence::SaveAs);
    ui->fileMenu->addAction(saveAs);
    auto *edit = new QAction(tr("修改多行字幕"), this);
    edit->setObjectName("actionEditCue");
    ui->subtitleMenu->addAction(edit);
    auto *toolbar = addToolBar(tr("字幕工具列"));
    toolbar->setObjectName("subtitleToolBar");
    auto *editMenu = menuBar()->addMenu(tr("編輯"));
    auto *undo = history->createUndoAction(this, tr("復原"));
    auto *redo = history->createRedoAction(this, tr("重做"));
    undo->setObjectName("actionUndo"); redo->setObjectName("actionRedo");
    undo->setShortcut(QKeySequence::Undo);
    redo->setShortcuts({QKeySequence(Qt::CTRL | Qt::Key_Y), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z)});
    editMenu->addActions({undo, redo}); toolbar->addActions({undo, redo});
    preview->addAction(undo); preview->addAction(redo);
    toolbar->addActions({ui->actionSave,ui->actionAddCue,ui->actionRemoveCue});
    ui->actionNew->setShortcut(QKeySequence::New);
    ui->actionImport->setShortcut(QKeySequence());
    ui->actionNew->setText(tr("新增專案"));ui->newButton->setText(tr("新增專案"));
    ui->actionSave->setText(tr("儲存專案"));ui->saveButton->setText(tr("儲存專案"));
    saveAs->setText(tr("另存專案"));ui->actionImport->setText(tr("匯入 SRT 字幕"));
    ui->importButton->setText(tr("匯入 SRT"));ui->actionOpen->setText(tr("開啟或重新連結影片"));
    ui->actionOpen->setShortcut(QKeySequence());
    auto *open = new QAction(tr("開啟專案"),this);open->setObjectName("actionOpenProject");
    open->setShortcut(QKeySequence::Open);ui->fileMenu->insertAction(ui->actionSave,open);toolbar->addAction(open);
    connect(open,&QAction::triggered,this,&MainWindow::openProject);
    auto *exportSrt = new QAction(tr("匯出 SRT 字幕"),this);exportSrt->setObjectName("actionExportSrt");
    ui->fileMenu->addAction(exportSrt);connect(exportSrt,&QAction::triggered,this,&MainWindow::exportFile);
    ui->actionSave->setShortcut(QKeySequence::Save);
    connect(ui->actionNew, &QAction::triggered, this, &MainWindow::newFile);
    connect(ui->actionImport, &QAction::triggered, this, &MainWindow::importFile);
    connect(ui->actionSave, &QAction::triggered, this, [this] { saveFile(); });
    connect(saveAs, &QAction::triggered, this, [this] { saveFile(true); });
    connect(ui->actionAddCue, &QAction::triggered, this, &MainWindow::addSubtitle);
    connect(ui->actionRemoveCue, &QAction::triggered, this, &MainWindow::removeSubtitle);
    connect(ui->newButton, &QPushButton::clicked, ui->actionNew, &QAction::trigger);
    connect(ui->importButton, &QPushButton::clicked, ui->actionImport, &QAction::trigger);
    connect(ui->saveButton, &QPushButton::clicked, ui->actionSave, &QAction::trigger);
    connect(ui->addCueButton, &QPushButton::clicked, ui->actionAddCue, &QAction::trigger);
    connect(ui->removeCueButton, &QPushButton::clicked, ui->actionRemoveCue, &QAction::trigger);
    connect(edit,&QAction::triggered,this,&MainWindow::editSubtitle);
    ui->subtitleTable->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    ui->subtitleTable->setColumnCount(5);
    ui->subtitleTable->setHorizontalHeaderItem(4, new QTableWidgetItem(tr("軌道")));
    ui->subtitleTable->setSortingEnabled(false);
    ui->subtitleTable->setItemDelegateForColumn(4,new TrackDelegate(&tracks,ui->subtitleTable));
    ui->subtitleTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    ui->subtitleTable->setColumnWidth(0, 40);
    ui->subtitleTable->setColumnWidth(1, 120);
    ui->subtitleTable->setColumnWidth(2, 120);
    connect(ui->subtitleTable, &QTableWidget::cellChanged, this, &MainWindow::editCell);
    connect(ui->subtitleTable->itemDelegate(), &QAbstractItemDelegate::closeEditor, this, [this] {
        // 等待編輯器關閉後恢復高亮；暫停播放時也會更新。
        QTimer::singleShot(0, this, [this] { syncPosition(player->position()); });
    });
    setupEditingActions();
    subtitleEditor = std::make_unique<SubtitleEditor>(*this, ui->subtitleMenu, trackMenu);
    toolbar->setToolButtonStyle(Qt::ToolButtonIconOnly);toolbar->setMovable(false);
    const QVector<QPair<QAction*,QStyle::StandardPixmap>> icons{
        {undo,QStyle::SP_ArrowBack},{redo,QStyle::SP_ArrowForward},
        {open,QStyle::SP_DialogOpenButton},{ui->actionSave,QStyle::SP_DialogSaveButton},
        {ui->actionAddCue,QStyle::SP_FileIcon},{ui->actionRemoveCue,QStyle::SP_TrashIcon}};
    for(const auto &entry:icons){entry.first->setIcon(style()->standardIcon(entry.second));entry.first->setToolTip(entry.first->text());}
    ui->commandBar->hide();ui->addCueButton->hide();ui->removeCueButton->hide();
    ui->previewHeading->hide();ui->tableHeading->hide();ui->timelineHeading->hide();
    connect(ui->subtitleTable->itemDelegateForColumn(4),&QAbstractItemDelegate::closeEditor,this,[this] {
        QTimer::singleShot(0,this,[this]{syncPosition(player->position());});
    });
    refreshTable();
    updatePlaybackUiState();
}

MainWindow::~MainWindow() {
    qApp->removeEventFilter(this);
    subtitleEditor.reset();
    disconnect(mediaProbe,nullptr,this,nullptr);
    mediaProbeThread->quit();
    mediaProbeThread->wait();
    disconnect(preview,nullptr,this,nullptr);
    disconnect(player,nullptr,this,nullptr);
    player->setVideoSink(nullptr);
    disconnect(timeline,nullptr,this,nullptr);
    if(fullscreenWindow)toggleFullscreen();
    // QUndoStack clears commands on destruction and can emit clean/index signals.
    disconnect(history,nullptr,this,nullptr);delete history;history=nullptr;
    delete ui;
}

void MainWindow::updateState()
{
    setWindowTitle(tr("Subtitle Studio %1 — %2[*]").arg(QString::fromLatin1(StudioVersion::display),projectName));
    setWindowModified(modified);
    ui->subtitleCount->setText(tr("%1 筆").arg(subtitles.size()));
    ui->statusBar->showMessage(tr("%1 | %2 段字幕 | UTF-8").arg(currentPath.isEmpty() ? tr("未命名") : currentPath).arg(subtitles.size()));
    const auto rows = ui->subtitleTable->selectionModel()->selectedRows();
    const bool selected = !rows.isEmpty();
    const bool editable = selected && std::all_of(rows.begin(), rows.end(), [this](const QModelIndex &index) {
        return index.row() < subtitles.size() && trackEditable(subtitles.at(index.row()).trackId);
    });
    const int row = ui->subtitleTable->currentRow();
    const bool currentEditable = row >= 0 && row < subtitles.size() && trackEditable(subtitles[row].trackId);
    ui->actionRemoveCue->setEnabled(editable);ui->removeCueButton->setEnabled(editable);
    if(auto *edit=findChild<QAction*>("actionEditCue"))edit->setEnabled(currentEditable);
    ui->actionShift->setEnabled(!subtitles.isEmpty());ui->shiftButton->setEnabled(!subtitles.isEmpty());
    for(const auto &entry:QVector<QPair<QString,bool>>{{"actionCopyCues",selected},{"actionCutCues",editable && videoReady()},
            {"actionPasteCues",canPasteSubtitles(player->position(),trackSelector?trackSelector->currentData().toULongLong():0)},{"actionSplitCue",videoReady() && currentEditable
                && player->position()>subtitles.value(ui->subtitleTable->currentRow()).startMs
                && player->position()<subtitles.value(ui->subtitleTable->currentRow()).endMs}})
        if(auto *action=findChild<QAction*>(entry.first))action->setEnabled(entry.second);
    if(trackSelector){
        const int index=subtitleTrackIndex(tracks,trackSelector->currentData().toULongLong());
        const bool unlocked = index >= 0 && !tracks[index].locked;
        const bool canAddCue = unlocked && videoReady();
        ui->actionAddCue->setEnabled(canAddCue);
        ui->addCueButton->setEnabled(canAddCue);
        if (auto *end = findChild<QAction*>("actionMarkEnd")) end->setEnabled(canAddCue && player->isSeekable());
        for(const auto &entry:QVector<QPair<QString,bool>>{{"deleteTrackButton",index>=0 && canDeleteTrack(tracks[index].id)},
                {"renameTrackButton",unlocked},{"raiseTrackButton",unlocked && index>0 && !tracks[index-1].locked},
                {"lowerTrackButton",unlocked && index<tracks.size()-1 && !tracks[index+1].locked}})
            if(auto *button=findChild<QPushButton*>(entry.first))button->setEnabled(entry.second);
    }
    if (subtitleEditor) subtitleEditor->updateActions();
}

void MainWindow::refreshTable()
{
    ensureCueIds();
    QSet<quint64> selectedIds;
    for(const auto &index:ui->subtitleTable->selectionModel()->selectedRows())
        if(auto *cell=ui->subtitleTable->item(index.row(),0))selectedIds.insert(cell->data(Qt::UserRole).toULongLong());
    const int oldRow=ui->subtitleTable->currentRow();
    const quint64 currentId=oldRow>=0 && ui->subtitleTable->item(oldRow,0)
        ?ui->subtitleTable->item(oldRow,0)->data(Qt::UserRole).toULongLong():0;
    activeRows.clear();
    // 阻擋程式填入表格所產生的訊號，避免誤判為使用者修改。
    QSignalBlocker blocker(ui->subtitleTable);
    ui->subtitleTable->setRowCount(subtitles.size());
    for (int row = 0; row < subtitles.size(); ++row) {
        auto &item = subtitles[row];
        item.number = row + 1;
        const auto &track = tracks[qMax(0, subtitleTrackIndex(tracks,item.trackId))];
        const QStringList values{QString::number(item.number), SubtitleItem::formatTime(item.startMs),
                                 SubtitleItem::formatTime(item.endMs), item.text, track.name};
        for (int col = 0; col < 5; ++col) {
            auto *cell = new QTableWidgetItem(values[col]);
            if (col == 0) {cell->setFlags(cell->flags() & ~Qt::ItemIsEditable);cell->setData(Qt::UserRole,QVariant::fromValue(item.id));}
            if (track.locked) cell->setFlags(cell->flags() & ~Qt::ItemIsEditable);
            if (col == 4) {cell->setToolTip(subtitleTrackLabel(track));cell->setData(Qt::UserRole,QVariant::fromValue(item.trackId));cell->setForeground(subtitleTrackColor(item.trackId));}
            ui->subtitleTable->setItem(row, col, cell);
        }
    }
    ui->subtitleTable->clearSelection();
    for(int row=0;row<subtitles.size();++row)if(selectedIds.contains(subtitles[row].id))
        ui->subtitleTable->selectionModel()->select(ui->subtitleTable->model()->index(row,0),QItemSelectionModel::Select|QItemSelectionModel::Rows);
    const int currentRow=cueRow(currentId);
    ui->subtitleTable->selectionModel()->setCurrentIndex(ui->subtitleTable->model()->index(currentRow,3),QItemSelectionModel::NoUpdate);
    ui->subtitleTable->resizeRowsToContents();
    clickTimer->stop();
    activeRow = -1;
    previewDirty=true;lookup.rebuild(subtitles,tracks);
    if (timeline) timeline->dataChanged();
    if (subtitleEditor) subtitleEditor->cancelGesture();
    syncPreviewSelection();
    syncPosition(player->position());
    updateState();
}

void MainWindow::editCell(int row, int column)
{
    if (row < 0 || row >= subtitles.size() || column < 1 || column > 4) return;
    const auto *cell = ui->subtitleTable->item(row, column);
    if (!cell) return;
    SubtitleItem candidate = subtitles[row];
    if (!trackEditable(candidate.trackId)) {
        updateCueCells(row);
        return;
    }
    const QString value = cell->text();
    bool valid = true;
    if (column == 1) valid = SubtitleItem::parseTime(value, candidate.startMs);
    if (column == 2) valid = SubtitleItem::parseTime(value, candidate.endMs);
    if (column == 4) {
        candidate.trackId=ui->subtitleTable->item(row,4)->data(Qt::UserRole).toULongLong();
        if (!trackEditable(candidate.trackId)) { updateCueCells(row); return; }
    }
    if (column == 3) {
        candidate.text = value;
        if (value.size() > 65536) valid = false;
        for (const auto &line : value.split('\n')) if (line.trimmed().isEmpty()) valid = false;
        if (value.contains('\r')) valid = false;
    }
    if (!valid || !SubtitleTimePolicy::editAllowed(candidate.startMs,candidate.endMs,
            subtitles[row].startMs,subtitles[row].endMs,videoReady()?player->duration():-1)) {
        updateCueCells(row);
        QMessageBox::warning(this, tr("字幕格式錯誤"), tr("時間格式為 HH:mm:ss,zzz，開始不得為負、結束須晚於開始，且不得建立新的影片超界時間；字幕不可包含空白分隔行。"));
    } else if (candidate.startMs != subtitles[row].startMs || candidate.endMs != subtitles[row].endMs
        || candidate.text != subtitles[row].text || candidate.trackId != subtitles[row].trackId) {
        changeCues(tr("修改字幕"), {subtitles[row]}, {candidate});
    } else if (column == 1 || column == 2 || column == 4) {
        updateCueCells(row);
    }
}

void MainWindow::updateCueCells(int row)
{
    QSignalBlocker blocker(ui->subtitleTable);
    const auto &saved = subtitles[row];
    ui->subtitleTable->item(row, 1)->setText(SubtitleItem::formatTime(saved.startMs));
    ui->subtitleTable->item(row, 2)->setText(SubtitleItem::formatTime(saved.endMs));
    ui->subtitleTable->item(row, 3)->setText(saved.text);
    const auto &track = tracks[qMax(0, subtitleTrackIndex(tracks, saved.trackId))];
    auto *cell = ui->subtitleTable->item(row, 4);
    cell->setToolTip(subtitleTrackLabel(track));
    cell->setText(track.name);
    cell->setData(Qt::UserRole, QVariant::fromValue(saved.trackId));
    cell->setForeground(subtitleTrackColor(saved.trackId));
    for (int column = 1; column < ui->subtitleTable->columnCount(); ++column) {
        auto *item = ui->subtitleTable->item(row, column);
        item->setFlags(item->flags().setFlag(Qt::ItemIsEditable, !track.locked));
    }
    ui->subtitleTable->resizeRowToContents(row);
}

bool MainWindow::confirmChanges()
{
    if (!modified) return true;
    const auto answer = QMessageBox::question(this, tr("尚未儲存"), tr("要儲存目前的修改嗎？"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    return answer == QMessageBox::Discard || (answer == QMessageBox::Save && saveFile());
}

bool MainWindow::saveFile(bool saveAs)
{
    QString path=currentPath;
    if(saveAs || path.isEmpty()) {
        path=QFileDialog::getSaveFileName(this,tr("儲存專案"),path,tr("Subtitle Studio Project (*.ssp)"));
        if(path.isEmpty())return false;
        if(!path.endsWith(".ssp",Qt::CaseInsensitive)) {
            path+=".ssp";
            if(QFileInfo::exists(path) && QMessageBox::question(this,tr("確認覆寫"),tr("%1 已存在，要覆寫嗎？").arg(path),
                QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes)return false;
        }
    }
    QString error;if(!saveProjectTo(path,error)){QMessageBox::warning(this,tr("儲存失敗"),error);return false;}return true;
}

void MainWindow::newFile()
{
    if(!confirmChanges())return;
    pendingStart=-1;restorePosition=-1;previewRow=-1;
    applySubtitleStyle(newProjectStyle());
    subtitles.clear();tracks={{1,QStringLiteral("S1")}};nextCueId=1;nextTrackId=2;
    currentPath.clear();projectName=tr("未命名");createdWith=QString::fromLatin1(StudioVersion::display);applyVideoSource(QString());
    history->clear();modified=false;refreshTracks();refreshTable();
    timingStatus->setText(tr("F1 記錄開始 / F2 建立字幕"));
}

void MainWindow::openProject()
{
    const QString path=QFileDialog::getOpenFileName(this,tr("開啟專案"),{},tr("Subtitle Studio Project (*.ssp)"));
    if(path.isEmpty())return;
    // Validate before asking to discard the current document or saving it.
    StudioProject candidate;QString error;
    if(!ProjectFile::load(path,candidate,error)){QMessageBox::warning(this,tr("開啟失敗"),error);return;}
    if(!confirmChanges())return;
    if (VideoExporter::sameFile(path,currentPath)) {
        // The unsaved-changes dialog may have saved this document in place.
        if (!ProjectFile::load(path,candidate,error)) { QMessageBox::warning(this,tr("開啟失敗"),error); return; }
    }
    const bool legacy = candidate.sourceSchema == 1;
    applyProject(std::move(candidate),path);
    if (legacy) {
        QMessageBox::information(this,tr("Schema 1 專案"),
            tr("儲存時會使用 Schema 2。舊版 Subtitle Studio 可能無法開啟 Schema 2，可使用「另存專案」保留原檔。"));
    }
    if(!videoPath.isEmpty() && !QFileInfo::exists(videoPath))
        QMessageBox::information(this,tr("影片不存在"),tr("已保留所有字幕與軌道。請使用「開啟或重新連結影片」指定影片：\n%1").arg(videoPath));
}

void MainWindow::importFile()
{
    const QString path=QFileDialog::getOpenFileName(this,tr("匯入 SRT 字幕"),{},tr("SRT 字幕 (*.srt)"));
    if(path.isEmpty())return;
    bool replace=false;
    if(!subtitles.isEmpty()) {
        QMessageBox choice(QMessageBox::Question,tr("匯入 SRT"),tr("合併到目前編輯軌道，或替換全部字幕？軌道設定會保留。"),QMessageBox::Cancel,this);
        auto *merge=choice.addButton(tr("合併"),QMessageBox::AcceptRole);
        auto *replacement=choice.addButton(tr("替換全部字幕"),QMessageBox::DestructiveRole);
        choice.exec();if(choice.clickedButton()!=merge && choice.clickedButton()!=replacement)return;
        replace=choice.clickedButton()==replacement;
        if(replace && QMessageBox::question(this,tr("確認替換"),tr("替換目前全部字幕？此操作可復原。"),
            QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes)return;
    }
    QString error;if(!importSrtFrom(path,replace,error))QMessageBox::warning(this,tr("匯入失敗"),error);
}

void MainWindow::exportFile()
{
    if(QMessageBox::warning(this,tr("SRT 格式限制"),tr("將依開始時間、軌道順序及穩定 ID 匯出全部字幕，包含未啟用影片輸出的軌道。SRT 僅保存文字與時間。"),
        QMessageBox::Save|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Save)return;
    QString path=QFileDialog::getSaveFileName(this,tr("匯出 SRT 字幕"),{},tr("SRT 字幕 (*.srt)"));if(path.isEmpty())return;
    if(!path.endsWith(".srt",Qt::CaseInsensitive)) {
        path+=".srt";
        if(QFileInfo::exists(path) && QMessageBox::question(this,tr("確認覆寫"),tr("%1 已存在，要覆寫嗎？").arg(path),
            QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes)return;
    }
    QString error;if(!exportSrtTo(path,error))QMessageBox::warning(this,tr("匯出失敗"),error);
}
void MainWindow::addSubtitle()
{
    if (!videoReady()) return;
    SubtitleItem item;
    item.startMs = player->position();
    if (item.startMs >= player->duration()) { timingStatus->setText(tr("播放位置已到影片結尾，無法新增字幕。")); return; }
    item.endMs = qMin(qMin(item.startMs, SubtitleTimePolicy::limit-1) + 2000,
                      qMin(player->duration(), SubtitleTimePolicy::limit-1));
    if(!SubtitleTimePolicy::valid(item.startMs,item.endMs))return;
    item.trackId = trackSelector ? trackSelector->currentData().toULongLong() : tracks.first().id;
    item.text = tr("新字幕");
    if(!insertCue(item))return;
    ui->subtitleTable->setCurrentCell(subtitles.size() - 1, 3);
}

void MainWindow::removeSubtitle()
{
    auto rows = ui->subtitleTable->selectionModel()->selectedRows();
    if (rows.isEmpty()) return;
    for (const auto &row : rows) if (!trackEditable(subtitles[row.row()].trackId)) return;
    ensureCueIds();
    std::sort(rows.begin(), rows.end(), [](const QModelIndex &a, const QModelIndex &b) { return a.row() < b.row(); });
    QVector<QPair<int, SubtitleItem>> removed;
    for (const auto &row : rows) removed.append({row.row(), subtitles[row.row()]});
    executeEdit(tr("刪除字幕"), [this, removed] {
        QSet<quint64> ids;for(const auto &entry:removed)ids.insert(entry.second.id);
        subtitles.erase(std::remove_if(subtitles.begin(),subtitles.end(),[&ids](const SubtitleItem &cue){return ids.contains(cue.id);}),subtitles.end());
    }, [this, removed] {
        for (const auto &entry : removed) subtitles.insert(qMin(entry.first, int(subtitles.size())), entry.second);
    });
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (exporter && exporter->busy()) {
        if(QMessageBox::question(this,tr("正在輸出"),tr("取消輸出？清理完成後請再次關閉。"))==QMessageBox::Yes)exporter->cancel();
        event->ignore(); return;
    }
    if (!confirmChanges()) { event->ignore(); return; }
    if(fullscreenWindow)toggleFullscreen();
    event->accept();
}


#include <QTimer>
#include <QApplication>
#include <QSlider>
#include <QUrl>
#include <climits>
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QAudioOutput>
#endif

void MainWindow::setupPlayer()
{
    player = new QMediaPlayer(this);
    player->setObjectName("mediaPlayer");
    preview = new VideoPreviewWidget(ui->videoSurface);
    preview->setObjectName("videoWidget");
    ui->previewSymbol->hide();
    ui->previewMessage->hide();
    while (auto *item = ui->videoLayout->takeAt(0)) delete item;
    ui->videoLayout->addWidget(preview, 1);
    player->setVideoSink(preview->videoSink());
    applySubtitleStyle(newProjectStyle());
    auto *volume = new QSlider(Qt::Horizontal, this);
    volume->setObjectName("volumeSlider");
    volume->setRange(0, 100); volume->setValue(70); volume->setMaximumWidth(100);
    volume->setAccessibleName(tr("音量"));
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    auto *audio = new QAudioOutput(this);
    player->setAudioOutput(audio); audio->setVolume(0.7f);
    connect(volume, &QSlider::valueChanged, audio, [audio](int value) { audio->setVolume(value / 100.0f); });
#else
    player->setVolume(70);
    connect(volume, &QSlider::valueChanged, player, &QMediaPlayer::setVolume);
#endif
    auto *stop = new QPushButton(tr("停止"), this);
    stop->setObjectName("stopButton");
    ui->playbackButtonsLayout->insertWidget(1, stop);
    ui->playbackButtonsLayout->addStretch();
    ui->playbackButtonsLayout->addWidget(new QLabel(tr("音量"), this));
    ui->playbackButtonsLayout->addWidget(volume);
    previewOverflow = new QLabel(tr("字幕超出安全範圍"), this);
    previewOverflow->setObjectName("previewOverflow");
    previewOverflow->setTextFormat(Qt::PlainText);
    previewOverflow->setStyleSheet("color:white;");
    previewOverflow->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    ui->playbackButtonsLayout->addWidget(previewOverflow, 1);
    previewOverflow->hide();
    const auto showRenderStatus = [this] {
        const auto &layout = preview->captionLayout();
        QStringList details;
        if (layout.overflow) details.append(tr("字幕超出可用範圍"));
        if (layout.positionClamped) details.append(tr("部分字幕已限制在影片內"));
        if (!layout.fontSubstitutions.isEmpty())
            details.append(tr("字型替代：%1").arg(layout.fontSubstitutions.join(QStringLiteral("、"))));
        previewOverflow->setText(details.join(QStringLiteral(" · ")));
        previewOverflow->setToolTip(QStringLiteral("<qt>%1</qt>").arg(previewOverflow->text().toHtmlEscaped()));
        previewOverflow->setVisible(!details.isEmpty());
    };
    connect(preview, &VideoPreviewWidget::renderStatusChanged, previewOverflow, showRenderStatus);
    previewGuides = new QToolButton(this);
    previewGuides->setObjectName("previewGuides");
    previewGuides->setText(tr("編輯外框"));
    previewGuides->setToolTip(tr("關閉編輯外框即可查看輸出字幕樣式"));
    previewGuides->setCheckable(true);
    previewGuides->setChecked(true);
    ui->playbackButtonsLayout->addWidget(previewGuides);
    connect(previewGuides, &QToolButton::toggled, preview, &VideoPreviewWidget::setEditingGuides);
    connect(preview, &VideoPreviewWidget::framePresented, this, [this] {
        if (!settingSource && followsFrameTimestamp()) updatePreviews(player->position());
    });
    connect(preview, &VideoPreviewWidget::guidesChanged, this, [this] {
        previewDirty = true;
        updatePreviews(player->position());
    });
    auto *fullscreen=new QToolButton(this);fullscreen->setObjectName("fullscreenButton");
    fullscreen->setIcon(style()->standardIcon(QStyle::SP_TitleBarMaxButton));
    fullscreen->setToolTip(tr("全螢幕預覽"));fullscreen->setAccessibleName(fullscreen->toolTip());
    ui->previewHeadingLayout->addWidget(fullscreen);
    connect(fullscreen,&QToolButton::clicked,this,&MainWindow::toggleFullscreen);
    ui->playPauseButton->setMinimumSize(32,28);ui->playPauseButton->setText(QString());
    ui->playPauseButton->setIcon(style()->standardIcon(QStyle::SP_MediaPlay));ui->playPauseButton->setToolTip(tr("播放"));
    stop->setText(QString());stop->setIcon(style()->standardIcon(QStyle::SP_MediaStop));stop->setToolTip(tr("停止"));
    ui->previewHeading->setText(tr("影片預覽 · Fit"));
    ui->mediaState->setTextFormat(Qt::PlainText);
    ui->mediaState->setText(tr("尚未開啟影片"));
    ui->playPauseButton->setEnabled(false); stop->setEnabled(false);
    ui->positionSlider->setEnabled(false);
    ui->positionSlider->setRange(0, 0);
    connect(ui->actionOpen, &QAction::triggered, this, &MainWindow::openVideo);
    connect(ui->openVideoButton, &QPushButton::clicked, this, &MainWindow::openVideo);
    connect(stop, &QPushButton::clicked, this, [this] { if (!videoReady()) return; preview->setFramesEnabled(false); player->stop(); syncPosition(player->position()); });
    auto playing = [this] {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        return player->playbackState() == QMediaPlayer::PlayingState;
#else
        return player->state() == QMediaPlayer::PlayingState;
#endif
    };
    connect(ui->playPauseButton, &QPushButton::clicked, this, [this, playing] {
        if (!videoReady()) return;
        if (playing()) player->pause(); else player->play();
        syncPosition(player->position());
    });
    auto stateChanged = [this, playing] {
        if (player->playbackState() != QMediaPlayer::StoppedState) preview->setFramesEnabled(true);
        ui->playPauseButton->setIcon(style()->standardIcon(playing()?QStyle::SP_MediaPause:QStyle::SP_MediaPlay));
        ui->playPauseButton->setToolTip(playing()?tr("暫停"):tr("播放"));
        syncPosition(player->position());
    };
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    connect(player, &QMediaPlayer::playbackStateChanged, this, stateChanged);
    connect(player, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error, const QString &message) {
        updatePlaybackUiState();
        ui->mediaState->setText(tr("播放失敗：%1").arg(message));
    });
#else
    connect(player, &QMediaPlayer::stateChanged, this, stateChanged);
    connect(player, QOverload<QMediaPlayer::Error>::of(&QMediaPlayer::error), this, [this] {
        ui->mediaState->setText(tr("播放失敗：%1").arg(player->errorString()));
    });
#endif
    const auto queueInspection = [this] { QTimer::singleShot(0, this, &MainWindow::inspectMedia); };
    connect(player, &QMediaPlayer::tracksChanged, this, queueInspection);
    connect(player, &QMediaPlayer::activeTracksChanged, this, queueInspection);
    connect(player, &QMediaPlayer::mediaStatusChanged, this, [this, queueInspection](QMediaPlayer::MediaStatus status) {
        queueInspection();
        if (status == QMediaPlayer::InvalidMedia || status == QMediaPlayer::NoMedia) preview->clearFrame();
        if (status == QMediaPlayer::LoadingMedia || status == QMediaPlayer::InvalidMedia || status == QMediaPlayer::NoMedia) { clickTimer->stop(); pendingRow=-1; }
        if (status == QMediaPlayer::LoadingMedia) ui->mediaState->setText(tr("載入中…"));
        else if (status == QMediaPlayer::InvalidMedia) ui->mediaState->setText(tr("無法播放：%1").arg(player->errorString()));
        else if (status == QMediaPlayer::EndOfMedia) ui->mediaState->setText(tr("播放結束"));
        else if (videoReady()) ui->mediaState->setText(tr("影片已載入"));
        else ui->mediaState->setText(tr("尚未開啟影片"));
        updatePlaybackUiState();
        if(videoReady()){previewDirty=true;restorePlaybackPosition();syncPosition(player->position());}
    });
    connect(player, &QMediaPlayer::positionChanged, this, [this](qint64 position) {
        if (!timeline || !timeline->isScrubbing()) syncPosition(position);
    });
    connect(player, &QMediaPlayer::durationChanged, this, [this](qint64 duration) {
        updatePlaybackUiState();
        if (timeline) timeline->setDuration(duration);
        QSignalBlocker blocker(ui->positionSlider);
        ui->positionSlider->setRange(0, int(qMin(duration, qint64(INT_MAX))));
        restorePlaybackPosition();
        syncPosition(player->position());
    });
    connect(player, &QMediaPlayer::seekableChanged, this, [this] { updatePlaybackUiState(); restorePlaybackPosition(); });
    connect(player, &QMediaPlayer::hasVideoChanged, this, [this, queueInspection] {
        queueInspection();
        updatePlaybackUiState();
        restorePlaybackPosition();
    });
    connect(ui->positionSlider, &QSlider::sliderMoved, this, [this](int value) { seek(value); });
    connect(ui->positionSlider, &QSlider::valueChanged, this, [this](int value) {
        if (!ui->positionSlider->isSliderDown()) seek(value);
    });
    clickTimer = new QTimer(this); clickTimer->setSingleShot(true);
    connect(ui->subtitleTable, &QTableWidget::cellClicked, this, [this](int row, int) {
        if (!videoReady() || !player->isSeekable()) return;
        pendingRow = row; clickTimer->start(QApplication::doubleClickInterval());
    });
    connect(ui->subtitleTable, &QTableWidget::cellDoubleClicked, clickTimer, &QTimer::stop);
    connect(clickTimer, &QTimer::timeout, this, [this] {
        if (pendingRow >= 0 && pendingRow < subtitles.size()) seek(subtitles[pendingRow].startMs);
    });
    syncPosition(0);
}

void MainWindow::openVideo()
{
    const QString path = QFileDialog::getOpenFileName(this, tr("開啟影片"), {},
        tr("影片 (*.mp4 *.mkv *.avi *.mov *.webm *.wmv);;所有檔案 (*)"));
    if (path.isEmpty()) return;
    relinkVideo(path);
}

void MainWindow::seek(qint64 position)
{
    if (subtitleEditor) subtitleEditor->cancelGesture();
    if (!videoReady() || !player->isSeekable()) return;
    // 停止時只改時間未必解碼畫面，先轉暫停再定位，讓目標影格可供預覽。
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    if (player->playbackState() == QMediaPlayer::StoppedState) player->pause();
#else
    if (player->state() == QMediaPlayer::StoppedState) player->pause();
#endif
    const auto target = qBound(qint64(0), position, player->duration());
    if (target != player->position()) player->setPosition(target);
}

void MainWindow::syncPosition(qint64 position)
{
    if (timeline) timeline->setPosition(position);
    QSignalBlocker sliderBlocker(ui->positionSlider);
    if (!ui->positionSlider->isSliderDown()) ui->positionSlider->setValue(int(qMin(position, qint64(INT_MAX))));
    ui->playbackTime->setText(SubtitleItem::formatTime(position) + " / " + SubtitleItem::formatTime(player->duration()));
    updatePreviews(position);
    const auto rows = captionRowsAt(position, false);
    int row = previewRow < 0 ? lookup.find(position) : -1;
    if (previewRow >= 0)
        for (int candidate : rows)
            if (row < 0 || cueBefore(candidate, row)) row = candidate;
    const int current=ui->subtitleTable->currentRow();
    if(auto *action=findChild<QAction*>("actionSplitCue"))action->setEnabled(videoReady() && current>=0 && current<subtitles.size()
        && trackEditable(subtitles[current].trackId)
        && player->position()>subtitles[current].startMs && player->position()<subtitles[current].endMs);
    if(auto *action=findChild<QAction*>("actionPasteCues"))action->setEnabled(canPasteSubtitles(player->position(),trackSelector?trackSelector->currentData().toULongLong():0));
    // 編輯器開啟時，背景變更也可能觸發 delegate 重設文字與游標；暫緩表格高亮。
    if (auto *editor = ui->subtitleTable->findChild<QLineEdit*>()) {
        if (editor->isVisible()) return;
    }
    for(auto *editor:ui->subtitleTable->findChildren<QComboBox*>())if(editor->isVisible())return;
    if (rows == activeRows && row==activeRow) return;
    QSignalBlocker tableBlocker(ui->subtitleTable);
    auto paintRow = [this](int r, const QBrush &brush) {
        if (r < 0 || r >= ui->subtitleTable->rowCount()) return;
        for (int c = 0; c < ui->subtitleTable->columnCount(); ++c) if (auto *cell = ui->subtitleTable->item(r, c)) cell->setBackground(brush);
    };
    for(int r:activeRows)paintRow(r,QBrush());
    for(int r:rows)paintRow(r,QBrush(QColor("#304b70")));
    activeRows=rows;activeRow = row;
    // 使用底色而非改變選取列，保留使用者的編輯與多列刪除選取；不產生點擊訊號。
    if (row >= 0 && !(QApplication::focusWidget() && ui->subtitleTable->isAncestorOf(QApplication::focusWidget()) && QApplication::focusWidget() != ui->subtitleTable))
        ui->subtitleTable->scrollToItem(ui->subtitleTable->item(row, 0), QAbstractItemView::EnsureVisible);
}

QSet<int> MainWindow::captionRowsAt(qint64 position, bool forPreview)
{
    auto rows = forPreview ? lookup.findAll(position, frameCursor) : lookup.findAll(position);
    if (previewRow >= 0 && previewRow < subtitles.size()) {
        rows.remove(previewRow);
        if (position >= dragStart && position < dragEnd) rows.insert(previewRow);
    }
    return rows;
}

bool MainWindow::cueBefore(int a, int b) const
{
    const auto ta = a == previewRow ? dragTrack : subtitles[a].trackId;
    const auto tb = b == previewRow ? dragTrack : subtitles[b].trackId;
    const auto sa = a == previewRow ? dragStart : subtitles[a].startMs;
    const auto sb = b == previewRow ? dragStart : subtitles[b].startMs;
    return subtitlePriorityBefore(subtitleTrackIndex(tracks,ta),sa,a,
                                  subtitleTrackIndex(tracks,tb),sb,b);
}

bool MainWindow::followsFrameTimestamp() const
{
    if (!preview->showsEditingGuides()) return true;
    return player->playbackState() == QMediaPlayer::PlayingState
        && previewRow < 0 && !(timeline && timeline->isScrubbing());
}

void MainWindow::updatePreviews(qint64 position)
{
    // Output preview uses the PTS of the displayed frame, as FFmpeg's
    // compositor does. The paused editor can still address each cue boundary.
    const qint64 frame = preview->presentedPosition();
    const bool editing = preview->showsEditingGuides();
    const auto frozen = subtitleEditor ? subtitleEditor->previewTime() : -1;
    if (editing && frozen >= 0) position = frozen;
    else if (frame >= 0 && followsFrameTimestamp()) position = frame;
    auto rows = captionRowsAt(position, true);
    if (!editing && previewRow >= 0 && previewRow < subtitles.size()) {
        const auto &saved = subtitles[previewRow];
        rows.remove(previewRow);
        if (position >= saved.startMs && position < saved.endMs) rows.insert(previewRow);
    }
    if (!previewDirty && previewRow < 0 && rows == previewRows) return;
    previewDirty = false;
    previewRows = rows;

    QVector<int> ordered(rows.begin(), rows.end());
    std::sort(ordered.begin(), ordered.end(), [this,editing](int a, int b) {
        if (editing) return cueBefore(a, b);
        const auto &first = subtitles[a], &second = subtitles[b];
        return subtitlePriorityBefore(subtitleTrackIndex(tracks,first.trackId),first.startMs,a,
                                      subtitleTrackIndex(tracks,second.trackId),second.startMs,b);
    });
    QVector<RenderCaption> captions;
    captions.reserve(ordered.size());
    for (int r : ordered) {
        const auto &cue = subtitles[r];
        const auto trackId = editing && r == previewRow ? dragTrack : cue.trackId;
        const int trackIndex = subtitleTrackIndex(tracks, trackId);
        if (trackIndex < 0) continue;
        const auto &track = tracks[trackIndex];
        if (editing ? !track.visible : !track.exportEnabled) continue;
        if (editing && subtitleEditor) captions.append(subtitleEditor->caption(cue, track));
        else captions.append(SubtitleRenderer::resolve(cue, track, projectStyle,
                             editing ? subtitleTrackColor(trackId) : QColor{}));
    }
    preview->setCaptions(captions);
}
bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    const auto type = event->type();
    auto *eventWidget=qobject_cast<QWidget*>(watched);
    if(fullscreenWindow && ((watched==fullscreenWindow && type==QEvent::Close)
        || (type==QEvent::KeyPress && eventWidget
            && (eventWidget==fullscreenWindow || fullscreenWindow->isAncestorOf(eventWidget))
            && static_cast<QKeyEvent*>(event)->key()==Qt::Key_Escape
            && !(subtitleEditor && subtitleEditor->gestureActive())
            && !(timeline && timeline->isInteracting())))) {
        if(type==QEvent::Close)event->ignore();
        toggleFullscreen();return true;
    }
    if(type==QEvent::ShortcutOverride && (qobject_cast<QLineEdit*>(watched)
        || qobject_cast<QTextEdit*>(watched) || qobject_cast<QPlainTextEdit*>(watched))) {
        const auto *key=static_cast<QKeyEvent*>(event);
        if(key->key()==Qt::Key_F1 || key->key()==Qt::Key_F2 || key->key()==Qt::Key_Delete || key->key()==Qt::Key_Backspace
            || (key->modifiers().testFlag(Qt::ControlModifier)
            && (key->key()==Qt::Key_Z || key->key()==Qt::Key_Y || key->key()==Qt::Key_C || key->key()==Qt::Key_X || key->key()==Qt::Key_V))) {
            event->accept();return true;
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::toggleFullscreen() {
    if (subtitleEditor) subtitleEditor->cancelGesture();
    if(!fullscreenWindow && !videoReady())return;
    if(!fullscreenWindow) {
        fullscreenWindow=new QWidget(this,Qt::Window);
        fullscreenWindow->setObjectName("previewFullscreen");fullscreenWindow->setStyleSheet("background:black;");
        auto *layout=new QVBoxLayout(fullscreenWindow);layout->setContentsMargins(0,0,0,0);
        auto *restore=new QToolButton(fullscreenWindow);restore->setIcon(style()->standardIcon(QStyle::SP_TitleBarNormalButton));
        restore->setToolTip(tr("還原預覽 (Esc)"));restore->setAccessibleName(restore->toolTip());
        auto *controls = new QHBoxLayout;
        controls->addWidget(previewOverflow, 1);
        controls->addWidget(previewGuides);
        controls->addWidget(restore);
        layout->addLayout(controls);
        connect(restore,&QToolButton::clicked,this,&MainWindow::toggleFullscreen);
        ui->previewPanelLayout->removeWidget(ui->previewAspectContainer);
        layout->addWidget(ui->previewAspectContainer,1);
        if (auto *previewScreen = screen()) {
            fullscreenWindow->setScreen(previewScreen);
            fullscreenWindow->setGeometry(previewScreen->geometry());
        }
        fullscreenWindow->showFullScreen();fullscreenWindow->setFocus();
    } else {
        auto *window=fullscreenWindow;fullscreenWindow=nullptr;
        ui->playbackButtonsLayout->addWidget(previewOverflow, 1);
        ui->playbackButtonsLayout->addWidget(previewGuides);
        window->layout()->removeWidget(ui->previewAspectContainer);
        ui->previewAspectContainer->setParent(ui->previewPanel);
        ui->previewPanelLayout->insertWidget(1,ui->previewAspectContainer,1);
        ui->previewAspectContainer->show();
        window->hide();window->deleteLater();
    }
}

void MainWindow::setupTimeline()
{
    ui->ruler->hide(); ui->track->hide();
    ui->timelineHeading->setText(tr("時間軸（拖曳移動；邊緣調整；Esc 取消）"));
    timeline = new TimelineWidget(&subtitles, this);
    timeline->setTracks(&tracks);
    ui->timelinePanelLayout->addWidget(timeline);
    auto *zoom = new QComboBox(this);zoom->setObjectName("timelineZoom");
    zoom->addItem(tr("放大：10 ms / px"), 10);
    zoom->addItem(tr("一般：50 ms / px"), 50);
    zoom->addItem(tr("縮小：200 ms / px"), 200);
    zoom->addItem(tr("總覽：1000 ms / px"), 1000);
    zoom->setCurrentIndex(1);
    zoom->setToolTip(tr("滾輪縮放；Shift+滾輪水平捲動；軌道標籤或 Alt+滾輪垂直捲動"));
    connect(timeline,&TimelineWidget::zoomChanged,zoom,[zoom](int value) {
        QSignalBlocker blocker(zoom);
        int index=zoom->findData(value);
        if(index<0){while(zoom->count()>4)zoom->removeItem(4);zoom->addItem(QObject::tr("%1 ms / px").arg(value),value);index=zoom->count()-1;}
        zoom->setCurrentIndex(index);
    });
    auto *timelineOptions = new QHBoxLayout;
    timelineOptions->addWidget(zoom,1);
    ui->timelinePanelLayout->addLayout(timelineOptions);
    auto *trackBar = new QHBoxLayout;
    trackSelector = new QComboBox(this);trackSelector->setObjectName("trackSelector");trackBar->addWidget(trackSelector);
    connect(trackSelector,&QComboBox::currentIndexChanged,this,[this]{if(history)updateState();});
    trackMenu=menuBar()->addMenu(tr("軌道"));
    auto button = [&](const QString &text, const QString &name, auto callback) {
        auto *b=new QPushButton(text,this);b->setObjectName(name);b->hide();
        connect(b,&QPushButton::clicked,this,callback);
        auto *action=trackMenu->addAction(text);
        connect(action,&QAction::triggered,b,&QPushButton::click);
        connect(trackMenu,&QMenu::aboutToShow,action,[action,b]{action->setEnabled(b->isEnabled());});
    };
    button(tr("新增軌道"),"addTrackButton",[this]{addTrack();});
    button(tr("刪除軌道"),"deleteTrackButton",[this]{
        if(tracks.size()<2)return;
        if(QMessageBox::question(this,tr("刪除軌道"),tr("刪除此軌道？字幕將保留並移至相鄰軌道。"),QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)==QMessageBox::Yes)
            deleteTrack(trackSelector->currentData().toULongLong());
    });
    button(tr("上移"),"raiseTrackButton",[this]{moveTrack(trackSelector->currentData().toULongLong(),-1);});
    button(tr("下移"),"lowerTrackButton",[this]{moveTrack(trackSelector->currentData().toULongLong(),1);});
    button(tr("重新命名"),"renameTrackButton",[this]{
        const int index=subtitleTrackIndex(tracks,trackSelector->currentData().toULongLong());if(index<0)return;
        bool ok=false;QString name=QInputDialog::getText(this,tr("軌道名稱"),tr("名稱"),QLineEdit::Normal,tracks[index].name,&ok).trimmed();
        if(!ok || name.isEmpty() || name==tracks[index].name)return;
        if(!subtitleTrackNameValid(tracks,name,tracks[index].id)) {QMessageBox::warning(this,tr("軌道名稱"),tr("軌道名稱不得空白或重複。"));return;}
        renameTrack(tracks[index].id, name);
    });
    timelineOptions->addLayout(trackBar);refreshTracks();
    auto *snap = new QCheckBox(tr("Snapping"),this);snap->setObjectName("snapping");snap->setChecked(true);
    timelineOptions->addWidget(snap);connect(snap,&QCheckBox::toggled,timeline,&TimelineWidget::setSnapping);
    connect(timeline,&TimelineWidget::cueEditRequested,this,[this](quint64 cueId,qint64 start,qint64 end,quint64 id) {
        commitCueEdit(cueRow(cueId), start, end, id);
    });
    connect(timeline,&TimelineWidget::cuePreviewRequested,this,[this](quint64 cueId,qint64 start,qint64 end,quint64 id){
        const int row = cueRow(cueId);
        if(row<0 || row>=subtitles.size())return;
        if (previewRow != row || dragTrack != id) previewDirty = true;
        previewRow=row;dragStart=start;dragEnd=end;dragTrack=id;syncPosition(player->position());
        timingStatus->setText(SubtitleItem::formatTime(start)+" – "+SubtitleItem::formatTime(end));
    });
    connect(timeline,&TimelineWidget::editCancelled,this,[this]{
        if (previewRow >= 0) previewDirty = true;
        previewRow=-1;syncPosition(player->position());
        if(pendingStart<0)timingStatus->setText(tr("F1 記錄開始 / F2 建立字幕"));
    });
    connect(zoom, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
        [this, zoom] { timeline->setZoom(zoom->currentData().toInt()); });
    auto *follow = new QCheckBox(tr("Auto Follow"), this);
    follow->setObjectName("autoFollow"); follow->setChecked(true);
    timelineOptions->addWidget(follow);
    connect(follow, &QCheckBox::toggled, timeline, &TimelineWidget::setAutoFollow);
    connect(timeline, &TimelineWidget::autoFollowChanged, follow, &QCheckBox::setChecked);
    connect(timeline, &TimelineWidget::previewRequested, this, &MainWindow::syncPosition);
    connect(timeline, &TimelineWidget::seekRequested, this, &MainWindow::seek);
    connect(timeline,&TimelineWidget::selectionRequested,this,[this](quint64 id,bool toggle) {
        clickTimer->stop();
        selectCueId(id, toggle);
    });
    connect(timeline,&TimelineWidget::contextRequested,this,[this](const QPoint &global, quint64 id, qint64 time, quint64 track) {
        showTimelineMenu(global, cueRow(id), time, track);
    });
    connect(timeline,&TimelineWidget::editRequested,this,&MainWindow::editSubtitleById);
    connect(ui->subtitleTable, &QTableWidget::itemSelectionChanged, this, &MainWindow::syncSelection);
    connect(ui->subtitleTable, &QTableWidget::currentCellChanged, this, [this]{syncSelection();});
    timingStatus = new QLabel(tr("F1 記錄開始 / F2 建立字幕"), this);
    ui->timelinePanelLayout->addWidget(timingStatus);
    auto *start = new QAction(tr("記錄開始 (F1)"), this);
    auto *end = new QAction(tr("建立字幕 (F2)"), this);
    start->setObjectName("actionMarkStart"); end->setObjectName("actionMarkEnd");
    start->setShortcut(QKeySequence(Qt::Key_F1)); end->setShortcut(QKeySequence(Qt::Key_F2));
    ui->subtitleMenu->addActions({start, end});
    connect(start, &QAction::triggered, this, &MainWindow::markStart);
    connect(end, &QAction::triggered, this, &MainWindow::markEnd);
    ui->actionShift->setEnabled(true);
    connect(ui->actionShift, &QAction::triggered, this, &MainWindow::shiftDialog);
    connect(ui->shiftButton, &QPushButton::clicked, ui->actionShift, &QAction::trigger);
}
void MainWindow::syncSelection()
{
    syncPreviewSelection();
    const int row=ui->subtitleTable->currentRow();
    if(trackSelector && row>=0 && row<subtitles.size())trackSelector->setCurrentIndex(subtitleTrackIndex(tracks,subtitles[row].trackId));
    if (subtitleEditor) subtitleEditor->selectionChanged();
    if(history)updateState();
}
void MainWindow::syncPreviewSelection()
{
    const auto ids = selectedCueIds();
    timeline->setSelection(QSet<quint64>(ids.cbegin(), ids.cend()));
    preview->setSelectedCaptions(ids);
}

QVector<quint64> MainWindow::selectedCueIds() const
{
    QVector<quint64> selection;
    for (const auto &index : ui->subtitleTable->selectionModel()->selectedRows()) {
        if (auto *item = ui->subtitleTable->item(index.row(), 0))
            selection.append(item->data(Qt::UserRole).toULongLong());
    }
    std::sort(selection.begin(), selection.end());
    return selection;
}

void MainWindow::selectCueId(quint64 id, bool toggle, bool keepSelection)
{
    auto *selection = ui->subtitleTable->selectionModel();
    const int row = cueRow(id);
    {
        const QSignalBlocker block(ui->subtitleTable);
        if (row < 0) {
            selection->clear();
        } else {
            const auto index = ui->subtitleTable->model()->index(row, 0);
            if (toggle || !keepSelection || !selection->isRowSelected(row, {}))
                selection->select(index, (toggle ? QItemSelectionModel::Toggle : QItemSelectionModel::ClearAndSelect) | QItemSelectionModel::Rows);
            selection->setCurrentIndex(index.siblingAtColumn(3), QItemSelectionModel::NoUpdate);
        }
    }
    syncSelection();
}
void MainWindow::markStart()
{
    if (!videoReady()) return;
    if (player->duration() <= 0 || !player->isSeekable()) {
        timingStatus->setText(tr("請先載入可定位的影片。")); return;
    }
    pendingStart = player->position();
    timingStatus->setText(tr("已記錄開始：%1；按 F2 建立字幕").arg(SubtitleItem::formatTime(pendingStart)));
}
void MainWindow::markEnd()
{
    if (!videoReady() || !player->isSeekable()) return;
    if (pendingStart < 0) { QMessageBox::warning(this, tr("快速打軸"), tr("請先按 F1 記錄開始時間。")); return; }
    const qint64 end = qMin(player->position(), player->duration());
    if (!SubtitleTimePolicy::valid(pendingStart,end)) { QMessageBox::warning(this, tr("快速打軸"), tr("結束時間必須晚於開始時間，且時間不得超出 SRT 支援範圍。")); return; }
    if(!insertCue({int(subtitles.size()) + 1, pendingStart, end, tr("新字幕"), trackSelector->currentData().toULongLong()}))return;
    pendingStart = -1;
    ui->subtitleTable->setCurrentCell(subtitles.size() - 1, 3);
    ui->subtitleTable->setFocus();
    ui->subtitleTable->editItem(ui->subtitleTable->item(subtitles.size() - 1, 3));
    timingStatus->setText(tr("已建立字幕；F1 記錄下一筆開始"));
}
bool MainWindow::shiftTimes(qint64 delta, bool selectedOnly, QString &error)
{
    error.clear(); if(delta==0)return true; QSet<int> rows;
    if (selectedOnly) for (const auto &i : ui->subtitleTable->selectionModel()->selectedRows()) rows.insert(i.row());
    else for (int i = 0; i < subtitles.size(); ++i) rows.insert(i);
    if (rows.isEmpty()) { error = tr("作用範圍內沒有字幕。"); return false; }
    constexpr qint64 limit = 3600000000000LL;
    for (int row : rows) {
        const auto &cue = subtitles[row];
        if (!trackEditable(cue.trackId)) { error = tr("範圍包含鎖定軌道，未平移字幕。"); return false; }
        if (!SubtitleTimePolicy::valid(cue.startMs,cue.endMs)
            || delta < -cue.startMs || delta >= limit - cue.endMs
            || !SubtitleTimePolicy::editAllowed(cue.startMs+delta,cue.endMs+delta,cue.startMs,cue.endMs,videoReady()?player->duration():-1)) {
            error = tr("平移後時間無效：開始不得小於 0，時間不得超出 SRT 支援範圍或已載入影片長度。所有字幕均未修改。"); return false;
        }
    }
    ensureCueIds(); QVector<SubtitleItem> before, after;
    for (int row : rows) { before.append(subtitles[row]); auto cue=subtitles[row]; cue.startMs+=delta; cue.endMs+=delta; after.append(cue); }
    changeCues(tr("字幕時間平移"), before, after); return true;
}
void MainWindow::shiftDialog()
{
    QDialog dialog(this); dialog.setWindowTitle(tr("字幕時間平移"));
    QFormLayout layout(&dialog);
    QLineEdit amount("0", &dialog); amount.setObjectName("shiftMilliseconds");
    QComboBox scope(&dialog); scope.addItems({tr("全部字幕"), tr("已選取字幕")});
    layout.addRow(tr("毫秒（負數提前，正數延後）"), &amount); layout.addRow(tr("作用範圍"), &scope);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog); layout.addRow(&buttons);
    connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        bool ok; qint64 delta = amount.text().trimmed().toLongLong(&ok); QString error;
        if (!ok) error = tr("請輸入有效的整數毫秒。");
        else if (shiftTimes(delta, scope.currentIndex() == 1, error)) { dialog.accept(); return; }
        QMessageBox::warning(&dialog, tr("無法平移"), error);
    });
    dialog.exec();
}

bool MainWindow::videoReady() const {
    const auto s = player->mediaStatus();
    return !settingSource && player->hasVideo() && player->error() == QMediaPlayer::NoError
        && (s == QMediaPlayer::LoadedMedia || s == QMediaPlayer::BufferedMedia
            || s == QMediaPlayer::BufferingMedia || s == QMediaPlayer::StalledMedia
            || s == QMediaPlayer::EndOfMedia);
}
void MainWindow::updatePlaybackUiState() {
    bool ready = videoReady();
    updateMediaInspectionUi();
    findChild<QToolButton*>("fullscreenButton")->setEnabled(ready);
    ui->actionAddCue->setEnabled(ready); ui->addCueButton->setEnabled(ready);
    ui->playPauseButton->setEnabled(ready);
    findChild<QPushButton*>("stopButton")->setEnabled(ready);
    ui->positionSlider->setEnabled(ready && player->isSeekable());
    for (const auto name : {"actionMarkStart", "actionMarkEnd"})
        if (auto *a = findChild<QAction*>(name)) a->setEnabled(ready && player->isSeekable());
    if (timeline) timeline->setMedia(ready && player->isSeekable(), ready ? QFileInfo(player->source().toLocalFile()).fileName() : QString());
    if (!ready) {
        clickTimer->stop();
        pendingRow = -1;
        pendingStart = -1;
        if(timingStatus)timingStatus->setText(tr("F1 記錄開始 / F2 建立字幕"));
        if (player->error() != QMediaPlayer::NoError) preview->clearFrame();
        if(fullscreenWindow)toggleFullscreen();
    }
    updateState();
}

void MainWindow::refreshTracks() {
    if(!trackSelector)return;
    const auto id=trackSelector->currentData().toULongLong();QSignalBlocker block(trackSelector);
    trackSelector->clear();
    for (const auto &track : tracks) {
        QString label = subtitleTrackLabel(track);
        if (track.locked) label += tr(" · 鎖定");
        if (!track.visible) label += tr(" · 隱藏");
        if (!track.exportEnabled) label += tr(" · 不輸出");
        trackSelector->addItem(label, QVariant::fromValue(track.id));
    }
    trackSelector->setCurrentIndex(qMax(0,subtitleTrackIndex(tracks,id)));
}
void MainWindow::addTrack() {
    if(nextTrackId>=9007199254740991ULL){timingStatus->setText(tr("軌道 ID 已用盡。"));return;}
    const auto id=nextTrackId++;QString name=QString("S%1").arg(id);
    while(!subtitleTrackNameValid(tracks,name))name+=QStringLiteral("_");
    const auto selected=trackSelector->currentData().toULongLong();
    executeEdit(tr("新增軌道"), [this,id,name,selected] {
        tracks.append({id,name});refreshTracks();trackSelector->setCurrentIndex(subtitleTrackIndex(tracks,selected));
    }, [this,id,selected] {
        int index=subtitleTrackIndex(tracks,id);if(index>=0)tracks.removeAt(index);
        refreshTracks();trackSelector->setCurrentIndex(qMax(0,subtitleTrackIndex(tracks,selected)));
    });
}
bool MainWindow::trackEditable(quint64 id) const
{
    const int index = subtitleTrackIndex(tracks, id);
    return index >= 0 && !tracks[index].locked;
}

bool MainWindow::canDeleteTrack(quint64 id) const
{
    const int index = subtitleTrackIndex(tracks,id);
    return index >= 0 && tracks.size() > 1 && !tracks[index].locked
        && !tracks[index == 0 ? 1 : index - 1].locked;
}

void MainWindow::changeTrack(const QString &label, const SubtitleTrack &track)
{
    const int index = subtitleTrackIndex(tracks, track.id);
    if (index < 0) return;
    const auto old = tracks[index];
    if (old.visible == track.visible && old.locked == track.locked
        && old.exportEnabled == track.exportEnabled && old.styleOverride == track.styleOverride) return;
    const auto apply = [this](const SubtitleTrack &value) {
        const int row = subtitleTrackIndex(tracks, value.id);
        if (row >= 0) tracks[row] = value;
        refreshTracks();
    };
    executeEdit(label, [apply,track] { apply(track); }, [apply,old] { apply(old); });
}

bool MainWindow::deleteTrack(quint64 id) {
    if (!canDeleteTrack(id)) return false;
    const int index=subtitleTrackIndex(tracks,id);
    const auto &destination = tracks[index==0?1:index-1];
    const auto target = destination.id;
    ensureCueIds();
    QHash<quint64,SubtitleStyleOverride> affected;
    const auto oldStyle = SubtitleStyles::resolve(projectStyle, tracks[index].styleOverride);
    const auto newStyle = SubtitleStyles::resolve(projectStyle, destination.styleOverride);
    SubtitleStyleOverride preserve;
    for (const auto &property : SubtitleStyles::properties()) {
        const auto value = property.read(oldStyle);
        if (value != property.read(newStyle)) preserve.insert(QLatin1String(property.key), value);
    }
    for(const auto &cue:subtitles)if(cue.trackId==id)affected.insert(cue.id, cue.styleOverride);
    const auto removed=tracks[index];const auto selected=trackSelector->currentData().toULongLong();
    executeEdit(tr("刪除軌道"), [this,id,target,affected,selected,preserve] {
        for(auto &cue:subtitles) if(affected.contains(cue.id)) {
            cue.trackId=target;
            for (auto it = preserve.cbegin(); it != preserve.cend(); ++it)
                if (!cue.styleOverride.contains(it.key())) cue.styleOverride.insert(it.key(), it.value());
        }
        int index=subtitleTrackIndex(tracks,id);if(index>=0)tracks.removeAt(index);
        refreshTracks();trackSelector->setCurrentIndex(subtitleTrackIndex(tracks,selected==id?target:selected));
    }, [this,index,removed,affected,selected] {
        tracks.insert(index,removed);
        for(auto &cue:subtitles)if(affected.contains(cue.id)) {
            cue.trackId=removed.id;
            cue.styleOverride = affected.value(cue.id);
        }
        refreshTracks();trackSelector->setCurrentIndex(qMax(0,subtitleTrackIndex(tracks,selected)));
    });return true;
}
bool MainWindow::moveTrack(quint64 id,int delta) {
    int index=subtitleTrackIndex(tracks,id), target=index+delta;
    if(index<0 || target<0 || target>=tracks.size() || target==index || tracks[index].locked || tracks[target].locked)return false;
    executeEdit(tr("排列軌道"), [this,id,target] {
        tracks.move(subtitleTrackIndex(tracks,id),target);refreshTracks();
    }, [this,id,index] {
        tracks.move(subtitleTrackIndex(tracks,id),index);refreshTracks();
    });return true;
}
bool MainWindow::commitCueEdit(int row,qint64 start,qint64 end,quint64 trackId) {
    if(row<0 || row>=subtitles.size() || !trackEditable(trackId) || !trackEditable(subtitles[row].trackId))return false;
    const auto cue=subtitles[row];
    if(cue.startMs==start && cue.endMs==end && cue.trackId==trackId)return false;
    if(!SubtitleTimePolicy::editAllowed(start,end,cue.startMs,cue.endMs,videoReady()?player->duration():-1))return false;
    auto candidate=cue;candidate.startMs=start;candidate.endMs=end;candidate.trackId=trackId;
    changeCues(tr("移動或裁切字幕"), {cue}, {candidate});
    return true;
}

int MainWindow::cueRow(quint64 id) const {
    for(int row=0;row<subtitles.size();++row)if(subtitles[row].id==id)return row;
    return -1;
}

void MainWindow::ensureCueIds() {
    // Also accepts data initialized by import or tests. Normal edits retain IDs.
    for(const auto &cue:subtitles)nextCueId=qMax(nextCueId,cue.id+1);
    QSet<quint64> used;
    for(auto &cue:subtitles){if(!cue.id || used.contains(cue.id))cue.id=nextCueId++;used.insert(cue.id);}
}

void MainWindow::executeEdit(const QString &label, std::function<void()> redo,
                             std::function<void()> undo) {
    auto wrap=[this](std::function<void()> operation) {
        return [this,operation] {
            if (subtitleEditor) subtitleEditor->cancelGesture();
            operation();
            refreshTable();
        };
    };
    history->push(new EditCommand(label,wrap(std::move(redo)),wrap(std::move(undo))));
}

void MainWindow::changeCues(const QString &label, const QVector<SubtitleItem> &before,
                            const QVector<SubtitleItem> &after) {
    if (before.isEmpty() || before.size() != after.size()) return;
    const auto apply = [this](const QVector<SubtitleItem> &values) {
        if (subtitleEditor) subtitleEditor->cancelGesture();
        QHash<quint64,int> rows;
        if (values.size() > 1) {
            rows.reserve(subtitles.size());
            for (int row = 0; row < subtitles.size(); ++row) rows.insert(subtitles[row].id, row);
        }
        bool indexed = false, repaintTimeline = false;
        for (const auto &cue : values) {
            const int row = values.size() == 1 ? cueRow(cue.id) : rows.value(cue.id, -1);
            if (row < 0) continue;
            const auto &old = subtitles.at(row);
            const bool trackChanged = old.trackId != cue.trackId;
            const bool timing = old.startMs != cue.startMs || old.endMs != cue.endMs;
            const bool text = old.text != cue.text;
            subtitles[row] = cue;
            if (timing || text || trackChanged) updateCueCells(row);
            indexed |= timing || trackChanged;
            repaintTimeline |= text;
            if (trackChanged && ui->subtitleTable->currentRow() == row)
                trackSelector->setCurrentIndex(subtitleTrackIndex(tracks, cue.trackId));
        }
        if (indexed) {
            lookup.rebuild(subtitles, tracks);
            timeline->dataChanged();
        } else if (repaintTimeline) {
            timeline->viewport()->update();
        }
        clickTimer->stop();
        previewDirty = true;
        syncPosition(player->position());
    };
    history->push(new EditCommand(label, [apply, after] { apply(after); }, [apply, before] { apply(before); }));
}

bool MainWindow::insertCue(SubtitleItem cue) {
    if (!videoReady() || !SubtitleTimePolicy::valid(cue.startMs, cue.endMs)
        || cue.endMs > player->duration() || !trackEditable(cue.trackId))
        return false;
    if(nextCueId>=9007199254740991ULL){timingStatus->setText(tr("字幕 ID 已用盡。"));return false;}
    cue.id=nextCueId++;
    executeEdit(tr("新增字幕"), [this,cue]{subtitles.append(cue);}, [this,id=cue.id]{int row=cueRow(id);if(row>=0)subtitles.removeAt(row);});
    return true;
}

bool MainWindow::renameTrack(quint64 id,const QString &name) {
    int index=subtitleTrackIndex(tracks,id);
    if(index<0 || tracks[index].locked || name==tracks[index].name || !subtitleTrackNameValid(tracks,name,id))return false;
    const auto before=tracks[index].name;
    auto apply=[this,id](const QString &value){int index=subtitleTrackIndex(tracks,id);if(index>=0)tracks[index].name=value;refreshTracks();};
    executeEdit(tr("重新命名軌道"),[apply,name]{apply(name);},[apply,before]{apply(before);});return true;
}

StudioProject MainWindow::projectData() const {
    StudioProject p;p.appVersion=createdWith;p.name=projectName;p.videoPath=videoPath;p.tracks=tracks;p.cues=subtitles;p.subtitleStyle=projectStyle;
    p.nextCueId=nextCueId;p.nextTrackId=nextTrackId;p.selectedTrack=trackSelector->currentData().toULongLong();
    p.position=restorePosition>=0?restorePosition:player->position();p.zoom=timeline->zoomValue();
    p.snapping=timeline->snappingEnabled();p.autoFollow=timeline->autoFollowEnabled();return p;
}

bool MainWindow::saveProjectTo(const QString &path,QString &error) {
    if (VideoExporter::sameFile(path,videoPath)) {
        error = tr("專案不可覆寫來源影片。");
        return false;
    }
    ensureCueIds();auto p=projectData();
    p.appVersion = QString::fromLatin1(StudioVersion::display);
    if(currentPath.isEmpty() && projectName==tr("未命名"))p.name=QFileInfo(path).completeBaseName();
    if(!ProjectFile::save(path,p,error))return false;
    currentPath=QFileInfo(path).absoluteFilePath();projectName=p.name;createdWith=p.appVersion;history->setClean();modified=false;updateState();return true;
}

bool MainWindow::loadProjectFrom(const QString &path,QString &error) {
    StudioProject p;if(!ProjectFile::load(path,p,error))return false;
    applyProject(std::move(p), path);
    return true;
}

void MainWindow::applyProject(StudioProject p, const QString &path) {
    timeline->setMedia(false,QString());
    previewRow=-1;pendingStart=-1;
    ui->subtitleTable->selectionModel()->clear();
    subtitles=std::move(p.cues);tracks=std::move(p.tracks);nextCueId=p.nextCueId;nextTrackId=p.nextTrackId;
    createdWith=p.appVersion;projectName=p.name;currentPath=QFileInfo(path).absoluteFilePath();
    refreshTracks();trackSelector->setCurrentIndex(subtitleTrackIndex(tracks,p.selectedTrack));
    bool legacyNames=false;
    for(const auto &track:tracks)if(!subtitleTrackNameValid(tracks,track.name,track.id))legacyNames=true;
    findChild<QCheckBox*>("snapping")->setChecked(p.snapping);
    findChild<QCheckBox*>("autoFollow")->setChecked(p.autoFollow);
    applySubtitleStyle(p.subtitleStyle);
    applyVideoSource(p.videoPath,p.position);
    timeline->setZoom(p.zoom);
    history->clear();history->setClean();modified=false;refreshTable();
    if(legacyNames)QMessageBox::information(this,tr("舊專案軌道名稱"),tr("此專案包含重複軌道名稱。已保留名稱與字幕的 Track ID 歸屬；請由軌道選單重新命名。下拉選單以 #ID 區分軌道。"));
}

bool MainWindow::importSrtFrom(const QString &path,bool replace,QString &error) {
    const auto track = trackSelector->currentData().toULongLong();
    if (!trackEditable(track) || (replace && std::any_of(subtitles.cbegin(), subtitles.cend(),
        [this](const SubtitleItem &cue) { return !trackEditable(cue.trackId); }))) {
        error = tr("匯入範圍包含鎖定軌道，未修改字幕。"); return false;
    }
    QVector<SubtitleItem> loaded;if(!SrtFileHandler::load(path,loaded,error))return false;
    exportProtectedPaths.insert(QFileInfo(path).absoluteFilePath());
    if(quint64(loaded.size())>9007199254740991ULL-nextCueId){error=tr("字幕 ID 已用盡。");return false;}
    ensureCueIds();
    for(auto &cue:loaded){cue.id=nextCueId++;cue.trackId=track;}
    if(loaded.isEmpty() && (!replace || subtitles.isEmpty()))return true;
    const QVector<SubtitleItem> removed=replace?subtitles:QVector<SubtitleItem>();
    executeEdit(replace?tr("替換 SRT 字幕"):tr("合併 SRT 字幕"),[this,loaded,replace] {
        if(replace)subtitles.clear();
        subtitles+=loaded;
    },[this,removed,loaded,replace] {
        if(replace)subtitles=removed;
        else {QSet<quint64> ids;for(const auto &cue:loaded)ids.insert(cue.id);
            subtitles.erase(std::remove_if(subtitles.begin(),subtitles.end(),[&ids](const SubtitleItem &cue){return ids.contains(cue.id);}),subtitles.end());}
    });return true;
}

bool MainWindow::exportSrtTo(const QString &path,QString &error) const {
    if (VideoExporter::sameFile(path,videoPath) || VideoExporter::sameFile(path,currentPath)) {
        error = tr("SRT 不可覆寫來源影片或目前專案。");
        return false;
    }
    auto sorted=subtitles;QHash<quint64,int> rank;for(int i=0;i<tracks.size();++i)rank.insert(tracks[i].id,i);
    std::stable_sort(sorted.begin(),sorted.end(),[&rank](const SubtitleItem &a,const SubtitleItem &b){
        return std::make_tuple(a.startMs,rank.value(a.trackId),a.id)<std::make_tuple(b.startMs,rank.value(b.trackId),b.id);
    });
    if(!SrtFileHandler::save(path,sorted,error))return false;
    exportProtectedPaths.insert(QFileInfo(path).absoluteFilePath());return true;
}

void MainWindow::applyVideoSource(const QString &path,qint64 position,bool resume) {
    if (subtitleEditor) subtitleEditor->cancelGesture();
    settingSource=true;
    media->loadedSource.reset();
    resetMediaInspection();
    player->setVideoSink(nullptr);
    preview->replaceSink();
    resumeAfterRelink=resume;
    videoPath=path;restorePosition=path.isEmpty()?-1:position;previewRow=-1;pendingStart=-1;
    previewDirty=true;lookup.rebuild(subtitles,tracks);activeRow=-1;
    clickTimer->stop();player->stop();if(timeline)timeline->setMedia(false,QString());
    const QUrl source=!path.isEmpty() && QFileInfo::exists(path)?QUrl::fromLocalFile(path):QUrl();
    if (!source.isEmpty()) {
        const auto captured = VideoExporter::sourceSnapshot(path);
        if (captured.isValid()) media->loadedSource = captured;
        else media->error = tr("無法確認來源檔案身分，請重新連結影片。");
    }
    if(!source.isEmpty() && player->source()==source)player->setSource(QUrl());
    player->setSource(source);
    player->setVideoSink(preview->videoSink());
    settingSource=false;
    previewDirty=true;
    updatePlaybackUiState();
    if(!path.isEmpty() && !QFileInfo::exists(path))ui->mediaState->setText(tr("影片不存在，請重新連結：%1").arg(QFileInfo(path).fileName()));
    restorePlaybackPosition();syncPosition(player->position());
    QTimer::singleShot(0, this, &MainWindow::inspectMedia);
}

void MainWindow::relinkVideo(const QString &path) {
    const QString absolute=QFileInfo(path).absoluteFilePath();if(path.isEmpty())return;
    if(absolute==videoPath) {
        const bool playing=player->playbackState()==QMediaPlayer::PlayingState;
        applyVideoSource(absolute,restorePosition>=0?restorePosition:player->position(),playing);
        return;
    }
    const QString before=videoPath;const qint64 previous=restorePosition>=0?restorePosition:player->position();
    executeEdit(tr("重新連結影片"),[this,absolute]{applyVideoSource(absolute);},[this,before,previous]{applyVideoSource(before,previous);});
}

void MainWindow::restorePlaybackPosition() {
    if(settingSource || restorePosition<0 || !videoReady() || !player->isSeekable() || player->duration()<=0)return;
    const qint64 position=qBound(qint64(0),restorePosition,player->duration());restorePosition=-1;seek(position);
    if (resumeAfterRelink && videoReady()) {
        resumeAfterRelink = false;
        player->play();
    }
}

namespace {
constexpr const char *cueMime="application/x-subtitlestudio-cues+json";
}

void MainWindow::setupEditingActions() {
    auto action=[this](const QString &name,const QString &text,const QKeySequence &key,auto callback) {
        auto *a=new QAction(text,this);a->setObjectName(name);a->setShortcut(key);
        a->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        ui->subtitleTable->addAction(a);timeline->addAction(a);ui->subtitleMenu->addAction(a);
        connect(a,&QAction::triggered,this,callback);return a;
    };
    // Scope document editing to the list and timeline; text editors keep native keys.
    ui->actionRemoveCue->setShortcut(QKeySequence::Delete);
    ui->actionRemoveCue->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    ui->subtitleTable->addAction(ui->actionRemoveCue);timeline->addAction(ui->actionRemoveCue);
    action("actionCopyCues",tr("複製字幕"),QKeySequence::Copy,[this]{copySubtitles();});
    action("actionCutCues",tr("剪下字幕"),QKeySequence::Cut,[this]{copySubtitles(true);});
    action("actionPasteCues",tr("貼上字幕"),QKeySequence::Paste,[this]{
        pasteSubtitles(player->position(),trackSelector->currentData().toULongLong());
    });
    action("actionSplitCue",tr("於播放指標分割字幕"),QKeySequence(),[this]{splitSubtitle(ui->subtitleTable->currentRow());});
    refreshClipboard();
    connect(QApplication::clipboard(),&QClipboard::dataChanged,this,[this]{refreshClipboard();updateState();});
    ui->subtitleTable->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(ui->subtitleTable,&QWidget::customContextMenuRequested,this,[this](const QPoint &point) {
        const int row=ui->subtitleTable->rowAt(point.y());
        showTimelineMenu(ui->subtitleTable->viewport()->mapToGlobal(point),row,player->position(),trackSelector->currentData().toULongLong());
    });
}

void MainWindow::editSubtitle() {
    const int row=ui->subtitleTable->currentRow();
    if(row<0 || row>=subtitles.size())return;
    editSubtitleById(subtitles[row].id);
}

void MainWindow::editSubtitleById(quint64 id) {
    const int row = cueRow(id);
    if (row < 0 || !trackEditable(subtitles[row].trackId)) return;
    if (player->playbackState() == QMediaPlayer::PlayingState) player->pause();
    bool ok=false;
    const QString text=QInputDialog::getMultiLineText(this,tr("修改字幕"),
        tr("每行顯示一行字幕；不可包含空白分隔行。"),subtitles[row].text,&ok);
    const int editedRow = ok ? cueRow(id) : -1;
    if(editedRow >= 0 && trackEditable(subtitles[editedRow].trackId))ui->subtitleTable->item(editedRow,3)->setText(text);
}

void MainWindow::addSubtitleAt(qint64 time,quint64 track) {
    if(!videoReady() || subtitleTrackIndex(tracks,track)<0 || time<0 || time>=player->duration())return;
    const qint64 end=qMin(qMin(time,SubtitleTimePolicy::limit-1)+2000,
                         qMin(player->duration(),SubtitleTimePolicy::limit-1));
    if(!SubtitleTimePolicy::valid(time,end))return;
    if(insertCue({int(subtitles.size())+1,time,end,tr("新字幕"),track})) {
        ui->subtitleTable->selectRow(subtitles.size()-1);
        ui->subtitleTable->setCurrentCell(subtitles.size()-1,3);
    }
}

void MainWindow::copySubtitles(bool cut) {
    if (cut && !videoReady()) return;
    auto rows=ui->subtitleTable->selectionModel()->selectedRows();
    if(rows.isEmpty())return;
    if (cut) for (const auto &r : rows) if (!trackEditable(subtitles[r.row()].trackId)) return;
    std::sort(rows.begin(),rows.end(),[](const QModelIndex &a,const QModelIndex &b){return a.row()<b.row();});
    qint64 origin=SubtitleTimePolicy::limit;int firstTrack=tracks.size();
    for(const auto &r:rows){origin=qMin(origin,subtitles[r.row()].startMs);firstTrack=qMin(firstTrack,subtitleTrackIndex(tracks,subtitles[r.row()].trackId));}
    QJsonArray cues;QStringList plain;
    for(const auto &r:rows) {
        const auto &cue=subtitles[r.row()];
        QJsonObject encoded{{"start",cue.startMs-origin},{"end",cue.endMs-origin},
            {"lane",subtitleTrackIndex(tracks,cue.trackId)-firstTrack},{"text",cue.text}};
        ProjectFile::encodeCueAppearance(encoded,cue);
        cues.append(encoded);
        plain.append(cue.text);
    }
    auto *mime=new QMimeData;
    const auto payload=QJsonDocument(QJsonObject{{"version",2},{"cues",cues}}).toJson(QJsonDocument::Compact);
    mime->setData(cueMime,payload);
    mime->setText(plain.join('\n'));QApplication::clipboard()->setMimeData(mime);refreshClipboard();
    const auto *stored=QApplication::clipboard()->mimeData();
    if(cut && stored && stored->data(cueMime)==payload && clipboardItems.size()==rows.size())removeSubtitle();
}

void MainWindow::refreshClipboard() {
    clipboardItems=clipboardCues();
    clipboardEnd=0;
    clipboardTracks=0;
    for(const auto &cue:clipboardItems) {
        clipboardEnd=qMax(clipboardEnd,cue.endMs);
        clipboardTracks=qMax(clipboardTracks,int(cue.trackId));
    }
}

QVector<SubtitleItem> MainWindow::clipboardCues() const {
    const auto *mime=QApplication::clipboard()->mimeData();
    if(!mime || !mime->hasFormat(cueMime))return {};
    QJsonParseError error;const auto doc=QJsonDocument::fromJson(mime->data(cueMime),&error);
    if(error.error!=QJsonParseError::NoError || !doc.isObject())return {};
    const auto object=doc.object();
    const auto version = object["version"];
    if((version!=QJsonValue(1) && version!=QJsonValue(2)) || !object["cues"].isArray())return {};
    QVector<SubtitleItem> result;
    auto integer=[](const QJsonValue &value,qint64 max,qint64 &out) {
        if(!value.isDouble())return false;
        const double n=value.toDouble();
        if(!std::isfinite(n) || n<0 || n>max || std::floor(n)!=n)return false;
        out=qint64(n);return true;
    };
    for(const auto &value:object["cues"].toArray()) {
        if(!value.isObject())return {};
        const auto c=value.toObject();SubtitleItem cue;qint64 lane=0;
        if(!integer(c["start"],SubtitleTimePolicy::limit-1,cue.startMs)
            || !integer(c["end"],SubtitleTimePolicy::limit-1,cue.endMs)
            || !integer(c["lane"],INT_MAX-1,lane) || !c["text"].isString()
            || !SubtitleTimePolicy::valid(cue.startMs,cue.endMs))return {};
        cue.text=c["text"].toString();
        if (version == QJsonValue(2) && !ProjectFile::decodeCueAppearance(c,cue)) return {};
        cue.trackId=quint64(lane)+1;result.append(cue);
    }
    return result;
}

bool MainWindow::canPasteSubtitles(qint64 time,quint64 track) const {
    if (!videoReady() || clipboardItems.isEmpty()) return false;
    const int target=subtitleTrackIndex(tracks,track);
    if (target < 0 || clipboardTracks > tracks.size() - target) return false;
    for (const auto &cue : clipboardItems)
        if (tracks[target + int(cue.trackId) - 1].locked) return false;
    return target>=0 && clipboardTracks<=tracks.size()-target
        && quint64(clipboardItems.size())<=9007199254740991ULL-nextCueId
        && time>=0 && time<SubtitleTimePolicy::limit-clipboardEnd
        && time+clipboardEnd<=player->duration();
}

void MainWindow::pasteSubtitles(qint64 time,quint64 track) {
    if(!canPasteSubtitles(time,track))return;
    auto cues=clipboardItems;
    const int target=subtitleTrackIndex(tracks,track);
    for(auto &cue:cues) {
        cue.startMs+=time;cue.endMs+=time;
        const int lane=target+(int(cue.trackId)-1);
        cue.trackId=tracks[lane].id;
    }
    QSet<quint64> ids;
    for(auto &cue:cues){cue.id=nextCueId++;ids.insert(cue.id);}
    executeEdit(tr("貼上字幕"),[this,cues]{subtitles+=cues;},[this,ids] {
        subtitles.erase(std::remove_if(subtitles.begin(),subtitles.end(),[&](const SubtitleItem &cue){return ids.contains(cue.id);}),subtitles.end());
    });
    {
        QSignalBlocker blocker(ui->subtitleTable);
        QItemSelection selection;
        int first=-1;
        for(int row=0;row<subtitles.size();++row)if(ids.contains(subtitles[row].id)) {
            const auto index=ui->subtitleTable->model()->index(row,0);
            selection.select(index,index);if(first<0)first=row;
        }
        auto *model=ui->subtitleTable->selectionModel();
        model->select(selection,QItemSelectionModel::ClearAndSelect|QItemSelectionModel::Rows);
        if(first>=0)model->setCurrentIndex(ui->subtitleTable->model()->index(first,3),QItemSelectionModel::NoUpdate);
    }
    syncSelection();
}

void MainWindow::splitSubtitle(int row) {
    if(!videoReady() || row<0 || row>=subtitles.size() || nextCueId>=9007199254740990ULL)return;
    const auto cue=subtitles[row];const qint64 time=player->position();
    if(time<=cue.startMs || time>=cue.endMs)return;
    auto left=cue,right=cue;left.endMs=time;right.startMs=time;
    if (!trackEditable(cue.trackId)) return;
    left.id=nextCueId++;right.id=nextCueId++;
    executeEdit(tr("分割字幕"),[this,cue,left,right] {
        const int row=cueRow(cue.id);if(row<0)return;
        subtitles[row]=left;subtitles.insert(row+1,right);
    },[this,cue,left,right,row] {
        int r=cueRow(right.id);if(r>=0)subtitles.removeAt(r);
        r=cueRow(left.id);if(r>=0)subtitles[r]=cue;else subtitles.insert(qMin(row,int(subtitles.size())),cue);
    });
}

void MainWindow::showTimelineMenu(const QPoint &global,int row,qint64 time,quint64 track) {
    if(row>=0 && row<subtitles.size()) {
        if(!ui->subtitleTable->selectionModel()->isRowSelected(row,QModelIndex()))ui->subtitleTable->selectRow(row);
        ui->subtitleTable->selectionModel()->setCurrentIndex(ui->subtitleTable->model()->index(row,3),QItemSelectionModel::NoUpdate);
        syncSelection();
    }
    QMenu menu(this);
    auto *add=menu.addAction(tr("新增字幕"));add->setEnabled(videoReady() && time>=0 && time<player->duration());
    connect(add,&QAction::triggered,this,[this,time,track]{addSubtitleAt(time,track);});
    if(row>=0) {
        menu.addAction(findChild<QAction*>("actionEditCue"));menu.addAction(ui->actionRemoveCue);
        menu.addSeparator();menu.addAction(findChild<QAction*>("actionCopyCues"));menu.addAction(findChild<QAction*>("actionCutCues"));
    }
    const bool insufficient=clipboardTracks>tracks.size()-subtitleTrackIndex(tracks,track);
    auto *paste=menu.addAction(insufficient?tr("貼上字幕（目的軌道不足）"):tr("貼上字幕"));paste->setEnabled(canPasteSubtitles(time,track));
    connect(paste,&QAction::triggered,this,[this,time,track]{pasteSubtitles(time,track);});
    const auto updateMenu = [this,add,paste,time,track] {
        add->setEnabled(videoReady() && trackEditable(track)
                        && time>=0 && time<player->duration());
        paste->setEnabled(canPasteSubtitles(time,track));
    };
    connect(player,&QMediaPlayer::mediaStatusChanged,&menu,updateMenu);
    connect(player,&QMediaPlayer::hasVideoChanged,&menu,updateMenu);
    connect(player,&QMediaPlayer::errorOccurred,&menu,updateMenu);
    connect(player,&QMediaPlayer::durationChanged,&menu,updateMenu);
    connect(QApplication::clipboard(),&QClipboard::dataChanged,&menu,updateMenu);
    updateMenu();
    if(row>=0)menu.addAction(findChild<QAction*>("actionSplitCue"));
    menu.exec(global);
}
void MainWindow::applySubtitleStyle(const SubtitleStyle &style)
{
    projectStyle = style;
    preview->setSubtitleStyle(projectStyle);
    previewDirty = true;
    updatePreviews(player->position());
}

void MainWindow::changeSubtitleStyle(const SubtitleStyle &style)
{
    if (style == projectStyle) return;
    const auto previous = projectStyle;
    history->push(new EditCommand(tr("調整專案字幕樣式"),
        [this, style] { applySubtitleStyle(style); },
        [this, previous] { applySubtitleStyle(previous); }));
}

void MainWindow::editSubtitleSize()
{
    bool accepted = false;
    auto style = projectStyle;
    style.size = QInputDialog::getInt(this, tr("專案字幕字級"), tr("字級（1080p 基準）"),
                                     style.size, 12, 96, 1, &accepted);
    if (accepted) changeSubtitleStyle(style);
}

ExportVideoTrack MainWindow::currentVideoTrack() const
{
    const auto tracks = player->videoTracks();
    const int active = player->activeVideoTrack();
    return {active, int(tracks.size()), tracks.value(active).value(QMediaMetaData::Resolution).toSize()};
}

void MainWindow::resetMediaInspection()
{
    ++media->revision;
    media->track.reset();
    media->info.reset();
    media->error.clear();
    if (media->running) {
        QMetaObject::invokeMethod(mediaProbe, [probe=mediaProbe] { probe->cancel(); }, Qt::QueuedConnection);
    }
    preview->setDisplayAspect(0);
    preview->setFrameClockOrigin(0, false);
}

void MainWindow::inspectMedia()
{
    if (!videoReady() || videoPath.isEmpty() || player->source() != QUrl::fromLocalFile(videoPath)) return;
    const auto track = currentVideoTrack();
    if (media->track && !(track == *media->track)) resetMediaInspection();
    media->track = track;
    if (media->running || media->attemptedRevision == media->revision) return;
    if (!verifyLoadedSource()) return;
    if (track.count < 1 || track.ordinal < 0 || track.ordinal >= track.count) {
        media->error = tr("播放器尚未提供可確認的影片流。");
        updateMediaInspectionUi();
        return;
    }
    media->requestPath = videoPath;
    media->attemptedRevision = media->revision;
    media->running = true;
    media->error.clear();
    updateMediaInspectionUi();
    QMetaObject::invokeMethod(mediaProbe, [probe=mediaProbe, path=videoPath,
                              executable=QSettings().value("export/ffmpeg").toString(),
                              track, loaded=*media->loadedSource, revision=media->revision] {
        probe->inspect(path, executable, track, loaded, revision);
    }, Qt::QueuedConnection);
}

bool MainWindow::verifyLoadedSource()
{
    if (media->loadedSource && VideoExporter::sourceSnapshot(videoPath) == *media->loadedSource) return true;
    media->info.reset();
    media->error = tr("來源檔案身分無法確認或已變更，請重新連結影片。");
    updateMediaInspectionUi();
    return false;
}

void MainWindow::updateMediaInspectionUi()
{
    if (!mediaInspectionState || !player) return;
    const bool ready = videoReady();
    const bool inspected = ready && media->info && media->track && currentVideoTrack() == *media->track;
    QString detail;
    if (exporter->busy()) detail = tr("正在輸出影片。");
    else if (!media->error.isEmpty()) detail = media->error;
    else if (ready && !inspected) detail = tr("正在讀取影片輸出資訊…");
    else if (!ready) detail = tr("請先載入影片。");
    videoExportAction->setEnabled(inspected && !exporter->busy());
    const auto tooltip = detail.isEmpty() ? QString() : QStringLiteral("<qt>%1</qt>").arg(detail.toHtmlEscaped());
    videoExportAction->setToolTip(tooltip);
    videoExportAction->setStatusTip(detail);
    mediaInspectionState->setVisible(exporter->busy() || (ready && !inspected));
    mediaInspectionState->setText(exporter->busy() ? tr("輸出中") : !media->error.isEmpty() ? tr("影片輸出資訊無法使用") : tr("正在讀取影片資訊…"));
    mediaInspectionState->setToolTip(tooltip);
    mediaInspectionState->setAccessibleDescription(detail);
}

void MainWindow::configureFfmpeg()
{
    QSettings preferences;
    QDialog dialog(this);
    dialog.setWindowTitle(tr("設定 FFmpeg"));
    QFormLayout layout(&dialog);
    QLineEdit executable(preferences.value("export/ffmpeg").toString());
    executable.setPlaceholderText(tr("留空使用 PATH"));
    QPushButton choose(tr("瀏覽…"));
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout.addRow(tr("FFmpeg 執行檔"), &executable);
    layout.addRow(&choose);
    layout.addRow(&buttons);
    connect(&choose, &QPushButton::clicked, &dialog, [&] {
        const auto path = QFileDialog::getOpenFileName(&dialog, tr("選擇 FFmpeg 執行檔"));
        if (!path.isEmpty()) executable.setText(path);
    });
    connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;
    const auto path = executable.text().trimmed();
    if (!path.isEmpty() && VideoExporter::resolveExecutable(path).isEmpty()) {
        QMessageBox::warning(this,tr("無法讀取 FFmpeg"),tr("請指定有效的 FFmpeg 執行檔。"));
        return;
    }
    preferences.setValue("export/ffmpeg",path);
    resetMediaInspection();
    inspectMedia();
}

void MainWindow::exportVideo()
{
    if (!videoReady() || exporter->busy()) return;
    if (!verifyLoadedSource()) {
        QMessageBox::warning(this,tr("無法輸出"),media->error);
        return;
    }
    if (!media->info || !media->track || !(currentVideoTrack() == *media->track)) {
        const auto reason = media->error.isEmpty() ? tr("來源資訊尚未讀取完成。") : media->error;
        QMessageBox::warning(this, tr("無法輸出"),
            reason + tr("\n請確認 FFmpeg／ffprobe，必要時使用「設定 FFmpeg／重新讀取影片資訊」。"));
        return;
    }

    ExportSettings s;
    s.source = videoPath;
    s.executable = QSettings().value("export/ffmpeg").toString();
    s.confirmedMedia = *media->info;
    s.previewTrack = *media->track;
    s.style = projectStyle;
    s.duration = player->duration();
    s.protectedPaths = exportProtectedPaths.values();
    s.protectedPaths << currentPath;
    const auto revision = media->revision;
    const auto cues = subtitles;
    const auto exportTracks = tracks;

    QDialog dialog(this);
    dialog.setWindowTitle(tr("輸出 MP4 影片"));
    QFormLayout layout(&dialog);
    QLineEdit target(QFileInfo(s.source).absolutePath()+"/"+QFileInfo(s.source).completeBaseName()+"-subtitled.mp4");
    QPushButton browse(tr("選擇輸出位置…"));
    layout.addRow(tr("輸出檔案"), &target);
    layout.addRow(&browse);
    connect(&browse,&QPushButton::clicked,&dialog,[&]{
        const auto path=QFileDialog::getSaveFileName(&dialog,tr("輸出影片"),target.text(),"MP4 (*.mp4)");
        if(!path.isEmpty()) target.setText(path);
    });
    QComboBox quality;
    quality.addItem(tr("高畫質"),exportQualityCrfs[0]);
    quality.addItem(tr("標準畫質"),exportQualityCrfs[1]);
    quality.addItem(tr("較小檔案"),exportQualityCrfs[2]);
    quality.setCurrentIndex(1);
    layout.addRow(tr("畫質"),&quality);
    QLabel font(tr("%1（1080p 基準）").arg(s.style.size));
    layout.addRow(tr("專案字幕字級"), &font);
    QComboBox audioChoice;
    audioChoice.addItem(tr("自動選擇第一條有效音訊"),-1);
    audioChoice.addItem(tr("無音訊／靜音"),-2);
    for (const auto &track : s.confirmedMedia.audioDetails)
        audioChoice.addItem(tr("串流 #%1 · %2 · %3").arg(track.index).arg(track.language,track.title),track.index);
    layout.addRow(tr("音訊流"), &audioChoice);
    QLabel unknownDuration(tr("來源影片流時長未知，輸出仍會完整解碼及核對影格數。"));
    unknownDuration.setWordWrap(true);
    if (!s.confirmedMedia.hasVideoDuration) layout.addRow(&unknownDuration);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons.button(QDialogButtonBox::Ok)->setText(tr("開始輸出"));
    layout.addRow(&buttons);
    connect(&buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    connect(&buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;
    if (revision != media->revision || !videoReady() || !(currentVideoTrack() == s.previewTrack)
        || !verifyLoadedSource()) {
        QMessageBox::warning(this,tr("來源已變更"),tr("請等待目前影片資訊讀取完成後再輸出。"));
        return;
    }
    s.target = VideoExporter::normalizedTarget(target.text());
    s.crf = quality.currentData().toInt();
    s.selectedAudioStream = audioChoice.currentData().toInt();
    auto check = s;
    check.overwrite = true;
    const auto error = VideoExporter::targetError(check);
    if (!error.isEmpty()) {
        QMessageBox::warning(this,tr("無法輸出"),error);
        return;
    }
    if (QFileInfo::exists(s.target)) {
        if (QMessageBox::question(this,tr("覆寫確認"),tr("確認取代既有目標檔案？")) != QMessageBox::Yes) return;
        s.overwrite = true;
    }
    if (revision != media->revision || !videoReady() || !(currentVideoTrack() == s.previewTrack)
        || !verifyLoadedSource()) {
        QMessageBox::warning(this,tr("來源已變更"),tr("請重新開啟輸出設定。"));
        return;
    }

    auto *progress=new QProgressDialog(tr("檢查 FFmpeg 並輸出影片…"),tr("取消輸出"),0,100,this);
    progress->setWindowModality(Qt::WindowModal);progress->setAutoClose(false);progress->setAutoReset(false);progress->show();
    connect(progress,&QProgressDialog::canceled,exporter,&VideoExporter::cancel);
    connect(exporter,&VideoExporter::progress,progress,&QProgressDialog::setValue);
    connect(exporter,&VideoExporter::statusChanged,progress,&QProgressDialog::setLabelText);
    connect(exporter,&VideoExporter::finished,progress,[this,progress,path=s.target](bool ok,const QString &message){
        disconnect(exporter,nullptr,progress,nullptr);
        progress->close();progress->deleteLater();updatePlaybackUiState();
        if(!ok){QMessageBox::warning(this,tr("影片輸出"),message);return;}
        QMessageBox result(QMessageBox::Information,tr("影片輸出"),message,QMessageBox::Ok,this);
        auto *open=result.addButton(tr("開啟影片"),QMessageBox::ActionRole);
        auto *folder=result.addButton(tr("開啟所在資料夾"),QMessageBox::ActionRole);
        result.exec();
        if(result.clickedButton()==open)QDesktopServices::openUrl(QUrl::fromLocalFile(path));
        if(result.clickedButton()==folder)QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
    });
    videoExportAction->setEnabled(false);exporter->start(s,cues,exportTracks);
    updateMediaInspectionUi();
}
