#pragma once

#include "subtitlemodel.h"
#include <QObject>
#include <memory>

class MainWindow;
class QAction;
class QMenu;
class QEvent;
class QToolBar;
struct RenderCaption;

// 管理視覺手勢及屬性編輯的草稿。接受修改後才交由主視窗更新模型與復原歷史。
class SubtitleEditor final : public QObject {
public:
    explicit SubtitleEditor(MainWindow &window, QMenu *subtitleMenu, QMenu *trackMenu);
    ~SubtitleEditor() override;
    void attachQuickBar(QToolBar *toolbar, QAction *beforeAction = nullptr);
    void cancelGesture();
    void selectionChanged();
    void updateActions();
    bool gestureActive() const;
    qint64 previewTime() const;
    RenderCaption caption(const SubtitleItem &cue, const SubtitleTrack &track) const;

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    struct State;
    std::unique_ptr<State> state;
};
