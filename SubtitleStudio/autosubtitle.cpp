#include "autosubtitle.h"

#include "videoexporter.h"

#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QThread>
#include <QUrl>
#include <QVBoxLayout>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

// 優先使用上次選擇的位置，否則尋找程式旁的 whisper 資料夾。
QString savedOrBundled(const QString &key, const QString &fileName)
{
    const QString saved = QSettings().value(key).toString();
    if (QFileInfo(saved).isFile()) {
        return saved;
    }
    const QString bundled = QCoreApplication::applicationDirPath() + QStringLiteral("/whisper/") + fileName;
    return QFileInfo(bundled).isFile() ? bundled : QString();
}

// Windows 內建的簡轉繁（逐字對應，少數一對多的字仍可能需要手動修正）。
QString toTraditional(const QString &text)
{
#ifdef Q_OS_WIN
    const auto *source = reinterpret_cast<const wchar_t *>(text.utf16());
    const int length = int(text.size());
    const int needed = LCMapStringEx(L"zh-CN", LCMAP_TRADITIONAL_CHINESE, source, length,
                                     nullptr, 0, nullptr, nullptr, 0);
    if (needed > 0) {
        std::wstring buffer(size_t(needed), L'\0');
        if (LCMapStringEx(L"zh-CN", LCMAP_TRADITIONAL_CHINESE, source, length,
                          buffer.data(), needed, nullptr, nullptr, 0) > 0)
            return QString::fromStdWString(buffer);
    }
#endif
    return text;
}

} // namespace

AutoSubtitleDialog::AutoSubtitleDialog(const QString &videoPath, QWidget *parent)
    : QDialog(parent), video(videoPath)
{
    setObjectName(QStringLiteral("autoSubtitleDialog"));
    setWindowTitle(tr("自動產生字幕（語音辨識）"));
    setMinimumWidth(560);

    auto *layout = new QVBoxLayout(this);
    settingsBox = new QWidget(this);
    auto *form = new QFormLayout(settingsBox);
    form->setContentsMargins(0, 0, 0, 0);

    const auto fileRow = [this, form](const QString &label, const QString &name, const QString &value,
                                      const QString &title) {
        auto *row = new QHBoxLayout;
        auto *edit = new QLineEdit(QDir::toNativeSeparators(value));
        edit->setObjectName(name);
        auto *browse = new QPushButton(tr("瀏覽…"));
        browse->setAutoDefault(false);
        connect(browse, &QPushButton::clicked, this, [this, edit, title] {
            const QString path = QFileDialog::getOpenFileName(this, title, edit->text());
            if (!path.isEmpty()) {
                edit->setText(QDir::toNativeSeparators(path));
            }
        });
        row->addWidget(edit);
        row->addWidget(browse);
        form->addRow(label, row);
        return edit;
    };

#ifdef Q_OS_WIN
    const QString programName = QStringLiteral("whisper-cli.exe");
#else
    const QString programName = QStringLiteral("whisper-cli");
#endif
    QString program = savedOrBundled(QStringLiteral("whisper/executable"), programName);
    if (program.isEmpty()) {
        program = QStandardPaths::findExecutable(QStringLiteral("whisper-cli"));
    }

    programEdit = fileRow(tr("whisper-cli 程式"), QStringLiteral("whisperProgram"), program,
                          tr("選擇 whisper-cli 執行檔"));
    modelEdit = fileRow(tr("small 模型檔"), QStringLiteral("whisperModel"),
                        savedOrBundled(QStringLiteral("whisper/model"), QStringLiteral("ggml-small.bin")),
                        tr("選擇 ggml-small.bin"));

    language = new QComboBox;
    language->setObjectName(QStringLiteral("whisperLanguage"));
    language->addItem(tr("中文（繁體）"), QStringLiteral("zh"));
    language->addItem(tr("英文"), QStringLiteral("en"));
    language->addItem(tr("日文"), QStringLiteral("ja"));
    language->addItem(tr("自動偵測"), QStringLiteral("auto"));
    form->addRow(tr("影片語言"), language);

    auto *download = new QPushButton(tr("開啟模型下載頁面"));
    download->setAutoDefault(false);
    connect(download, &QPushButton::clicked, this, [] {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://huggingface.co/ggerganov/whisper.cpp/tree/main")));
    });
    form->addRow(QString(), download);
    layout->addWidget(settingsBox);

    status = new QLabel(tr("辨識完成後會建立新的字幕軌道。"));
    status->setObjectName(QStringLiteral("whisperStatus"));
    status->setWordWrap(true);
    status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(status);

    progress = new QProgressBar;
    progress->setRange(0, 100);
    progress->setValue(0);
    layout->addWidget(progress);

    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    startButton = new QPushButton(tr("開始辨識"));
    startButton->setObjectName(QStringLiteral("whisperStart"));
    startButton->setDefault(true);
    auto *cancel = new QPushButton(tr("取消"));
    cancel->setAutoDefault(false);
    buttons->addWidget(startButton);
    buttons->addWidget(cancel);
    layout->addLayout(buttons);
    connect(startButton, &QPushButton::clicked, this, &AutoSubtitleDialog::start);
    connect(cancel, &QPushButton::clicked, this, &AutoSubtitleDialog::reject);

    process.setProcessChannelMode(QProcess::MergedChannels);
    connect(&process, &QProcess::readyReadStandardOutput, this, &AutoSubtitleDialog::readOutput);
    connect(&process, &QProcess::finished, this, &AutoSubtitleDialog::processFinished);
    connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            fail(tr("無法啟動程式：%1").arg(process.errorString()));
        }
    });
}

