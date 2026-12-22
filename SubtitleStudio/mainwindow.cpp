#include <QDateTime>
#include <QJsonParseError>
#include <QJsonValue>
#include <QDesktopServices>
#include "videoexporter.h"
#include <QSettings>
#include <QSpinBox>
#include <QProgressDialog>
#include <QMediaPlayer>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <QAction>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include "version.h"
#include <QVideoWidget>
#include <QApplication>
#include <QPalette>
#include <QTimer>
#include <QLineEdit>
#include <QEvent>
#include <QFontMetrics>
#include <QPainter>
#include <QPaintEvent>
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
#include <QVideoSink>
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

class SubtitlePreviewLabel : public QLabel
{
public:
    using QLabel::QLabel;
    static constexpr int horizontalPadding = 9;
    static constexpr int verticalPadding = 4;
    int textFlags = Qt::AlignCenter | Qt::TextWordWrap;
    QColor outline = QColor("#468cff");
protected:
    void paintEvent(QPaintEvent *event) override {
        QPainter painter(this);
        painter.setClipRegion(event->region());
        painter.setPen(Qt::white);
        painter.drawText(rect().adjusted(horizontalPadding, verticalPadding,
                                         -horizontalPadding, -verticalPadding), textFlags, text());
        painter.setPen(outline);
        painter.drawRect(rect().adjusted(0, 0, -1, -1));
    }
};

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
    connect(exporter,&VideoExporter::finished,this,[this]{updatePlaybackUiState();});
    videoExportAction = ui->fileMenu->addAction(tr("輸出影片…"));
    videoExportAction->setObjectName("actionExportVideo");
    videoExportAction->setEnabled(false);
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
    disconnect(player,nullptr,this,nullptr);
    disconnect(timeline,nullptr,this,nullptr);
    if(fullscreenWindow)toggleFullscreen();
    hidePreviews();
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
    const bool selected=!ui->subtitleTable->selectionModel()->selectedRows().isEmpty();
    ui->actionRemoveCue->setEnabled(selected);ui->removeCueButton->setEnabled(selected);
    if(auto *edit=findChild<QAction*>("actionEditCue"))edit->setEnabled(ui->subtitleTable->currentRow()>=0 && !subtitles.isEmpty());
    ui->actionShift->setEnabled(!subtitles.isEmpty());ui->shiftButton->setEnabled(!subtitles.isEmpty());
    for(const auto &entry:QVector<QPair<QString,bool>>{{"actionCopyCues",selected},{"actionCutCues",selected && videoReady()},
            {"actionPasteCues",canPasteSubtitles(player->position(),trackSelector?trackSelector->currentData().toULongLong():0)},{"actionSplitCue",videoReady() && ui->subtitleTable->currentRow()>=0
                && ui->subtitleTable->currentRow()<subtitles.size()
                && player->position()>subtitles.value(ui->subtitleTable->currentRow()).startMs
                && player->position()<subtitles.value(ui->subtitleTable->currentRow()).endMs}})
        if(auto *action=findChild<QAction*>(entry.first))action->setEnabled(entry.second);
    if(trackSelector){
        const int index=subtitleTrackIndex(tracks,trackSelector->currentData().toULongLong());
        for(const auto &entry:QVector<QPair<QString,bool>>{{"deleteTrackButton",tracks.size()>1},{"raiseTrackButton",index>0},{"lowerTrackButton",index>=0&&index<tracks.size()-1}})
            if(auto *button=findChild<QPushButton*>(entry.first))button->setEnabled(entry.second);
    }
}

