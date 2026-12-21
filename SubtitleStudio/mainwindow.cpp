#include <QMediaPlayer>
#include <QApplication>
#include <QPalette>
#include <QTimer>
#include <QLineEdit>
#include <QEvent>
#include <QFontMetrics>
#include <QPainter>
#include "mainwindow.h"
#ifdef SUBTITLESTUDIO_QMAKE_BUILD
#include <generated-ui/ui_mainwindow.h>
#else
#include <ui_mainwindow.h>
#endif
#include "srtfilehandler.hpp"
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
#include "editcommand.hpp"
#include "subtitletimepolicy.hpp"
#include <memory>
#include <QKeyEvent>
#include <QTextEdit>
#include <QPlainTextEdit>

// 透明頂層 QLabel 在部分 Windows 樣式不繪製樣式表邊框，明確畫出藍色細框。
class SubtitlePreviewLabel : public QLabel
{
public:
    using QLabel::QLabel;
protected:
    void paintEvent(QPaintEvent *event) override {
        QLabel::paintEvent(event);
        QPainter painter(this);
        painter.setPen(QColor("#468cff"));
        painter.drawRect(rect().adjusted(0, 0, -1, -1));
    }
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
    setupPlayer();
    installEventFilter(this);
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
    toolbar->addActions({ui->actionNew, ui->actionImport, ui->actionAddCue,
                        edit, ui->actionRemoveCue, ui->actionSave, saveAs});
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
    connect(edit, &QAction::triggered, this, [this] {
        const int row = ui->subtitleTable->currentRow();
        if (row < 0) return;
        bool ok;
        const QString text = QInputDialog::getMultiLineText(this, tr("修改字幕"),
            tr("每行顯示一行字幕；不可包含空白分隔行。"), subtitles[row].text, &ok);
        if (ok) ui->subtitleTable->item(row, 3)->setText(text);
    });
    ui->subtitleTable->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    ui->subtitleTable->setColumnCount(5);
    ui->subtitleTable->setHorizontalHeaderItem(4, new QTableWidgetItem(tr("軌道")));
    ui->subtitleTable->setSortingEnabled(false);
    ui->subtitleTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    ui->subtitleTable->setColumnWidth(0, 40);
    ui->subtitleTable->setColumnWidth(1, 120);
    ui->subtitleTable->setColumnWidth(2, 120);
    connect(ui->subtitleTable, &QTableWidget::cellChanged, this, &MainWindow::editCell);
    connect(ui->subtitleTable->itemDelegate(), &QAbstractItemDelegate::closeEditor, this, [this] {
        // 等待編輯器關閉後恢復高亮；暫停播放時也會更新。
        QTimer::singleShot(0, this, [this] { syncPosition(player->position()); });
    });
    refreshTable();
    updatePlaybackUiState();
}

MainWindow::~MainWindow() {
    // QUndoStack clears commands on destruction and can emit clean/index signals.
    disconnect(history,nullptr,this,nullptr);delete history;history=nullptr;
    delete ui;
}

void MainWindow::updateState()
{
    setWindowTitle(tr("Subtitle Studio v1.4.0-beta — %1[*]").arg(projectName));
    setWindowModified(modified);
    ui->subtitleCount->setText(tr("%1 筆").arg(subtitles.size()));
    ui->statusBar->showMessage(tr("%1 | %2 段字幕 | UTF-8").arg(currentPath.isEmpty() ? tr("未命名") : currentPath).arg(subtitles.size()));
    const bool selected=!ui->subtitleTable->selectionModel()->selectedRows().isEmpty();
    ui->actionRemoveCue->setEnabled(selected);ui->removeCueButton->setEnabled(selected);
    if(auto *edit=findChild<QAction*>("actionEditCue"))edit->setEnabled(ui->subtitleTable->currentRow()>=0 && !subtitles.isEmpty());
    ui->actionShift->setEnabled(!subtitles.isEmpty());ui->shiftButton->setEnabled(!subtitles.isEmpty());
    if(trackSelector){
        const int index=subtitleTrackIndex(tracks,trackSelector->currentData().toULongLong());
        for(const auto &entry:QVector<QPair<QString,bool>>{{"deleteTrackButton",tracks.size()>1},{"raiseTrackButton",index>0},{"lowerTrackButton",index>=0&&index<tracks.size()-1}})
            if(auto *button=findChild<QPushButton*>(entry.first))button->setEnabled(entry.second);
    }
}

