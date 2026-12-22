#pragma once
#include <QSizePolicy>
#include <QPoint>
#include <QSize>
#include <QRect>

#include <QWidget>
#include <QResizeEvent>

// Fit the preview into both available dimensions, independently of media size hints.
class AspectRatioWidget : public QWidget
{
public:
    explicit AspectRatioWidget(QWidget *parent = nullptr) : QWidget(parent) {
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }
    static QRect fitRect(const QRect &area, const QSize &source) {
        const QSize fitted = source.isEmpty() ? area.size() : source.scaled(area.size(), Qt::KeepAspectRatio);
        return QRect(QPoint(area.x()+(area.width()-fitted.width())/2, area.y()+(area.height()-fitted.height())/2), fitted);
    }
    void setContent(QWidget *content) {
        content_ = content;
        content_->setParent(this);
        fitContent();
    }
protected:
    void resizeEvent(QResizeEvent *event) override {
        QWidget::resizeEvent(event);
        fitContent();
    }
private:
    void fitContent() {
        if (!content_) return;
        QSize fitted = QSize(16, 9);
        fitted.scale(contentsRect().size(), Qt::KeepAspectRatio);
        const QRect area = contentsRect();
        content_->setGeometry(QRect(QPoint(area.x() + (area.width() - fitted.width()) / 2,
                                          area.y() + (area.height() - fitted.height()) / 2), fitted));
    }
    QWidget *content_ = nullptr;
};
