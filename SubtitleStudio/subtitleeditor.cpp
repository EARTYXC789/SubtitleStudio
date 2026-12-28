#include "subtitleeditor.h"
#include "mainwindow.h"
#include "studiotheme.h"
#include "videopreviewwidget.h"

#ifdef SUBTITLESTUDIO_QMAKE_BUILD
#include <generated-ui/ui_subtitleplacementdialog.h>
#include <generated-ui/ui_subtitlestyledialog.h>
#else
#include <ui_subtitleplacementdialog.h>
#include <ui_subtitlestyledialog.h>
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
#include <QFontDatabase>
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
#include <QVBoxLayout>
#include <QVariantAnimation>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace {

using Handle = VideoPreviewWidget::Handle;
constexpr qreal precision = 0.00001;

// ============================================================================
// 幾何邊界、畫面吸附計算與樣式欄位字串轉換輔助工具
// ============================================================================

struct PositionedCue {
    SubtitleItem cue;
    SubtitlePlacement initial;
    QRectF box;
    SubtitleStyle style;
};

struct MovementBounds {
    QPointF minimum;
    QPointF maximum;
};

MovementBounds computeMovementBounds(const QRectF &bounds, const QSizeF &reference)
{
    return {
        QPointF(-bounds.left(), -bounds.top()),
        QPointF(reference.width() - bounds.right(), reference.height() - bounds.bottom())
    };
}

QPointF clampDelta(const QPointF &delta, const MovementBounds &bounds)
{
    return {
        qBound(bounds.minimum.x(), delta.x(), qMax(bounds.minimum.x(), bounds.maximum.x())),
        qBound(bounds.minimum.y(), delta.y(), qMax(bounds.minimum.y(), bounds.maximum.y()))
    };
}

// 將 1080p 參考空間內的字框矩形依所選九宮格錨點換算回 0..1 正規化手動定位座標。
SubtitlePlacement placementAtBox(const SubtitlePlacement &initial,
                                 const QRectF &box,
                                 const QSizeF &reference)
{
    SubtitlePlacement placement = initial;
    const QPointF anchorPos = SubtitleRenderer::anchorPosition(box, placement.anchor);
    placement.manual = true;
    placement.x = qBound(0.0, anchorPos.x() / reference.width(), 1.0);
    placement.y = qBound(0.0, anchorPos.y() / reference.height(), 1.0);
    return placement;
}

QRectF uniteGroupRect(const QVector<PositionedCue> &items)
{
    QRectF result;
    for (const PositionedCue &item : items) {
        result = result.united(item.box);
    }
    return result;
}

struct SnapMatch {
    qreal position = -1.0;
    qreal correction = 0.0;
};

SnapMatch findClosestSnap(const QVector<qreal> &targets,
                          const QVector<qreal> &edges,
                          qreal delta,
                          qreal tolerance,
                          qreal low,
                          qreal high)
{
    SnapMatch best;
    qreal bestError = tolerance + precision;

    for (const qreal target : targets) {
        for (const qreal edge : edges) {
            const qreal candidateDelta = target - edge;
            const qreal error = std::abs(candidateDelta - delta);
            if (candidateDelta < low || candidateDelta > high || error > tolerance) {
                continue;
            }
            const bool closer = (error + precision < bestError);
            const bool winsTie = (std::abs(error - bestError) <= precision)
                && (best.position < 0.0 || target < best.position);
            if (closer || winsTie) {
                bestError = error;
                best = {target, candidateDelta - delta};
            }
        }
    }
    return best;
}

bool hasSameAppearance(const SubtitleItem &a, const SubtitleItem &b)
{
    return a.placement == b.placement && a.styleOverride == b.styleOverride;
}

QString formatPropertyText(const SubtitleStyles::Property &field, const QVariant &value)
{
    if (field.type == SubtitleStyles::Type::Color) {
        return value.value<QColor>().name(QColor::HexArgb).toUpper();
    }
    return value.toString();
}

QVariant parsePropertyInput(const SubtitleStyles::Property &field, const QString &text)
{
    using Type = SubtitleStyles::Type;
    if (field.type == Type::Color) {
        const QColor color(text);
        if (text.size() != 9
            || !color.isValid()
            || color.name(QColor::HexArgb).compare(text, Qt::CaseInsensitive) != 0) {
            return {};
        }
        return QVariant::fromValue(color);
    }
    bool ok = false;
    const double number = text.toDouble(&ok);
    if (!ok || !SubtitleStyles::valid(field, number)) {
        return {};
    }
    return (field.type == Type::Decimal) ? QVariant(number) : QVariant(int(number));
}

int stylePropertyTabIndex(const QByteArray &key)
{
    if (key == "family" || key == "size" || key == "weight" || key == "italic"
        || key == "underline" || key == "strikeOut" || key == "letterSpacing") {
        return 0;
    }
    if (key == "textColor" || key == "outlineColor" || key == "outlineWidth") {
        return 1;
    }
    if (key == "backgroundColor" || key == "backgroundPadding" || key == "backgroundRadius") {
        return 3;
    }
    if (key == "shadowColor" || key == "shadowX" || key == "shadowY" || key == "shadowBlur") {
        return 4;
    }
    return 2;
}

// ============================================================================
// 對話框與工具列輔助介面元件（透明棋盤色票、即時樣式示例、滑出式快捷面板）
// ============================================================================

class ColorSwatch final : public QWidget {
public:
    explicit ColorSwatch(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setFixedSize(24, 20);
    }

    void setColor(const QColor &value)
    {
        if (color == value) {
            return;
        }
        color = value;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        constexpr int cellSize = 5;
        for (int y = 0; y < height(); y += cellSize) {
            for (int x = 0; x < width(); x += cellSize) {
                const bool even = (((x / cellSize) + (y / cellSize)) % 2 == 0);
                p.fillRect(x, y, cellSize, cellSize,
                           even ? QColor(QStringLiteral("#4A4A4A")) : QColor(QStringLiteral("#282828")));
            }
        }
        if (color.isValid()) {
            p.fillRect(rect(), color);
        }
        p.setPen(QColor(QStringLiteral("#666666")));
        p.drawRect(rect().adjusted(0, 0, -1, -1));
    }

private:
    QColor color;
};

class StyleSample final : public QWidget {
public:
    explicit StyleSample(QWidget *parent)
        : QWidget(parent)
    {
        setMinimumHeight(136);
        setAccessibleName(tr("字幕樣式預覽"));
    }

    void setCheckerboard(bool enabled)
    {
        if (checkerboard == enabled) {
            return;
        }
        checkerboard = enabled;
        update();
    }

    void setCaption(RenderCaption value)
    {
        if (caption == value) {
            return;
        }
        caption = std::move(value);
        layout = SubtitleRenderer::layout(16.0 / 9.0, SubtitleStyle{}, {caption});
        update();
    }

    QString status() const
    {
        QStringList warnings;
        if (layout.overflow) {
            warnings.append(tr("示例字框超出範圍"));
        }
        if (!layout.fontSubstitutions.isEmpty()) {
            warnings.append(tr("系統找不到指定字型，改以替代字型顯示：%1").arg(layout.fontSubstitutions.join(QStringLiteral("、"))));
        }
        return warnings.join(QStringLiteral(" · "));
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const QRectF frame = SubtitleRenderer::fit(rect(), 16.0 / 9.0);
        QPainter painter(this);
        painter.fillRect(rect(), QColor(QStringLiteral("#101010")));

        if (checkerboard) {
            painter.save();
            painter.setClipRect(frame);
            constexpr int tileSize = 10;
            for (int y = int(frame.top()); y < int(frame.bottom()) + tileSize; y += tileSize) {
                for (int x = int(frame.left()); x < int(frame.right()) + tileSize; x += tileSize) {
                    const bool even =
                        ((((x - int(frame.left())) / tileSize) + ((y - int(frame.top())) / tileSize)) % 2 == 0);
                    painter.fillRect(x, y, tileSize, tileSize,
                                     even ? QColor(QStringLiteral("#363636"))
                                          : QColor(QStringLiteral("#222222")));
                }
            }
            painter.restore();
        } else {
            painter.fillRect(frame, Qt::black);
        }

        SubtitleRenderer::paint(painter, layout, frame);
        painter.setPen(QColor(QStringLiteral("#3E3E3E")));
        painter.drawRect(frame.adjusted(0, 0, -1, -1));
    }

private:
    bool checkerboard = true;
    RenderCaption caption;
    SubtitleLayout layout;
};

// 選取至少一筆字幕時，由寬度 0 以 OutCubic 緩動平滑水平滑出的快捷字體樣式容器。
class SlidePanel final : public QWidget {
public:
    explicit SlidePanel(QWidget *parent = nullptr)
        : QWidget(parent)
        , content(new QWidget(this))
    {
        animation.setDuration(220);
        animation.setEasingCurve(QEasingCurve::OutCubic);
        QObject::connect(&animation, &QVariantAnimation::valueChanged, this,
                         [this](const QVariant &value) { setProgress(value.toReal()); });
    }

    QWidget *body() const { return content; }

    void finishSetup()
    {
        content->adjustSize();
        setFixedHeight(content->height());
        setProgress(0.0);
    }

    void setShown(bool value)
    {
        if (shown == value) {
            return;
        }
        shown = value;
        animation.stop();
        animation.setStartValue(progress);
        animation.setEndValue(value ? 1.0 : 0.0);
        animation.start();
    }

private:
    void setProgress(qreal value)
    {
        progress = value;
        const int fullWidth = content->width();
        const int visibleWidth = qRound(fullWidth * progress);
        setFixedWidth(visibleWidth);
        content->move(visibleWidth - fullWidth, 0);
        content->setVisible(visibleWidth > 0);
    }

    QWidget *content = nullptr;
    QVariantAnimation animation;
    qreal progress = 0.0;
    bool shown = false;
};

} // namespace

// ============================================================================
// SubtitleEditor::State：視覺編輯內部狀態、草稿層與命令提交
// ============================================================================

struct SubtitleEditor::State {
    enum Scope {
        Project,
        Track,
        Cues
    };

    enum Arrangement {
        Left,
        CenterX,
        Right,
        Top,
        CenterY,
        Bottom,
        SpaceX,
        SpaceY
    };

