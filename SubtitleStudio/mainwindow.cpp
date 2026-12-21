#include <QMediaPlayer>
#include <QApplication>
#include <QPalette>
#include <QTimer>
#include <QLineEdit>
#include <QEvent>
#include <QFontMetrics>
#include <QPainter>
#include "mainwindow.h"
#include <ui_mainwindow.h>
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

    setupTimeline();
    auto *saveAs = new QAction(tr("另存新檔"), this);
    saveAs->setObjectName("actionSaveAs");
    saveAs->setShortcut(QKeySequence::SaveAs);
    ui->fileMenu->addAction(saveAs);
    auto *edit = new QAction(tr("修改多行字幕"), this);
    edit->setObjectName("actionEditCue");
    ui->subtitleMenu->addAction(edit);
    auto *toolbar = addToolBar(tr("字幕工具列"));
    toolbar->setObjectName("subtitleToolBar");
    toolbar->addActions({ui->actionNew, ui->actionImport, ui->actionAddCue,
                        edit, ui->actionRemoveCue, ui->actionSave, saveAs});
    ui->actionNew->setShortcut(QKeySequence::New);
    ui->actionImport->setShortcut(QKeySequence::Open);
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

MainWindow::~MainWindow() { delete ui; }

void MainWindow::updateState()
{
    setWindowTitle(tr("Subtitle Studio — %1[*]").arg(currentPath.isEmpty() ? tr("未命名.srt") : QFileInfo(currentPath).fileName()));
    setWindowModified(modified);
    ui->subtitleCount->setText(tr("%1 筆").arg(subtitles.size()));
    ui->statusBar->showMessage(tr("%1 | %2 段字幕 | UTF-8").arg(currentPath.isEmpty() ? tr("未命名") : currentPath).arg(subtitles.size()));
}

void MainWindow::refreshTable()
{
    // 阻擋程式填入表格所產生的訊號，避免誤判為使用者修改。
    QSignalBlocker blocker(ui->subtitleTable);
    ui->subtitleTable->setRowCount(subtitles.size());
    for (int row = 0; row < subtitles.size(); ++row) {
        auto &item = subtitles[row];
        item.number = row + 1;
        const QStringList values{QString::number(item.number), SubtitleItem::formatTime(item.startMs),
                                 SubtitleItem::formatTime(item.endMs), item.text};
        for (int col = 0; col < 4; ++col) {
            auto *cell = new QTableWidgetItem(values[col]);
            if (col == 0) cell->setFlags(cell->flags() & ~Qt::ItemIsEditable);
            ui->subtitleTable->setItem(row, col, cell);
        }
    }
    ui->subtitleTable->resizeRowsToContents();
    clickTimer->stop();
    activeRow = -1;
    lookup.rebuild(subtitles);
    if (timeline) { timeline->dataChanged(); syncSelection(); }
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
    if (column == 3) {
        candidate.text = value;
        for (const auto &line : value.split('\n')) if (line.trimmed().isEmpty()) valid = false;
        if (value.contains('\r')) valid = false;
    }
    if (!valid || candidate.endMs <= candidate.startMs) {
        QMessageBox::warning(this, tr("字幕格式錯誤"), tr("時間格式為 HH:mm:ss,zzz，結束須晚於開始；字幕不可包含空白分隔行。"));
    } else {
        // cellChanged also fires for presentation roles and repeated editor commits.
        // Only a real data change should mark an already saved document dirty.
        if (candidate.startMs != subtitles[row].startMs || candidate.endMs != subtitles[row].endMs
            || candidate.text != subtitles[row].text) {
            subtitles[row] = candidate;
            modified = true;
        }
    }
    // 只更新原儲存格，避免重建整張表格使編輯器、游標與焦點失效。
    QSignalBlocker blocker(ui->subtitleTable);
    const auto &saved = subtitles[row];
    if (column == 1) ui->subtitleTable->item(row, column)->setText(SubtitleItem::formatTime(saved.startMs));
    if (column == 2) ui->subtitleTable->item(row, column)->setText(SubtitleItem::formatTime(saved.endMs));
    if (column == 3) ui->subtitleTable->item(row, column)->setText(saved.text);
    clickTimer->stop();
    lookup.rebuild(subtitles);
    if (timeline) { timeline->dataChanged(); syncSelection(); }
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
    QString path = currentPath;
    if (saveAs || path.isEmpty()) {
        path = QFileDialog::getSaveFileName(this, tr("儲存字幕"), path, tr("SRT 字幕 (*.srt)"));
        if (path.isEmpty()) return false;
        if (!path.endsWith(".srt", Qt::CaseInsensitive)) {
            path += ".srt";
            // The native dialog only checked the name before the extension was added.
            if (QFileInfo::exists(path) && QMessageBox::question(this, tr("確認覆寫"),
                tr("%1 已存在，要覆寫嗎？").arg(path), QMessageBox::Yes | QMessageBox::Cancel,
                QMessageBox::Cancel) != QMessageBox::Yes) return false;
        }
    }
    QString error;
    if (!SrtFileHandler::save(path, subtitles, error)) {
        QMessageBox::warning(this, tr("儲存失敗"), error); return false;
    }
    currentPath = path; modified = false; updateState(); return true;
}

