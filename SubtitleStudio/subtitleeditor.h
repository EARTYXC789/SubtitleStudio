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

// Coordinates the temporary state for visual and property editing. The
// MainWindow model and undo stack are only touched by accepted edits.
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