    struct Gesture {
        VideoPreviewWidget::Hit hit;
        QPointF press;
        QRectF area;
        QSizeF reference;
        QVector<quint64> selection;
        QVector<PositionedCue> seed;
        QVector<SubtitleItem> result;
        QVector<qreal> xTargets;
        QVector<qreal> yTargets;
        bool moved = false;
    };

    explicit State(MainWindow &window)
        : w(window)
        , preview(*w.preview)
    {
    }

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
    std::optional<Gesture> gesture;

    // 滑出式符號快捷樣式列元件（僅於有選取字幕時展開）
    SlidePanel *quickPanel = nullptr;
    QAction *quickPanelAction = nullptr;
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

    const SubtitleTrack *track(quint64 id) const
    {
        const int index = subtitleTrackIndex(w.tracks, id);
        return (index < 0) ? nullptr : &w.tracks[index];
    }

    const SubtitleTrack *currentTrack() const
    {
        return track(w.trackSelector->currentData().toULongLong());
    }

    const SubtitleItem *cue(quint64 id) const
    {
        const int row = w.cueRow(id);
        return (row < 0) ? nullptr : &w.subtitles[row];
    }

    SubtitleStyle effectiveStyle(const SubtitleItem &item) const
    {
        const SubtitleTrack *owner = track(item.trackId);
        return owner
            ? SubtitleStyles::resolveLayered(w.projectStyle, owner->styleOverride, item.styleOverride)
            : SubtitleStyles::resolve(w.projectStyle, item.styleOverride);
    }

    QVector<SubtitleItem> selected(bool requireEditable = true) const;

    bool canEditVisual() const
    {
        return w.videoReady() && preview.showsEditingGuides() && !preview.videoRect().isEmpty();
    }

    void message(const QString &text)
    {
        w.statusBar()->showMessage(text, 6000);
    }

    void redraw()
    {
        w.previewDirty = true;
        w.updatePreviews(w.player->position());
    }

    void pause();
    void clearDrafts();
    void commit(const QString &label,
                const QVector<SubtitleItem> &before,
                const QVector<SubtitleItem> &after);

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
    QVector<SubtitleItem> moveItems(const QVector<PositionedCue> &items,
                                    const QPointF &delta,
                                    const QSizeF &reference) const;
    QVector<SubtitleItem> resizeItems(const Gesture &g, const QPointF &delta);
    QVector<SubtitleItem> scaled(const QVector<SubtitleItem> &items, qreal ratio) const;
    void nudge(QPointF direction, qreal step);
    void align(Arrangement direction);
};

QVector<SubtitleItem> SubtitleEditor::State::selected(bool requireEditable) const
{
    const QVector<quint64> ids = w.selectedCueIds();
    QVector<SubtitleItem> result;
    result.reserve(ids.size());

    for (const quint64 id : ids) {
        const SubtitleItem *item = cue(id);
        if (!item || (requireEditable && !w.trackEditable(item->trackId))) {
            return {};
        }
        result.append(*item);
    }
    return result;
}

void SubtitleEditor::State::pause()
{
    const qint64 displayed = preview.presentedPosition();
    frozen = (w.followsFrameTimestamp() && displayed >= 0) ? displayed : w.player->position();
    if (w.player->playbackState() == QMediaPlayer::PlayingState) {
        w.player->pause();
    }
}

void SubtitleEditor::State::clearDrafts()
{
    draftProject.reset();
    draftTrack.reset();
    draftCues.clear();
    frozen = -1;
}

void SubtitleEditor::State::commit(const QString &label,
                                   const QVector<SubtitleItem> &before,
                                   const QVector<SubtitleItem> &after)
{
    if (before.size() != after.size()) {
        return;
    }

    QVector<SubtitleItem> changedBefore;
    QVector<SubtitleItem> changedAfter;

    for (qsizetype i = 0; i < before.size(); ++i) {
        const SubtitleItem &original = before[i];
        const SubtitleItem &proposed = after[i];
        const SubtitleItem *current = cue(original.id);
        if (!current || !w.trackEditable(current->trackId) || !hasSameAppearance(*current, original)) {
            return;
        }
        if (hasSameAppearance(original, proposed)) {
            continue;
        }

        // 以目前模型中的最新字幕為基底，只替換外觀與定位欄位，保留期間可能同步過的文字或編號。
        changedBefore.append(*current);
        SubtitleItem updated = *current;
        updated.placement = proposed.placement;
        updated.styleOverride = proposed.styleOverride;
        changedAfter.append(std::move(updated));
    }

    if (!changedAfter.isEmpty()) {
        w.changeCues(label, changedBefore, changedAfter);
    }
}

// ============================================================================
// 三層字幕樣式設定對話框（專案預設 L1 / 軌道覆寫 L2 / 選取字幕覆寫 L3）
// ============================================================================