void MainWindow::refreshTable()
{
    ensureCueIds();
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
            if (col == 0) cell->setFlags(cell->flags() & ~Qt::ItemIsEditable);
            ui->subtitleTable->setItem(row, col, cell);
        }
    }
    ui->subtitleTable->resizeRowsToContents();
    clickTimer->stop();
    activeRow = -1;
    lookup.rebuild(subtitles, tracks);
    if (timeline) { timeline->dataChanged(); QSet<int> rows; for(const auto &index:ui->subtitleTable->selectionModel()->selectedRows()) rows.insert(index.row()); timeline->setSelection(rows); }
    syncPosition(player->position());
    updateState();
}

void MainWindow::editCell(int row, int column)
{
    if (row < 0 || row >= subtitles.size()) return;
    SubtitleItem candidate = subtitles[row];
    const QString value = ui->subtitleTable->item(row, column)->text();
    bool valid = true;
    if (column == 1) valid = SubtitleItem::parseTime(value, candidate.startMs);
    if (column == 2) valid = SubtitleItem::parseTime(value, candidate.endMs);
    if (column == 4) {
        valid = false;
        for (const auto &track : tracks) if (track.name == value) { candidate.trackId = track.id; valid = true; break; }
    }
    if (column == 3) {
        candidate.text = value;
        for (const auto &line : value.split('\n')) if (line.trimmed().isEmpty()) valid = false;
        if (value.contains('\r')) valid = false;
    }
    if (!valid || !SubtitleTimePolicy::editAllowed(candidate.startMs,candidate.endMs,
            subtitles[row].startMs,subtitles[row].endMs,videoReady()?player->duration():-1)) {
        QMessageBox::warning(this, tr("字幕格式錯誤"), tr("時間格式為 HH:mm:ss,zzz，開始不得為負、結束須晚於開始，且不得建立新的影片超界時間；字幕不可包含空白分隔行。"));
    } else {
        // cellChanged also fires for presentation roles and repeated editor commits.
        // Only a real data change should mark an already saved document dirty.
        if (candidate.startMs != subtitles[row].startMs || candidate.endMs != subtitles[row].endMs
            || candidate.text != subtitles[row].text || candidate.trackId != subtitles[row].trackId) {
            changeCues(tr("修改字幕"), {subtitles[row]}, {candidate}, false);
        }
    }
    // 只更新原儲存格，避免重建整張表格使編輯器、游標與焦點失效。
    QSignalBlocker blocker(ui->subtitleTable);
    const auto &saved = subtitles[row];
    if (column == 1) ui->subtitleTable->item(row, column)->setText(SubtitleItem::formatTime(saved.startMs));
    if (column == 2) ui->subtitleTable->item(row, column)->setText(SubtitleItem::formatTime(saved.endMs));
    if (column == 3) ui->subtitleTable->item(row, column)->setText(saved.text);
    if (column == 4) ui->subtitleTable->item(row, column)->setText(tracks[qMax(0,subtitleTrackIndex(tracks,saved.trackId))].name);
    clickTimer->stop();
    lookup.rebuild(subtitles, tracks);
    if (timeline) { timeline->dataChanged(); QSet<int> rows; for(const auto &index:ui->subtitleTable->selectionModel()->selectedRows()) rows.insert(index.row()); timeline->setSelection(rows); }
    ui->subtitleTable->resizeRowToContents(row);
    syncPosition(player->position());
    updateState();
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
    item.endMs = qMin(qMin(item.startMs + 2000, player->duration()), SubtitleTimePolicy::limit-1);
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
    if (confirmChanges()) event->accept(); else event->ignore();
}


