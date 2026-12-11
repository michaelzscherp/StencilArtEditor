#include "toolicons.h"

#include <QApplication>
#include <QIconEngine>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmap>

namespace artgui {
namespace {

class ToolIconEngine : public QIconEngine {
public:
    explicit ToolIconEngine(ToolIcon icon) : m_icon(icon) {}
    QIconEngine *clone() const override { return new ToolIconEngine(m_icon); }

    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
    {
        QPixmap result(size);
        result.fill(Qt::transparent);
        QPainter painter(&result);
        paint(&painter, QRect(QPoint(0, 0), size), mode, state);
        return result;
    }

    void paint(QPainter *p, const QRect &rect, QIcon::Mode mode, QIcon::State) override
    {
        const auto group = mode == QIcon::Disabled ? QPalette::Disabled : QPalette::Active;
        const QColor ink = QApplication::palette().color(group, QPalette::ButtonText);
        QColor wash = ink;
        wash.setAlphaF(0.15);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const qreal scale = qMin(rect.width(), rect.height()) / 24.0;
        p->translate(rect.x() + rect.width() / 2.0 - 12 * scale,
                     rect.y() + rect.height() / 2.0 - 12 * scale);
        p->scale(scale, scale);
        p->setPen(QPen(ink, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->setBrush(Qt::NoBrush);
        switch (m_icon) {
        case ToolIcon::Import:
        case ToolIcon::Export: {
            p->drawPolyline(QPolygonF{{4, 15}, {4, 21}, {20, 21}, {20, 15}});
            p->drawLine(QPointF(12, 3), QPointF(12, 15));
            p->drawPolyline(m_icon == ToolIcon::Import ? QPolygonF{{8, 11}, {12, 15}, {16, 11}} :
                                                                       QPolygonF{{8, 7}, {12, 3}, {16, 7}});
            break;
        }
        case ToolIcon::Undo:
        case ToolIcon::Redo: {
            if (m_icon == ToolIcon::Redo) { p->translate(24, 0); p->scale(-1, 1); }
            QPainterPath curve;
            curve.moveTo(4, 9);
            curve.lineTo(13, 9);
            curve.cubicTo(18, 9, 21, 12, 21, 18);
            p->drawPath(curve);
            p->drawPolyline(QPolygonF{{8, 4}, {3, 9}, {8, 14}});
            break;
        }
        case ToolIcon::LinearGradient: {
            QLinearGradient gradient(3, 12, 21, 12);
            gradient.setColorAt(0, wash);
            gradient.setColorAt(1, ink);
            p->setBrush(gradient);
            p->drawRoundedRect(QRectF(3, 3, 18, 18), 2, 2);
            break;
        }
        case ToolIcon::RadialGradient: {
            QRadialGradient gradient(QPointF(12, 12), 9);
            gradient.setColorAt(0, ink);
            gradient.setColorAt(1, wash);
            p->setBrush(gradient);
            p->drawEllipse(QRectF(3, 3, 18, 18));
            break;
        }
        case ToolIcon::ColorFill: {
            QPainterPath drop;
            drop.moveTo(12, 3);
            drop.cubicTo(9, 7, 5, 11, 5, 15);
            drop.cubicTo(5, 23, 19, 23, 19, 15);
            drop.cubicTo(19, 11, 15, 7, 12, 3);
            p->setBrush(wash);
            p->drawPath(drop);
            p->drawArc(QRectF(8, 12, 8, 6), 180 * 16, 90 * 16);
            break;
        }
        case ToolIcon::Passepartout: {
            QPainterPath border;
            border.addRect(QRectF(2, 3, 20, 18));
            border.addRect(QRectF(6, 7, 12, 10));
            p->setBrush(wash);
            p->drawPath(border);
            break;
        }
        case ToolIcon::GradientPlacement:
            p->drawLine(QPointF(5, 19), QPointF(19, 5));
            p->setBrush(QApplication::palette().color(group, QPalette::Button));
            p->drawRect(QRectF(2, 16, 6, 6));
            p->drawEllipse(QRectF(16, 2, 6, 6));
            break;
        case ToolIcon::Stencil:
            p->save();
            p->setClipRect(QRectF(3, 4, 18, 16));
            for (int x = -12; x < 25; x += 5)
                p->drawLine(QPointF(x, 21), QPointF(x + 16, 3));
            p->restore();
            p->drawRoundedRect(QRectF(2, 3, 20, 18), 2, 2);
            break;
        case ToolIcon::History:
            p->drawLine(QPointF(5, 5), QPointF(5, 19));
            p->setBrush(QApplication::palette().color(group, QPalette::Button));
            for (int y : {5, 12, 19}) {
                p->drawEllipse(QPointF(5, y), 2, 2);
                p->drawLine(QPointF(11, y), QPointF(21, y));
            }
            break;
        case ToolIcon::FitCanvas:
            p->drawPolyline(QPolygonF{{3, 8}, {3, 3}, {8, 3}});
            p->drawPolyline(QPolygonF{{16, 3}, {21, 3}, {21, 8}});
            p->drawPolyline(QPolygonF{{3, 16}, {3, 21}, {8, 21}});
            p->drawPolyline(QPolygonF{{16, 21}, {21, 21}, {21, 16}});
            p->drawRect(QRectF(8, 8, 8, 8));
            break;
        case ToolIcon::Dither:
            p->setPen(Qt::NoPen);
            p->setBrush(ink);
            for (int y = 0; y < 4; ++y)
                for (int x = 0; x < 4; ++x)
                    if (x < 2 || (x + y) % 2 == 0) p->drawRect(QRectF(3 + x * 5, 3 + y * 5, 3, 3));
            break;
        case ToolIcon::DistortStencil: {
            // A stencil sheet in perspective with its four corner handles.
            const QPolygonF sheet{{7, 4}, {17, 4}, {21, 20}, {3, 20}};
            p->save();
            QPainterPath clip;
            clip.addPolygon(sheet);
            p->setClipPath(clip);
            p->setPen(QPen(ink, 1.2));
            for (qreal t : {0.25, 0.5, 0.75})
                p->drawLine(QPointF(7 + 10 * t, 4), QPointF(3 + 18 * t, 20));
            p->restore();
            p->drawPolygon(sheet);
            p->setBrush(QApplication::palette().color(group, QPalette::Button));
            p->setPen(QPen(ink, 1.3));
            for (const auto &corner : sheet)
                p->drawRect(QRectF(corner - QPointF(2, 2), QSizeF(4, 4)));
            break;
        }
        case ToolIcon::ColorDots:
            p->setBrush(wash);
            p->drawEllipse(QRectF(7, 2, 10, 10));
            p->drawEllipse(QRectF(2, 11, 10, 10));
            p->drawEllipse(QRectF(12, 11, 10, 10));
            break;
        }
        p->restore();
    }

private:
    ToolIcon m_icon;
};

} // namespace

QIcon toolIcon(ToolIcon icon) { return QIcon(new ToolIconEngine(icon)); }

} // namespace artgui