void SubtitleEditor::State::editStyles(Scope scope)
{
    const SubtitleTrack *target = currentTrack();
    if (scope == Track && (!target || target->locked)) {
        return;
    }

    const QVector<SubtitleItem> before = (scope == Cues) ? selected() : QVector<SubtitleItem>{};
    if (scope == Cues && before.isEmpty()) {
        return;
    }

    const SubtitleTrack trackBefore = target ? *target : SubtitleTrack{};
    const SubtitleStyle projectBefore = w.projectStyle;
    const SubtitleStyleOverride projectValues = SubtitleStyles::all(projectBefore);

    QVector<SubtitleStyleOverride> original;
    QVector<SubtitleStyleOverride> effective;

    if (scope == Project) {
        original.append(projectValues);
        effective.append(projectValues);
    } else if (scope == Track) {
        original.append(trackBefore.styleOverride);
        effective.append(SubtitleStyles::all(
            SubtitleStyles::resolve(projectBefore, trackBefore.styleOverride)));
    } else {
        original.reserve(before.size());
        effective.reserve(before.size());
        for (const SubtitleItem &item : before) {
            original.append(item.styleOverride);
            const SubtitleTrack *owner = track(item.trackId);
            const SubtitleStyle resolved = owner
                ? SubtitleStyles::resolveLayered(projectBefore, owner->styleOverride, item.styleOverride)
                : SubtitleStyles::resolve(projectBefore, item.styleOverride);
            effective.append(SubtitleStyles::all(resolved));
        }
    }

    pause();
    QVector<SubtitleStyleOverride> overrides = original;
    QVector<SubtitleItem> edited = before;
    SubtitleTrack newTrack = trackBefore;
    SubtitleStyle newProject = projectBefore;

    QDialog dialog(&w);
    Ui::SubtitleStyleDialog ui;
    ui.setupUi(&dialog);
    dialog.setObjectName(QStringLiteral("subtitleStyleDialog"));
    dialog.setWindowTitle(scope == Project
        ? tr("專案字幕樣式")
        : (scope == Track ? tr("軌道樣式") : tr("選取字幕樣式")));

    ui.scopeTitleLabel->setText(scope == Project
        ? tr("專案預設樣式（全域套用）")
        : (scope == Track
            ? tr("軌道專屬樣式（軌道：%1）").arg(subtitleTrackLabel(trackBefore))
            : tr("單筆／多筆字幕樣式（已選 %1 筆）").arg(before.size())));

    ui.scopeDescriptionLabel->setText(scope == Project
        ? tr("修改全專案的預設字幕外觀（字級與間距以 1080p 畫面為基準）；未單獨自訂的軌道與字幕會自動套用。")
        : tr("套用優先序：單筆字幕 ＞ 所屬軌道 ＞ 專案預設。「維持不變」保留原設定，「自訂覆寫」指定新值，「改回沿用上層」清除本層自訂。"));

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

    struct FieldControl {
        SubtitleStyles::Property property;
        int tabIndex;
        QLabel *dot;
        QComboBox *mode;
        QLineEdit *text;
        QComboBox *choices;
        QCheckBox *checkBox;
        QPushButton *extra;
        ColorSwatch *swatch;
        bool initiallyOverridden;
        bool initiallyMixed;
    };
    QVector<FieldControl> fields;

    const auto setInvalidVisual = [](QWidget *widget, bool invalid) {
        if (!widget || widget->property("invalid").toBool() == invalid) {
            return;
        }
        widget->setProperty("invalid", invalid);
        widget->style()->unpolish(widget);
        widget->style()->polish(widget);
    };

    const auto refresh = [&]() {
        QVector<SubtitleStyleOverride> values = original;
        QString firstInvalidMessage;
        int overrideCount = 0;
        int mixedCount = 0;
        int errorCount = 0;
        int tabOverrides[5] = {};
        int tabMixed[5] = {};
        int tabErrors[5] = {};

        for (const FieldControl &control : fields) {
            const SubtitleStyles::Property &prop = control.property;
            const QLatin1String key(prop.key);
            const int modeIdx = control.mode->currentIndex();

            if (control.choices) {
                control.choices->setEnabled(modeIdx == 1);
            }
            if (control.checkBox) {
                control.checkBox->setEnabled(modeIdx == 1);
            }
            if (control.text) {
                control.text->setEnabled(modeIdx == 1);
            }
            if (control.extra) {
                control.extra->setEnabled(modeIdx == 1);
            }

            if (modeIdx == 0) {
                if (control.initiallyMixed) {
                    ++mixedCount;
                    ++tabMixed[control.tabIndex];
                } else if (control.initiallyOverridden) {
                    ++overrideCount;
                    ++tabOverrides[control.tabIndex];
                }
                setInvalidVisual(control.text, false);
                control.dot->setStyleSheet(control.initiallyMixed
                    ? QStringLiteral("color:#C084FC;")
                    : (control.initiallyOverridden
                        ? QStringLiteral("color:#ECECEC;")
                        : QStringLiteral("color:#5A5A5A;")));
                continue;
            }

            if (modeIdx == 2) {
                for (SubtitleStyleOverride &v : values) {
                    v.remove(key);
                }
                setInvalidVisual(control.text, false);
                control.dot->setStyleSheet(QStringLiteral("color:#22C55E;"));
                continue;
            }

            QVariant parsed;
            if (control.choices) {
                parsed = control.choices->currentData();
            } else if (control.checkBox) {
                parsed = control.checkBox->isChecked();
            } else {
                parsed = parsePropertyInput(prop, control.text->text());
            }
            if (control.swatch) {
                control.swatch->setColor(parsed.isValid() ? parsed.value<QColor>() : QColor());
            }

            const bool fieldInvalid = !parsed.isValid() || !SubtitleStyles::valid(prop, parsed);
            if (fieldInvalid) {
                ++errorCount;
                ++tabErrors[control.tabIndex];
                if (firstInvalidMessage.isEmpty()) {
                    firstInvalidMessage = tr("「%1」的輸入格式或數值範圍不正確，請重新確認。").arg(QString::fromUtf8(prop.label));
                }
            } else {
                ++overrideCount;
                ++tabOverrides[control.tabIndex];
                for (SubtitleStyleOverride &v : values) {
                    v.insert(key, parsed);
                }
            }
            setInvalidVisual(control.text, fieldInvalid);
            control.dot->setStyleSheet(fieldInvalid
                ? QStringLiteral("color:#EF4444;")
                : QStringLiteral("color:#FFFFFF;"));
        }

        for (int t = 0; t < 5; ++t) {
            QString title = tabNames[t];
            if (tabErrors[t] > 0) {
                title += QStringLiteral(" (!)");
            } else if (tabMixed[t] > 0 || tabOverrides[t] > 0) {
                title += QStringLiteral(" •");
            }
            ui.styleTabs->setTabText(t, title);
        }

        ui.overrideCountBadge->setVisible(scope != Project && overrideCount > 0);
        ui.overrideCountBadge->setText(tr("已自訂 %1 項").arg(overrideCount));
        ui.overrideCountBadge->setStyleSheet(
            QStringLiteral("background:#3A3A3A;border:1px solid #888888;color:#FFFFFF;padding:1px 6px;font-size:11px;"));

        ui.mixedCountBadge->setVisible(mixedCount > 0);
        ui.mixedCountBadge->setText(tr("多筆不同 %1 項").arg(mixedCount));
        ui.mixedCountBadge->setStyleSheet(
            QStringLiteral("background:#30223E;border:1px solid #C084FC;color:#E9D5FF;padding:1px 6px;font-size:11px;"));

        ui.errorCountBadge->setVisible(errorCount > 0);
        ui.errorCountBadge->setText(tr("格式有誤 %1 項").arg(errorCount));
        ui.errorCountBadge->setStyleSheet(
            QStringLiteral("background:#3E1919;border:1px solid #EF4444;color:#FCA5A5;padding:1px 6px;font-size:11px;"));

        ui.buttonBox->button(QDialogButtonBox::Ok)->setEnabled(firstInvalidMessage.isEmpty());
        if (!firstInvalidMessage.isEmpty()) {
            ui.subtitleStyleStatus->setStyleSheet(
                QStringLiteral("background:#3E1919;border:1px solid #993333;color:#FCA5A5;padding:4px 8px;"));
            ui.subtitleStyleStatus->setText(firstInvalidMessage);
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
            for (qsizetype i = 0; i < edited.size(); ++i) {
                edited[i].styleOverride = overrides[i];
                draftCues.insert(edited[i].id, edited[i]);
            }
            if (const SubtitleTrack *owner = track(edited.first().trackId)) {
                sampleTrack = *owner;
            }
            sampleCue.styleOverride = edited.first().styleOverride;
        }

        sample->setCaption(SubtitleRenderer::resolve(sampleCue, sampleTrack, newProject));
        const QString warn = sample->status();
        ui.subtitleStyleStatus->setText(warn);
        ui.subtitleStyleStatus->setVisible(!warn.isEmpty());
        ui.subtitleStyleStatus->setStyleSheet(warn.isEmpty()
            ? QString()
            : QStringLiteral("background:#362B12;border:1px solid #85681C;color:#FDE047;padding:4px 8px;"));
        redraw();
    };

    QObject liveUpdates;
    for (const SubtitleStyles::Property &field : SubtitleStyles::properties()) {
        using Type = SubtitleStyles::Type;
        const QLatin1String key(field.key);
        const int tabIdx = stylePropertyTabIndex(QByteArray(field.key));
        QFormLayout *form = tabForms[tabIdx];

        auto *row = new QWidget(form->parentWidget());
        auto *line = new QHBoxLayout(row);
        line->setContentsMargins(0, 0, 0, 0);
        line->setSpacing(6);

        auto *dot = new QLabel(QStringLiteral("●"), row);
        dot->setFixedWidth(12);
        line->addWidget(dot);

        auto *modeCombo = new QComboBox(row);
        modeCombo->setObjectName(QStringLiteral("styleMode_") + key);
        modeCombo->setMinimumWidth(116);

        const QVariant firstValue = effective.first().value(key);
        const bool isMixed = [&]() {
            for (qsizetype i = 1; i < effective.size(); ++i) {
                if (effective[i].value(key) != firstValue
                    || original[i].contains(key) != original.first().contains(key)) {
                    return true;
                }
            }
            return false;
        }();
        const bool isOverridden = (scope != Project) && original.first().contains(key);

        modeCombo->addItem(isMixed
            ? tr("維持不變（多筆不同）")
            : (scope == Project
                ? tr("維持不變")
                : (isOverridden ? tr("維持不變（已自訂）") : tr("維持不變（沿用上層）"))));
        modeCombo->addItem(scope == Project ? tr("修改此項") : tr("自訂覆寫"));
        if (scope != Project) {
            modeCombo->addItem(tr("改回沿用上層"));
        }
        line->addWidget(modeCombo);

        FieldControl control{
            field, tabIdx, dot, modeCombo, nullptr, nullptr, nullptr, nullptr, nullptr,
            isOverridden, isMixed
        };

        if (field.type == Type::Boolean) {
            auto *checkBox = new QCheckBox(tr("開啟"), row);
            checkBox->setObjectName(QStringLiteral("styleValue_") + key);
            checkBox->setAccessibleName(QString::fromUtf8(field.label));
            checkBox->setChecked(firstValue.toBool());
            line->addWidget(checkBox, 1);
            control.checkBox = checkBox;
            QObject::connect(checkBox, &QCheckBox::toggled, &liveUpdates, refresh);
        } else if (field.type == Type::Family || field.type == Type::Horizontal || field.type == Type::Vertical) {
            auto *choices = new QComboBox(row);
            if (field.type == Type::Family) {
                choices->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
                choices->setMinimumContentsLength(16);
                choices->setMaxVisibleItems(16);
                choices->addItem(tr("自動（新細明體／Arial）"), SubtitleStyles::automaticFontFamily);
                for (const QString &family : QFontDatabase::families()) {
                    choices->addItem(family, family);
                }
                if (choices->findData(firstValue) < 0) {
                    choices->insertItem(1, firstValue.toString(), firstValue);
                }
            } else if (field.type == Type::Horizontal) {
                choices->addItem(tr("靠左"), int(Qt::AlignLeft));
                choices->addItem(tr("置中"), int(Qt::AlignHCenter));
                choices->addItem(tr("靠右"), int(Qt::AlignRight));
            } else {
                choices->addItem(tr("靠上"), int(Qt::AlignTop));
                choices->addItem(tr("置中"), int(Qt::AlignVCenter));
                choices->addItem(tr("靠下"), int(Qt::AlignBottom));
            }
            choices->setObjectName(QStringLiteral("styleValue_") + key);
            choices->setCurrentIndex(choices->findData(firstValue));
            line->addWidget(choices, 1);
            control.choices = choices;
            QObject::connect(choices, &QComboBox::currentIndexChanged, &liveUpdates, refresh);
        } else {
            if (field.type == Type::Color) {
                auto *swatch = new ColorSwatch(row);
                swatch->setColor(firstValue.value<QColor>());
                line->addWidget(swatch);
                control.swatch = swatch;
            }

            auto *input = new QLineEdit(formatPropertyText(field, firstValue), row);
            input->setObjectName(QStringLiteral("styleValue_") + key);
            input->setMaxLength(field.type == Type::Color ? 9 : 32);
            control.text = input;
            line->addWidget(input, 1);
            QObject::connect(input, &QLineEdit::textChanged, &liveUpdates, refresh);

            if (field.type == Type::Color) {
                auto *picker = new QPushButton(tr("選色…"), row);
                line->addWidget(picker);
                control.extra = picker;
                QObject::connect(picker, &QPushButton::clicked, &dialog, [input, &dialog]() {
                    const QColor color = QColorDialog::getColor(
                        QColor(input->text()), &dialog, tr("顏色與透明度"), QColorDialog::ShowAlphaChannel);
                    if (color.isValid()) {
                        input->setText(color.name(QColor::HexArgb).toUpper());
                    }
                });
            }
        }

        QString rowLabel = QString::fromUtf8(field.label);
        if (field.type == Type::Integer || field.type == Type::Decimal) {
            rowLabel += QStringLiteral(" (%1–%2)").arg(field.minimum).arg(field.maximum);
        }
        form->addRow(rowLabel, row);
        fields.append(control);
        QObject::connect(modeCombo, &QComboBox::currentIndexChanged, &liveUpdates, refresh);
    }

    if (scope != Project) {
        QObject::connect(ui.styleInheritAll, &QPushButton::clicked, &liveUpdates, [&]() {
            for (const FieldControl &field : fields) {
                const QSignalBlocker block(field.mode);
                field.mode->setCurrentIndex(2);
            }
            refresh();
        });
    }

    refresh();
    const bool accepted = (dialog.exec() == QDialog::Accepted);
    clearDrafts();

    if (accepted) {
        if (scope == Project) {
            w.changeSubtitleStyle(newProject);
        } else if (scope == Track && w.trackEditable(newTrack.id)) {
            w.changeTrack(tr("調整軌道樣式"), newTrack);
        } else if (scope == Cues) {
            commit(tr("調整字幕樣式"), before, edited);
        }
    }
    redraw();
}

// ============================================================================
// 樣式複製貼上、設為軌道預設、定位對話框與等比例字級縮放
// ============================================================================

void SubtitleEditor::State::copy()
{
    const QVector<SubtitleItem> items = selected(false);
    if (items.size() != 1) {
        return;
    }
    const SubtitleItem &item = items.first();
    const SubtitleTrack *owner = track(item.trackId);
    if (!owner) {
        return;
    }
    styleClipboard = SubtitleStyles::all(
        SubtitleStyles::resolveLayered(w.projectStyle, owner->styleOverride, item.styleOverride));
    updateActions();
    message(tr("已複製目前字幕的完整外觀樣式。"));
}