void MainWindow::refreshTable()
{
    ensureCueIds();
    QSet<quint64> selectedIds;
    for(const auto &index:ui->subtitleTable->selectionModel()->selectedRows())
        if(auto *cell=ui->subtitleTable->item(index.row(),0))selectedIds.insert(cell->data(Qt::UserRole).toULongLong());
    QSet<quint64> currentIds;for(const auto &cue:subtitles)currentIds.insert(cue.id);
    for(auto it=previewLabels.begin();it!=previewLabels.end();) {
        if(!currentIds.contains(it.key())){delete it.value();it=previewLabels.erase(it);}else ++it;
    }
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
        const QStringList values{QString::number(item.number), SubtitleItem::formatTime(item.startMs),
                                 SubtitleItem::formatTime(item.endMs), item.text, tracks[qMax(0, subtitleTrackIndex(tracks,item.trackId))].name};
        for (int col = 0; col < 5; ++col) {
            auto *cell = new QTableWidgetItem(values[col]);
            if (col == 0) {cell->setFlags(cell->flags() & ~Qt::ItemIsEditable);cell->setData(Qt::UserRole,QVariant::fromValue(item.id));}
            if (col == 4) {cell->setToolTip(subtitleTrackLabel(tracks[qMax(0,subtitleTrackIndex(tracks,item.trackId))]));cell->setData(Qt::UserRole,QVariant::fromValue(item.trackId));cell->setForeground(subtitleTrackColor(item.trackId));}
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
    if (timeline) { timeline->dataChanged(); QSet<int> rows; for(const auto &index:ui->subtitleTable->selectionModel()->selectedRows()) rows.insert(index.row()); timeline->setSelection(rows); }
    syncPosition(player->position());
    updateState();
}

void MainWindow::editCell(int row, int column)
{
    if (row < 0 || row >= subtitles.size() || column < 1 || column > 4) return;
    const auto *cell = ui->subtitleTable->item(row, column);
    if (!cell) return;
    SubtitleItem candidate = subtitles[row];
    const QString value = cell->text();
    bool valid = true;
    if (column == 1) valid = SubtitleItem::parseTime(value, candidate.startMs);
    if (column == 2) valid = SubtitleItem::parseTime(value, candidate.endMs);
    if (column == 4) {
        candidate.trackId=ui->subtitleTable->item(row,4)->data(Qt::UserRole).toULongLong();
        valid=subtitleTrackIndex(tracks,candidate.trackId)>=0;
    }
    if (column == 3) {
        candidate.text = value;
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
    if(!loadProjectFrom(path,error)){QMessageBox::warning(this,tr("開啟失敗"),error);return;}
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
    if(tracks.size()>1 && QMessageBox::warning(this,tr("SRT 軌道限制"),tr("將依開始時間、軌道順序及穩定 ID 匯出全部字幕。SRT 無法保存軌道、ID 或專案設定。"),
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
    auto *video = new QVideoWidget(ui->videoSurface);
    video->setObjectName("videoWidget");
    // 忽略影片原始解析度的 sizeHint，讓預覽受版面配置約束並保持長寬比。
    video->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    video->setMinimumSize(1, 1);
    video->setAspectRatioMode(Qt::KeepAspectRatio);
    ui->previewSymbol->hide();
    ui->previewMessage->hide();
    // 清除預留排版項目，保留 Designer 元件的所有權。
    while (auto *item = ui->videoLayout->takeAt(0)) delete item;
    ui->videoLayout->addWidget(video, 1);
    ui->previewPanelLayout->removeWidget(ui->currentSubtitle);
    delete ui->currentSubtitle;
    ui->currentSubtitle = new SubtitlePreviewLabel(this);
    ui->currentSubtitle->setObjectName("currentSubtitle");
    ui->currentSubtitle->setAlignment(Qt::AlignCenter);
    // 字幕作為影片區域上的獨立疊加元件，不占用影片的版面高度。
    // 原生影音表面可能蓋住一般 QWidget；以主視窗擁有的透明工具窗顯示字幕。
    // 不設全域置頂，不接收輸入，也不搶走表格的編輯焦點。
    ui->currentSubtitle->setParent(this, Qt::Tool | Qt::FramelessWindowHint
        | Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput);
    ui->currentSubtitle->setAttribute(Qt::WA_TranslucentBackground);
    ui->currentSubtitle->setAttribute(Qt::WA_StyledBackground);
    ui->currentSubtitle->setAttribute(Qt::WA_ShowWithoutActivating);
    ui->currentSubtitle->setAttribute(Qt::WA_TransparentForMouseEvents);
    ui->currentSubtitle->setTextFormat(Qt::PlainText);
    ui->currentSubtitle->setWordWrap(true);
    ui->currentSubtitle->setMinimumSize(0, 0);
    ui->currentSubtitle->setStyleSheet("color:white; background:transparent; border:1px solid #468cff; padding:3px 8px;");
    ui->currentSubtitle->hide();
    player->setVideoOutput(video);
    connect(video->videoSink(), &QVideoSink::videoSizeChanged, this, [this] { positionSubtitle(); });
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
    previewOverflow = new QLabel(tr("部分字幕未顯示"), this);
    previewOverflow->setObjectName("previewOverflow");
    previewOverflow->setStyleSheet("color:white;");
    previewOverflow->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    ui->playbackButtonsLayout->addWidget(previewOverflow, 1);
    previewOverflow->hide();
    auto *fullscreen=new QToolButton(this);fullscreen->setObjectName("fullscreenButton");
    fullscreen->setIcon(style()->standardIcon(QStyle::SP_TitleBarMaxButton));
    fullscreen->setToolTip(tr("全螢幕預覽"));fullscreen->setAccessibleName(fullscreen->toolTip());
    ui->previewHeadingLayout->addWidget(fullscreen);
    connect(fullscreen,&QToolButton::clicked,this,&MainWindow::toggleFullscreen);
    ui->playPauseButton->setMinimumSize(32,28);ui->playPauseButton->setText(QString());
    ui->playPauseButton->setIcon(style()->standardIcon(QStyle::SP_MediaPlay));ui->playPauseButton->setToolTip(tr("播放"));
    stop->setText(QString());stop->setIcon(style()->standardIcon(QStyle::SP_MediaStop));stop->setToolTip(tr("停止"));
    ui->previewHeading->setText(tr("影片預覽 · Fit"));
    ui->mediaState->setText(tr("尚未開啟影片"));
    ui->playPauseButton->setEnabled(false); stop->setEnabled(false);
    ui->positionSlider->setEnabled(false);
    ui->positionSlider->setRange(0, 0);
    connect(ui->actionOpen, &QAction::triggered, this, &MainWindow::openVideo);
    connect(ui->openVideoButton, &QPushButton::clicked, this, &MainWindow::openVideo);
    connect(stop, &QPushButton::clicked, this, [this] { if (!videoReady()) return; player->stop(); syncPosition(player->position()); });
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
    connect(player, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus status) {
        mediaTransition = status==QMediaPlayer::LoadingMedia || status==QMediaPlayer::InvalidMedia || status==QMediaPlayer::NoMedia;
        if(mediaTransition){hidePreviews();clickTimer->stop();pendingRow=-1;}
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
    connect(player, &QMediaPlayer::hasVideoChanged, this, [this] {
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
    auto rows=lookup.findAll(position);
    if(previewRow>=0 && previewRow<subtitles.size()) {
        rows.remove(previewRow);
        if(position>=dragStart && position<dragEnd)rows.insert(previewRow);
    }
    if(previewDirty || previewRow>=0 || rows!=previewRows) {
        previewDirty=false;
        previewRows=rows;
        previewFirst=updatePreviews(rows);
    }
    const int row=previewFirst;
    const int current=ui->subtitleTable->currentRow();
    if(auto *action=findChild<QAction*>("actionSplitCue"))action->setEnabled(videoReady() && current>=0 && current<subtitles.size()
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

int MainWindow::updatePreviews(const QSet<int> &rows) {
    QVector<int> ordered(rows.begin(),rows.end());
    std::sort(ordered.begin(),ordered.end(),[this](int a,int b) {
        const auto ta=a==previewRow?dragTrack:subtitles[a].trackId;
        const auto tb=b==previewRow?dragTrack:subtitles[b].trackId;
        const int ra=subtitleTrackIndex(tracks,ta),rb=subtitleTrackIndex(tracks,tb);
        return subtitlePriorityBefore(ra,subtitles[a].startMs,a,rb,subtitles[b].startMs,b);
    });
    QSet<quint64> nextVisible;
    for(int r:ordered)nextVisible.insert(subtitles[r].id);
    QVector<quint64> idle;
    for(auto it=previewLabels.cbegin();it!=previewLabels.cend();++it) {
        if(!nextVisible.contains(it.key())) {
            it.value()->hide();
            idle.append(it.key());
        }
    }
    visiblePreviewIds.clear();
    for(int r:ordered) {
        const auto &cue=subtitles[r];
        auto *label=previewLabels.value(cue.id,nullptr);
        if(!label && !idle.isEmpty()) {
            label=previewLabels.take(idle.takeLast());
            previewLabels.insert(cue.id,label);
        }
        if(!label) {
            label=new SubtitlePreviewLabel(fullscreenWindow?fullscreenWindow:this);
            label->setWindowFlags(Qt::Tool|Qt::FramelessWindowHint|Qt::WindowDoesNotAcceptFocus|Qt::WindowTransparentForInput);
            label->setAttribute(Qt::WA_TranslucentBackground);
            label->setAttribute(Qt::WA_ShowWithoutActivating);
            label->setAttribute(Qt::WA_TransparentForMouseEvents);
            label->setAlignment(Qt::AlignCenter);label->setTextFormat(Qt::PlainText);label->setWordWrap(true);
            previewLabels.insert(cue.id,label);
        }
        auto *preview=static_cast<SubtitlePreviewLabel*>(label);
        const auto color=subtitleTrackColor(r==previewRow?dragTrack:cue.trackId);
        if(preview->outline!=color){preview->outline=color;preview->update();}
        if(label->text()!=cue.text)label->setText(cue.text);
        visiblePreviewIds.append(cue.id);
    }
    while(idle.size()>8)delete previewLabels.take(idle.takeLast());
    const int row=ordered.isEmpty()?-1:ordered.first();
    // Keep the original Designer label as a hidden compatibility/status object.
    ui->currentSubtitle->setText(row<0?QString():subtitles[row].text);
    positionSubtitle();
    return row;
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    const auto type = event->type();
    auto *eventWidget=qobject_cast<QWidget*>(watched);
    if(fullscreenWindow && ((watched==fullscreenWindow && type==QEvent::Close)
        || (type==QEvent::KeyPress && eventWidget
            && (eventWidget==fullscreenWindow || fullscreenWindow->isAncestorOf(eventWidget))
            && static_cast<QKeyEvent*>(event)->key()==Qt::Key_Escape))) {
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
    if (watched == qApp && (type == QEvent::ApplicationDeactivate || type == QEvent::ApplicationActivate)) {
        previewSuspended = type == QEvent::ApplicationDeactivate; positionSubtitle();
    }
    if (watched == this || watched == fullscreenWindow
        || (eventWidget && eventWidget->objectName()=="videoWidget"
            && (isAncestorOf(eventWidget) || (fullscreenWindow && fullscreenWindow->isAncestorOf(eventWidget))))) {
        if (type == QEvent::WindowDeactivate && QApplication::applicationState() != Qt::ApplicationActive) { previewSuspended=true;hidePreviews(); }
        else if(type == QEvent::WindowActivate) { previewSuspended=false;positionSubtitle(); }
        else if (type == QEvent::Hide) hidePreviews();
        else if (type == QEvent::Resize || type == QEvent::Move || type == QEvent::Show
                 || type == QEvent::WindowStateChange) {
            positionSubtitle();
            QTimer::singleShot(0, this, [this] { positionSubtitle(); });
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::hidePreviews() {
    for(auto id:visiblePreviewIds)if(auto *label=previewLabels.value(id))label->hide();
    ui->currentSubtitle->hide();
    if(previewOverflow)previewOverflow->hide();
}

void MainWindow::positionSubtitle()
{
    auto *video = ui->videoSurface->findChild<QVideoWidget*>("videoWidget");
    if (!video) return;
    if (settingSource || mediaTransition || !isVisible() || isMinimized() || !video->isVisible() || previewSuspended) {
        hidePreviews(); return;
    }
    const QRect area=AspectRatioWidget::fitRect(QRect(video->mapToGlobal(QPoint()),video->size()),video->videoSink()->videoSize());
    constexpr int minFont = 10; // Logical pixels, including on high-DPI displays.
    constexpr int gap = 6;
    const int width = area.width()*9/10;
    const int textWidth = width - 2*SubtitlePreviewLabel::horizontalPadding;
    const int budget = area.height();
    const int preferredFont = qBound(minFont, budget/16, 24);
    QFont font = this->font();
    struct CaptionSize { quint64 id; int width; int height; int flags; };
    QVector<CaptionSize> sizes;
    // Select readable captions in track order, skipping those that cannot fit.
    auto fit = [&](int pixels, const QVector<quint64> &ids, QVector<CaptionSize> &result) {
        font.setPixelSize(pixels);
        const QFontMetrics metrics(font, video);
        result.clear();
        int height = 0;
        if (textWidth <= 0 || budget <= 0) return height;
        for (auto id : ids) {
            const auto *label = previewLabels.value(id);
            if (!label) continue;
            const QRect textRect(0, 0, textWidth, budget);
            int flags = Qt::AlignCenter | Qt::TextWordWrap;
            QRect bounds = metrics.boundingRect(textRect, flags, label->text());
            if (bounds.width() > textWidth) {
                flags = Qt::AlignCenter | Qt::TextWrapAnywhere;
                bounds = metrics.boundingRect(textRect, flags, label->text());
            }
            // Measure again using the exact inner rectangle used by paintEvent.
            const int innerWidth = qBound(1, bounds.width(), textWidth);
            bounds = metrics.boundingRect(QRect(0, 0, innerWidth, budget), flags, label->text());
            const int space = result.isEmpty() ? 0 : gap;
            const qint64 needed = qint64(bounds.height()) + 2*SubtitlePreviewLabel::verticalPadding;
            if (bounds.width() > innerWidth || needed > budget-height-space) continue;
            result.append(CaptionSize{id, innerWidth+2*SubtitlePreviewLabel::horizontalPadding, int(needed), flags});
            height += space + int(needed);
        }
        return height;
    };
    int used = fit(minFont, visiblePreviewIds, sizes);
    QVector<quint64> selectedIds;
    for (const auto &size : sizes) selectedIds.append(size.id);
    int pixels = minFont;
    QVector<CaptionSize> larger;
    for (int candidate = preferredFont; candidate > minFont && !sizes.isEmpty(); --candidate) {
        const int height = fit(candidate, selectedIds, larger);
        if (larger.size() == sizes.size()) {
            sizes.swap(larger);
            used = height;
            pixels = candidate;
            break;
        }
    }
    font.setPixelSize(pixels);
    int y = area.top() + budget - used - qMin(10, budget-used);
    QSet<quint64> displayed;
    for (const auto &size : sizes) displayed.insert(size.id);
    for (auto id : visiblePreviewIds)
        if (!displayed.contains(id))
            if (auto *label = previewLabels.value(id)) label->hide();
    for (const auto &size : sizes) {
        auto *label = static_cast<SubtitlePreviewLabel*>(previewLabels.value(size.id));
        label->textFlags = size.flags;
        if (label->font() != font) label->setFont(font);
        label->setGeometry(area.x()+(area.width()-size.width)/2, y, size.width, size.height);
        y += size.height+gap;
        label->show();
    }
    previewOverflow->setVisible(sizes.size() < visiblePreviewIds.size());
}

void MainWindow::toggleFullscreen() {
    if(!fullscreenWindow && !videoReady())return;
    hidePreviews();
    if(!fullscreenWindow) {
        fullscreenWindow=new QWidget(this,Qt::Window);
        fullscreenWindow->setObjectName("previewFullscreen");fullscreenWindow->setStyleSheet("background:black;");
        auto *layout=new QVBoxLayout(fullscreenWindow);layout->setContentsMargins(0,0,0,0);
        auto *restore=new QToolButton(fullscreenWindow);restore->setIcon(style()->standardIcon(QStyle::SP_TitleBarNormalButton));
        restore->setToolTip(tr("還原預覽 (Esc)"));restore->setAccessibleName(restore->toolTip());
        auto *controls = new QHBoxLayout;
        controls->addWidget(previewOverflow, 1);
        controls->addWidget(restore);
        layout->addLayout(controls);
        connect(restore,&QToolButton::clicked,this,&MainWindow::toggleFullscreen);
        ui->previewPanelLayout->removeWidget(ui->previewAspectContainer);
        layout->addWidget(ui->previewAspectContainer,1);
        for(auto *label:previewLabels)label->setParent(fullscreenWindow,label->windowFlags());
        fullscreenWindow->showFullScreen();fullscreenWindow->setFocus();
    } else {
        auto *window=fullscreenWindow;fullscreenWindow=nullptr;
        ui->playbackButtonsLayout->addWidget(previewOverflow, 1);
        window->layout()->removeWidget(ui->previewAspectContainer);
        ui->previewAspectContainer->setParent(ui->previewPanel);
        ui->previewPanelLayout->insertWidget(1,ui->previewAspectContainer,1);
        ui->previewAspectContainer->show();
        for(auto *label:previewLabels)label->setParent(this,label->windowFlags());
        window->hide();window->deleteLater();
    }
    QTimer::singleShot(0,this,[this]{positionSubtitle();});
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
    auto *trackMenu=menuBar()->addMenu(tr("軌道"));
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
    connect(timeline,&TimelineWidget::cueEditRequested,this,&MainWindow::commitCueEdit);
    connect(timeline,&TimelineWidget::cuePreviewRequested,this,[this](int row,qint64 start,qint64 end,quint64 id){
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
    connect(timeline,&TimelineWidget::selectionRequested,this,[this](int row,bool toggle) {
        clickTimer->stop();
        auto *selection=ui->subtitleTable->selectionModel();
        selection->select(ui->subtitleTable->model()->index(row,0),
            (toggle?QItemSelectionModel::Toggle:QItemSelectionModel::ClearAndSelect)|QItemSelectionModel::Rows);
        selection->setCurrentIndex(ui->subtitleTable->model()->index(row,3),QItemSelectionModel::NoUpdate);
        syncSelection();
    });
    connect(timeline,&TimelineWidget::contextRequested,this,&MainWindow::showTimelineMenu);
    connect(timeline,&TimelineWidget::editRequested,this,[this](int){editSubtitle();});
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
    QSet<int> rows;
    for (const auto &index : ui->subtitleTable->selectionModel()->selectedRows()) rows.insert(index.row());
    timeline->setSelection(rows);
    const int row=ui->subtitleTable->currentRow();
    if(trackSelector && row>=0 && row<subtitles.size())trackSelector->setCurrentIndex(subtitleTrackIndex(tracks,subtitles[row].trackId));
    if(history)updateState();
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
    if(videoExportAction)videoExportAction->setEnabled(ready && !exporter->busy());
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
        if(player->error()!=QMediaPlayer::NoError)mediaTransition=true;
        hidePreviews();
        if(fullscreenWindow)toggleFullscreen();
    }
    updateState();
}

void MainWindow::refreshTracks() {
    if(!trackSelector)return;
    const auto id=trackSelector->currentData().toULongLong();QSignalBlocker block(trackSelector);
    trackSelector->clear();for(const auto &track:tracks)trackSelector->addItem(subtitleTrackLabel(track),QVariant::fromValue(track.id));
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
bool MainWindow::deleteTrack(quint64 id) {
    int index=subtitleTrackIndex(tracks,id);if(index<0 || tracks.size()<2)return false;
    const auto target=tracks[index==0?1:index-1].id;
    ensureCueIds();QSet<quint64> affected;
    for(const auto &cue:subtitles)if(cue.trackId==id)affected.insert(cue.id);
    const auto removed=tracks[index];const auto selected=trackSelector->currentData().toULongLong();
    executeEdit(tr("刪除軌道"), [this,id,target,affected,selected] {
        for(auto &cue:subtitles)if(affected.contains(cue.id))cue.trackId=target;
        int index=subtitleTrackIndex(tracks,id);if(index>=0)tracks.removeAt(index);
        refreshTracks();trackSelector->setCurrentIndex(subtitleTrackIndex(tracks,selected==id?target:selected));
    }, [this,index,removed,affected,selected] {
        tracks.insert(index,removed);
        for(auto &cue:subtitles)if(affected.contains(cue.id))cue.trackId=removed.id;
        refreshTracks();trackSelector->setCurrentIndex(qMax(0,subtitleTrackIndex(tracks,selected)));
    });return true;
}
bool MainWindow::moveTrack(quint64 id,int delta) {
    int index=subtitleTrackIndex(tracks,id), target=index+delta;
    if(index<0 || target<0 || target>=tracks.size() || target==index)return false;
    executeEdit(tr("排列軌道"), [this,id,target] {
        tracks.move(subtitleTrackIndex(tracks,id),target);refreshTracks();
    }, [this,id,index] {
        tracks.move(subtitleTrackIndex(tracks,id),index);refreshTracks();
    });return true;
}
bool MainWindow::commitCueEdit(int row,qint64 start,qint64 end,quint64 trackId) {
    if(row<0 || row>=subtitles.size() || subtitleTrackIndex(tracks,trackId)<0)return false;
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
            operation();
            refreshTable();
        };
    };
    history->push(new EditCommand(label,wrap(std::move(redo)),wrap(std::move(undo))));
}

void MainWindow::changeCues(const QString &label, const QVector<SubtitleItem> &before,
                            const QVector<SubtitleItem> &after) {
    if (before.size() == 1 && after.size() == 1 && before.first().id == after.first().id) {
        const auto apply = [this](const SubtitleItem &cue) {
            const int row = cueRow(cue.id);
            if (row < 0) return;
            const auto &old = subtitles.at(row);
            const bool trackChanged = old.trackId != cue.trackId;
            const bool indexedChange = old.startMs != cue.startMs || old.endMs != cue.endMs
                || trackChanged;
            subtitles[row] = cue;
            updateCueCells(row);
            clickTimer->stop();
            previewDirty = true;
            if (indexedChange) {
                lookup.rebuild(subtitles, tracks);
                timeline->dataChanged();
                if (trackChanged && ui->subtitleTable->currentRow() == row)
                    trackSelector->setCurrentIndex(subtitleTrackIndex(tracks, cue.trackId));
            } else {
                timeline->viewport()->update();
            }
            syncPosition(player->position());
        };
        history->push(new EditCommand(label, [apply, cue=after.first()] { apply(cue); },
                                      [apply, cue=before.first()] { apply(cue); }));
        return;
    }
    auto apply=[this](const QVector<SubtitleItem> &values) {
        QHash<quint64,int> rows;for(int row=0;row<subtitles.size();++row)rows.insert(subtitles[row].id,row);
        for(const auto &cue:values){int row=rows.value(cue.id,-1);if(row>=0)subtitles[row]=cue;}
    };
    executeEdit(label, [apply, after] { apply(after); }, [apply, before] { apply(before); });
}

bool MainWindow::insertCue(SubtitleItem cue) {
    if (!videoReady() || !SubtitleTimePolicy::valid(cue.startMs, cue.endMs)
        || cue.endMs > player->duration() || subtitleTrackIndex(tracks, cue.trackId) < 0)
        return false;
    if(nextCueId>=9007199254740991ULL){timingStatus->setText(tr("字幕 ID 已用盡。"));return false;}
    cue.id=nextCueId++;
    executeEdit(tr("新增字幕"), [this,cue]{subtitles.append(cue);}, [this,id=cue.id]{int row=cueRow(id);if(row>=0)subtitles.removeAt(row);});
    return true;
}

bool MainWindow::renameTrack(quint64 id,const QString &name) {
    int index=subtitleTrackIndex(tracks,id);
    if(index<0 || name==tracks[index].name || !subtitleTrackNameValid(tracks,name,id))return false;
    const auto before=tracks[index].name;
    auto apply=[this,id](const QString &value){int index=subtitleTrackIndex(tracks,id);if(index>=0)tracks[index].name=value;refreshTracks();};
    executeEdit(tr("重新命名軌道"),[apply,name]{apply(name);},[apply,before]{apply(before);});return true;
}

StudioProject MainWindow::projectData() const {
    StudioProject p;p.appVersion=createdWith;p.name=projectName;p.videoPath=videoPath;p.tracks=tracks;p.cues=subtitles;
    p.nextCueId=nextCueId;p.nextTrackId=nextTrackId;p.selectedTrack=trackSelector->currentData().toULongLong();
    p.position=restorePosition>=0?restorePosition:player->position();p.zoom=timeline->zoomValue();
    p.snapping=timeline->snappingEnabled();p.autoFollow=timeline->autoFollowEnabled();return p;
}

bool MainWindow::saveProjectTo(const QString &path,QString &error) {
    ensureCueIds();auto p=projectData();
    if(currentPath.isEmpty() && projectName==tr("未命名"))p.name=QFileInfo(path).completeBaseName();
    if(!ProjectFile::save(path,p,error))return false;
    currentPath=QFileInfo(path).absoluteFilePath();projectName=p.name;history->setClean();modified=false;updateState();return true;
}

bool MainWindow::loadProjectFrom(const QString &path,QString &error) {
    StudioProject p;if(!ProjectFile::load(path,p,error))return false;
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
    applyVideoSource(p.videoPath,p.position);
    timeline->setZoom(p.zoom);
    history->clear();history->setClean();modified=false;refreshTable();
    if(legacyNames)QMessageBox::information(this,tr("舊專案軌道名稱"),tr("此專案包含重複軌道名稱。已保留名稱與字幕的 Track ID 歸屬；請由軌道選單重新命名。下拉選單以 #ID 區分軌道。"));
    return true;
}

bool MainWindow::importSrtFrom(const QString &path,bool replace,QString &error) {
    QVector<SubtitleItem> loaded;if(!SrtFileHandler::load(path,loaded,error))return false;
    exportProtectedPaths.insert(QFileInfo(path).absoluteFilePath());
    if(quint64(loaded.size())>9007199254740991ULL-nextCueId){error=tr("字幕 ID 已用盡。");return false;}
    ensureCueIds();const auto track=trackSelector->currentData().toULongLong();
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
    auto sorted=subtitles;QHash<quint64,int> rank;for(int i=0;i<tracks.size();++i)rank.insert(tracks[i].id,i);
    std::stable_sort(sorted.begin(),sorted.end(),[&rank](const SubtitleItem &a,const SubtitleItem &b){
        return std::make_tuple(a.startMs,rank.value(a.trackId),a.id)<std::make_tuple(b.startMs,rank.value(b.trackId),b.id);
    });
    if(!SrtFileHandler::save(path,sorted,error))return false;
    exportProtectedPaths.insert(QFileInfo(path).absoluteFilePath());return true;
}

void MainWindow::applyVideoSource(const QString &path,qint64 position,bool resume) {
    settingSource=true;
    resumeAfterRelink=resume;
    videoPath=path;restorePosition=path.isEmpty()?-1:position;previewRow=-1;pendingStart=-1;
    previewDirty=true;lookup.rebuild(subtitles,tracks);activeRow=-1;
    clickTimer->stop();player->stop();if(timeline)timeline->setMedia(false,QString());
    const QUrl source=!path.isEmpty() && QFileInfo::exists(path)?QUrl::fromLocalFile(path):QUrl();
    if(!source.isEmpty() && player->source()==source)player->setSource(QUrl());
    player->setSource(source);
    settingSource=false;
    previewDirty=true;
    updatePlaybackUiState();
    if(!path.isEmpty() && !QFileInfo::exists(path))ui->mediaState->setText(tr("影片不存在，請重新連結：%1").arg(QFileInfo(path).fileName()));
    restorePlaybackPosition();syncPosition(player->position());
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
    const quint64 id = subtitles[row].id;
    bool ok=false;
    const QString text=QInputDialog::getMultiLineText(this,tr("修改字幕"),
        tr("每行顯示一行字幕；不可包含空白分隔行。"),subtitles[row].text,&ok);
    const int editedRow = ok ? cueRow(id) : -1;
    if(editedRow >= 0)ui->subtitleTable->item(editedRow,3)->setText(text);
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
    std::sort(rows.begin(),rows.end(),[](const QModelIndex &a,const QModelIndex &b){return a.row()<b.row();});
    qint64 origin=SubtitleTimePolicy::limit;int firstTrack=tracks.size();
    for(const auto &r:rows){origin=qMin(origin,subtitles[r.row()].startMs);firstTrack=qMin(firstTrack,subtitleTrackIndex(tracks,subtitles[r.row()].trackId));}
    QJsonArray cues;QStringList plain;
    for(const auto &r:rows) {
        const auto &cue=subtitles[r.row()];
        cues.append(QJsonObject{{"start",cue.startMs-origin},{"end",cue.endMs-origin},
            {"lane",subtitleTrackIndex(tracks,cue.trackId)-firstTrack},{"text",cue.text}});
        plain.append(cue.text);
    }
    auto *mime=new QMimeData;
    const auto payload=QJsonDocument(QJsonObject{{"version",1},{"cues",cues}}).toJson(QJsonDocument::Compact);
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
    if(object["version"]!=QJsonValue(1) || !object["cues"].isArray())return {};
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
        if(cue.text.contains('\r'))return {};
        for(const auto &line:cue.text.split('\n'))if(line.trimmed().isEmpty())return {};
        cue.trackId=quint64(lane)+1;result.append(cue);
    }
    return result;
}

bool MainWindow::canPasteSubtitles(qint64 time,quint64 track) const {
    if (!videoReady() || clipboardItems.isEmpty()) return false;
    const int target=subtitleTrackIndex(tracks,track);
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
        add->setEnabled(videoReady() && subtitleTrackIndex(tracks,track)>=0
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
void MainWindow::exportVideo() {
    if(!videoReady() || exporter->busy())return;
    QDialog dialog(this);dialog.setWindowTitle(tr("輸出 MP4 影片"));QFormLayout layout(&dialog);
    QLineEdit target(QFileInfo(videoPath).absolutePath()+"/"+QFileInfo(videoPath).completeBaseName()+"-subtitled.mp4");
    QPushButton browse(tr("選擇輸出位置…"));layout.addRow(tr("輸出檔案"),&target);layout.addRow(&browse);
    connect(&browse,&QPushButton::clicked,&dialog,[&]{auto path=QFileDialog::getSaveFileName(&dialog,tr("輸出影片"),target.text(),"MP4 (*.mp4)");if(!path.isEmpty())target.setText(path);});
    QSettings preferences;QLineEdit executable(preferences.value("export/ffmpeg").toString());executable.setPlaceholderText(tr("留空使用 PATH"));
    QPushButton choose(tr("選擇 FFmpeg 執行檔…"));layout.addRow(tr("FFmpeg"),&executable);layout.addRow(&choose);
    connect(&choose,&QPushButton::clicked,&dialog,[&]{auto path=QFileDialog::getOpenFileName(&dialog,tr("FFmpeg 執行檔"));if(!path.isEmpty())executable.setText(path);});
    QLabel help(tr("安裝含 libx264、AAC、libass 的 FFmpeg，加入 PATH 或指定位置。說明：doc/guide/README.md"));help.setWordWrap(true);layout.addRow(&help);
    QComboBox quality;quality.addItem(tr("高畫質"),exportQualityCrfs[0]);quality.addItem(tr("標準畫質"),exportQualityCrfs[1]);quality.addItem(tr("較小檔案"),exportQualityCrfs[2]);quality.setCurrentIndex(1);layout.addRow(tr("畫質"),&quality);
    QSpinBox font;font.setRange(12,96);font.setValue(36);layout.addRow(tr("字幕字級（1080p 基準）"),&font);
    QCheckBox audio(tr("保留原始音訊（AAC）"));audio.setChecked(true);layout.addRow(&audio);
    QComboBox audioChoice;audioChoice.addItem(tr("自動選擇第一條有效音訊"),-1);
    layout.addRow(tr("音訊流"),&audioChoice);
    connect(&audio,&QCheckBox::toggled,&audioChoice,&QComboBox::setEnabled);
    QPushButton readAudio(tr("讀取音軌"));layout.addRow(&readAudio);
    QLabel probeStatus(tr("讀取來源資訊後才能輸出"));probeStatus.setWordWrap(true);layout.addRow(&probeStatus);
    QDialogButtonBox buttons(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);buttons.button(QDialogButtonBox::Ok)->setText(tr("開始輸出"));layout.addRow(&buttons);
    connect(&buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);connect(&buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    buttons.button(QDialogButtonBox::Ok)->setEnabled(false);
    QFileInfo inspectedSource;
    connect(exporter,&VideoExporter::finished,&dialog,[&](bool ok,const QString &message){
        readAudio.setEnabled(true);if(!ok)probeStatus.setText(message);
    });
    connect(exporter,&VideoExporter::mediaReady,&dialog,[&](const ExportMediaInfo &info){
        audioChoice.clear();audioChoice.addItem(tr("自動選擇第一條有效音訊"),-1);
        audioChoice.addItem(tr("無音訊／靜音"),-2);
        for(const auto &track:info.audioDetails)
            audioChoice.addItem(tr("串流 #%1 · %2 · %3").arg(track.index).arg(track.language,track.title),track.index);
        inspectedSource=QFileInfo(videoPath);
        probeStatus.setText(info.audioDetails.isEmpty()?tr("來源沒有有效音訊，可輸出靜音影片"):tr("音軌來源：ffprobe；使用實際 stream index"));
        buttons.button(QDialogButtonBox::Ok)->setEnabled(true);
    });
    const auto inspectAudio=[&]{
        if(exporter->busy()){probeStatus.setText(tr("等待上一個探測結束後請重新讀取"));return;}
        buttons.button(QDialogButtonBox::Ok)->setEnabled(false);readAudio.setEnabled(false);
        probeStatus.setText(tr("正在讀取來源資訊…"));exporter->inspect(videoPath,executable.text().trimmed());
    };
    connect(&readAudio,&QPushButton::clicked,&dialog,inspectAudio);
    connect(&executable,&QLineEdit::textChanged,&dialog,[&]{buttons.button(QDialogButtonBox::Ok)->setEnabled(false);if(exporter->busy())exporter->cancel();probeStatus.setText(tr("FFmpeg 位置已變更，請重新讀取音軌"));});
    QTimer::singleShot(0,&dialog,inspectAudio);
    if(dialog.exec()!=QDialog::Accepted){if(exporter->busy())exporter->cancel();return;}
    const QFileInfo currentSource(videoPath);
    if(currentSource.size()!=inspectedSource.size() || currentSource.lastModified()!=inspectedSource.lastModified()){
        QMessageBox::warning(this,tr("來源已變更"),tr("請重新開啟輸出設定並讀取音軌"));return;
    }
    preferences.setValue("export/ffmpeg",executable.text().trimmed());
    ExportSettings s;s.source=videoPath;s.target=VideoExporter::normalizedTarget(target.text());s.protectedPaths=exportProtectedPaths.values();s.protectedPaths<<currentPath;s.executable=executable.text().trimmed();s.crf=quality.currentData().toInt();s.fontSize=font.value();s.audio=audio.isChecked();s.selectedAudioStream=audioChoice.currentData().toInt();s.duration=player->duration();
    // Exporter obtains dimensions and duration from ffprobe; preview readiness is only a UI guard.
    {auto check=s;check.overwrite=true;const auto error=VideoExporter::targetError(check);if(!error.isEmpty()){QMessageBox::warning(this,tr("無法輸出"),error);return;}}
    if(QFileInfo::exists(s.target)){if(QMessageBox::question(this,tr("覆寫確認"),tr("確認取代既有目標檔案？"))!=QMessageBox::Yes)return;s.overwrite=true;}
    auto *progress=new QProgressDialog(tr("檢查 FFmpeg 並輸出影片…"),tr("取消輸出"),0,100,this);
    progress->setWindowModality(Qt::WindowModal);progress->setAutoClose(false);progress->setAutoReset(false);progress->show();
    connect(progress,&QProgressDialog::canceled,exporter,&VideoExporter::cancel);
    connect(exporter,&VideoExporter::progress,progress,&QProgressDialog::setValue);
    connect(exporter,&VideoExporter::statusChanged,progress,&QProgressDialog::setLabelText);
    connect(exporter,&VideoExporter::finished,progress,[this,progress,path=s.target](bool ok,const QString &message){
        progress->close();progress->deleteLater();updatePlaybackUiState();
        if(!ok){QMessageBox::warning(this,tr("影片輸出"),message);return;}
        QMessageBox result(QMessageBox::Information,tr("影片輸出"),message,QMessageBox::Ok,this);
        auto *open=result.addButton(tr("開啟影片"),QMessageBox::ActionRole);
        auto *folder=result.addButton(tr("開啟所在資料夾"),QMessageBox::ActionRole);
        result.exec();
        if(result.clickedButton()==open)QDesktopServices::openUrl(QUrl::fromLocalFile(path));
        if(result.clickedButton()==folder)QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
    });
    videoExportAction->setEnabled(false);exporter->start(s,subtitles,tracks);
}