AutoSubtitleDialog::~AutoSubtitleDialog()
{
    stop();
}

void AutoSubtitleDialog::reject()
{
    stop();
    QDialog::reject();
}

void AutoSubtitleDialog::stop()
{
    stage = Stage::Idle;
    process.disconnect(this);
    if (process.state() != QProcess::NotRunning) {
        process.kill();
        process.waitForFinished(3000);
    }
}

void AutoSubtitleDialog::setRunning(bool running)
{
    settingsBox->setEnabled(!running);
    startButton->setEnabled(!running);
}

void AutoSubtitleDialog::fail(const QString &message)
{
    stage = Stage::Idle;
    setRunning(false);
    progress->setRange(0, 100);
    progress->setValue(0);
    status->setText(message);
}

void AutoSubtitleDialog::start()
{
    const QFileInfo program(programEdit->text().trimmed());
    const QFileInfo model(modelEdit->text().trimmed());
    if (!program.isFile() || !program.isExecutable()) {
        fail(tr("請選擇 whisper-cli 執行檔。"));
        return;
    }
    if (!model.isFile()) {
        fail(tr("請選擇 small 模型檔 ggml-small.bin。"));
        return;
    }

    const QString ffmpeg = VideoExporter::resolveExecutable(
        QSettings().value(QStringLiteral("export/ffmpeg")).toString());
    if (ffmpeg.isEmpty()) {
        fail(tr("找不到 FFmpeg，請先到「檔案 → 設定 FFmpeg／重新讀取影片資訊」指定位置。"));
        return;
    }

    temp = std::make_unique<QTemporaryDir>();
    if (!temp->isValid()) {
        fail(tr("無法建立暫存資料夾。"));
        return;
    }

    QSettings preferences;
    preferences.setValue(QStringLiteral("whisper/executable"), program.absoluteFilePath());
    preferences.setValue(QStringLiteral("whisper/model"), model.absoluteFilePath());

    log.clear();
    result.clear();
    stage = Stage::Audio;
    setRunning(true);
    progress->setRange(0, 0); // 抽取聲音階段不顯示百分比
    status->setText(tr("步驟 1/2：正在從影片抽出聲音…"));
    process.setWorkingDirectory(temp->path());
    // whisper.cpp 需要 16 kHz 單聲道 WAV；first_pts=0 讓聲音的時間起點與影片一致。
    process.start(ffmpeg, {"-nostdin", "-hide_banner", "-v", "error", "-y", "-i", video,
                           "-map", "0:a:0", "-vn", "-af", "aresample=async=1:first_pts=0",
                           "-ar", "16000", "-ac", "1", "-c:a", "pcm_s16le",
                           temp->filePath(QStringLiteral("audio.wav"))});
}