void SubtitleEditor::State::paste()
{
    if (!styleClipboard) {
        return;
    }
    const QVector<SubtitleItem> before = selected();
    QVector<SubtitleItem> after = before;
    for (SubtitleItem &item : after) {
        item.styleOverride = *styleClipboard;
    }
    commit(tr("貼上字幕樣式"), before, after);
}

void SubtitleEditor::State::assignTrackDefault()
{
    const QVector<SubtitleItem> items = selected();
    if (items.size() != 1) {
        return;
    }
    const SubtitleItem &item = items.first();
    const SubtitleTrack *owner = track(item.trackId);
    if (!owner) {
        return;
    }
    SubtitleTrack updated = *owner;
    updated.styleOverride = SubtitleStyles::all(
        SubtitleStyles::resolveLayered(w.projectStyle, owner->styleOverride, item.styleOverride));
    w.changeTrack(tr("將字幕樣式設為所屬軌道預設"), updated);
}

void SubtitleEditor::State::resetPlacement(bool clearStyle)
{
    const QVector<SubtitleItem> before = selected();
    QVector<SubtitleItem> after = before;
    for (SubtitleItem &item : after) {
        item.placement = {};
        if (clearStyle) {
            item.styleOverride.clear();
        }
    }
    commit(clearStyle ? tr("重設字幕樣式與定位") : tr("重設字幕定位"), before, after);
}

