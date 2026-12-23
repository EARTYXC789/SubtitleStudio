#include "subtitleeditor.h"
#include "mainwindow.h"
#include "videopreviewwidget.h"
#include "trackcolor.h"
#include "studiotheme.h"
#ifdef SUBTITLESTUDIO_QMAKE_BUILD
#include <generated-ui/ui_subtitlestyledialog.h>
#include <generated-ui/ui_subtitleplacementdialog.h>
#else
#include <ui_subtitlestyledialog.h>
#include <ui_subtitleplacementdialog.h>
#endif

#include <QAction>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFontComboBox>
#include <QFontDialog>
#include <QFontInfo>
#include <QFormLayout>
#include <QHash>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMediaPlayer>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QStyle>
#include <QToolBar>
#include <QToolButton>
#include <QVariantAnimation>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace {
using Handle = VideoPreviewWidget::Handle;
constexpr qreal precision = 0.00001;

struct PositionedCue {
    SubtitleItem cue;
    SubtitlePlacement initial;
    QRectF box;
    SubtitleStyle style;
};

struct Movement {
    QPointF minimum, maximum;
};

Movement movementBounds(const QRectF &bounds, const QSizeF &reference)
{
    return {QPointF(-bounds.left(), -bounds.top()),
            QPointF(reference.width() - bounds.right(), reference.height() - bounds.bottom())};
}

QPointF boundedDelta(const QPointF &delta, const Movement &bounds)
{
    return {qBound(bounds.minimum.x(), delta.x(), qMax(bounds.minimum.x(), bounds.maximum.x())),
            qBound(bounds.minimum.y(), delta.y(), qMax(bounds.minimum.y(), bounds.maximum.y()))};
}

SubtitlePlacement atBox(const SubtitlePlacement &initial, const QRectF &box, const QSizeF &reference)
{
    auto p = initial;
    const auto anchor = SubtitleRenderer::anchorPosition(box, p.anchor);
    p.manual = true;
    p.x = qBound(0.0, anchor.x() / reference.width(), 1.0);
    p.y = qBound(0.0, anchor.y() / reference.height(), 1.0);
    return p;
}

QRectF groupRect(const QVector<PositionedCue> &items)
{
    QRectF result;
    for (const auto &item : items) result = result.united(item.box);
    return result;
}

struct Snap {
    qreal position = -1;
    qreal correction = 0;
};

Snap closestSnap(const QVector<qreal> &targets, const QVector<qreal> &edges,
                qreal delta, qreal tolerance, qreal low, qreal high)
{
    Snap best;
    qreal distance = tolerance + precision;
    for (qreal target : targets) {
        for (qreal edge : edges) {
            const qreal next = target - edge;
            const qreal error = std::abs(next - delta);
            if (next < low || next > high || error > tolerance) continue;
            if (error + precision < distance || (std::abs(error - distance) <= precision
                && (best.position < 0 || target < best.position))) {
                distance = error;
                best = {target, next - delta};
            }
        }
    }
    return best;
}

bool sameAppearance(const SubtitleItem &a, const SubtitleItem &b)
{
    return a.placement == b.placement && a.styleOverride == b.styleOverride;
}

QString typeText(const SubtitleStyles::Property &field, const QVariant &value)
{
    if (field.type == SubtitleStyles::Type::Color) return value.value<QColor>().name(QColor::HexArgb).toUpper();
    return value.toString();
}

QVariant parsedValue(const SubtitleStyles::Property &field, const QString &text)
{
    using Type = SubtitleStyles::Type;
    if (field.type == Type::Color) {
        const QColor color(text);
        if (text.size() != 9 || !color.isValid()
            || color.name(QColor::HexArgb).compare(text, Qt::CaseInsensitive) != 0) return {};
        return QVariant::fromValue(color);
    }
    if (field.type == Type::Family) return text.trimmed();
    bool ok = false;
    const auto number = text.toDouble(&ok);
    if (!ok || !SubtitleStyles::valid(field, number)) return {};
    return field.type == Type::Decimal ? QVariant(number) : QVariant(int(number));
}

class ColorSwatch final : public QWidget {
public:
    explicit ColorSwatch(QWidget *parent = nullptr) : QWidget(parent) {
        setFixedSize(24, 20);
    }
    void setColor(const QColor &value) {
        if (color == value) return;
        color = value;
        update();
    }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        constexpr int sz = 5;
        for (int y = 0; y < height(); y += sz)
            for (int x = 0; x < width(); x += sz)
                p.fillRect(x, y, sz, sz, ((x / sz + y / sz) % 2 == 0) ? QColor("#4A4A4A") : QColor("#282828"));
        if (color.isValid()) p.fillRect(rect(), color);
        p.setPen(QColor("#666666"));
        p.drawRect(rect().adjusted(0, 0, -1, -1));
    }
private:
    QColor color;
};

int stylePropertyTabIndex(const QByteArray &key)
{
    if (key == "family" || key == "size" || key == "weight" || key == "italic"
        || key == "underline" || key == "strikeOut" || key == "letterSpacing") return 0;
    if (key == "textColor" || key == "outlineColor" || key == "outlineWidth") return 1;
    if (key == "backgroundColor" || key == "backgroundPadding" || key == "backgroundRadius") return 3;
    if (key == "shadowColor" || key == "shadowX" || key == "shadowY" || key == "shadowBlur") return 4;
    return 2;
}

class StyleSample final : public QWidget {
public:
    explicit StyleSample(QWidget *parent) : QWidget(parent) {
        setMinimumHeight(136);
        setAccessibleName(tr("字幕樣式預覽"));
    }
    void setCheckerboard(bool enabled) {
        if (checkerboard == enabled) return;
        checkerboard = enabled;
        update();
    }
    void setCaption(RenderCaption value) {
        if (caption == value) return;
        caption = std::move(value);
        layout = SubtitleRenderer::layout(16.0 / 9, SubtitleStyle{}, {caption});
        update();
    }
    QString status() const {
        QStringList warnings;
        if (layout.overflow) warnings.append(tr("示例字框超出範圍"));
        if (!layout.fontSubstitutions.isEmpty()) warnings.append(tr("字型替代：%1").arg(layout.fontSubstitutions.join(", ")));
        return warnings.join(QStringLiteral(" · "));
    }
protected:
    void paintEvent(QPaintEvent *) override {
        const auto frame = SubtitleRenderer::fit(rect(), 16.0 / 9);
        QPainter painter(this);
        painter.fillRect(rect(), QColor("#101010"));
        if (checkerboard) {
            painter.save();
            painter.setClipRect(frame);
            constexpr int sz = 10;
            for (int y = int(frame.top()); y < int(frame.bottom()) + sz; y += sz)
                for (int x = int(frame.left()); x < int(frame.right()) + sz; x += sz)
                    painter.fillRect(x, y, sz, sz, (((x - int(frame.left())) / sz + (y - int(frame.top())) / sz) % 2 == 0)
                                     ? QColor("#363636") : QColor("#222222"));
            painter.restore();
        } else {
            painter.fillRect(frame, Qt::black);
        }
        SubtitleRenderer::paint(painter, layout, frame);
        painter.setPen(QColor("#3E3E3E"));
        painter.drawRect(frame.adjusted(0, 0, -1, -1));
    }
private:
    bool checkerboard = true;
    RenderCaption caption;
    SubtitleLayout layout;
};

// Neutral black-gray painter palette icon with current text color swatch bar underneath.
QIcon paletteIcon(const QColor &current)
{
    QIcon icon;
    for (qreal dpr : {1.0, 1.5, 2.0}) {
        const int px = int(std::round(22 * dpr));
        QPixmap pixmap(px, px);
        pixmap.setDevicePixelRatio(dpr);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(22.0 / 64.0, 22.0 / 64.0);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#E2CEA6"));
        p.drawEllipse(QRectF(4, 2, 56, 46));
        p.setBrush(QColor("#1B1B1B"));
        p.drawEllipse(QRectF(38, 29, 13, 11));
        const std::pair<QPointF, const char *> dots[]{
            {{18, 30}, "#EF4444"}, {{19, 16}, "#F59E0B"}, {{33, 11}, "#22C55E"}, {{47, 17}, "#3B82F6"}};
        for (const auto &[center, color] : dots) {
            p.setBrush(QColor(color));
            p.drawEllipse(center, 6, 6);
        }
        if (current.isValid()) {
            p.setPen(QPen(QColor("#787878"), 2.5));
            p.setBrush(current);
            p.drawRoundedRect(QRectF(5, 51, 54, 11), 2, 2);
        }
        p.end();
        icon.addPixmap(pixmap);
    }
    return icon;
}

// Smoothly slides open horizontally from width 0 when subtitles are selected.
class SlidePanel final : public QWidget {
public:
    explicit SlidePanel(QWidget *parent = nullptr) : QWidget(parent), content(new QWidget(this)) {
        animation.setDuration(220);
        animation.setEasingCurve(QEasingCurve::OutCubic);
        QObject::connect(&animation, &QVariantAnimation::valueChanged, this,
                         [this](const QVariant &value) { setProgress(value.toReal()); });
    }
    QWidget *body() const { return content; }
    void finishSetup() {
        content->adjustSize();
        setFixedHeight(content->height());
        setProgress(0);
    }
    void setShown(bool value) {
        if (shown == value) return;
        shown = value;
        animation.stop();
        animation.setStartValue(progress);
        animation.setEndValue(value ? 1.0 : 0.0);
        animation.start();
    }
private:
    void setProgress(qreal value) {
        progress = value;
        const int full = content->width();
        const int width = qRound(full * progress);
        setFixedWidth(width);
        content->move(width - full, 0);
        content->setVisible(width > 0);
    }
    QWidget *content;
    QVariantAnimation animation;
    qreal progress = 0;
    bool shown = false;
};
}