void MainWindow::newFile()
{
    if (!confirmChanges()) return;
    pendingStart = -1; timingStatus->setText(tr("F1 記錄開始 / F2 建立字幕"));
    subtitles.clear(); currentPath.clear(); modified = false; refreshTable();
}

void MainWindow::importFile()
{
    if (!confirmChanges()) return;
    const QString path = QFileDialog::getOpenFileName(this, tr("匯入字幕"), {}, tr("SRT 字幕 (*.srt)"));
    if (path.isEmpty()) return;
    QVector<SubtitleItem> loaded;
    QString error;
    if (!SrtFileHandler::load(path, loaded, error)) {
        QMessageBox::warning(this, tr("匯入失敗"), error); return;
    }
    pendingStart = -1; timingStatus->setText(tr("F1 記錄開始 / F2 建立字幕"));
    subtitles = loaded; currentPath = path; modified = false; refreshTable();
}

void MainWindow::addSubtitle()
{
    if (!videoReady()) return;
    SubtitleItem item;
    item.startMs = subtitles.isEmpty() ? 0 : subtitles.last().endMs;
    item.endMs = item.startMs + 2000;
    item.text = tr("新字幕");
    subtitles.append(item); modified = true; refreshTable();
    ui->subtitleTable->setCurrentCell(subtitles.size() - 1, 3);
}

void MainWindow::removeSubtitle()
{
    auto rows = ui->subtitleTable->selectionModel()->selectedRows();
    if (rows.isEmpty()) return;
    // 由後往前刪除，避免前面的刪除使後面的索引位移。
    std::sort(rows.begin(), rows.end(), [](const QModelIndex &a, const QModelIndex &b) { return a.row() > b.row(); });
    for (const auto &row : rows) subtitles.removeAt(row.row());
    modified = true; refreshTable();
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
        if (status == QMediaPlayer::LoadingMedia) ui->mediaState->setText(tr("載入中…"));
        else if (status == QMediaPlayer::InvalidMedia) ui->mediaState->setText(tr("無法播放：%1").arg(player->errorString()));
        else if (status == QMediaPlayer::EndOfMedia) ui->mediaState->setText(tr("播放結束"));
        else if (videoReady()) ui->mediaState->setText(tr("影片已載入"));
        else ui->mediaState->setText(tr("尚未開啟影片"));
        updatePlaybackUiState();
    });
    connect(player, &QMediaPlayer::positionChanged, this, &MainWindow::syncPosition);
    connect(player, &QMediaPlayer::durationChanged, this, [this](qint64 duration) {
        if (timeline) timeline->setDuration(duration);
        ui->positionSlider->setRange(0, int(qMin(duration, qint64(INT_MAX))));
        syncPosition(player->position());
    });
    connect(player, &QMediaPlayer::seekableChanged, this, [this] { updatePlaybackUiState(); });
    connect(player, &QMediaPlayer::mediaStatusChanged, this, [this] { updatePlaybackUiState(); });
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
    pendingStart = -1; timingStatus->setText(tr("F1 記錄開始 / F2 建立字幕"));
    clickTimer->stop(); player->stop();
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    player->setSource(QUrl::fromLocalFile(path));
#else
    player->setMedia(QUrl::fromLocalFile(path));