#include <QMediaPlayer>
#include <QVideoWidget>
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
    video->installEventFilter(this);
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
        ui->playPauseButton->setText(playing() ? tr("暫停") : tr("播放"));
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
        if(mediaTransition){ui->currentSubtitle->hide();clickTimer->stop();pendingRow=-1;}
        if (status == QMediaPlayer::LoadingMedia) ui->mediaState->setText(tr("載入中…"));
        else if (status == QMediaPlayer::InvalidMedia) ui->mediaState->setText(tr("無法播放：%1").arg(player->errorString()));
        else if (status == QMediaPlayer::EndOfMedia) ui->mediaState->setText(tr("播放結束"));
        else if (videoReady()) ui->mediaState->setText(tr("影片已載入"));
        else ui->mediaState->setText(tr("尚未開啟影片"));
        updatePlaybackUiState();
        if(videoReady()){restorePlaybackPosition();syncPosition(player->position());}
    });
    connect(player, &QMediaPlayer::positionChanged, this, &MainWindow::syncPosition);
    connect(player, &QMediaPlayer::durationChanged, this, [this](qint64 duration) {
        updatePlaybackUiState();
        if (timeline) timeline->setDuration(duration);
        ui->positionSlider->setRange(0, int(qMin(duration, qint64(INT_MAX))));
        restorePlaybackPosition();
        syncPosition(player->position());
    });
    connect(player, &QMediaPlayer::seekableChanged, this, [this] { updatePlaybackUiState(); restorePlaybackPosition(); });
    connect(ui->positionSlider, &QSlider::sliderMoved, this, [this](int value) { seek(value); });
    connect(ui->positionSlider, &QSlider::valueChanged, this, [this](int value) {
        if (!ui->positionSlider->isSliderDown()) seek(value);
    });
    clickTimer = new QTimer(this); clickTimer->setSingleShot(true);
    connect(ui->subtitleTable, &QTableWidget::cellClicked, this, [this](int row, int) {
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
    player->setPosition(qBound(qint64(0), position, player->duration()));
    syncPosition(player->position());
}

void MainWindow::syncPosition(qint64 position)
{
    if (timeline) timeline->setPosition(position);
    QSignalBlocker sliderBlocker(ui->positionSlider);
    if (!ui->positionSlider->isSliderDown()) ui->positionSlider->setValue(int(qMin(position, qint64(INT_MAX))));
    ui->playbackTime->setText(SubtitleItem::formatTime(position) + " / " + SubtitleItem::formatTime(player->duration()));
    int row = lookup.find(position);
    if(row>=subtitles.size())row=-1;
    if(previewRow>=0 && previewRow<subtitles.size()) {
        QHash<quint64,int> rank;for(int i=0;i<tracks.size();++i)rank.insert(tracks[i].id,i);
        row=-1;std::tuple<int,qint64,int> best;
        for(int i=0;i<subtitles.size();++i) {
            const auto &cue=subtitles[i];const bool edited=i==previewRow;
            const auto start=edited?dragStart:cue.startMs, end=edited?dragEnd:cue.endMs;
            auto key=std::make_tuple(-rank.value(edited?dragTrack:cue.trackId),start,i);
            if(position>=start && position<end && (row<0 || key>best)){row=i;best=key;}
        }
    }
    ui->currentSubtitle->setText(row < 0 ? QString() : subtitles[row].text);
    positionSubtitle();
    // 編輯器開啟時，背景變更也可能觸發 delegate 重設文字與游標；暫緩表格高亮。
    if (auto *editor = ui->subtitleTable->findChild<QLineEdit*>()) {
        if (editor->isVisible()) return;
    }
    if (row == activeRow) return;
    QSignalBlocker tableBlocker(ui->subtitleTable);
    auto paintRow = [this](int r, const QBrush &brush) {
        if (r < 0 || r >= ui->subtitleTable->rowCount()) return;
        for (int c = 0; c < ui->subtitleTable->columnCount(); ++c) if (auto *cell = ui->subtitleTable->item(r, c)) cell->setBackground(brush);
    };
    paintRow(activeRow, QBrush());
    paintRow(row, QBrush(QColor("#304b70")));
    activeRow = row;
    // 使用底色而非改變選取列，保留使用者的編輯與多列刪除選取；不產生點擊訊號。
    if (row >= 0 && !(QApplication::focusWidget() && ui->subtitleTable->isAncestorOf(QApplication::focusWidget()) && QApplication::focusWidget() != ui->subtitleTable))
        ui->subtitleTable->scrollToItem(ui->subtitleTable->item(row, 0), QAbstractItemView::EnsureVisible);
}



bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    const auto type = event->type();
    if(type==QEvent::ShortcutOverride && (qobject_cast<QLineEdit*>(watched)
        || qobject_cast<QTextEdit*>(watched) || qobject_cast<QPlainTextEdit*>(watched))) {
        const auto *key=static_cast<QKeyEvent*>(event);
        if(key->modifiers().testFlag(Qt::ControlModifier)
            && (key->key()==Qt::Key_Z || key->key()==Qt::Key_Y)) {
            event->accept();return true;
        }
    }
    if (watched == qApp && (type == QEvent::ApplicationDeactivate || type == QEvent::ApplicationActivate)) {
        previewSuspended = type == QEvent::ApplicationDeactivate; positionSubtitle();
    }
    if (watched == this || watched->objectName() == "videoWidget") {
        if (type == QEvent::WindowDeactivate && QApplication::applicationState() != Qt::ApplicationActive) { previewSuspended=true;ui->currentSubtitle->hide(); }
        else if(type == QEvent::WindowActivate) { previewSuspended=false;positionSubtitle(); }
        else if (type == QEvent::Hide) ui->currentSubtitle->hide();
        else if (type == QEvent::Resize || type == QEvent::Move || type == QEvent::Show
                 || type == QEvent::WindowStateChange) {
            positionSubtitle();
            QTimer::singleShot(0, this, [this] { positionSubtitle(); });
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::positionSubtitle()
{
    auto *video = ui->videoSurface->findChild<QVideoWidget*>("videoWidget");
    if (!video) return;
    if (mediaTransition || ui->currentSubtitle->text().isEmpty() || !isVisible() || isMinimized() || !video->isVisible()) {
        ui->currentSubtitle->hide(); return;
    }
    const QRect area = AspectRatioWidget::fitRect(QRect(video->mapToGlobal(QPoint()), video->size()), video->videoSink()->videoSize());
    const int maxWidth = qMax(1, area.width() * 9 / 10);
    // 以實際文字量測尺寸；長文字換行，藍框只圍住字幕，不橫跨整個影片。
    const QRect text = ui->currentSubtitle->fontMetrics().boundingRect(
        QRect(0, 0, qMax(1, maxWidth - 18), 100000), Qt::TextWordWrap | Qt::AlignHCenter,
        ui->currentSubtitle->text());
    const int width = qMin(maxWidth, text.width() + 18);
    const int height = qMin(area.height(), text.height() + 8);
    ui->currentSubtitle->setGeometry(area.x() + (area.width() - width) / 2,
        area.y() + qMax(0, area.height() - height - 12), width, height);
    if(previewSuspended){ui->currentSubtitle->hide();return;}
    ui->currentSubtitle->show();
    if (isActiveWindow()) ui->currentSubtitle->raise();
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
    auto *timelineOptions = new QHBoxLayout;
    timelineOptions->addWidget(zoom,1);
    ui->timelinePanelLayout->addLayout(timelineOptions);
    auto *trackBar = new QHBoxLayout;
    trackSelector = new QComboBox(this);trackSelector->setObjectName("trackSelector");trackBar->addWidget(trackSelector);
    connect(trackSelector,&QComboBox::currentIndexChanged,this,[this]{if(history)updateState();});
    auto button = [&](const QString &text, const QString &name, auto callback) {
        auto *b = new QPushButton(text,this);b->setObjectName(name);trackBar->addWidget(b);connect(b,&QPushButton::clicked,this,callback);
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
        for(const auto &track:tracks)if(track.name==name)return;
        renameTrack(tracks[index].id, name);
    });
    ui->timelinePanelLayout->addLayout(trackBar);refreshTracks();
    auto *snap = new QCheckBox(tr("Snapping"),this);snap->setObjectName("snapping");snap->setChecked(true);
    timelineOptions->addWidget(snap);connect(snap,&QCheckBox::toggled,timeline,&TimelineWidget::setSnapping);
    connect(timeline,&TimelineWidget::cueEditRequested,this,&MainWindow::commitCueEdit);
    connect(timeline,&TimelineWidget::cuePreviewRequested,this,[this](int row,qint64 start,qint64 end,quint64 id){
        if(row<0 || row>=subtitles.size())return;
        previewRow=row;dragStart=start;dragEnd=end;dragTrack=id;syncPosition(player->position());
        timingStatus->setText(SubtitleItem::formatTime(start)+" – "+SubtitleItem::formatTime(end));
    });
    connect(timeline,&TimelineWidget::editCancelled,this,[this]{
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
    connect(timeline, &TimelineWidget::subtitleClicked, this, [this](int row) {
        clickTimer->stop(); ui->subtitleTable->selectRow(row); ui->subtitleTable->setCurrentCell(row, 3);
    });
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
    ui->actionShift->setEnabled(true); ui->shiftButton->show();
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
    error.clear(); QSet<int> rows;
    if (selectedOnly) for (const auto &i : ui->subtitleTable->selectionModel()->selectedRows()) rows.insert(i.row());
    else for (int i = 0; i < subtitles.size(); ++i) rows.insert(i);
    if (rows.isEmpty()) { error = tr("作用範圍內沒有字幕。"); return false; }
    constexpr qint64 limit = 3600000000000LL;
    for (int row : rows) {
        const auto &cue = subtitles[row];
        if (!SubtitleTimePolicy::valid(cue.startMs,cue.endMs)
            || delta < -cue.startMs || delta >= limit - cue.endMs
            || (videoReady() && delta > player->duration()-cue.endMs)) {
            error = tr("平移後時間無效：開始不得小於 0，時間不得超出 SRT 支援範圍或已載入影片長度。所有字幕均未修改。"); return false;
        }
    }
    if (delta == 0) return true;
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
    return player->error() == QMediaPlayer::NoError && (s == QMediaPlayer::LoadedMedia || s == QMediaPlayer::BufferedMedia || s == QMediaPlayer::BufferingMedia || s == QMediaPlayer::EndOfMedia);
}
void MainWindow::updatePlaybackUiState() {
    bool ready = videoReady();
    ui->actionAddCue->setEnabled(ready); ui->addCueButton->setEnabled(ready);
    ui->playPauseButton->setEnabled(ready);
    findChild<QPushButton*>("stopButton")->setEnabled(ready);
    ui->positionSlider->setEnabled(ready && player->isSeekable());
    for (const auto name : {"actionMarkStart", "actionMarkEnd"})
        if (auto *a = findChild<QAction*>(name)) a->setEnabled(ready && player->isSeekable());
    if (timeline) timeline->setMedia(ready && player->isSeekable(), ready ? QFileInfo(player->source().toLocalFile()).fileName() : QString());
    if (!ready) {
        pendingStart = -1;
        if(timingStatus)timingStatus->setText(tr("F1 記錄開始 / F2 建立字幕"));
        if(player->error()!=QMediaPlayer::NoError)mediaTransition=true;
        ui->currentSubtitle->hide();
    }
}

void MainWindow::refreshTracks() {
    if(!trackSelector)return;
    const auto id=trackSelector->currentData().toULongLong();QSignalBlocker block(trackSelector);
    trackSelector->clear();for(const auto &track:tracks)trackSelector->addItem(track.name,QVariant::fromValue(track.id));
    trackSelector->setCurrentIndex(qMax(0,subtitleTrackIndex(tracks,id)));
    if(timeline)timeline->dataChanged();
}
void MainWindow::addTrack() {
    if(nextTrackId>=9007199254740991ULL){timingStatus->setText(tr("軌道 ID 已用盡。"));return;}
    const auto id=nextTrackId++;QString name=QString("S%1").arg(id);
    while(std::any_of(tracks.begin(),tracks.end(),[&](const SubtitleTrack &t){return t.name==name;}))name+=QStringLiteral("_");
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
    ui->subtitleTable->selectRow(row);ui->subtitleTable->setCurrentCell(row,3);return true;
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
                             std::function<void()> undo, bool refresh) {
    auto wrap=[this,refresh](std::function<void()> operation) {
        return [this,refresh,operation] {
            operation();
            if(refresh)refreshTable();
            else {lookup.rebuild(subtitles,tracks);if(timeline)timeline->dataChanged();syncPosition(player->position());}
        };
    };
    history->push(new EditCommand(label,wrap(std::move(redo)),wrap(std::move(undo))));
}

void MainWindow::changeCues(const QString &label, const QVector<SubtitleItem> &before,
                            const QVector<SubtitleItem> &after, bool refresh) {
    auto apply=[this](const QVector<SubtitleItem> &values) {
        QHash<quint64,int> rows;for(int row=0;row<subtitles.size();++row)rows.insert(subtitles[row].id,row);
        for(const auto &cue:values){int row=rows.value(cue.id,-1);if(row>=0)subtitles[row]=cue;}
    };
    // Only the initial cell commit avoids replacing its live editor. History replay refreshes.
    auto first=std::make_shared<bool>(true);
    history->push(new EditCommand(label, [this,apply,after,refresh,first] {
        apply(after);if(refresh || !*first)refreshTable();*first=false;
    }, [this,apply,before] {apply(before);refreshTable();}));
}

bool MainWindow::insertCue(SubtitleItem cue) {
    if(nextCueId>=9007199254740991ULL){timingStatus->setText(tr("字幕 ID 已用盡。"));return false;}
    cue.id=nextCueId++;
    executeEdit(tr("新增字幕"), [this,cue]{subtitles.append(cue);}, [this,id=cue.id]{int row=cueRow(id);if(row>=0)subtitles.removeAt(row);});
    return true;
}

bool MainWindow::renameTrack(quint64 id,const QString &name) {
    int index=subtitleTrackIndex(tracks,id);
    if(index<0 || name.trimmed().isEmpty() || name==tracks[index].name)return false;
    for(const auto &track:tracks)if(track.id!=id && track.name==name)return false;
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
    previewRow=-1;pendingStart=-1;
    subtitles=std::move(p.cues);tracks=std::move(p.tracks);nextCueId=p.nextCueId;nextTrackId=p.nextTrackId;
    createdWith=p.appVersion;projectName=p.name;currentPath=QFileInfo(path).absoluteFilePath();
    refreshTracks();trackSelector->setCurrentIndex(subtitleTrackIndex(tracks,p.selectedTrack));
    auto *zoom=findChild<QComboBox*>("timelineZoom");
    int index=zoom->findData(p.zoom);if(index<0){zoom->addItem(tr("%1 ms / px").arg(p.zoom),p.zoom);index=zoom->count()-1;}zoom->setCurrentIndex(index);
    timeline->setZoom(p.zoom);findChild<QCheckBox*>("snapping")->setChecked(p.snapping);
    findChild<QCheckBox*>("autoFollow")->setChecked(p.autoFollow);
    applyVideoSource(p.videoPath,p.position);
    history->clear();history->setClean();modified=false;refreshTable();return true;
}

bool MainWindow::importSrtFrom(const QString &path,bool replace,QString &error) {
    QVector<SubtitleItem> loaded;if(!SrtFileHandler::load(path,loaded,error))return false;
    if(quint64(loaded.size())>=9007199254740991ULL-nextCueId){error=tr("字幕 ID 已用盡。");return false;}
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
    });return SrtFileHandler::save(path,sorted,error);
}

void MainWindow::applyVideoSource(const QString &path,qint64 position) {
    settingSource=true;
    videoPath=path;restorePosition=path.isEmpty()?-1:position;previewRow=-1;pendingStart=-1;
    lookup.rebuild(subtitles,tracks);activeRow=-1;
    clickTimer->stop();player->stop();if(timeline)timeline->setMedia(false,QString());
    player->setSource(!path.isEmpty() && QFileInfo::exists(path)?QUrl::fromLocalFile(path):QUrl());
    settingSource=false;
    if(!path.isEmpty() && !QFileInfo::exists(path))ui->mediaState->setText(tr("影片不存在，請重新連結：%1").arg(QFileInfo(path).fileName()));
    restorePlaybackPosition();syncPosition(player->position());
}

void MainWindow::relinkVideo(const QString &path) {
    const QString absolute=QFileInfo(path).absoluteFilePath();if(path.isEmpty() || absolute==videoPath)return;
    const QString before=videoPath;const qint64 previous=restorePosition>=0?restorePosition:player->position();
    executeEdit(tr("重新連結影片"),[this,absolute]{applyVideoSource(absolute);},[this,before,previous]{applyVideoSource(before,previous);});
}

void MainWindow::restorePlaybackPosition() {
    if(settingSource || restorePosition<0 || !videoReady() || !player->isSeekable() || player->duration()<=0)return;
    const qint64 position=qBound(qint64(0),restorePosition,player->duration());restorePosition=-1;seek(position);
}