struct SubtitleEditor::State {
    enum Scope { Project, Track, Cues };
    enum Arrangement { Left, CenterX, Right, Top, CenterY, Bottom, SpaceX, SpaceY };

    explicit State(MainWindow &window) : w(window), preview(*w.preview) {}
    MainWindow &w;
    VideoPreviewWidget &preview;
    QAction *projectStyle = nullptr;
    QAction *trackStyle = nullptr;
    QAction *cueStyle = nullptr;
    QAction *copyStyle = nullptr;
    QAction *pasteStyle = nullptr;
    QAction *useTrackStyle = nullptr;
    QAction *reset = nullptr;
    QAction *resetAppearance = nullptr;
    QAction *placement = nullptr;
    QAction *scaleFont = nullptr;
    QAction *snapping = nullptr;
    QAction *trackVisible = nullptr;
    QAction *trackLocked = nullptr;
    QAction *trackExport = nullptr;
    QMenu *arrange = nullptr;
    QVector<QAction *> arrangements;
    std::optional<SubtitleStyleOverride> styleClipboard;
    std::optional<SubtitleStyle> draftProject;
    std::optional<SubtitleTrack> draftTrack;
    QHash<quint64, SubtitleItem> draftCues;
    qint64 frozen = -1;
    struct Gesture {
        VideoPreviewWidget::Hit hit;
        QPointF press;
        QRectF area;
        QSizeF reference;
        QVector<quint64> selection;
        QVector<PositionedCue> seed;
        QVector<SubtitleItem> result;
        QVector<qreal> xTargets, yTargets;
        bool moved = false;
    };
    std::optional<Gesture> gesture;

    // Toolbar slide-out quick typography controls (shown only when cues are selected).
    SlidePanel *quickPanel = nullptr;
    QToolButton *quickColor = nullptr;
    QFontComboBox *quickFont = nullptr;
    QToolButton *quickSizeDown = nullptr;
    QToolButton *quickSizeUp = nullptr;
    QToolButton *quickBold = nullptr;
    QToolButton *quickItalic = nullptr;
    QToolButton *quickUnderline = nullptr;
    QToolButton *quickStrikeOut = nullptr;
    void buildQuickBar(QObject *context, QToolBar *toolbar, QAction *beforeAction);
    void syncQuickBar();
    void applyQuickStyle(const char *key, const QVariant &value, const QString &label);
    void stepQuickFontSize(int delta);
    void chooseQuickColor();
    SubtitleStyle effectiveStyle(const SubtitleItem &item) const {
        const auto *owner = track(item.trackId);
        return owner ? *SubtitleRenderer::resolve(item, *owner, w.projectStyle).resolvedStyle : w.projectStyle;
    }

    const SubtitleTrack *track(quint64 id) const {
        const int index = subtitleTrackIndex(w.tracks, id);
        return index < 0 ? nullptr : &w.tracks[index];
    }
    const SubtitleTrack *currentTrack() const { return track(w.trackSelector->currentData().toULongLong()); }
    const SubtitleItem *cue(quint64 id) const {
        const int row = w.cueRow(id);
        return row < 0 ? nullptr : &w.subtitles[row];
    }
    QVector<SubtitleItem> selected(bool requireEditable = true) const;
    bool canEditVisual() const {
        return w.videoReady() && preview.showsEditingGuides() && !preview.videoRect().isEmpty();
    }
    void message(const QString &text) { w.statusBar()->showMessage(text, 6000); }
    void redraw() {
        w.previewDirty = true;
        w.updatePreviews(w.player->position());
    }
    void pause();
    void clearDrafts();
    void commit(const QString &label, const QVector<SubtitleItem> &before, const QVector<SubtitleItem> &after);
    void editStyles(Scope scope);
    void editPlacement();
    void copy();
    void paste();
    void assignTrackDefault();
    void resetPlacement(bool clearStyle = false);
    void scaleSelection();
    void changeTrackFlag(int flag, bool value);
    void updateActions();
    void context(const QPoint &screen, quint64 id);
    const SubtitleLayout::Box *box(quint64 id) const;
    std::optional<QRectF> measure(const SubtitleItem &item, const QSizeF &reference) const;
    QVector<PositionedCue> positions(const QVector<SubtitleItem> &items);
    void startGesture(const QMouseEvent &event, VideoPreviewWidget::Hit hit);
    void updateGesture(const QMouseEvent &event);
    void finishGesture(bool accepted);
    void collectSnapTargets(Gesture &g);
    QVector<SubtitleItem> moveItems(const QVector<PositionedCue> &items, const QPointF &delta,
                                    const QSizeF &reference) const;
    QVector<SubtitleItem> resizeItems(const Gesture &g, const QPointF &delta);
    QVector<SubtitleItem> scaled(const QVector<SubtitleItem> &items, qreal ratio) const;
    void nudge(QPointF direction, qreal step);
    void align(Arrangement direction);
};

QVector<SubtitleItem> SubtitleEditor::State::selected(bool requireEditable) const
{
    QVector<SubtitleItem> result;
    for (const auto id : w.selectedCueIds()) {
        const auto *item = cue(id);
        if (!item || (requireEditable && !w.trackEditable(item->trackId))) return {};
        result.append(*item);
    }
    return result;
}

void SubtitleEditor::State::pause()
{
    const auto displayed = preview.presentedPosition();
    frozen = w.followsFrameTimestamp() && displayed >= 0 ? displayed : w.player->position();
    if (w.player->playbackState() == QMediaPlayer::PlayingState) w.player->pause();
}

void SubtitleEditor::State::clearDrafts()
{
    draftProject.reset();
    draftTrack.reset();
    draftCues.clear();
    frozen = -1;
}

void SubtitleEditor::State::commit(const QString &label, const QVector<SubtitleItem> &before,
                                   const QVector<SubtitleItem> &after)
{
    if (before.size() != after.size()) return;
    QVector<SubtitleItem> changedBefore, changedAfter;
    for (int i = 0; i < before.size(); ++i) {
        const auto *current = cue(before[i].id);
        if (!current || !w.trackEditable(current->trackId) || !sameAppearance(*current, before[i])) return;
        if (!sameAppearance(before[i], after[i])) {
            changedBefore.append(before[i]);
            auto value = *current;
            value.placement = after[i].placement;
            value.styleOverride = after[i].styleOverride;
            changedAfter.append(value);
            // Preserve any unrelated model fields from the current cue.
            changedBefore.last() = *current;
        }
    }
    if (!changedAfter.isEmpty()) w.changeCues(label, changedBefore, changedAfter);
}

