#pragma once

#include "subtitlemodel.h"

#include <QObject>
#include <memory>

class MainWindow;
class QAction;
class QEvent;
class QMenu;
class QToolBar;
struct RenderCaption;

// ============================================================================
// SubtitleEditor：影片畫面互動手勢、滑出快捷樣式列與樣式／定位對話框控制器
// ============================================================================

// 管理所有視覺拖曳、縮放與屬性對話框的暫存草稿；使用者確認或放開有效手勢後才交由主視窗寫入歷史堆疊。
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
