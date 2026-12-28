#pragma once

#include "subtitlemodel.h"

#include <QDialog>
#include <QProcess>
#include <QTemporaryDir>
#include <memory>

class QComboBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;

// 自動字幕：FFmpeg 抽出聲音 → whisper.cpp（small 模型）辨識 → 讀回時間與文字。
// 兩個外部程式皆以 QProcess 非同步執行，辨識期間視窗不會卡住。
class AutoSubtitleDialog final : public QDialog
{
    Q_OBJECT

public:
    explicit AutoSubtitleDialog(const QString &videoPath, QWidget *parent = nullptr);
    ~AutoSubtitleDialog() override;

    // 對話框回傳 Accepted 後取用；只包含時間與文字，編號與軌道由呼叫端指定。
    const QVector<SubtitleItem> &cues() const { return result; }

    void reject() override;

private:
    friend struct PlayerChecks;

    enum class Stage { Idle, Audio, Recognize };

    void start();
    void startRecognition();
    void processFinished(int code, QProcess::ExitStatus status);
    void readOutput();
    void stop();
    void fail(const QString &message);
    void setRunning(bool running);
    static QVector<SubtitleItem> parseResult(const QByteArray &json);

    QString video;
    QLineEdit *programEdit = nullptr;
    QLineEdit *modelEdit = nullptr;
    QComboBox *language = nullptr;
    QProgressBar *progress = nullptr;
    QLabel *status = nullptr;
    QPushButton *startButton = nullptr;
    QWidget *settingsBox = nullptr;

    QProcess process;
    std::unique_ptr<QTemporaryDir> temp;
    QByteArray log;
    Stage stage = Stage::Idle;
    QVector<SubtitleItem> result;
};