void SubtitleEditor::State::editStyles(Scope scope)
{
    const auto *target = currentTrack();
    if (scope == Track && (!target || target->locked)) return;
    const auto before = scope == Cues ? selected() : QVector<SubtitleItem>();
    if (scope == Cues && before.isEmpty()) return;
    const auto trackBefore = target ? *target : SubtitleTrack{};
    const auto projectBefore = w.projectStyle;
    const auto projectValues = SubtitleStyles::all(projectBefore);
    QVector<SubtitleStyleOverride> original;
    QVector<SubtitleStyleOverride> effective;
    if (scope == Project) {
        original.append(projectValues);
        effective.append(projectValues);
    } else if (scope == Track) {
        original.append(trackBefore.styleOverride);
        effective.append(SubtitleStyles::all(SubtitleStyles::resolve(projectBefore, trackBefore.styleOverride)));
    } else {
        for (const auto &item : before) {
            original.append(item.styleOverride);
            const auto *owner = track(item.trackId);
            const auto base = SubtitleStyles::resolve(projectBefore, owner->styleOverride);
            effective.append(SubtitleStyles::all(SubtitleStyles::resolve(base, item.styleOverride)));
        }
    }
    pause();
    auto overrides = original;
    auto edited = before;
    auto newTrack = trackBefore;
    auto newProject = projectBefore;

    QDialog dialog(&w);
    Ui::SubtitleStyleDialog ui;
    ui.setupUi(&dialog);
    dialog.setObjectName("subtitleStyleDialog");
    dialog.setWindowTitle(scope == Project ? tr("專案字幕樣式") : scope == Track ? tr("軌道樣式") : tr("選取字幕樣式"));
    ui.scopeTitleLabel->setText(scope == Project ? tr("專案預設樣式（L1 專案層）")
        : scope == Track ? tr("軌道樣式覆寫（L2 軌道：%1）").arg(subtitleTrackLabel(trackBefore))
        : tr("選取字幕樣式覆寫（L3 字幕 · 已選 %1 筆）").arg(before.size()));
    ui.scopeDescriptionLabel->setText(scope == Project
        ? tr("更新專案預設值（字級與距離使用 1080p 參考像素）。未覆寫的軌道與字幕將即時連動。")
        : tr("繼承鏈：專案預設 → 軌道 → 字幕。「保留」維持原值，「覆寫」指定新值，「恢復繼承」清除覆寫。"));

    auto *sample = new StyleSample(ui.sampleHost);
    ui.sampleHostLayout->addWidget(sample);
    QObject::connect(ui.sampleBackdropToggle, &QToolButton::toggled, sample, &StyleSample::setCheckerboard);
    ui.styleInheritAll->setVisible(scope != Project);
    ui.buttonBox->button(QDialogButtonBox::Ok)->setText(tr("確定"));
    ui.buttonBox->button(QDialogButtonBox::Cancel)->setText(tr("取消"));
    QObject::connect(ui.buttonBox, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(ui.buttonBox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    QFormLayout *tabForms[5] = {
        ui.formTypography, ui.formColorOutline, ui.formLayoutSafe, ui.formBackground, ui.formShadow
    };
    const QString tabNames[5] = {
        tr("字體與文字"), tr("色彩與描邊"), tr("排版與安全區"), tr("背景底框"), tr("文字陰影")
    };

    struct Control {
        SubtitleStyles::Property property;
        int tabIndex;
        QLabel *dot;
        QComboBox *mode;
        QLineEdit *text;
        QComboBox *choices;
        QPushButton *extra;
        ColorSwatch *swatch;
        bool initiallyOverridden;
        bool initiallyMixed;
    };
    QVector<Control> fields;

    const auto setInvalidVisual = [](QWidget *widget, bool invalid) {
        if (!widget) return;
        if (widget->property("invalid").toBool() == invalid) return;
        widget->setProperty("invalid", invalid);
        widget->style()->unpolish(widget);
        widget->style()->polish(widget);
    };

    const auto refresh = [&] {
        auto values = original;
        QString invalid;
        int overrideCount = 0, mixedCount = 0, errorCount = 0;
        int tabOverrides[5] = {}, tabMixed[5] = {}, tabErrors[5] = {};
        for (const auto &control : fields) {
            const auto &p = control.property;
            const auto key = QLatin1String(p.key);
            const int mode = control.mode->currentIndex();
            if (control.choices) control.choices->setEnabled(mode == 1);
            if (control.text) control.text->setEnabled(mode == 1);
            if (control.extra) control.extra->setEnabled(mode == 1);
            bool fieldInvalid = false;
            if (mode == 0) {
                if (control.initiallyMixed) { ++mixedCount; ++tabMixed[control.tabIndex]; }
                else if (control.initiallyOverridden) { ++overrideCount; ++tabOverrides[control.tabIndex]; }
                setInvalidVisual(control.text, false);
                control.dot->setStyleSheet(control.initiallyMixed ? QStringLiteral("color:#C084FC;")
                    : control.initiallyOverridden ? QStringLiteral("color:#ECECEC;") : QStringLiteral("color:#5A5A5A;"));
                continue;
            }
            if (mode == 2) {
                for (auto &v : values) v.remove(key);
                setInvalidVisual(control.text, false);
                control.dot->setStyleSheet(QStringLiteral("color:#22C55E;"));
                continue;
            }
            const auto value = control.choices ? control.choices->currentData() : parsedValue(p, control.text->text());
            if (control.swatch) {
                control.swatch->setColor(value.isValid() ? value.value<QColor>() : QColor());
            }
            if (!value.isValid() || !SubtitleStyles::valid(p, value)) {
                fieldInvalid = true;
                ++errorCount;
                ++tabErrors[control.tabIndex];
                if (invalid.isEmpty())
                    invalid = tr("請檢查「%1」的值。").arg(QString::fromUtf8(p.label));
            } else {
                ++overrideCount;
                ++tabOverrides[control.tabIndex];
                for (auto &v : values) v.insert(key, value);
            }
            setInvalidVisual(control.text, fieldInvalid);
            control.dot->setStyleSheet(fieldInvalid ? QStringLiteral("color:#EF4444;") : QStringLiteral("color:#FFFFFF;"));
        }

        for (int t = 0; t < 5; ++t) {
            QString title = tabNames[t];
            if (tabErrors[t] > 0) title += QStringLiteral(" (!)");
            else if (tabMixed[t] > 0 || tabOverrides[t] > 0) title += QStringLiteral(" •");
            ui.styleTabs->setTabText(t, title);
        }
        ui.overrideCountBadge->setVisible(scope != Project && overrideCount > 0);
        ui.overrideCountBadge->setText(tr("覆寫 %1").arg(overrideCount));
        ui.overrideCountBadge->setStyleSheet(QStringLiteral("background:#3A3A3A;border:1px solid #888888;color:#FFFFFF;padding:1px 6px;font-size:11px;"));
        ui.mixedCountBadge->setVisible(mixedCount > 0);
        ui.mixedCountBadge->setText(tr("混合 %1").arg(mixedCount));
        ui.mixedCountBadge->setStyleSheet(QStringLiteral("background:#30223E;border:1px solid #C084FC;color:#E9D5FF;padding:1px 6px;font-size:11px;"));
        ui.errorCountBadge->setVisible(errorCount > 0);
        ui.errorCountBadge->setText(tr("錯誤 %1").arg(errorCount));
        ui.errorCountBadge->setStyleSheet(QStringLiteral("background:#3E1919;border:1px solid #EF4444;color:#FCA5A5;padding:1px 6px;font-size:11px;"));

        ui.buttonBox->button(QDialogButtonBox::Ok)->setEnabled(invalid.isEmpty());
        if (!invalid.isEmpty()) {
            ui.subtitleStyleStatus->setStyleSheet(QStringLiteral("background:#3E1919;border:1px solid #993333;color:#FCA5A5;padding:4px 8px;"));
            ui.subtitleStyleStatus->setText(invalid);
            ui.subtitleStyleStatus->setVisible(true);
            return;
        }
        overrides = std::move(values);
        SubtitleItem sampleCue;
        sampleCue.text = tr("字幕樣式\nSubtitle Style");
        SubtitleTrack sampleTrack;
        if (scope == Project) {
            newProject = SubtitleStyles::resolve(projectBefore, overrides.first());
            draftProject = newProject;
        } else if (scope == Track) {
            newTrack.styleOverride = overrides.first();
            draftTrack = newTrack;
            sampleTrack = newTrack;
        } else {
            for (int i = 0; i < edited.size(); ++i) {
                edited[i].styleOverride = overrides[i];
                draftCues.insert(edited[i].id, edited[i]);
            }
            sampleTrack = *track(edited.first().trackId);
            sampleCue.styleOverride = edited.first().styleOverride;
        }
        sample->setCaption(SubtitleRenderer::resolve(sampleCue, sampleTrack, newProject));
        const QString warn = sample->status();
        ui.subtitleStyleStatus->setText(warn);
        ui.subtitleStyleStatus->setVisible(!warn.isEmpty());
        ui.subtitleStyleStatus->setStyleSheet(warn.isEmpty() ? QString()
            : QStringLiteral("background:#362B12;border:1px solid #85681C;color:#FDE047;padding:4px 8px;"));
        redraw();
    };

    QObject liveUpdates;
    for (const auto &field : SubtitleStyles::properties()) {
        using Type = SubtitleStyles::Type;
        const auto key = QLatin1String(field.key);
        const int tabIdx = stylePropertyTabIndex(QByteArray(field.key));
        auto *form = tabForms[tabIdx];
        auto *row = new QWidget(form->parentWidget());
        auto *line = new QHBoxLayout(row);
        line->setContentsMargins(0, 0, 0, 0);
        line->setSpacing(6);
        auto *dot = new QLabel(QStringLiteral("●"), row);
        dot->setFixedWidth(12);
        line->addWidget(dot);
        auto *mode = new QComboBox(row);
        mode->setObjectName(QStringLiteral("styleMode_") + key);
        mode->setMinimumWidth(116);
        const auto first = effective.first().value(key);
        const bool mixed = [&] {
            for (int i = 1; i < effective.size(); ++i)
                if (effective[i].value(key) != first || original[i].contains(key) != original.first().contains(key)) return true;
            return false;
        }();
        const bool overridden = scope != Project && original.first().contains(key);
        mode->addItem(mixed ? tr("保留（混合）") : scope == Project ? tr("保留")
            : overridden ? tr("保留（覆寫）") : tr("保留（繼承）"));
        mode->addItem(scope == Project ? tr("修改") : tr("覆寫"));
        if (scope != Project) mode->addItem(tr("恢復繼承"));
        line->addWidget(mode);
        Control control{field, tabIdx, dot, mode, nullptr, nullptr, nullptr, nullptr, overridden, mixed};
        if (field.type == Type::Horizontal || field.type == Type::Vertical || field.type == Type::Boolean) {
            auto *choices = new QComboBox(row);
            if (field.type == Type::Horizontal) {
                choices->addItem(tr("靠左"), int(Qt::AlignLeft));
                choices->addItem(tr("置中"), int(Qt::AlignHCenter));
                choices->addItem(tr("靠右"), int(Qt::AlignRight));
            } else if (field.type == Type::Vertical) {
                choices->addItem(tr("靠上"), int(Qt::AlignTop));
                choices->addItem(tr("置中"), int(Qt::AlignVCenter));
                choices->addItem(tr("靠下"), int(Qt::AlignBottom));
            } else {
                choices->addItem(tr("關閉"), false);
                choices->addItem(tr("開啟"), true);
            }
            choices->setObjectName(QStringLiteral("styleValue_") + key);
            choices->setCurrentIndex(choices->findData(first));
            line->addWidget(choices, 1);
            control.choices = choices;
            QObject::connect(choices, &QComboBox::currentIndexChanged, &liveUpdates, refresh);
        } else {
            if (field.type == Type::Color) {
                auto *swatch = new ColorSwatch(row);
                swatch->setColor(first.value<QColor>());
                line->addWidget(swatch);
                control.swatch = swatch;
            }
            auto *input = new QLineEdit(typeText(field, first), row);
            input->setObjectName(QStringLiteral("styleValue_") + key);
            input->setMaxLength(field.type == Type::Family ? 128 : field.type == Type::Color ? 9 : 32);
            control.text = input;
            line->addWidget(input, 1);
            QObject::connect(input, &QLineEdit::textChanged, &liveUpdates, refresh);
            if (field.type == Type::Color) {
                auto *picker = new QPushButton(tr("選色…"), row);
                line->addWidget(picker);
                control.extra = picker;
                QObject::connect(picker, &QPushButton::clicked, &dialog, [input, &dialog] {
                    const auto color = QColorDialog::getColor(QColor(input->text()), &dialog, tr("顏色與透明度"), QColorDialog::ShowAlphaChannel);
                    if (color.isValid()) input->setText(color.name(QColor::HexArgb).toUpper());
                });
            } else if (field.type == Type::Family) {
                auto *fontBtn = new QPushButton(tr("選字型…"), row);
                line->addWidget(fontBtn);
                control.extra = fontBtn;
                QObject::connect(fontBtn, &QPushButton::clicked, &dialog, [input, &dialog] {
                    bool ok = false;
                    const QFont picked = QFontDialog::getFont(&ok, QFont(input->text()), &dialog, tr("選擇字幕字型"));
                    if (ok && !picked.family().trimmed().isEmpty()) input->setText(picked.family());
                });
            }
        }
        QString label = QString::fromUtf8(field.label);
        if (field.type == Type::Integer || field.type == Type::Decimal)
            label += QStringLiteral(" (%1–%2)").arg(field.minimum).arg(field.maximum);
        form->addRow(label, row);
        fields.append(control);
        QObject::connect(mode, &QComboBox::currentIndexChanged, &liveUpdates, refresh);
    }
    if (scope != Project) {
        QObject::connect(ui.styleInheritAll, &QPushButton::clicked, &liveUpdates, [&] {
            for (const auto &field : fields) {
                const QSignalBlocker block(field.mode);
                field.mode->setCurrentIndex(2);
            }
            refresh();
        });
    }
    refresh();
    const bool accepted = dialog.exec() == QDialog::Accepted;
    clearDrafts();
    if (accepted) {
        if (scope == Project) w.changeSubtitleStyle(newProject);
        else if (scope == Track && w.trackEditable(newTrack.id)) w.changeTrack(tr("調整軌道樣式"), newTrack);
        else if (scope == Cues) commit(tr("調整字幕樣式"), before, edited);
    }
    redraw();
}

void SubtitleEditor::State::copy()
{
    const auto items = selected(false);
    if (items.size() != 1) return;
    const auto &item = items.first();
    const auto *owner = track(item.trackId);
    if (!owner) return;
    styleClipboard = SubtitleStyles::all(SubtitleStyles::resolve(
        SubtitleStyles::resolve(w.projectStyle, owner->styleOverride), item.styleOverride));
    updateActions();
    message(tr("已複製解析後的字幕樣式。"));
}

void SubtitleEditor::State::paste()
{
    if (!styleClipboard) return;
    const auto before = selected();
    auto after = before;
    for (auto &item : after) item.styleOverride = *styleClipboard;
    commit(tr("貼上字幕樣式"), before, after);
}

void SubtitleEditor::State::assignTrackDefault()
{
    const auto items = selected();
    if (items.size() != 1) return;
    const auto &item = items.first();
    const auto *owner = track(item.trackId);
    if (!owner) return;
    auto updated = *owner;
    updated.styleOverride = SubtitleStyles::all(SubtitleStyles::resolve(
        SubtitleStyles::resolve(w.projectStyle, owner->styleOverride), item.styleOverride));
    w.changeTrack(tr("將字幕樣式設為所屬軌道預設"), updated);
}

void SubtitleEditor::State::resetPlacement(bool clearStyle)
{
    const auto before = selected();
    auto after = before;
    for (auto &item : after) {
        item.placement = {};
        if (clearStyle) item.styleOverride.clear();
    }
    commit(clearStyle ? tr("重設字幕樣式與定位") : tr("重設字幕定位"), before, after);
}

void SubtitleEditor::State::editPlacement()
{
    if (!canEditVisual()) return;
    const auto before = selected();
    if (before.size() != 1) return;
    auto edited = before.first();
    const auto reference = preview.captionLayout().reference;
    const auto *current = box(edited.id);
    auto initial = edited.placement;
    if (!initial.manual && current)
        initial = atBox(initial, current->rect, reference);
    else if (!initial.manual) {
        message(tr("請先將播放位置移至此自動字幕。"));
        return;
    }
    initial.manual = edited.placement.manual;
    pause();

    QDialog dialog(&w);
    Ui::SubtitlePlacementDialog ui;
    ui.setupUi(&dialog);
    dialog.setObjectName("subtitlePlacementDialog");
    ui.placementMode->setCurrentIndex(initial.manual ? 1 : 0);
    ui.placementAnchor->setCurrentIndex(initial.anchor);
    ui.placementX->setValue(initial.x);
    ui.placementY->setValue(initial.y);
    ui.placementWidth->setValue(initial.width);
    ui.placementHeight->setValue(initial.height);
    ui.placementWrap->setChecked(initial.wrap);

    QButtonGroup anchorGroup(&dialog);
    anchorGroup.setExclusive(true);
    QToolButton *anchorButtons[9] = {
        ui.anchorBtn_0, ui.anchorBtn_1, ui.anchorBtn_2,
        ui.anchorBtn_3, ui.anchorBtn_4, ui.anchorBtn_5,
        ui.anchorBtn_6, ui.anchorBtn_7, ui.anchorBtn_8
    };
    for (int i = 0; i < 9; ++i) anchorGroup.addButton(anchorButtons[i], i);
    if (auto *btn = anchorGroup.button(initial.anchor)) btn->setChecked(true);

    ui.buttonBox->button(QDialogButtonBox::Ok)->setText(tr("確定"));
    ui.buttonBox->button(QDialogButtonBox::Cancel)->setText(tr("取消"));
    QObject::connect(ui.buttonBox, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(ui.buttonBox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    const auto setSpinInvalid = [](QDoubleSpinBox *spin, bool invalid) {
        if (spin->property("invalid").toBool() == invalid) return;
        spin->setProperty("invalid", invalid);
        spin->style()->unpolish(spin);
        spin->style()->polish(spin);
    };

    const auto update = [&] {
        const bool manual = ui.placementMode->currentIndex() == 1;
        ui.placementAnchor->setEnabled(manual);
        for (int i = 0; i < 9; ++i) anchorButtons[i]->setEnabled(manual);
        ui.placementX->setEnabled(manual);
        ui.placementY->setEnabled(manual);
        const bool legal = ui.placementWidth->value() == 0 || ui.placementWidth->value() >= SubtitlePlacement::minimumWidth;
        setSpinInvalid(ui.placementWidth, !legal);
        ui.buttonBox->button(QDialogButtonBox::Ok)->setEnabled(legal);
        ui.placementStatus->setText(legal ? QString() : tr("固定寬度至少為影片寬度的 0.02。"));
        ui.placementStatus->setVisible(!legal);
        ui.placementStatus->setStyleSheet(legal ? QString()
            : QStringLiteral("background:#3E1919;border:1px solid #993333;color:#FCA5A5;padding:4px 8px;"));
        if (!legal) return;
        auto &p = edited.placement;
        p = {manual, manual ? ui.placementX->value() : SubtitlePlacement{}.x,
             manual ? ui.placementY->value() : SubtitlePlacement{}.y,
             manual ? static_cast<SubtitlePlacement::Anchor>(ui.placementAnchor->currentIndex()) : SubtitlePlacement::Bottom,
             ui.placementWidth->value(), ui.placementHeight->value(), ui.placementWrap->isChecked()};
        if (p.manual) {
            const auto fit = measure(edited, reference);
            if (fit) {
                const auto effective = atBox(p, *fit, reference);
                if (std::abs(effective.x - p.x) > precision || std::abs(effective.y - p.y) > precision) {
                    ui.placementStatus->setText(tr("字框會保持在影片內。儲存時採用可見位置。"));
                    ui.placementStatus->setStyleSheet(QStringLiteral("background:#362B12;border:1px solid #85681C;color:#FDE047;padding:4px 8px;"));
                    ui.placementStatus->setVisible(true);
                }
            } else {
                ui.placementStatus->setText(tr("內容超出文字範圍，請調整區域或樣式。"));
                ui.placementStatus->setStyleSheet(QStringLiteral("background:#3E1919;border:1px solid #993333;color:#FCA5A5;padding:4px 8px;"));
                ui.placementStatus->setVisible(true);
                ui.buttonBox->button(QDialogButtonBox::Ok)->setEnabled(false);
            }
        }
        draftCues.insert(edited.id, edited);
        redraw();
    };
    QObject liveUpdates;
    QObject::connect(&anchorGroup, &QButtonGroup::idClicked, &liveUpdates, [&](int id) {
        if (ui.placementAnchor->currentIndex() != id) ui.placementAnchor->setCurrentIndex(id);
    });
    QObject::connect(ui.placementAnchor, &QComboBox::currentIndexChanged, &liveUpdates, [&](int index) {
        if (auto *btn = anchorGroup.button(index)) {
            const QSignalBlocker block(&anchorGroup);
            btn->setChecked(true);
        }
        update();
    });
    QObject::connect(ui.resetAutoButton, &QPushButton::clicked, &liveUpdates, [&] {
        ui.placementMode->setCurrentIndex(0);
        ui.placementWidth->setValue(0);
        ui.placementHeight->setValue(0);
        ui.placementWrap->setChecked(true);
        update();
    });
    for (auto *spin : {ui.placementX, ui.placementY, ui.placementWidth, ui.placementHeight})
        QObject::connect(spin, &QDoubleSpinBox::valueChanged, &liveUpdates, update);
    QObject::connect(ui.placementMode, &QComboBox::currentIndexChanged, &liveUpdates, update);
    QObject::connect(ui.placementWrap, &QCheckBox::toggled, &liveUpdates, update);
    update();
    if (dialog.exec() == QDialog::Accepted) {
        const auto finalReference = preview.captionLayout().reference;
        clearDrafts();
        if (!canEditVisual()) {
            redraw();
            message(tr("影片畫面已變更，未儲存定位。"));
            return;
        }
        if (edited.placement.manual) {
            const auto fit = measure(edited, finalReference);
            if (!fit) {
                redraw();
                message(tr("目前影片畫面無法容納字框，未儲存定位。"));
                return;
            }
            edited.placement = atBox(edited.placement, *fit, finalReference);
        }
        commit(tr("調整字幕定位"), before, {edited});
    } else {
        clearDrafts();
    }
    redraw();
}

QVector<SubtitleItem> SubtitleEditor::State::scaled(const QVector<SubtitleItem> &items, qreal ratio) const
{
    QVector<int> sizes;
    qreal lower = 0, upper = std::numeric_limits<qreal>::max();
    for (const auto &item : items) {
        const auto *owner = track(item.trackId);
        if (!owner) return {};
        const auto style = SubtitleRenderer::resolve(item, *owner, w.projectStyle).resolvedStyle;
        sizes.append(style->size);
        lower = qMax(lower, 12.0 / style->size);
        upper = qMin(upper, 96.0 / style->size);
    }
    ratio = qBound(lower, ratio, upper);
    auto after = items;
    for (int i = 0; i < after.size(); ++i) {
        const int size = qRound(sizes[i] * ratio);
        if (size != sizes[i]) after[i].styleOverride.insert(QStringLiteral("size"), size);
    }
    return after;
}

void SubtitleEditor::State::scaleSelection()
{
    const auto before = selected();
    if (before.isEmpty()) return;
    pause();
    bool accepted = false;
    const auto percent = QInputDialog::getInt(&w, tr("等比例調整字級"),
        tr("百分比（共同限制在 12–96 字級）"), 100, 1, 800, 1, &accepted);
    clearDrafts();
    if (accepted) commit(tr("等比例調整字級"), before, scaled(before, percent / 100.0));
    redraw();
}

void SubtitleEditor::State::changeTrackFlag(int flag, bool value)
{
    const auto *owner = currentTrack();
    if (!owner) return;
    auto changed = *owner;
    if (flag == 0) changed.visible = value;
    else if (flag == 1) changed.locked = value;
    else changed.exportEnabled = value;
    w.changeTrack(tr("調整軌道狀態"), changed);
}

void SubtitleEditor::State::buildQuickBar(QObject *context, QToolBar *toolbar, QAction *beforeAction)
{
    if (!toolbar || quickPanel) return;
    quickPanel = new SlidePanel(toolbar);
    quickPanel->setObjectName("quickStylePanel");
    auto *body = quickPanel->body();
    auto *line = new QHBoxLayout(body);
    line->setContentsMargins(8, 1, 4, 1);
    line->setSpacing(4);

    auto *divider = new QFrame(body);
    divider->setFrameShape(QFrame::VLine);
    divider->setStyleSheet(QStringLiteral("color:#3A3A3A;"));
    divider->setFixedHeight(18);
    line->addWidget(divider);

    quickColor = new QToolButton(body);
    quickColor->setObjectName("quickColorButton");
    quickColor->setIconSize(QSize(20, 20));
    quickColor->setFixedSize(28, 26);
    quickColor->setToolTip(SubtitleEditor::tr("文字顏色與透明度"));
    quickColor->setAccessibleName(quickColor->toolTip());

    quickFont = new QFontComboBox(body);
    quickFont->setObjectName("quickFontBox");
    quickFont->setEditable(false);
    quickFont->setMaxVisibleItems(16);
    quickFont->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    quickFont->setMinimumContentsLength(10);
    quickFont->setFixedWidth(156);
    quickFont->setFixedHeight(26);
    quickFont->setToolTip(SubtitleEditor::tr("字幕字型"));
    quickFont->setAccessibleName(quickFont->toolTip());

    const QString symStyle = QStringLiteral(
        "QToolButton { color:#D4D4D4; background:#262626; border:1px solid #424242; border-radius:2px; padding:0px; }"
        "QToolButton:hover { background:#363636; border-color:#6A6A6A; color:#FFFFFF; }"
        "QToolButton:pressed { background:#1F1F1F; }"
        "QToolButton:checked { color:#FFFFFF; background:#4A4A4A; border-color:#D4D4D4; }"
        "QToolButton:disabled { color:#5A5A5A; background:#1A1A1A; border-color:#2A2A2A; }");

    auto makeSymbolBtn = [&](const char *objName, const QString &symbol, const QString &tip,
                             bool checkable, const QFont &font, int width = 26) {
        auto *btn = new QToolButton(body);
        btn->setObjectName(QLatin1String(objName));
        btn->setText(symbol);
        btn->setFont(font);
        btn->setCheckable(checkable);
        btn->setFixedSize(width, 26);
        btn->setStyleSheet(symStyle);
        btn->setToolTip(tip);
        btn->setAccessibleName(tip);
        return btn;
    };

    QFont sizeFont(QStringLiteral("Segoe UI"), 9);
    sizeFont.setBold(true);
    quickSizeDown = makeSymbolBtn("quickSizeDownButton", QStringLiteral("A-"), SubtitleEditor::tr("縮小字級 (-2)"), false, sizeFont, 28);
    quickSizeUp   = makeSymbolBtn("quickSizeUpButton",   QStringLiteral("A+"), SubtitleEditor::tr("放大字級 (+2)"), false, sizeFont, 28);

    QFont boldFont(QStringLiteral("Georgia"), 10);
    boldFont.setBold(true);
    quickBold = makeSymbolBtn("quickBoldButton", QStringLiteral("B"), SubtitleEditor::tr("粗體"), true, boldFont);

    QFont italicFont(QStringLiteral("Georgia"), 10);
    italicFont.setItalic(true);
    quickItalic = makeSymbolBtn("quickItalicButton", QStringLiteral("I"), SubtitleEditor::tr("斜體"), true, italicFont);

    QFont underlineFont(QStringLiteral("Georgia"), 10);
    underlineFont.setUnderline(true);
    quickUnderline = makeSymbolBtn("quickUnderlineButton", QStringLiteral("U"), SubtitleEditor::tr("底線"), true, underlineFont);

    QFont strikeFont(QStringLiteral("Georgia"), 10);
    strikeFont.setStrikeOut(true);
    quickStrikeOut = makeSymbolBtn("quickStrikeOutButton", QStringLiteral("S"), SubtitleEditor::tr("刪除線"), true, strikeFont);

    line->addWidget(quickColor);
    line->addWidget(quickFont);
    line->addWidget(quickSizeDown);
    line->addWidget(quickSizeUp);
    line->addWidget(quickBold);
    line->addWidget(quickItalic);
    line->addWidget(quickUnderline);
    line->addWidget(quickStrikeOut);

    quickPanel->finishSetup();
    if (beforeAction) toolbar->insertWidget(beforeAction, quickPanel);
    else toolbar->addWidget(quickPanel);

    QObject::connect(quickColor, &QToolButton::clicked, context, [this] { chooseQuickColor(); });
    QObject::connect(quickFont, &QComboBox::activated, context, [this] {
        applyQuickStyle("family", quickFont->currentFont().family(), SubtitleEditor::tr("變更字型"));
    });
    QObject::connect(quickSizeDown, &QToolButton::clicked, context, [this] { stepQuickFontSize(-2); });
    QObject::connect(quickSizeUp, &QToolButton::clicked, context, [this] { stepQuickFontSize(2); });
    QObject::connect(quickBold, &QToolButton::clicked, context, [this](bool checked) {
        applyQuickStyle("weight", int(checked ? QFont::Bold : QFont::Normal),
                        checked ? SubtitleEditor::tr("設為粗體") : SubtitleEditor::tr("取消粗體"));
    });
    QObject::connect(quickItalic, &QToolButton::clicked, context, [this](bool checked) {
        applyQuickStyle("italic", checked,
                        checked ? SubtitleEditor::tr("設為斜體") : SubtitleEditor::tr("取消斜體"));
    });
    QObject::connect(quickUnderline, &QToolButton::clicked, context, [this](bool checked) {
        applyQuickStyle("underline", checked,
                        checked ? SubtitleEditor::tr("加上底線") : SubtitleEditor::tr("移除底線"));
    });
    QObject::connect(quickStrikeOut, &QToolButton::clicked, context, [this](bool checked) {
        applyQuickStyle("strikeOut", checked,
                        checked ? SubtitleEditor::tr("加上刪除線") : SubtitleEditor::tr("移除刪除線"));
    });
    syncQuickBar();
}

void SubtitleEditor::State::syncQuickBar()
{
    if (!quickPanel) return;
    const auto items = selected(false);
    const bool show = !items.isEmpty()
        && std::all_of(items.cbegin(), items.cend(), [this](const SubtitleItem &item) { return track(item.trackId) != nullptr; });
    quickPanel->setShown(show);
    quickPanel->body()->setEnabled(show && !selected().isEmpty());
    if (!show) return;

    const auto first = effectiveStyle(items.first());
    bool sameColor = true, sameFamily = true;
    bool allBold = true, allItalic = true, allUnderline = true, allStrikeOut = true;
    bool canShrink = false, canGrow = false;
    for (const auto &item : items) {
        const auto style = effectiveStyle(item);
        sameColor &= style.textColor == first.textColor;
        sameFamily &= style.family == first.family;
        allBold &= style.weight >= QFont::Bold;
        allItalic &= style.italic;
        allUnderline &= style.underline;
        allStrikeOut &= style.strikeOut;
        canShrink |= style.size > 12;
        canGrow |= style.size < 96;
    }
    quickColor->setIcon(paletteIcon(sameColor ? first.textColor : QColor()));
    quickBold->setChecked(allBold);
    quickItalic->setChecked(allItalic);
    quickUnderline->setChecked(allUnderline);
    quickStrikeOut->setChecked(allStrikeOut);
    quickSizeDown->setEnabled(canShrink);
    quickSizeUp->setEnabled(canGrow);

    const QSignalBlocker block(quickFont);
    int index = -1;
    if (sameFamily) {
        index = quickFont->findText(first.family);
        if (index < 0) index = quickFont->findText(QFontInfo(QFont(first.family)).family());
    }
    quickFont->setPlaceholderText(sameFamily ? first.family : SubtitleEditor::tr("多種字型"));
    quickFont->setCurrentIndex(index);
}

void SubtitleEditor::State::applyQuickStyle(const char *key, const QVariant &value, const QString &label)
{
    const auto before = selected();
    if (before.isEmpty()) return;
    auto after = before;
    const auto name = QLatin1String(key);
    for (auto &item : after) {
        const auto current = effectiveStyle(item);
        for (const auto &property : SubtitleStyles::properties())
            if (name == QLatin1String(property.key) && property.read(current) != value)
                item.styleOverride.insert(name, value);
    }
    commit(label, before, after);
    redraw();
    syncQuickBar();
}

void SubtitleEditor::State::stepQuickFontSize(int delta)
{
    const auto before = selected();
    if (before.isEmpty()) return;
    auto after = before;
    for (auto &item : after) {
        const auto current = effectiveStyle(item);
        const int next = qBound(12, current.size + delta, 96);
        if (next != current.size) item.styleOverride.insert(QStringLiteral("size"), next);
    }
    commit(delta > 0 ? SubtitleEditor::tr("放大字級") : SubtitleEditor::tr("縮小字級"), before, after);
    redraw();
    syncQuickBar();
}

void SubtitleEditor::State::chooseQuickColor()
{
    const auto items = selected();
    if (items.isEmpty()) return;
    const auto initial = effectiveStyle(items.first()).textColor;
    pause();
    const auto color = QColorDialog::getColor(initial, &w, SubtitleEditor::tr("文字顏色與透明度"),
                                              QColorDialog::ShowAlphaChannel);
    clearDrafts();
    if (color.isValid())
        applyQuickStyle("textColor", QVariant::fromValue(color), SubtitleEditor::tr("變更文字顏色"));
    redraw();
}

void SubtitleEditor::State::updateActions()
{
    syncQuickBar();
    const auto *owner = currentTrack();
    const auto ids = w.selectedCueIds();
    const bool editable = !ids.isEmpty() && std::all_of(ids.cbegin(), ids.cend(), [this](quint64 id) {
        const auto *item = cue(id);
        return item && w.trackEditable(item->trackId);
    });
    trackStyle->setEnabled(owner && !owner->locked);
    cueStyle->setEnabled(editable);
    copyStyle->setEnabled(ids.size() == 1);
    pasteStyle->setEnabled(editable && styleClipboard.has_value());
    useTrackStyle->setEnabled(editable && ids.size() == 1);
    reset->setEnabled(editable);
    resetAppearance->setEnabled(editable);
    placement->setEnabled(editable && ids.size() == 1 && canEditVisual());
    scaleFont->setEnabled(editable);
    arrange->setEnabled(editable && ids.size() >= 2 && canEditVisual());
    for (int i = 0; i < arrangements.size(); ++i)
        arrangements[i]->setEnabled(editable && ids.size() >= (i >= SpaceX ? 3 : 2) && canEditVisual());
    for (auto *action : {trackVisible, trackLocked, trackExport}) action->setEnabled(owner != nullptr);
    if (owner) {
        for (auto *action : {trackVisible, trackLocked, trackExport}) {
            const QSignalBlocker block(action);
            action->setChecked(action == trackVisible ? owner->visible : action == trackLocked ? owner->locked : owner->exportEnabled);
        }
    }
}

void SubtitleEditor::State::context(const QPoint &screen, quint64 id)
{
    if (!id) return;
    w.selectCueId(id, false, true);
    QMenu menu(&preview);
    menu.addAction(w.findChild<QAction *>("actionEditCue"));
    menu.addAction(cueStyle);
    menu.addAction(placement);
    menu.addAction(reset);
    menu.addAction(resetAppearance);
    menu.addSeparator();
    menu.addAction(copyStyle);
    menu.addAction(pasteStyle);
    menu.addAction(w.findChild<QAction *>("actionRemoveCue"));
    menu.exec(screen);
}

const SubtitleLayout::Box *SubtitleEditor::State::box(quint64 id) const
{
    for (const auto &candidate : preview.captionLayout().boxes)
        if (candidate.caption.id == id) return &candidate;
    return nullptr;
}

std::optional<QRectF> SubtitleEditor::State::measure(const SubtitleItem &item, const QSizeF &reference) const
{
    const auto *owner = track(item.trackId);
    if (!owner || reference.isEmpty()) return std::nullopt;
    const auto isolated = SubtitleRenderer::layout(reference.width() / reference.height(), w.projectStyle,
        {SubtitleRenderer::resolve(item, *owner, w.projectStyle)});
    if (isolated.overflow || isolated.boxes.isEmpty()) return std::nullopt;
    return isolated.boxes.first().rect;
}

QVector<PositionedCue> SubtitleEditor::State::positions(const QVector<SubtitleItem> &items)
{
    QVector<PositionedCue> result;
    if (!canEditVisual()) return result;
    const auto reference = preview.captionLayout().reference;
    for (const auto &item : items) {
        const auto *owner = track(item.trackId);
        if (!owner || owner->locked) return {};
        const auto *visible = box(item.id);
        std::optional<QRectF> rect;
        if (visible) rect = visible->rect;
        else if (item.placement.manual) rect = measure(item, reference);
        if (!rect) {
            message(tr("選取項目含目前無法量測的字幕。請顯示所選自動字幕或先調整溢出文字。"));
            return {};
        }
        auto initial = atBox(item.placement, *rect, reference);
        if (!item.placement.manual && initial.width > 0) {
            const auto style = SubtitleRenderer::resolve(item, *owner, w.projectStyle).resolvedStyle;
            initial.width = qMin(initial.width, 1 - 2 * style->safeHorizontal);
        }
        result.append({item, initial, *rect, *SubtitleRenderer::resolve(item, *owner, w.projectStyle).resolvedStyle});
    }
    return result;
}

void SubtitleEditor::State::collectSnapTargets(Gesture &g)
{
    const auto primary = std::find_if(g.seed.cbegin(), g.seed.cend(), [&g](const PositionedCue &p) { return p.cue.id == g.hit.id; });
    if (primary == g.seed.cend()) return;
    const auto width = g.reference.width(), height = g.reference.height();
    const auto safeX = width * primary->style.safeHorizontal, safeY = height * primary->style.safeVertical;
    g.xTargets = {0, safeX, width / 2, width - safeX, width};
    g.yTargets = {0, safeY, height / 2, height - safeY, height};
    const auto resizesWidth = g.hit.handle == Handle::LeftEdge || g.hit.handle == Handle::RightEdge;
    QVector<RenderCaption> others;
    for (const auto &caption : preview.captions()) {
        if (resizesWidth ? caption.id != g.hit.id : !g.selection.contains(caption.id)) others.append(caption);
    }
    const auto targets = SubtitleRenderer::layout(g.reference.width() / g.reference.height(), w.projectStyle,
                                                   others, &preview.captionLayout());
    for (const auto &other : targets.boxes) {
        g.xTargets += {other.rect.left(), other.rect.center().x(), other.rect.right()};
        g.yTargets += {other.rect.top(), other.rect.center().y(), other.rect.bottom()};
    }
}

void SubtitleEditor::State::startGesture(const QMouseEvent &event, VideoPreviewWidget::Hit hit)
{
    const auto items = selected();
    if (items.isEmpty()) {
        message(tr("選取項目包含鎖定軌道。請調整選取範圍或解除鎖定。"));
        return;
    }
    auto seed = positions(items);
    if (seed.isEmpty()) return;
    gesture = Gesture{hit, event.position(), preview.videoRect(), preview.captionLayout().reference,
                      w.selectedCueIds(), std::move(seed), {}, {}, {}, false};
    collectSnapTargets(*gesture);
    pause();
}

QVector<SubtitleItem> SubtitleEditor::State::moveItems(const QVector<PositionedCue> &items,
                                                      const QPointF &delta, const QSizeF &reference) const
{
    QVector<SubtitleItem> result;
    for (const auto &item : items) {
        auto changed = item.cue;
        changed.placement = atBox(item.initial, item.box.translated(delta), reference);
        result.append(changed);
    }
    return result;
}

QVector<SubtitleItem> SubtitleEditor::State::resizeItems(const Gesture &g, const QPointF &delta)
{
    const auto primary = std::find_if(g.seed.cbegin(), g.seed.cend(), [&g](const PositionedCue &p) { return p.cue.id == g.hit.id; });
    if (primary == g.seed.cend()) return {};
    QVector<SubtitleItem> values;
    for (const auto &item : g.seed) values.append(item.cue);
    const auto index = qsizetype(primary - g.seed.cbegin());
    const auto handle = g.hit.handle;
    if (handle == Handle::LeftEdge || handle == Handle::RightEdge) {
        const bool left = handle == Handle::LeftEdge;
        const qreal fixed = left ? primary->box.right() : primary->box.left();
        const qreal maxWidth = left ? fixed : g.reference.width() - fixed;
        const qreal minWidth = g.reference.width() * SubtitlePlacement::minimumWidth;
        if (maxWidth < minWidth) return {};
        const auto width = qBound(minWidth, primary->box.width() + (left ? -delta.x() : delta.x()), maxWidth);
        if (std::abs(width - primary->box.width()) <= precision) return values;
        auto target = primary->box;
        if (left) target.setLeft(fixed - width);
        else target.setRight(fixed + width);
        auto &item = values[index];
        auto initial = primary->initial;
        initial.width = width / g.reference.width();
        item.placement = atBox(initial, target, g.reference);
        const auto measured = measure(item, g.reference);
        if (!measured) return {};
        target.setHeight(measured->height());
        target.moveCenter(QPointF(target.center().x(), primary->box.center().y()));
        target.moveTop(qBound(0.0, target.top(), qMax(0.0, g.reference.height() - target.height())));
        item.placement = atBox(initial, target, g.reference);
        return values;
    }
    const bool left = handle == Handle::TopLeft || handle == Handle::BottomLeft;
    const bool top = handle == Handle::TopLeft || handle == Handle::TopRight;
    const QPointF diagonal((left ? -1 : 1) * primary->box.width(), (top ? -1 : 1) * primary->box.height());
    const auto lengthSquared = QPointF::dotProduct(diagonal, diagonal);
    if (lengthSquared <= precision) return {};
    values = scaled(values, 1 + QPointF::dotProduct(delta, diagonal) / lengthSquared);
    for (int i = 0; i < g.seed.size(); ++i) {
        const auto &seed = g.seed[i];
        if (values[i].styleOverride == seed.cue.styleOverride) continue;
        auto &value = values[i];
        value.placement = seed.initial;
        const auto measured = measure(value, g.reference);
        if (!measured) return {};
        const auto fixed = i == index ? QPointF(left ? seed.box.right() : seed.box.left(),
            top ? seed.box.bottom() : seed.box.top()) : seed.box.center();
        auto target = *measured;
        if (i == index) target.moveTo(fixed - QPointF(left ? target.width() : 0, top ? target.height() : 0));
        else target.moveCenter(fixed);
        target.moveTo(qBound(0.0, target.left(), qMax(0.0, g.reference.width() - target.width())),
                      qBound(0.0, target.top(), qMax(0.0, g.reference.height() - target.height())));
        value.placement = atBox(seed.initial, target, g.reference);
    }
    return values;
}

void SubtitleEditor::State::updateGesture(const QMouseEvent &event)
{
    if (!gesture) return;
    auto &g = *gesture;
    if (preview.videoRect() != g.area || !canEditVisual()) {
        finishGesture(false);
        return;
    }
    const auto pointer = event.position() - g.press;
    if (!g.moved && pointer.manhattanLength() < QApplication::startDragDistance()) return;
    g.moved = true;
    preview.setDragActive(true);
    auto delta = SubtitleRenderer::toReference(event.position(), g.area, g.reference)
        - SubtitleRenderer::toReference(g.press, g.area, g.reference);
    QPointF guides(-1, -1);
    if (g.hit.handle == Handle::Body) {
        const auto group = groupRect(g.seed);
        const auto bounds = movementBounds(group, g.reference);
        delta = boundedDelta(delta, bounds);
        if (snapping->isChecked() && !event.modifiers().testFlag(Qt::AltModifier)) {
            const auto x = closestSnap(g.xTargets, {group.left(),group.center().x(),group.right()}, delta.x(),
                8 * g.reference.width() / g.area.width(), bounds.minimum.x(), bounds.maximum.x());
            const auto y = closestSnap(g.yTargets, {group.top(),group.center().y(),group.bottom()}, delta.y(),
                8 * g.reference.height() / g.area.height(), bounds.minimum.y(), bounds.maximum.y());
            guides = {x.position, y.position};
            delta += QPointF(x.correction, y.correction);
        }
        g.result = delta.manhattanLength() <= precision ? QVector<SubtitleItem>{} : moveItems(g.seed, delta, g.reference);
    } else {
        const auto original = delta;
        if ((g.hit.handle == Handle::LeftEdge || g.hit.handle == Handle::RightEdge)
            && snapping->isChecked() && !event.modifiers().testFlag(Qt::AltModifier)) {
            const auto primary = std::find_if(g.seed.cbegin(), g.seed.cend(),
                [&g](const PositionedCue &cue) { return cue.cue.id == g.hit.id; });
            if (primary != g.seed.cend()) {
                const bool left = g.hit.handle == Handle::LeftEdge;
                const auto edge = left ? primary->box.left() : primary->box.right();
                const qreal minWidth = g.reference.width() * SubtitlePlacement::minimumWidth;
                const auto low = left ? 0.0 : primary->box.left() + minWidth;
                const auto high = left ? primary->box.right() - minWidth : g.reference.width();
                const auto snap = closestSnap(g.xTargets, {edge}, delta.x(),
                    8 * g.reference.width() / g.area.width(), low - edge, high - edge);
                delta.rx() += snap.correction;
                guides.setX(snap.position);
            }
        }
        g.result = resizeItems(g, delta);
        if (g.result.isEmpty() && guides.x() >= 0) {
            g.result = resizeItems(g, original);
            guides.setX(-1);
        }
        if (g.result.isEmpty()) message(tr("字框無法容納文字，請調整寬度、字級或換行。"));
    }
    draftCues.clear();
    for (const auto &item : g.result) draftCues.insert(item.id, item);
    preview.setSnapGuides(guides);
    redraw();
}

void SubtitleEditor::State::finishGesture(bool accepted)
{
    if (!gesture) return;
    auto finished = std::exchange(gesture, std::nullopt);
    clearDrafts();
    preview.setDragActive(false);
    preview.setSnapGuides(QPointF(-1,-1));
    if (accepted && finished->moved && !finished->result.isEmpty()) {
        QVector<SubtitleItem> before;
        for (const auto &item : finished->seed) before.append(item.cue);
        const auto handle = finished->hit.handle;
        commit(handle == Handle::Body ? tr("移動字幕位置") : handle == Handle::LeftEdge || handle == Handle::RightEdge
            ? tr("調整字幕文字區域") : tr("拖曳調整字級"), before, finished->result);
    }
    redraw();
}

void SubtitleEditor::State::nudge(QPointF direction, qreal step)
{
    const auto items = selected();
    const auto seed = positions(items);
    if (seed.isEmpty()) return;
    const auto reference = preview.captionLayout().reference;
    const auto area = preview.videoRect();
    pause();
    const QPointF delta(direction.x() * step * reference.width() / area.width(),
                        direction.y() * step * reference.height() / area.height());
    const auto bounded = boundedDelta(delta, movementBounds(groupRect(seed), reference));
    clearDrafts();
    if (bounded.manhattanLength() > precision) commit(tr("微調字幕位置"), items, moveItems(seed, bounded, reference));
    redraw();
}

void SubtitleEditor::State::align(Arrangement direction)
{
    const auto items = selected();
    auto seed = positions(items);
    const bool distribute = direction == SpaceX || direction == SpaceY;
    if (seed.size() < (distribute ? 3 : 2)) return;
    const auto reference = preview.captionLayout().reference;
    const auto group = groupRect(seed);
    QHash<quint64, QRectF> targets;
    if (distribute) {
        const bool horizontal = direction == SpaceX;
        auto edge = [horizontal](const QRectF &r) { return horizontal ? r.left() : r.top(); };
        auto length = [horizontal](const QRectF &r) { return horizontal ? r.width() : r.height(); };
        std::sort(seed.begin(), seed.end(), [&edge](const PositionedCue &a, const PositionedCue &b) {
            return edge(a.box) == edge(b.box) ? a.cue.id < b.cue.id : edge(a.box) < edge(b.box);
        });
        qreal total = 0;
        for (const auto &value : seed) total += length(value.box);
        const auto gap = (length(group) - total) / (seed.size() - 1);
        if (gap < -precision) { message(tr("字幕範圍不足以分布成非重疊的等距間隔。")); return; }
        qreal position = edge(group);
        for (const auto &item : seed) {
            auto dst = item.box;
            if (horizontal) dst.moveLeft(position);
            else dst.moveTop(position);
            position += length(dst) + gap;
            targets.insert(item.cue.id, dst);
        }
    } else {
        for (const auto &item : seed) {
            auto dst = item.box;
            switch (direction) {
            case Left: dst.moveLeft(group.left()); break;
            case CenterX: dst.moveLeft(group.center().x() - dst.width() / 2); break;
            case Right: dst.moveRight(group.right()); break;
            case Top: dst.moveTop(group.top()); break;
            case CenterY: dst.moveTop(group.center().y() - dst.height() / 2); break;
            case Bottom: dst.moveBottom(group.bottom()); break;
            default: return;
            }
            targets.insert(item.cue.id, dst);
        }
    }
    const QRectF frame(QPointF(), reference);
    const auto within = frame.adjusted(-precision, -precision, precision, precision);
    QHash<quint64, SubtitlePlacement> placements;
    for (const auto &item : seed) {
        const auto dst = targets.value(item.cue.id);
        if (!within.contains(dst)) { message(tr("對齊結果超出影片範圍。")); return; }
        placements.insert(item.cue.id, atBox(item.initial, dst, reference));
    }
    pause();
    auto after = items;
    for (auto &item : after) item.placement = placements.value(item.id);
    clearDrafts();
    commit(distribute ? tr("等距分布字幕") : tr("對齊字幕"), items, after);
    redraw();
}

SubtitleEditor::SubtitleEditor(MainWindow &window, QMenu *subtitleMenu, QMenu *trackMenu)
    : QObject(&window), state(std::make_unique<State>(window))
{
    auto *s = state.get();
    auto add = [this](QMenu *menu, const char *name, const QString &label, auto callback) {
        auto *action = menu->addAction(label, this, callback);
        action->setObjectName(QLatin1String(name));
        return action;
    };
    subtitleMenu->addSeparator();
    s->projectStyle = add(subtitleMenu, "actionProjectSubtitleStyle", tr("專案字幕樣式…"), [s] { s->editStyles(State::Project); });
    s->cueStyle = add(subtitleMenu, "actionCueStyle", tr("選取字幕樣式…"), [s] { s->editStyles(State::Cues); });
    s->placement = add(subtitleMenu, "actionCuePlacement", tr("字幕定位與文字區域…"), [s] { s->editPlacement(); });
    s->reset = add(subtitleMenu, "actionResetCuePlacement", tr("重設字幕定位"), [s] { s->resetPlacement(); });
    s->resetAppearance = add(subtitleMenu, "actionResetCueAppearance", tr("重設字幕樣式與定位"), [s] { s->resetPlacement(true); });
    s->copyStyle = add(subtitleMenu, "actionCopyCueStyle", tr("複製字幕樣式"), [s] { s->copy(); });
    s->pasteStyle = add(subtitleMenu, "actionPasteCueStyle", tr("貼上字幕樣式"), [s] { s->paste(); });
    s->useTrackStyle = add(subtitleMenu, "actionCueStyleToTrack", tr("將字幕樣式設為所屬軌道預設"), [s] { s->assignTrackDefault(); });
    s->scaleFont = add(subtitleMenu, "actionScaleCueFonts", tr("等比例調整字級…"), [s] { s->scaleSelection(); });
    s->snapping = subtitleMenu->addAction(tr("畫面吸附（Alt 暫停）"));
    s->snapping->setObjectName("actionVisualSnapping");
    s->snapping->setCheckable(true);
    s->snapping->setChecked(true);
    s->arrange = subtitleMenu->addMenu(tr("對齊與分布"));
    s->arrange->setObjectName("cueArrangementMenu");
    s->arrangements = {
        add(s->arrange, "actionAlignCueLeft", tr("靠左對齊"), [s] { s->align(State::Left); }),
        add(s->arrange, "actionAlignCueCenterX", tr("水平置中對齊"), [s] { s->align(State::CenterX); }),
        add(s->arrange, "actionAlignCueRight", tr("靠右對齊"), [s] { s->align(State::Right); }),
        add(s->arrange, "actionAlignCueTop", tr("靠上對齊"), [s] { s->align(State::Top); }),
        add(s->arrange, "actionAlignCueCenterY", tr("垂直置中對齊"), [s] { s->align(State::CenterY); }),
        add(s->arrange, "actionAlignCueBottom", tr("靠下對齊"), [s] { s->align(State::Bottom); }),
        add(s->arrange, "actionDistributeCueX", tr("水平等距分布"), [s] { s->align(State::SpaceX); }),
        add(s->arrange, "actionDistributeCueY", tr("垂直等距分布"), [s] { s->align(State::SpaceY); })};
    trackMenu->addSeparator();
    s->trackStyle = add(trackMenu, "actionTrackStyle", tr("軌道樣式…"), [s] { s->editStyles(State::Track); });
    auto trackFlag = [this, s, trackMenu](const char *name, const QString &label, int flag) {
        auto *action = trackMenu->addAction(label);
        action->setObjectName(QLatin1String(name));
        action->setCheckable(true);
        connect(action, &QAction::triggered, this, [s,flag](bool checked) { s->changeTrackFlag(flag, checked); });
        return action;
    };
    s->trackVisible = trackFlag("actionTrackVisible", tr("預覽顯示軌道"), 0);
    s->trackLocked = trackFlag("actionTrackLocked", tr("鎖定軌道"), 1);
    s->trackExport = trackFlag("actionTrackExportEnabled", tr("影片輸出軌道"), 2);

    s->preview.installEventFilter(this);
    connect(&s->preview, &VideoPreviewWidget::guidesChanged, this, [this] { cancelGesture(); updateActions(); });
    connect(&s->preview, &VideoPreviewWidget::geometryChanged, this, [this, s] {
        if (s->gesture && s->gesture->area != s->preview.videoRect()) cancelGesture();
        updateActions();
    });
    connect(window.player, &QMediaPlayer::playbackStateChanged, this, [this](QMediaPlayer::PlaybackState mode) {
        if (mode == QMediaPlayer::PlayingState) cancelGesture();
    });
    connect(window.history, &QUndoStack::indexChanged, this, [this] { cancelGesture(); });
    updateActions();
}

SubtitleEditor::~SubtitleEditor() = default;

void SubtitleEditor::attachQuickBar(QToolBar *toolbar, QAction *beforeAction)
{
    state->buildQuickBar(this, toolbar, beforeAction);
}

void SubtitleEditor::cancelGesture() { state->finishGesture(false); }
bool SubtitleEditor::gestureActive() const { return state->gesture.has_value(); }
qint64 SubtitleEditor::previewTime() const { return state->frozen; }
void SubtitleEditor::updateActions() { state->updateActions(); }

void SubtitleEditor::selectionChanged()
{
    if (state->gesture && state->gesture->selection != state->w.selectedCueIds()) cancelGesture();
}

RenderCaption SubtitleEditor::caption(const SubtitleItem &cue, const SubtitleTrack &track) const
{
    const auto cueDraft = state->draftCues.constFind(cue.id);
    const auto &item = cueDraft == state->draftCues.cend() ? cue : cueDraft.value();
    const auto &owner = state->draftTrack && state->draftTrack->id == track.id ? *state->draftTrack : track;
    const auto &base = state->draftProject ? *state->draftProject : state->w.projectStyle;
    return SubtitleRenderer::resolve(item, owner, base, subtitleTrackColor(track.id));
}

bool SubtitleEditor::eventFilter(QObject *object, QEvent *event)
{
    auto &s = *state;
    if (object != &s.preview) return false;
    switch (event->type()) {
    case QEvent::FocusOut:
    case QEvent::Hide:
    case QEvent::WindowDeactivate:
    case QEvent::UngrabMouse:
    case QEvent::Resize:
        cancelGesture();
        return false;
    default: break;
    }
    if (!s.canEditVisual()) return false;
    if (event->type() == QEvent::ContextMenu) {
        const auto &context = *static_cast<QContextMenuEvent *>(event);
        const auto hit = s.preview.hitCaption(context.pos());
        if (hit.id) { s.context(context.globalPos(), hit.id); return true; }
    }
    if (event->type() == QEvent::MouseButtonDblClick) {
        const auto &mouse = *static_cast<QMouseEvent *>(event);
        const auto hit = s.preview.hitCaption(mouse.position());
        if (mouse.button() == Qt::LeftButton && hit.id && hit.handle == Handle::Body) {
            cancelGesture();
            s.w.selectCueId(hit.id);
            s.w.editSubtitleById(hit.id);
            return true;
        }
    }
    if (event->type() == QEvent::MouseButtonPress) {
        const auto &mouse = *static_cast<QMouseEvent *>(event);
        if (mouse.button() != Qt::LeftButton) return false;
        s.preview.setFocus(Qt::MouseFocusReason);
        const auto hit = s.preview.hitCaption(mouse.position());
        const bool toggle = mouse.modifiers().testFlag(Qt::ControlModifier);
        s.w.selectCueId(hit.id, toggle, hit.id != 0);
        if (hit.id && !toggle) s.startGesture(mouse, hit);
        return true;
    }
    if (event->type() == QEvent::MouseMove) {
        const auto &mouse = *static_cast<QMouseEvent *>(event);
        if (s.gesture) { s.updateGesture(mouse); return true; }
        const auto hit = s.preview.hitCaption(mouse.position());
        s.preview.setCursor(!hit.id ? Qt::ArrowCursor : hit.handle == Handle::Body ? Qt::SizeAllCursor
            : hit.handle == Handle::LeftEdge || hit.handle == Handle::RightEdge ? Qt::SizeHorCursor
            : hit.handle == Handle::TopLeft || hit.handle == Handle::BottomRight ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor);
    }
    if (event->type() == QEvent::MouseButtonRelease && s.gesture) {
        const auto &mouse = *static_cast<QMouseEvent *>(event);
        if (mouse.button() == Qt::LeftButton) {
            s.updateGesture(mouse);
            const auto click = s.gesture && !s.gesture->moved ? s.gesture->hit.id : quint64(0);
            s.finishGesture(true);
            if (click) s.w.selectCueId(click);
            return true;
        }
    }
    if (event->type() == QEvent::KeyPress) {
        const auto &key = *static_cast<QKeyEvent *>(event);
        if (key.key() == Qt::Key_Escape && s.gesture) { cancelGesture(); return true; }
        if (key.key() == Qt::Key_Delete) { cancelGesture(); s.w.removeSubtitle(); return true; }
        if (key.modifiers() & (Qt::ControlModifier | Qt::MetaModifier | Qt::AltModifier)) return false;
        if (s.gesture) return false;
        QPointF direction;
        switch (key.key()) {
        case Qt::Key_Left: direction.setX(-1); break;
        case Qt::Key_Right: direction.setX(1); break;
        case Qt::Key_Up: direction.setY(-1); break;
        case Qt::Key_Down: direction.setY(1); break;
        default: return false;
        }
        s.nudge(direction, key.modifiers().testFlag(Qt::ShiftModifier) ? 10 : 1);
        return true;
    }
    return false;
}