void AutoSubtitleDialog::startRecognition()
{
    const QFileInfo model(modelEdit->text().trimmed());
    const QString code = language->currentData().toString();
    stage = Stage::Recognize;
    log.clear();
    progress->setRange(0, 100);
    progress->setValue(0);
    status->setText(tr("步驟 2/2：正在辨識語音，影片越長需要越久…"));

    // Windows 版 whisper.cpp 讀模型時假設路徑是 UTF-8，含中文的完整路徑可能開啟失敗；
    // 因此切到模型所在資料夾，只傳檔名。
    process.setWorkingDirectory(model.absolutePath());
    QStringList args{"-m", model.fileName(),
                     "-f", QDir::toNativeSeparators(temp->filePath(QStringLiteral("audio.wav"))),
                     "-of", QDir::toNativeSeparators(temp->filePath(QStringLiteral("result"))),
                     "-l", code, "-oj", "-pp",
                     "-t", QString::number(qBound(1, QThread::idealThreadCount(), 8))};
#ifndef Q_OS_WIN
    // Windows 的命令列中文會變成亂碼，所以只在其他系統用提示詞引導繁體輸出。
    if (code == QLatin1String("zh")) {
        args << "--prompt" << QStringLiteral("以下是繁體中文的句子。");
    }
#endif
    process.start(QFileInfo(programEdit->text().trimmed()).absoluteFilePath(), args);
}

void AutoSubtitleDialog::readOutput()
{
    const QByteArray chunk = process.readAllStandardOutput();
    log = (log + chunk).right(4000); // 只保留最後一段供錯誤訊息使用
    if (stage != Stage::Recognize) {
        return;
    }
    static const QRegularExpression pattern(QStringLiteral("progress\\s*=\\s*(\\d+)%"));
    auto matches = pattern.globalMatch(QString::fromUtf8(log));
    while (matches.hasNext()) {
        progress->setValue(qMin(100, matches.next().captured(1).toInt()));
    }
}

void AutoSubtitleDialog::processFinished(int code, QProcess::ExitStatus exitStatus)
{
    readOutput();
    if (stage == Stage::Idle) {
        return;
    }
    if (code != 0 || exitStatus != QProcess::NormalExit) {
        const QString detail = QString::fromUtf8(log).trimmed().right(600);
        const QString message = stage == Stage::Audio ? tr("抽出聲音失敗（請確認影片有聲音）。")
                                                       : tr("語音辨識失敗。");
        fail(detail.isEmpty() ? message : message + u'\n' + detail);
        return;
    }
    if (stage == Stage::Audio) {
        startRecognition();
        return;
    }

    QFile file(temp->filePath(QStringLiteral("result.json")));
    if (!file.open(QIODevice::ReadOnly)) {
        fail(tr("找不到辨識結果檔案。"));
        return;
    }
    result = parseResult(file.readAll());
    if (result.isEmpty()) {
        fail(tr("沒有辨識到任何語音。"));
        return;
    }
    if (language->currentData().toString() == QLatin1String("zh")) {
        for (SubtitleItem &cue : result) {
            cue.text = toTraditional(cue.text);
        }
    }
    stage = Stage::Idle;
    accept();
}

QVector<SubtitleItem> AutoSubtitleDialog::parseResult(const QByteArray &json)
{
    QVector<SubtitleItem> items;
    const auto segments = QJsonDocument::fromJson(json).object().value(QStringLiteral("transcription")).toArray();
    for (const auto &value : segments) {
        const auto segment = value.toObject();
        const auto offsets = segment.value(QStringLiteral("offsets")).toObject();
        SubtitleItem item;
        item.startMs = offsets.value(QStringLiteral("from")).toInteger(-1);
        item.endMs = offsets.value(QStringLiteral("to")).toInteger(-1);
        item.text = segment.value(QStringLiteral("text")).toString().simplified();
        if (item.text.isEmpty() || !SubtitleTimePolicy::valid(item.startMs, item.endMs)) {
            continue;
        }
        items.append(item);
    }
    return items;
}