void SubtitleEditor::State::editPlacement()
{
    if (!canEditVisual()) {
        return;
    }
    const QVector<SubtitleItem> before = selected();
    if (before.size() != 1) {
        return;
    }

    SubtitleItem edited = before.first();
    const QSizeF reference = preview.captionLayout().reference;
    const SubtitleLayout::Box *currentBox = box(edited.id);

    SubtitlePlacement initial = edited.placement;
    if (!initial.manual && currentBox) {
        initial = placementAtBox(initial, currentBox->rect, reference);
    } else if (!initial.manual) {
        message(tr("此字幕目前為自動排版，請先將播放位置移至此字幕出現的時間點，以便量測實際位置。"));
        return;
    }
    initial.manual = edited.placement.manual;
    pause();

    QDialog dialog(&w);
    Ui::SubtitlePlacementDialog ui;
    ui.setupUi(&dialog);
    dialog.setObjectName(QStringLiteral("subtitlePlacementDialog"));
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
    for (int i = 0; i < 9; ++i) {
        anchorGroup.addButton(anchorButtons[i], i);
    }
    if (QAbstractButton *activeBtn = anchorGroup.button(initial.anchor)) {
        activeBtn->setChecked(true);
    }

    ui.buttonBox->button(QDialogButtonBox::Ok)->setText(tr("確定"));
    ui.buttonBox->button(QDialogButtonBox::Cancel)->setText(tr("取消"));
    QObject::connect(ui.buttonBox, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(ui.buttonBox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    const auto setSpinInvalid = [](QDoubleSpinBox *spin, bool invalid) {
        if (spin->property("invalid").toBool() == invalid) {
            return;
        }
        spin->setProperty("invalid", invalid);
        spin->style()->unpolish(spin);
        spin->style()->polish(spin);
    };

    const auto updateDraft = [&]() {
        const bool manual = (ui.placementMode->currentIndex() == 1);
        ui.placementAnchor->setEnabled(manual);
        for (int i = 0; i < 9; ++i) {
            anchorButtons[i]->setEnabled(manual);
        }
        ui.placementX->setEnabled(manual);
        ui.placementY->setEnabled(manual);

        const double widthVal = ui.placementWidth->value();
        const bool legalWidth = (widthVal == 0.0 || widthVal >= SubtitlePlacement::minimumWidth);
        setSpinInvalid(ui.placementWidth, !legalWidth);
        ui.buttonBox->button(QDialogButtonBox::Ok)->setEnabled(legalWidth);
        ui.placementStatus->setText(legalWidth ? QString() : tr("指定寬度不可小於影片總寬度的 2%（0.02）。"));
        ui.placementStatus->setVisible(!legalWidth);
        ui.placementStatus->setStyleSheet(legalWidth
            ? QString()
            : QStringLiteral("background:#3E1919;border:1px solid #993333;color:#FCA5A5;padding:4px 8px;"));
        if (!legalWidth) {
            return;
        }

        SubtitlePlacement &p = edited.placement;
        p = {
            manual,
            manual ? ui.placementX->value() : SubtitlePlacement{}.x,
            manual ? ui.placementY->value() : SubtitlePlacement{}.y,
            manual ? static_cast<SubtitlePlacement::Anchor>(ui.placementAnchor->currentIndex())
                   : SubtitlePlacement::Bottom,
            widthVal,
            ui.placementHeight->value(),
            ui.placementWrap->isChecked()
        };

        if (p.manual) {
            const std::optional<QRectF> fittedRect = measure(edited, reference);
            if (fittedRect) {
                const SubtitlePlacement clamped = placementAtBox(p, *fittedRect, reference);
                if (std::abs(clamped.x - p.x) > precision || std::abs(clamped.y - p.y) > precision) {
                    ui.placementStatus->setText(tr("字幕位置已超出畫面邊緣，儲存時將自動調整回畫面內。"));
                    ui.placementStatus->setStyleSheet(
                        QStringLiteral("background:#362B12;border:1px solid #85681C;color:#FDE047;padding:4px 8px;"));
                    ui.placementStatus->setVisible(true);
                }
            } else {
                ui.placementStatus->setText(tr("字幕文字超出指定區域大小，請放寬區域寬高或縮小字級。"));
                ui.placementStatus->setStyleSheet(
                    QStringLiteral("background:#3E1919;border:1px solid #993333;color:#FCA5A5;padding:4px 8px;"));
                ui.placementStatus->setVisible(true);
                ui.buttonBox->button(QDialogButtonBox::Ok)->setEnabled(false);
            }
        }
        draftCues.insert(edited.id, edited);
        redraw();
    };

    QObject liveUpdates;
    QObject::connect(&anchorGroup, &QButtonGroup::idClicked, &liveUpdates, [&](int id) {
        if (ui.placementAnchor->currentIndex() != id) {
            ui.placementAnchor->setCurrentIndex(id);
        }
    });
    QObject::connect(ui.placementAnchor, &QComboBox::currentIndexChanged, &liveUpdates, [&](int index) {
        if (QAbstractButton *btn = anchorGroup.button(index)) {
            const QSignalBlocker block(&anchorGroup);
            btn->setChecked(true);
        }
        updateDraft();
    });
    QObject::connect(ui.resetAutoButton, &QPushButton::clicked, &liveUpdates, [&]() {
        ui.placementMode->setCurrentIndex(0);
        ui.placementWidth->setValue(0.0);
        ui.placementHeight->setValue(0.0);
        ui.placementWrap->setChecked(true);
        updateDraft();
    });
    for (QDoubleSpinBox *spin : {ui.placementX, ui.placementY, ui.placementWidth, ui.placementHeight}) {
        QObject::connect(spin, &QDoubleSpinBox::valueChanged, &liveUpdates, updateDraft);
    }
    QObject::connect(ui.placementMode, &QComboBox::currentIndexChanged, &liveUpdates, updateDraft);
    QObject::connect(ui.placementWrap, &QCheckBox::toggled, &liveUpdates, updateDraft);

    updateDraft();
    if (dialog.exec() == QDialog::Accepted) {
        const QSizeF finalReference = preview.captionLayout().reference;
        clearDrafts();
        if (!canEditVisual()) {
            redraw();
            message(tr("影片畫面已變更，未儲存定位。"));
            return;
        }
        if (edited.placement.manual) {
            const std::optional<QRectF> fittedRect = measure(edited, finalReference);
            if (!fittedRect) {
                redraw();
                message(tr("目前影片畫面無法容納字框，未儲存定位。"));
                return;
            }
            edited.placement = placementAtBox(edited.placement, *fittedRect, finalReference);
        }
        commit(tr("調整字幕定位"), before, {edited});
    } else {
        clearDrafts();
    }
    redraw();
}

QVector<SubtitleItem> SubtitleEditor::State::scaled(const QVector<SubtitleItem> &items, qreal ratio) const
{
    QVector<int> currentSizes;
    currentSizes.reserve(items.size());

    qreal lowerBound = 0.0;
    qreal upperBound = std::numeric_limits<qreal>::max();

    for (const SubtitleItem &item : items) {
        const SubtitleTrack *owner = track(item.trackId);
        if (!owner) {
            return {};
        }
        const SubtitleStyle style =
            SubtitleStyles::resolveLayered(w.projectStyle, owner->styleOverride, item.styleOverride);
        currentSizes.append(style.size);
        lowerBound = qMax(lowerBound, 12.0 / style.size);
        upperBound = qMin(upperBound, 96.0 / style.size);
    }

    const qreal clampedRatio = qBound(lowerBound, ratio, upperBound);
    QVector<SubtitleItem> after = items;
    for (qsizetype i = 0; i < after.size(); ++i) {
        const int nextSize = qBound(12, qRound(currentSizes[i] * clampedRatio), 96);
        if (nextSize != currentSizes[i]) {
            after[i].styleOverride.insert(QStringLiteral("size"), nextSize);
        }
    }
    return after;
}

void SubtitleEditor::State::scaleSelection()
{
    const QVector<SubtitleItem> before = selected();
    if (before.isEmpty()) {
        return;
    }
    pause();
    bool accepted = false;
    const int percent = QInputDialog::getInt(&w,
                                             tr("等比例調整字級"),
                                             tr("縮放百分比（所有選取字幕字級將維持在 12–96 之間）"),
                                             100, 1, 800, 1, &accepted);
    clearDrafts();
    if (accepted) {
        commit(tr("等比例調整字級"), before, scaled(before, percent / 100.0));
    }
    redraw();
}

void SubtitleEditor::State::changeTrackFlag(int flag, bool value)
{
    const SubtitleTrack *owner = currentTrack();
    if (!owner) {
        return;
    }
    SubtitleTrack changed = *owner;
    if (flag == 0) {
        changed.visible = value;
    } else if (flag == 1) {
        changed.locked = value;
    } else {
        changed.exportEnabled = value;
    }
    w.changeTrack(tr("調整軌道狀態"), changed);
}

// ============================================================================
// 工具列滑出式符號快捷樣式列（調色盤、字型選單、A-/A+、B/I/U/S）
// ============================================================================

void SubtitleEditor::State::buildQuickBar(QObject *context, QToolBar *toolbar, QAction *beforeAction)
{
    if (!toolbar || quickPanel) {
        return;
    }

    quickPanel = new SlidePanel(toolbar);
    quickPanel->setObjectName(QStringLiteral("quickStylePanel"));
    QWidget *body = quickPanel->body();
    auto *line = new QHBoxLayout(body);
    line->setContentsMargins(8, 1, 4, 1);
    line->setSpacing(4);

    auto *divider = new QFrame(body);
    divider->setFrameShape(QFrame::VLine);
    divider->setStyleSheet(QStringLiteral("color:#3A3A3A;"));
    divider->setFixedHeight(18);
    line->addWidget(divider);

    quickColor = new QToolButton(body);
    quickColor->setObjectName(QStringLiteral("quickColorButton"));
    quickColor->setIconSize(QSize(20, 20));
    quickColor->setFixedSize(28, 26);
    quickColor->setToolTip(SubtitleEditor::tr("文字顏色與透明度"));
    quickColor->setAccessibleName(quickColor->toolTip());

    quickFont = new QFontComboBox(body);
    quickFont->setObjectName(QStringLiteral("quickFontBox"));
    quickFont->setEditable(false);
    quickFont->setMaxVisibleItems(16);
    quickFont->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    quickFont->setMinimumContentsLength(10);
    quickFont->setFixedWidth(156);
    quickFont->setFixedHeight(26);
    quickFont->setToolTip(SubtitleEditor::tr("字幕字型"));
    quickFont->setAccessibleName(quickFont->toolTip());

    const QString symbolButtonStyle = QStringLiteral(
        "QToolButton { color:#D4D4D4; background:#262626; border:1px solid #424242; border-radius:2px; padding:0px; }"
        "QToolButton:hover { background:#363636; border-color:#6A6A6A; color:#FFFFFF; }"
        "QToolButton:pressed { background:#1F1F1F; }"
        "QToolButton:checked { color:#FFFFFF; background:#4A4A4A; border-color:#D4D4D4; }"
        "QToolButton:disabled { color:#5A5A5A; background:#1A1A1A; border-color:#2A2A2A; }");

    const auto makeSymbolButton = [&](const char *objName,
                                      const QString &symbol,
                                      const QString &tip,
                                      bool checkable,
                                      const QFont &font,
                                      int width = 26) {
        auto *btn = new QToolButton(body);
        btn->setObjectName(QLatin1String(objName));
        btn->setText(symbol);
        btn->setFont(font);
        btn->setCheckable(checkable);
        btn->setFixedSize(width, 26);
        btn->setStyleSheet(symbolButtonStyle);
        btn->setToolTip(tip);
        btn->setAccessibleName(tip);
        return btn;
    };

    QFont sizeFont(QStringLiteral("Segoe UI"), 9);
    sizeFont.setBold(true);
    quickSizeDown = makeSymbolButton("quickSizeDownButton", QStringLiteral("A-"),
                                     SubtitleEditor::tr("縮小字級 (-2)"), false, sizeFont, 28);
    quickSizeUp   = makeSymbolButton("quickSizeUpButton", QStringLiteral("A+"),
                                     SubtitleEditor::tr("放大字級 (+2)"), false, sizeFont, 28);

    QFont boldFont(QStringLiteral("Georgia"), 10);
    boldFont.setBold(true);
    quickBold = makeSymbolButton("quickBoldButton", QStringLiteral("B"),
                                 SubtitleEditor::tr("粗體"), true, boldFont);

    QFont italicFont(QStringLiteral("Georgia"), 10);
    italicFont.setItalic(true);
    quickItalic = makeSymbolButton("quickItalicButton", QStringLiteral("I"),
                                   SubtitleEditor::tr("斜體"), true, italicFont);

    QFont underlineFont(QStringLiteral("Georgia"), 10);
    underlineFont.setUnderline(true);
    quickUnderline = makeSymbolButton("quickUnderlineButton", QStringLiteral("U"),
                                      SubtitleEditor::tr("底線"), true, underlineFont);

    QFont strikeFont(QStringLiteral("Georgia"), 10);
    strikeFont.setStrikeOut(true);
    quickStrikeOut = makeSymbolButton("quickStrikeOutButton", QStringLiteral("S"),
                                      SubtitleEditor::tr("刪除線"), true, strikeFont);

    line->addWidget(quickColor);
    line->addWidget(quickFont);
    line->addWidget(quickSizeDown);
    line->addWidget(quickSizeUp);
    line->addWidget(quickBold);
    line->addWidget(quickItalic);
    line->addWidget(quickUnderline);
    line->addWidget(quickStrikeOut);

    quickPanel->finishSetup();
    quickPanelAction = beforeAction ? toolbar->insertWidget(beforeAction, quickPanel)
                                    : toolbar->addWidget(quickPanel);

    QObject::connect(quickColor, &QToolButton::clicked, context, [this]() { chooseQuickColor(); });

    // 直接讀取被選取索引項目的字型家族名稱，避免 QSignalBlocker 期間 QFontComboBox::currentFont() 未同步更新。
    QObject::connect(quickFont, &QComboBox::activated, context, [this](int index) {
        if (index >= 0 && index < quickFont->count()) {
            applyQuickStyle("family", quickFont->itemText(index), SubtitleEditor::tr("變更字型"));
        }
    });

    QObject::connect(quickSizeDown, &QToolButton::clicked, context, [this]() { stepQuickFontSize(-2); });
    QObject::connect(quickSizeUp, &QToolButton::clicked, context, [this]() { stepQuickFontSize(2); });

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
    if (!quickPanel) {
        return;
    }

    const QVector<SubtitleItem> items = selected(false);
    const bool show = !items.isEmpty()
        && std::all_of(items.cbegin(), items.cend(),
                       [this](const SubtitleItem &item) { return track(item.trackId) != nullptr; });

    quickPanelAction->setVisible(show);
    quickPanel->setShown(show);
    quickPanel->body()->setEnabled(show && !selected().isEmpty());
    if (!show) {
        quickFont->hidePopup();
        return;
    }

    const SubtitleStyle first = effectiveStyle(items.first());
    bool sameColor = true;
    bool sameFamily = true;
    bool allBold = true;
    bool allItalic = true;
    bool allUnderline = true;
    bool allStrikeOut = true;
    bool canShrink = false;
    bool canGrow = false;

    for (const SubtitleItem &item : items) {
        const SubtitleStyle style = effectiveStyle(item);
        sameColor &= (style.textColor == first.textColor);
        sameFamily &= (style.family == first.family);
        allBold &= (style.weight >= QFont::Bold);
        allItalic &= style.italic;
        allUnderline &= style.underline;
        allStrikeOut &= style.strikeOut;
        canShrink |= (style.size > 12);
        canGrow |= (style.size < 96);
    }

    quickColor->setIcon(StudioIcons::paletteIcon(sameColor ? first.textColor : QColor()));
    quickBold->setChecked(allBold);
    quickItalic->setChecked(allItalic);
    quickUnderline->setChecked(allUnderline);
    quickStrikeOut->setChecked(allStrikeOut);
    quickSizeDown->setEnabled(canShrink);
    quickSizeUp->setEnabled(canGrow);

    const QSignalBlocker block(quickFont);
    int fontIndex = -1;
    const bool automaticFamily = first.family == SubtitleStyles::automaticFontFamily;
    if (sameFamily && !automaticFamily) {
        fontIndex = quickFont->findText(first.family);
        if (fontIndex < 0) {
            fontIndex = quickFont->findText(QFontInfo(QFont(first.family)).family());
        }
    }
    const QString fontLabel = automaticFamily ? SubtitleEditor::tr("自動字型") : first.family;
    quickFont->setPlaceholderText(sameFamily ? fontLabel : SubtitleEditor::tr("多種字型"));
    quickFont->setCurrentIndex(fontIndex);
}

void SubtitleEditor::State::applyQuickStyle(const char *key, const QVariant &value, const QString &label)
{
    const QVector<SubtitleItem> before = selected();
    if (before.isEmpty()) {
        return;
    }

    QVector<SubtitleItem> after = before;
    const QLatin1String fieldName(key);
    for (SubtitleItem &item : after) {
        const SubtitleStyle current = effectiveStyle(item);
        for (const SubtitleStyles::Property &property : SubtitleStyles::properties()) {
            if (fieldName == QLatin1String(property.key) && property.read(current) != value) {
                item.styleOverride.insert(fieldName, value);
            }
        }
    }
    commit(label, before, after);
    redraw();
    syncQuickBar();
}

void SubtitleEditor::State::stepQuickFontSize(int delta)
{
    const QVector<SubtitleItem> before = selected();
    if (before.isEmpty()) {
        return;
    }

    QVector<SubtitleItem> after = before;
    for (SubtitleItem &item : after) {
        const SubtitleStyle current = effectiveStyle(item);
        const int nextSize = qBound(12, current.size + delta, 96);
        if (nextSize != current.size) {
            item.styleOverride.insert(QStringLiteral("size"), nextSize);
        }
    }
    commit(delta > 0 ? SubtitleEditor::tr("放大字級") : SubtitleEditor::tr("縮小字級"), before, after);
    redraw();
    syncQuickBar();
}

void SubtitleEditor::State::chooseQuickColor()
{
    const QVector<SubtitleItem> items = selected();
    if (items.isEmpty()) {
        return;
    }
    const QColor initial = effectiveStyle(items.first()).textColor;
    pause();
    const QColor picked = QColorDialog::getColor(initial,
                                                 &w,
                                                 SubtitleEditor::tr("文字顏色與透明度"),
                                                 QColorDialog::ShowAlphaChannel);
    clearDrafts();
    if (picked.isValid()) {
        applyQuickStyle("textColor", QVariant::fromValue(picked), SubtitleEditor::tr("變更文字顏色"));
    }
    redraw();
}

// ============================================================================
// 動作啟用同步、畫面滑鼠手勢（拖曳／縮放／吸附）、微調與批次對齊分布
// ============================================================================

void SubtitleEditor::State::updateActions()
{
    syncQuickBar();
    const SubtitleTrack *owner = currentTrack();
    const QVector<quint64> ids = w.selectedCueIds();

    const bool editable = !ids.isEmpty() && std::all_of(ids.cbegin(), ids.cend(), [this](quint64 id) {
        const SubtitleItem *item = cue(id);
        return item && w.trackEditable(item->trackId);
    });
    const bool visualReady = canEditVisual();

    trackStyle->setEnabled(owner && !owner->locked);
    for (QAction *action : {cueStyle, copyStyle, pasteStyle, useTrackStyle, resetAppearance, scaleFont}) {
        action->setVisible(!ids.isEmpty());
    }
    cueStyle->setEnabled(editable);
    copyStyle->setEnabled(ids.size() == 1);
    pasteStyle->setEnabled(editable && styleClipboard.has_value());
    useTrackStyle->setEnabled(editable && ids.size() == 1);
    reset->setEnabled(editable);
    resetAppearance->setEnabled(editable);
    placement->setEnabled(editable && ids.size() == 1 && visualReady);
    scaleFont->setEnabled(editable);
    arrange->setEnabled(editable && ids.size() >= 2 && visualReady);

    for (int i = 0; i < arrangements.size(); ++i) {
        const int requiredCount = (i >= SpaceX) ? 3 : 2;
        arrangements[i]->setEnabled(editable && ids.size() >= requiredCount && visualReady);
    }

    for (QAction *action : {trackVisible, trackLocked, trackExport}) {
        action->setEnabled(owner != nullptr);
    }
    if (owner) {
        for (QAction *action : {trackVisible, trackLocked, trackExport}) {
            const QSignalBlocker block(action);
            const bool checked = (action == trackVisible)
                ? owner->visible
                : ((action == trackLocked) ? owner->locked : owner->exportEnabled);
            action->setChecked(checked);
        }
    }
}

void SubtitleEditor::State::context(const QPoint &screen, quint64 id)
{
    if (!id) {
        return;
    }
    w.selectCueId(id, false, true);

    QMenu menu(&preview);
    menu.addAction(w.findChild<QAction *>(QStringLiteral("actionEditCue")));
    menu.addAction(cueStyle);
    menu.addAction(placement);
    menu.addAction(reset);
    menu.addAction(resetAppearance);
    menu.addSeparator();
    menu.addAction(copyStyle);
    menu.addAction(pasteStyle);
    menu.addAction(w.findChild<QAction *>(QStringLiteral("actionRemoveCue")));
    menu.exec(screen);
}

const SubtitleLayout::Box *SubtitleEditor::State::box(quint64 id) const
{
    for (const SubtitleLayout::Box &candidate : preview.captionLayout().boxes) {
        if (candidate.caption.id == id) {
            return &candidate;
        }
    }
    return nullptr;
}

std::optional<QRectF> SubtitleEditor::State::measure(const SubtitleItem &item,
                                                     const QSizeF &reference) const
{
    const SubtitleTrack *owner = track(item.trackId);
    if (!owner || reference.isEmpty()) {
        return std::nullopt;
    }
    const SubtitleLayout isolated = SubtitleRenderer::layout(
        reference.width() / reference.height(),
        w.projectStyle,
        {SubtitleRenderer::resolve(item, *owner, w.projectStyle)});
    if (isolated.overflow || isolated.boxes.isEmpty()) {
        return std::nullopt;
    }
    return isolated.boxes.first().rect;
}

QVector<PositionedCue> SubtitleEditor::State::positions(const QVector<SubtitleItem> &items)
{
    QVector<PositionedCue> result;
    if (!canEditVisual()) {
        return result;
    }

    const QSizeF reference = preview.captionLayout().reference;
    result.reserve(items.size());

    for (const SubtitleItem &item : items) {
        const SubtitleTrack *owner = track(item.trackId);
        if (!owner || owner->locked) {
            return {};
        }

        const SubtitleLayout::Box *visibleBox = box(item.id);
        std::optional<QRectF> measuredRect;
        if (visibleBox) {
            measuredRect = visibleBox->rect;
        } else if (item.placement.manual) {
            measuredRect = measure(item, reference);
        }

        if (!measuredRect) {
            message(tr("部分選取的自動字幕目前不在畫面上或已超出範圍，無法計算位置。請先移至該字幕時間點或縮小字級。"));
            return {};
        }

        const SubtitleStyle resolvedStyle =
            SubtitleStyles::resolveLayered(w.projectStyle, owner->styleOverride, item.styleOverride);
        SubtitlePlacement initial = placementAtBox(item.placement, *measuredRect, reference);
        if (!item.placement.manual && initial.width > 0.0) {
            initial.width = qMin(initial.width, 1.0 - 2.0 * resolvedStyle.safeHorizontal);
        }
        result.append({item, initial, *measuredRect, resolvedStyle});
    }
    return result;
}

void SubtitleEditor::State::collectSnapTargets(Gesture &g)
{
    const auto primary = std::find_if(g.seed.cbegin(), g.seed.cend(),
                                      [&g](const PositionedCue &p) { return p.cue.id == g.hit.id; });
    if (primary == g.seed.cend()) {
        return;
    }

    const qreal width = g.reference.width();
    const qreal height = g.reference.height();
    const qreal safeX = width * primary->style.safeHorizontal;
    const qreal safeY = height * primary->style.safeVertical;

    g.xTargets = {0.0, safeX, width / 2.0, width - safeX, width};
    g.yTargets = {0.0, safeY, height / 2.0, height - safeY, height};

    const bool resizesWidth = (g.hit.handle == Handle::LeftEdge || g.hit.handle == Handle::RightEdge);
    QVector<RenderCaption> otherCaptions;
    for (const RenderCaption &caption : preview.captions()) {
        const bool keep = resizesWidth ? (caption.id != g.hit.id) : !g.selection.contains(caption.id);
        if (keep) {
            otherCaptions.append(caption);
        }
    }

    const SubtitleLayout targetLayout = SubtitleRenderer::layout(
        g.reference.width() / g.reference.height(),
        w.projectStyle,
        otherCaptions,
        &preview.captionLayout());

    for (const SubtitleLayout::Box &other : targetLayout.boxes) {
        g.xTargets += {other.rect.left(), other.rect.center().x(), other.rect.right()};
        g.yTargets += {other.rect.top(), other.rect.center().y(), other.rect.bottom()};
    }
}

void SubtitleEditor::State::startGesture(const QMouseEvent &event, VideoPreviewWidget::Hit hit)
{
    const QVector<SubtitleItem> items = selected();
    if (items.isEmpty()) {
        message(tr("選取項目包含鎖定軌道。請調整選取範圍或解除鎖定。"));
        return;
    }
    QVector<PositionedCue> seed = positions(items);
    if (seed.isEmpty()) {
        return;
    }

    gesture = Gesture{
        hit,
        event.position(),
        preview.videoRect(),
        preview.captionLayout().reference,
        w.selectedCueIds(),
        std::move(seed),
        {},
        {},
        {},
        false
    };
    collectSnapTargets(*gesture);
    pause();
}

QVector<SubtitleItem> SubtitleEditor::State::moveItems(const QVector<PositionedCue> &items,
                                                       const QPointF &delta,
                                                       const QSizeF &reference) const
{
    QVector<SubtitleItem> result;
    result.reserve(items.size());
    for (const PositionedCue &item : items) {
        SubtitleItem changed = item.cue;
        changed.placement = placementAtBox(item.initial, item.box.translated(delta), reference);
        result.append(std::move(changed));
    }
    return result;
}

QVector<SubtitleItem> SubtitleEditor::State::resizeItems(const Gesture &g, const QPointF &delta)
{
    const auto primary = std::find_if(g.seed.cbegin(), g.seed.cend(),
                                      [&g](const PositionedCue &p) { return p.cue.id == g.hit.id; });
    if (primary == g.seed.cend()) {
        return {};
    }

    QVector<SubtitleItem> values;
    values.reserve(g.seed.size());
    for (const PositionedCue &item : g.seed) {
        values.append(item.cue);
    }

    const auto primaryIdx = qsizetype(primary - g.seed.cbegin());
    const Handle handle = g.hit.handle;

    // 左右側邊控制點：調整文字區域換行寬度，並保持對側邊緣固定與垂直中心穩定。
    if (handle == Handle::LeftEdge || handle == Handle::RightEdge) {
        const bool isLeft = (handle == Handle::LeftEdge);
        const qreal fixedEdge = isLeft ? primary->box.right() : primary->box.left();
        const qreal maxWidth = isLeft ? fixedEdge : (g.reference.width() - fixedEdge);
        const qreal minWidth = g.reference.width() * SubtitlePlacement::minimumWidth;
        if (maxWidth < minWidth) {
            return {};
        }

        const qreal newWidth =
            qBound(minWidth, primary->box.width() + (isLeft ? -delta.x() : delta.x()), maxWidth);
        if (std::abs(newWidth - primary->box.width()) <= precision) {
            return values;
        }

        QRectF targetRect = primary->box;
        if (isLeft) {
            targetRect.setLeft(fixedEdge - newWidth);
        } else {
            targetRect.setRight(fixedEdge + newWidth);
        }

        SubtitleItem &item = values[primaryIdx];
        SubtitlePlacement initial = primary->initial;
        initial.width = newWidth / g.reference.width();
        item.placement = placementAtBox(initial, targetRect, g.reference);

        const std::optional<QRectF> measured = measure(item, g.reference);
        if (!measured) {
            return {};
        }

        targetRect.setHeight(measured->height());
        targetRect.moveCenter(QPointF(targetRect.center().x(), primary->box.center().y()));
        targetRect.moveTop(
            qBound(0.0, targetRect.top(), qMax(0.0, g.reference.height() - targetRect.height())));
        item.placement = placementAtBox(initial, targetRect, g.reference);
        return values;
    }

    // 四角控制點：沿對角線投影計算共同字級倍率，主操控框固定對角點，其餘複選框維持各自中心。
    const bool isLeft = (handle == Handle::TopLeft || handle == Handle::BottomLeft);
    const bool isTop = (handle == Handle::TopLeft || handle == Handle::TopRight);
    const QPointF diagonal((isLeft ? -1.0 : 1.0) * primary->box.width(),
                           (isTop ? -1.0 : 1.0) * primary->box.height());
    const qreal lengthSquared = QPointF::dotProduct(diagonal, diagonal);
    if (lengthSquared <= precision) {
        return {};
    }

    values = scaled(values, 1.0 + QPointF::dotProduct(delta, diagonal) / lengthSquared);
    if (values.size() != g.seed.size()) {
        return {};
    }

    for (qsizetype i = 0; i < g.seed.size(); ++i) {
        const PositionedCue &seed = g.seed[i];
        if (values[i].styleOverride == seed.cue.styleOverride) {
            continue;
        }

        SubtitleItem &value = values[i];
        value.placement = seed.initial;
        const std::optional<QRectF> measured = measure(value, g.reference);
        if (!measured) {
            return {};
        }

        const QPointF fixedPoint = (i == primaryIdx)
            ? QPointF(isLeft ? seed.box.right() : seed.box.left(),
                      isTop ? seed.box.bottom() : seed.box.top())
            : seed.box.center();

        QRectF targetRect = *measured;
        if (i == primaryIdx) {
            targetRect.moveTo(fixedPoint - QPointF(isLeft ? targetRect.width() : 0.0,
                                                   isTop ? targetRect.height() : 0.0));
        } else {
            targetRect.moveCenter(fixedPoint);
        }
        targetRect.moveTo(
            qBound(0.0, targetRect.left(), qMax(0.0, g.reference.width() - targetRect.width())),
            qBound(0.0, targetRect.top(), qMax(0.0, g.reference.height() - targetRect.height())));
        value.placement = placementAtBox(seed.initial, targetRect, g.reference);
    }
    return values;
}

void SubtitleEditor::State::updateGesture(const QMouseEvent &event)
{
    if (!gesture) {
        return;
    }
    Gesture &g = *gesture;
    if (preview.videoRect() != g.area || !canEditVisual()) {
        finishGesture(false);
        return;
    }

    const QPointF pointerDelta = event.position() - g.press;
    if (!g.moved && pointerDelta.manhattanLength() < QApplication::startDragDistance()) {
        return;
    }
    g.moved = true;
    preview.setDragActive(true);

    QPointF delta = SubtitleRenderer::toReference(event.position(), g.area, g.reference)
        - SubtitleRenderer::toReference(g.press, g.area, g.reference);
    QPointF guides(-1.0, -1.0);

    if (g.hit.handle == Handle::Body) {
        const QRectF group = uniteGroupRect(g.seed);
        const MovementBounds bounds = computeMovementBounds(group, g.reference);
        delta = clampDelta(delta, bounds);

        if (snapping->isChecked() && !event.modifiers().testFlag(Qt::AltModifier)) {
            const SnapMatch snapX = findClosestSnap(
                g.xTargets,
                {group.left(), group.center().x(), group.right()},
                delta.x(),
                8.0 * g.reference.width() / g.area.width(),
                bounds.minimum.x(),
                bounds.maximum.x());
            const SnapMatch snapY = findClosestSnap(
                g.yTargets,
                {group.top(), group.center().y(), group.bottom()},
                delta.y(),
                8.0 * g.reference.height() / g.area.height(),
                bounds.minimum.y(),
                bounds.maximum.y());
            guides = {snapX.position, snapY.position};
            delta += QPointF(snapX.correction, snapY.correction);
        }

        g.result = (delta.manhattanLength() <= precision)
            ? QVector<SubtitleItem>{}
            : moveItems(g.seed, delta, g.reference);
    } else {
        const QPointF unsnappedDelta = delta;
        if ((g.hit.handle == Handle::LeftEdge || g.hit.handle == Handle::RightEdge)
            && snapping->isChecked()
            && !event.modifiers().testFlag(Qt::AltModifier)) {
            const auto primary = std::find_if(g.seed.cbegin(), g.seed.cend(),
                                              [&g](const PositionedCue &cue) { return cue.cue.id == g.hit.id; });
            if (primary != g.seed.cend()) {
                const bool isLeft = (g.hit.handle == Handle::LeftEdge);
                const qreal movingEdge = isLeft ? primary->box.left() : primary->box.right();
                const qreal minWidth = g.reference.width() * SubtitlePlacement::minimumWidth;
                const qreal low = isLeft ? 0.0 : (primary->box.left() + minWidth);
                const qreal high = isLeft ? (primary->box.right() - minWidth) : g.reference.width();
                const SnapMatch snap = findClosestSnap(
                    g.xTargets,
                    {movingEdge},
                    delta.x(),
                    8.0 * g.reference.width() / g.area.width(),
                    low - movingEdge,
                    high - movingEdge);
                delta.rx() += snap.correction;
                guides.setX(snap.position);
            }
        }

        g.result = resizeItems(g, delta);
        if (g.result.isEmpty() && guides.x() >= 0.0) {
            g.result = resizeItems(g, unsnappedDelta);
            guides.setX(-1.0);
        }
        if (g.result.isEmpty()) {
            message(tr("字框無法容納文字，請調整寬度、字級或換行。"));
        }
    }

    draftCues.clear();
    for (const SubtitleItem &item : g.result) {
        draftCues.insert(item.id, item);
    }
    preview.setSnapGuides(guides);
    redraw();
}

void SubtitleEditor::State::finishGesture(bool accepted)
{
    if (!gesture) {
        return;
    }
    Gesture finished = std::move(*gesture);
    gesture.reset();

    clearDrafts();
    preview.setDragActive(false);
    preview.setSnapGuides(QPointF(-1.0, -1.0));

    if (accepted && finished.moved && !finished.result.isEmpty()) {
        QVector<SubtitleItem> before;
        before.reserve(finished.seed.size());
        for (const PositionedCue &item : finished.seed) {
            before.append(item.cue);
        }
        const Handle handle = finished.hit.handle;
        const QString commandLabel = (handle == Handle::Body)
            ? tr("移動字幕位置")
            : ((handle == Handle::LeftEdge || handle == Handle::RightEdge)
                ? tr("調整字幕文字區域")
                : tr("拖曳調整字級"));
        commit(commandLabel, before, finished.result);
    }
    redraw();
}

void SubtitleEditor::State::nudge(QPointF direction, qreal step)
{
    const QVector<SubtitleItem> items = selected();
    const QVector<PositionedCue> seed = positions(items);
    if (seed.isEmpty()) {
        return;
    }

    const QSizeF reference = preview.captionLayout().reference;
    const QRectF area = preview.videoRect();
    pause();

    const QPointF delta(direction.x() * step * reference.width() / area.width(),
                        direction.y() * step * reference.height() / area.height());
    const QPointF bounded = clampDelta(delta, computeMovementBounds(uniteGroupRect(seed), reference));
    clearDrafts();

    if (bounded.manhattanLength() > precision) {
        commit(tr("微調字幕位置"), items, moveItems(seed, bounded, reference));
    }
    redraw();
}

void SubtitleEditor::State::align(Arrangement direction)
{
    const QVector<SubtitleItem> items = selected();
    QVector<PositionedCue> seed = positions(items);
    const bool distribute = (direction == SpaceX || direction == SpaceY);
    if (seed.size() < (distribute ? 3 : 2)) {
        return;
    }

    const QSizeF reference = preview.captionLayout().reference;
    const QRectF group = uniteGroupRect(seed);
    QHash<quint64, QRectF> targetRects;

    if (distribute) {
        const bool horizontal = (direction == SpaceX);
        const auto leadingEdge = [horizontal](const QRectF &r) { return horizontal ? r.left() : r.top(); };
        const auto boxExtent = [horizontal](const QRectF &r) { return horizontal ? r.width() : r.height(); };

        std::sort(seed.begin(), seed.end(),
                  [&leadingEdge](const PositionedCue &a, const PositionedCue &b) {
            return (leadingEdge(a.box) == leadingEdge(b.box))
                ? (a.cue.id < b.cue.id)
                : (leadingEdge(a.box) < leadingEdge(b.box));
        });

        qreal occupiedLength = 0.0;
        for (const PositionedCue &value : seed) {
            occupiedLength += boxExtent(value.box);
        }
        const qreal gap = (boxExtent(group) - occupiedLength) / qreal(seed.size() - 1);
        if (gap < -precision) {
            message(tr("可用畫面空間不足，無法在不重疊的情況下將所選字幕等距分布。"));
            return;
        }

        qreal cursor = leadingEdge(group);
        for (const PositionedCue &item : seed) {
            QRectF dst = item.box;
            if (horizontal) {
                dst.moveLeft(cursor);
            } else {
                dst.moveTop(cursor);
            }
            cursor += boxExtent(dst) + gap;
            targetRects.insert(item.cue.id, dst);
        }
    } else {
        for (const PositionedCue &item : seed) {
            QRectF dst = item.box;
            switch (direction) {
            case Left:    dst.moveLeft(group.left()); break;
            case CenterX: dst.moveLeft(group.center().x() - dst.width() / 2.0); break;
            case Right:   dst.moveRight(group.right()); break;
            case Top:     dst.moveTop(group.top()); break;
            case CenterY: dst.moveTop(group.center().y() - dst.height() / 2.0); break;
            case Bottom:  dst.moveBottom(group.bottom()); break;
            default:      return;
            }
            targetRects.insert(item.cue.id, dst);
        }
    }

    const QRectF validBounds = QRectF(QPointF(), reference).adjusted(-precision, -precision, precision, precision);
    QHash<quint64, SubtitlePlacement> placements;
    for (const PositionedCue &item : seed) {
        const QRectF dst = targetRects.value(item.cue.id);
        if (!validBounds.contains(dst)) {
            message(tr("對齊結果超出影片範圍。"));
            return;
        }
        placements.insert(item.cue.id, placementAtBox(item.initial, dst, reference));
    }

    pause();
    QVector<SubtitleItem> after = items;
    for (SubtitleItem &item : after) {
        item.placement = placements.value(item.id);
    }
    clearDrafts();
    commit(distribute ? tr("等距分布字幕") : tr("對齊字幕"), items, after);
    redraw();
}

// ============================================================================
// SubtitleEditor 公開介面、選單註冊與預覽區事件過濾器
// ============================================================================

SubtitleEditor::SubtitleEditor(MainWindow &window, QMenu *subtitleMenu, QMenu *trackMenu)
    : QObject(&window)
    , state(std::make_unique<State>(window))
{
    State *s = state.get();
    const auto addMenuAction = [this](QMenu *menu, const char *name, const QString &label, auto callback) {
        QAction *action = menu->addAction(label, this, callback);
        action->setObjectName(QLatin1String(name));
        return action;
    };

    subtitleMenu->addSeparator();
    s->projectStyle = addMenuAction(subtitleMenu, "actionProjectSubtitleStyle", tr("專案字幕樣式…"),
                                    [s]() { s->editStyles(State::Project); });
    s->cueStyle = addMenuAction(subtitleMenu, "actionCueStyle", tr("選取字幕樣式…"),
                                [s]() { s->editStyles(State::Cues); });
    s->placement = addMenuAction(subtitleMenu, "actionCuePlacement", tr("字幕定位與文字區域…"),
                                 [s]() { s->editPlacement(); });
    s->reset = addMenuAction(subtitleMenu, "actionResetCuePlacement", tr("重設字幕定位"),
                             [s]() { s->resetPlacement(); });
    s->resetAppearance = addMenuAction(subtitleMenu, "actionResetCueAppearance", tr("重設字幕樣式與定位"),
                                       [s]() { s->resetPlacement(true); });
    s->copyStyle = addMenuAction(subtitleMenu, "actionCopyCueStyle", tr("複製字幕樣式"),
                                 [s]() { s->copy(); });
    s->pasteStyle = addMenuAction(subtitleMenu, "actionPasteCueStyle", tr("貼上字幕樣式"),
                                  [s]() { s->paste(); });
    s->useTrackStyle = addMenuAction(subtitleMenu, "actionCueStyleToTrack", tr("將字幕樣式設為所屬軌道預設"),
                                     [s]() { s->assignTrackDefault(); });
    s->scaleFont = addMenuAction(subtitleMenu, "actionScaleCueFonts", tr("等比例調整字級…"),
                                 [s]() { s->scaleSelection(); });

    s->snapping = subtitleMenu->addAction(tr("畫面吸附（Alt 暫停）"));
    s->snapping->setObjectName(QStringLiteral("actionVisualSnapping"));
    s->snapping->setCheckable(true);
    s->snapping->setChecked(true);

    s->arrange = subtitleMenu->addMenu(tr("對齊與分布"));
    s->arrange->setObjectName(QStringLiteral("cueArrangementMenu"));
    s->arrangements = {
        addMenuAction(s->arrange, "actionAlignCueLeft",    tr("靠左對齊"),     [s]() { s->align(State::Left); }),
        addMenuAction(s->arrange, "actionAlignCueCenterX", tr("水平置中對齊"), [s]() { s->align(State::CenterX); }),
        addMenuAction(s->arrange, "actionAlignCueRight",   tr("靠右對齊"),     [s]() { s->align(State::Right); }),
        addMenuAction(s->arrange, "actionAlignCueTop",     tr("靠上對齊"),     [s]() { s->align(State::Top); }),
        addMenuAction(s->arrange, "actionAlignCueCenterY", tr("垂直置中對齊"), [s]() { s->align(State::CenterY); }),
        addMenuAction(s->arrange, "actionAlignCueBottom",  tr("靠下對齊"),     [s]() { s->align(State::Bottom); }),
        addMenuAction(s->arrange, "actionDistributeCueX",  tr("水平等距分布"), [s]() { s->align(State::SpaceX); }),
        addMenuAction(s->arrange, "actionDistributeCueY",  tr("垂直等距分布"), [s]() { s->align(State::SpaceY); })
    };

    trackMenu->addSeparator();
    s->trackStyle = addMenuAction(trackMenu, "actionTrackStyle", tr("軌道樣式…"),
                                  [s]() { s->editStyles(State::Track); });

    const auto addTrackFlagAction = [this, s, trackMenu](const char *name, const QString &label, int flag) {
        QAction *action = trackMenu->addAction(label);
        action->setObjectName(QLatin1String(name));
        action->setCheckable(true);
        connect(action, &QAction::triggered, this,
                [s, flag](bool checked) { s->changeTrackFlag(flag, checked); });
        return action;
    };
    s->trackVisible = addTrackFlagAction("actionTrackVisible", tr("預覽顯示軌道"), 0);
    s->trackLocked  = addTrackFlagAction("actionTrackLocked", tr("鎖定軌道"), 1);
    s->trackExport  = addTrackFlagAction("actionTrackExportEnabled", tr("影片輸出軌道"), 2);

    s->preview.installEventFilter(this);
    connect(&s->preview, &VideoPreviewWidget::guidesChanged, this, [this]() {
        cancelGesture();
        updateActions();
    });
    connect(&s->preview, &VideoPreviewWidget::geometryChanged, this, [this, s]() {
        if (s->gesture && s->gesture->area != s->preview.videoRect()) {
            cancelGesture();
        }
        updateActions();
    });
    connect(window.player, &QMediaPlayer::playbackStateChanged, this,
            [this](QMediaPlayer::PlaybackState playbackState) {
        if (playbackState == QMediaPlayer::PlayingState) {
            cancelGesture();
        }
    });
    connect(window.history, &QUndoStack::indexChanged, this, [this]() { cancelGesture(); });

    updateActions();
}

SubtitleEditor::~SubtitleEditor() = default;

void SubtitleEditor::attachQuickBar(QToolBar *toolbar, QAction *beforeAction)
{
    state->buildQuickBar(this, toolbar, beforeAction);
}

void SubtitleEditor::cancelGesture()
{
    state->finishGesture(false);
}

bool SubtitleEditor::gestureActive() const
{
    return state->gesture.has_value();
}

qint64 SubtitleEditor::previewTime() const
{
    return state->frozen;
}

void SubtitleEditor::updateActions()
{
    state->updateActions();
}

void SubtitleEditor::selectionChanged()
{
    if (state->gesture && state->gesture->selection != state->w.selectedCueIds()) {
        cancelGesture();
    }
}

RenderCaption SubtitleEditor::caption(const SubtitleItem &cue, const SubtitleTrack &track) const
{
    const auto cueDraft = state->draftCues.constFind(cue.id);
    const SubtitleItem &effectiveCue = (cueDraft == state->draftCues.cend()) ? cue : cueDraft.value();
    const SubtitleTrack &effectiveTrack =
        (state->draftTrack && state->draftTrack->id == track.id) ? *state->draftTrack : track;
    const SubtitleStyle &effectiveBase =
        state->draftProject ? *state->draftProject : state->w.projectStyle;
    return SubtitleRenderer::resolve(effectiveCue, effectiveTrack, effectiveBase,
                                     subtitleTrackColor(track.id));
}

bool SubtitleEditor::eventFilter(QObject *object, QEvent *event)
{
    State &s = *state;
    if (object != &s.preview) {
        return false;
    }

    switch (event->type()) {
    case QEvent::FocusOut:
    case QEvent::Hide:
    case QEvent::WindowDeactivate:
    case QEvent::UngrabMouse:
    case QEvent::Resize:
        cancelGesture();
        return false;
    default:
        break;
    }

    if (!s.canEditVisual()) {
        return false;
    }

    if (event->type() == QEvent::ContextMenu) {
        const auto &contextEvent = *static_cast<QContextMenuEvent *>(event);
        const VideoPreviewWidget::Hit hit = s.preview.hitCaption(contextEvent.pos());
        if (hit.id != 0) {
            s.context(contextEvent.globalPos(), hit.id);
            return true;
        }
    }

    if (event->type() == QEvent::MouseButtonDblClick) {
        const auto &mouse = *static_cast<QMouseEvent *>(event);
        const VideoPreviewWidget::Hit hit = s.preview.hitCaption(mouse.position());
        if (mouse.button() == Qt::LeftButton && hit.id != 0 && hit.handle == Handle::Body) {
            cancelGesture();
            s.w.selectCueId(hit.id);
            s.w.editSubtitleById(hit.id);
            return true;
        }
    }

    if (event->type() == QEvent::MouseButtonPress) {
        const auto &mouse = *static_cast<QMouseEvent *>(event);
        if (mouse.button() != Qt::LeftButton) {
            return false;
        }
        s.preview.setFocus(Qt::MouseFocusReason);
        const VideoPreviewWidget::Hit hit = s.preview.hitCaption(mouse.position());
        const bool toggle = mouse.modifiers().testFlag(Qt::ControlModifier);
        s.w.selectCueId(hit.id, toggle, hit.id != 0);
        if (hit.id != 0 && !toggle) {
            s.startGesture(mouse, hit);
        }
        return true;
    }

    if (event->type() == QEvent::MouseMove) {
        const auto &mouse = *static_cast<QMouseEvent *>(event);
        if (s.gesture) {
            s.updateGesture(mouse);
            return true;
        }
        const VideoPreviewWidget::Hit hit = s.preview.hitCaption(mouse.position());
        const Qt::CursorShape cursor = (hit.id == 0)
            ? Qt::ArrowCursor
            : ((hit.handle == Handle::Body)
                ? Qt::SizeAllCursor
                : ((hit.handle == Handle::LeftEdge || hit.handle == Handle::RightEdge)
                    ? Qt::SizeHorCursor
                    : ((hit.handle == Handle::TopLeft || hit.handle == Handle::BottomRight)
                        ? Qt::SizeFDiagCursor
                        : Qt::SizeBDiagCursor)));
        s.preview.setCursor(cursor);
    }

    if (event->type() == QEvent::MouseButtonRelease && s.gesture) {
        const auto &mouse = *static_cast<QMouseEvent *>(event);
        if (mouse.button() == Qt::LeftButton) {
            s.updateGesture(mouse);
            const quint64 singleClickId =
                (s.gesture && !s.gesture->moved) ? s.gesture->hit.id : quint64(0);
            s.finishGesture(true);
            if (singleClickId != 0) {
                s.w.selectCueId(singleClickId);
            }
            return true;
        }
    }

    if (event->type() == QEvent::KeyPress) {
        const auto &key = *static_cast<QKeyEvent *>(event);
        if (key.key() == Qt::Key_Escape && s.gesture) {
            cancelGesture();
            return true;
        }
        if (key.key() == Qt::Key_Delete) {
            cancelGesture();
            s.w.removeSubtitle();
            return true;
        }
        if (key.modifiers() & (Qt::ControlModifier | Qt::MetaModifier | Qt::AltModifier)) {
            return false;
        }
        if (s.gesture) {
            return false;
        }

        QPointF direction;
        switch (key.key()) {
        case Qt::Key_Left:  direction.setX(-1.0); break;
        case Qt::Key_Right: direction.setX(1.0);  break;
        case Qt::Key_Up:    direction.setY(-1.0); break;
        case Qt::Key_Down:  direction.setY(1.0);  break;
        default:            return false;
        }
        s.nudge(direction, key.modifiers().testFlag(Qt::ShiftModifier) ? 10.0 : 1.0);
        return true;
    }

    return false;
}