#endif
    syncPosition(0);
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
    const int row = lookup.find(position);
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
        for (int c = 0; c < 4; ++c) if (auto *cell = ui->subtitleTable->item(r, c)) cell->setBackground(brush);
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
    if (watched == this || watched->objectName() == "videoWidget") {
        if (type == QEvent::Hide) ui->currentSubtitle->hide();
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
    if (ui->currentSubtitle->text().isEmpty() || !isVisible() || isMinimized() || !video->isVisible()) {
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
    ui->currentSubtitle->show();
    if (isActiveWindow()) ui->currentSubtitle->raise();
}





void MainWindow::setupTimeline()
{
    ui->ruler->hide(); ui->track->hide();
    ui->timelineHeading->setText(tr("時間軸（點擊定位；藍框為字幕）"));
    timeline = new TimelineWidget(&subtitles, this);
    ui->timelinePanelLayout->addWidget(timeline);
    auto *zoom = new QComboBox(this);
    zoom->addItem(tr("放大：10 ms / px"), 10);
    zoom->addItem(tr("一般：50 ms / px"), 50);
    zoom->addItem(tr("縮小：200 ms / px"), 200);
    zoom->addItem(tr("總覽：1000 ms / px"), 1000);
    zoom->setCurrentIndex(1);
    ui->timelinePanelLayout->addWidget(zoom);
    connect(zoom, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
        [this, zoom] { timeline->setZoom(zoom->currentData().toInt()); });
    auto *follow = new QCheckBox(tr("Auto Follow"), this);
    follow->setObjectName("autoFollow"); follow->setChecked(true);
    ui->timelinePanelLayout->addWidget(follow);
    connect(follow, &QCheckBox::toggled, timeline, &TimelineWidget::setAutoFollow);
    connect(timeline, &TimelineWidget::autoFollowChanged, follow, &QCheckBox::setChecked);
    connect(timeline, &TimelineWidget::previewRequested, this, &MainWindow::syncPosition);
    connect(timeline, &TimelineWidget::seekRequested, this, &MainWindow::seek);
    connect(timeline, &TimelineWidget::subtitleClicked, this, [this](int row) {
        clickTimer->stop(); ui->subtitleTable->selectRow(row); ui->subtitleTable->setCurrentCell(row, 3);
    });
    connect(ui->subtitleTable, &QTableWidget::itemSelectionChanged, this, &MainWindow::syncSelection);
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
    if (!videoReady()) return;
    if (pendingStart < 0) { QMessageBox::warning(this, tr("快速打軸"), tr("請先按 F1 記錄開始時間。")); return; }
    const qint64 end = player->position();
    if (end <= pendingStart) { QMessageBox::warning(this, tr("快速打軸"), tr("結束時間必須晚於開始時間。")); return; }
    subtitles.append({int(subtitles.size()) + 1, pendingStart, end, tr("新字幕")});
    pendingStart = -1; modified = true; refreshTable();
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
        if (cue.startMs < 0 || cue.endMs <= cue.startMs || cue.endMs >= limit
            || delta < -cue.startMs || delta >= limit - cue.endMs) {
            error = tr("平移後時間無效：開始不得小於 0，時間不得超出 SRT 支援範圍。所有字幕均未修改。"); return false;
        }
    }
    if (delta == 0) return true;
    for (int row : rows) { subtitles[row].startMs += delta; subtitles[row].endMs += delta; }
    modified = true; refreshTable(); return true;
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
    if (!ready) pendingStart = -1;
}
