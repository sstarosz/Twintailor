#include "Icons.h"

#include <QFont>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QToolButton>

namespace twintailor::ui {

namespace {

// Strokes and fills on the 24-unit grid. Each icon is a few of these.
struct Pen {
    QPainter& p;
    QColor colour;
    void line(QPointF a,
              QPointF b) {
        p.drawLine(a, b);
    }
    void lines(std::initializer_list<QPointF> points) {
        QPainterPath path;
        bool first = true;
        for (const QPointF point : points) {
            if (first) {
                path.moveTo(point);
            } else {
                path.lineTo(point);
            }
            first = false;
        }
        p.drawPath(path);
    }
    void dashed(QPointF a,
                QPointF b) {
        QPen pen = p.pen();
        pen.setDashPattern({1.5, 1.5});
        p.save();
        p.setPen(pen);
        p.drawLine(a, b);
        p.restore();
    }
    void dot(QPointF at,
             double radius) {
        p.save();
        p.setBrush(colour);
        p.drawEllipse(at, radius, radius);
        p.restore();
    }
    void filled(std::initializer_list<QPointF> points) {
        const QPolygonF shape(points);
        p.save();
        p.setBrush(colour);
        p.setPen(Qt::NoPen);
        p.drawPolygon(shape);
        p.restore();
    }
};

void draw(Icon which,
          Pen& d) {
    QPainter& p = d.p;
    switch (which) {
    case Icon::Select: d.lines({{5, 3}, {11, 20}, {13, 13}, {20, 11}, {5, 3}}); break;
    case Icon::Move:  // four arrows out from the middle
        d.line({12, 3}, {12, 21});
        d.line({3, 12}, {21, 12});
        d.lines({{9, 6}, {12, 3}, {15, 6}});
        d.lines({{9, 18}, {12, 21}, {15, 18}});
        d.lines({{6, 9}, {3, 12}, {6, 15}});
        d.lines({{18, 9}, {21, 12}, {18, 15}});
        break;
    case Icon::Rotate: {  // a ring nearly closed, with an arrow head
        QPainterPath around;
        around.moveTo(19.5, 9);
        around.arcTo(QRectF(4, 4, 16, 16), 20, 290);
        p.drawPath(around);
        d.lines({{15.5, 4.5}, {19.5, 9}, {21, 3.5}});
        break;
    }
    case Icon::Scale:  // a small box, a big one, an arrow from the one to the other
        p.drawRect(QRectF(3, 13, 8, 8));
        p.drawRect(QRectF(3, 3, 18, 18));
        d.line({10, 14}, {18, 6});
        d.lines({{13, 6}, {18, 6}, {18, 11}});
        break;
    case Icon::Rectangle: p.drawRoundedRect(QRectF(4, 6, 16, 12), 1, 1); break;
    case Icon::Circle: p.drawEllipse(QPointF(12, 12), 8, 8); break;
    case Icon::Ring: {
        QPainterPath ring;
        ring.moveTo(3, 9);
        ring.cubicTo(8, 4, 16, 4, 21, 9);
        ring.lineTo(16.5, 13.5);
        ring.cubicTo(14, 11, 10, 11, 7.5, 13.5);
        ring.closeSubpath();
        p.drawPath(ring);
        break;
    }
    case Icon::Point:
        d.line({3, 16}, {21, 16});
        d.dot({12, 16}, 3);
        d.line({12, 4}, {12, 10});
        d.line({9, 7}, {15, 7});
        break;
    case Icon::Dart:
        d.lines({{3, 6}, {9, 6}, {12, 20}, {15, 6}, {21, 6}});
        d.dashed({12, 6}, {12, 16});
        break;
    case Icon::Curve: {  // an arc, with the circle in its middle
        QPainterPath curve;
        curve.moveTo(4, 18);
        curve.arcTo(QRectF(4, 6, 16, 24), 180, -180);
        p.drawPath(curve);
        p.drawEllipse(QPointF(12, 6), 1.8, 1.8);
        break;
    }
    case Icon::FreeCurve: {  // a free curve, with its two handles
        QPainterPath curve;
        curve.moveTo(4, 18);
        curve.cubicTo(6, 4, 18, 20, 20, 6);
        p.drawPath(curve);
        d.line({4, 18}, {6, 7});
        d.line({20, 6}, {18, 17});
        p.drawEllipse(QPointF(6, 7), 1.5, 1.5);
        p.drawEllipse(QPointF(18, 17), 1.5, 1.5);
        break;
    }
    case Icon::Line:
        d.line({5, 19}, {19, 5});
        p.drawEllipse(QPointF(5, 19), 2, 2);
        p.drawEllipse(QPointF(19, 5), 2, 2);
        break;
    case Icon::Mirror:
        d.dashed({12, 3}, {12, 21});
        d.lines({{9, 6}, {4, 6}, {4, 18}, {9, 18}});
        d.lines({{15, 6}, {20, 6}, {20, 18}, {15, 18}});
        break;
    case Icon::Pleats: d.lines({{3, 17}, {9, 7}, {9, 17}, {15, 7}, {15, 17}, {21, 7}}); break;  // knife pleats seen from above
    case Icon::Crease:
        d.lines({{3, 17}, {12, 12}, {21, 17}});
        d.dashed({12, 3}, {12, 21});
        break;  // a sheet folded along a line, seen from the end
    case Icon::Cut:
        p.drawEllipse(QPointF(6, 18), 3, 3);
        p.drawEllipse(QPointF(18, 18), 3, 3);
        d.line({8, 16}, {20, 4});
        d.line({16, 16}, {4, 4});
        break;
    case Icon::Split:
        p.drawRect(QRectF(3, 5, 7, 14));
        p.drawRect(QRectF(14, 5, 7, 14));
        break;
    case Icon::Twist:  // two edges whose ends cross over: a seam sewn start to start
        d.line({4, 6}, {20, 18});
        d.line({4, 18}, {20, 6});
        d.lines({{15, 6}, {20, 6}, {20, 11}});
        d.lines({{15, 18}, {20, 18}, {20, 13}});
        break;
    case Icon::Sew:
        d.line({4, 7}, {20, 7});
        d.line({4, 17}, {20, 17});
        for (const double x : {8.0, 12.0, 16.0}) {
            d.dashed({x, 7}, {x, 17});
        }
        break;
    case Icon::SewSeveral:  // one edge sewn to two
        d.line({3, 7}, {11, 7});
        d.line({13, 7}, {21, 7});
        d.line({3, 17}, {21, 17});
        for (const double x : {6.0, 9.0, 15.0, 18.0}) {
            d.dashed({x, 7}, {x, 17});
        }
        break;
    case Icon::Measure:  // a tape's strip with its marks
        p.drawRoundedRect(QRectF(2.5, 8, 19, 8), 1, 1);
        for (const double x : {6.0, 10.0, 14.0, 18.0}) {
            d.line({x, 8}, {x, 12});
        }
        break;
    case Icon::MeasureAlong: {  // a tape laid over a curve, with a mark at each end
        QPainterPath over;
        over.moveTo(4, 17);
        over.cubicTo(8, 4, 15, 20, 20, 7);
        p.drawPath(over);
        p.drawEllipse(QPointF(4, 17), 1.8, 1.8);
        p.drawEllipse(QPointF(20, 7), 1.8, 1.8);
        break;
    }
    case Icon::Undo:
        d.lines({{9, 14}, {4, 9}, {9, 4}});
        {
            QPainterPath back;
            back.moveTo(4, 9);
            back.lineTo(15, 9);
            back.arcTo(QRectF(10, 9, 10, 10), 90, -180);
            back.lineTo(12, 19);
            p.drawPath(back);
        }
        break;
    case Icon::Redo:
        d.lines({{15, 14}, {20, 9}, {15, 4}});
        {
            QPainterPath on;
            on.moveTo(20, 9);
            on.lineTo(9, 9);
            on.arcTo(QRectF(4, 9, 10, 10), 90, 180);
            on.lineTo(12, 19);
            p.drawPath(on);
        }
        break;
    case Icon::Play: d.filled({{7, 4}, {7, 20}, {20, 12}}); break;
    case Icon::Pause:
        p.fillRect(QRectF(6, 4, 4.5, 16), d.colour);
        p.fillRect(QRectF(13.5, 4, 4.5, 16), d.colour);
        break;
    case Icon::Reset: {  // the reset arrow round two panels: all the cloth
        QPainterPath around;
        around.moveTo(7, 5.8);
        around.arcTo(QRectF(4, 4, 16, 16), 125, 305);
        p.drawPath(around);
        d.lines({{4, 4}, {4, 9}, {9, 9}});
        p.drawRect(QRectF(8.5, 10, 3, 5));
        p.drawRect(QRectF(12.5, 10, 3, 5));
        break;
    }
    case Icon::ResetSelected: {  // the reset arrow round one panel, filled in the colour of what is selected
        QPainterPath around;
        around.moveTo(7, 5.8);
        around.arcTo(QRectF(4, 4, 16, 16), 125, 305);
        p.drawPath(around);
        d.lines({{4, 4}, {4, 9}, {9, 9}});
        p.fillRect(QRectF(9.5, 9.5, 5, 5), theme::selected);
        break;
    }
    case Icon::Body:
        p.drawEllipse(QPointF(12, 5), 3, 3);
        d.lines({{8, 10}, {16, 10}, {15, 21}, {9, 21}, {8, 10}});
        break;
    case Icon::Mesh:
        p.drawRect(QRectF(3, 3, 18, 18));
        d.line({3, 3}, {21, 21});
        d.line({12, 3}, {12, 21});
        d.line({3, 12}, {21, 12});
        break;
    case Icon::Lengths:
        d.line({3, 12}, {21, 12});
        d.line({3, 8}, {3, 16});
        d.line({21, 8}, {21, 16});
        break;
    case Icon::NewFile:
        d.lines({{14, 3}, {6, 3}, {6, 21}, {19, 21}, {19, 8}, {14, 3}, {14, 8}, {19, 8}});
        break;            // a sheet with a corner turned
    case Icon::OpenFile:  // a folder with its front let down
        d.lines({{3, 19}, {3, 5}, {9, 5}, {11, 8}, {19, 8}, {19, 11}});
        d.lines({{3, 19}, {6, 11}, {22, 11}, {19, 19}, {3, 19}});
        break;
    case Icon::SaveFile:  // a floppy disk
        d.lines({{4, 4}, {17, 4}, {20, 7}, {20, 20}, {4, 20}, {4, 4}});
        d.lines({{8, 4}, {8, 9}, {15, 9}, {15, 4}});
        p.drawRect(QRectF(7, 13, 10, 7));
        break;
    case Icon::SetLength:  // an edge made longer: two arrows out from its middle
        d.line({3, 12}, {21, 12});
        d.line({12, 7}, {12, 17});
        d.lines({{7, 8}, {3, 12}, {7, 16}});
        d.lines({{17, 8}, {21, 12}, {17, 16}});
        break;
    case Icon::SpaceOnly:  // a view with a cube in it
        p.drawRoundedRect(QRectF(3, 4, 18, 16), 1, 1);
        d.lines({{12, 7}, {17, 9.5}, {17, 14.5}, {12, 17}, {7, 14.5}, {7, 9.5}, {12, 7}});
        d.lines({{7, 9.5}, {12, 12}, {17, 9.5}});
        d.line({12, 12}, {12, 17});
        break;
    case Icon::TableOnly:  // a view with a pattern piece in it
        p.drawRoundedRect(QRectF(3, 4, 18, 16), 1, 1);
        d.lines({{8, 8}, {16, 8}, {16, 16}, {11, 16}, {8, 13}, {8, 8}});
        break;
    case Icon::SideBySide:
        p.drawRoundedRect(QRectF(3, 4, 18, 16), 1, 1);
        d.line({12, 4}, {12, 20});
        break;
    case Icon::Stacked:
        p.drawRoundedRect(QRectF(3, 4, 18, 16), 1, 1);
        d.line({3, 12}, {21, 12});
        break;
    case Icon::Eye: {
        QPainterPath eye;
        eye.moveTo(2, 12);
        eye.cubicTo(6, 5, 18, 5, 22, 12);
        eye.cubicTo(18, 19, 6, 19, 2, 12);
        p.drawPath(eye);
        p.drawEllipse(QPointF(12, 12), 3, 3);
        break;
    }
    case Icon::Active: {  // a power sign: a ring open at the top, and a stroke through the opening
        QPainterPath ring;
        ring.moveTo(8, 6);
        ring.arcTo(QRectF(4, 5, 16, 16), 120, 300);
        p.drawPath(ring);
        d.line({12, 2}, {12, 11});
        break;
    }
    case Icon::Problem:  // a warning sign: a triangle with an exclamation mark
        d.lines({{12, 3}, {22, 20}, {2, 20}, {12, 3}});
        d.line({12, 9}, {12, 14});
        d.dot({12, 17}, 0.5);
        break;
    case Icon::PanelMode:  // a panel taken whole
        d.filled({{5, 6}, {19, 4}, {20, 19}, {4, 17}});
        break;
    case Icon::CornerMode:  // one corner of a panel, taken by itself
        d.line({7, 6}, {19, 4});
        d.line({19, 4}, {20, 19});
        d.line({7, 18}, {20, 19});
        d.line({7, 6}, {7, 18});
        d.filled({{3.5, 2.5}, {10.5, 2.5}, {10.5, 9.5}, {3.5, 9.5}});
        break;
    case Icon::EdgeMode:  // one edge of a panel, taken by itself
        d.line({5, 6}, {19, 4});
        d.line({5, 6}, {4, 17});
        d.line({4, 17}, {20, 19});
        d.filled({{17.5, 4}, {21, 3.5}, {22, 19}, {18.5, 19}});
        break;
    case Icon::SeamMode:  // a seam: a line with stitches across it
        d.line({3, 12}, {21, 12});
        for (const double x : {7.0, 12.0, 17.0}) {
            d.line({x - 2, 7}, {x + 2, 17});
        }
        break;
    case Icon::Freeze:  // a snowflake: three bars across each other, each with a barb at both ends
        for (const double angle : {0.0, 60.0, 120.0}) {
            p.save();
            p.translate(12, 12);
            p.rotate(angle);
            d.line({0, -9.5}, {0, 9.5});
            d.lines({{-3, -8.5}, {0, -5.5}, {3, -8.5}});
            d.lines({{-3, 8.5}, {0, 5.5}, {3, 8.5}});
            p.restore();
        }
        break;
    case Icon::Inactive:
        p.drawEllipse(QPointF(12, 12), 8, 8);
        d.line({6.5, 17.5}, {17.5, 6.5});
        break;
    case Icon::Solid:  // the body filled in
        d.dot({12, 5}, 3);
        d.filled({{8, 10}, {16, 10}, {15, 21}, {9, 21}});
        break;
    case Icon::SeeThrough:  // the body in broken lines
        d.dashed({8, 10}, {16, 10});
        d.dashed({16, 10}, {15, 21});
        d.dashed({15, 21}, {9, 21});
        d.dashed({9, 21}, {8, 10});
        {
            QPen broken = p.pen();
            broken.setDashPattern({1.5, 1.5});
            p.save();
            p.setPen(broken);
            p.drawEllipse(QPointF(12, 5), 3, 3);
            p.restore();
        }
        break;
    case Icon::EyeShut: {
        QPainterPath lid;
        lid.moveTo(2, 11);
        lid.cubicTo(6, 17, 18, 17, 22, 11);
        p.drawPath(lid);
        d.line({3, 3}, {21, 21});
        break;
    }
    case Icon::Lock:
        p.drawRoundedRect(QRectF(5, 11, 14, 10), 1, 1);
        {
            QPainterPath shackle;
            shackle.moveTo(8, 11);
            shackle.lineTo(8, 7);
            shackle.arcTo(QRectF(8, 3, 8, 8), 180, -180);
            shackle.lineTo(16, 11);
            p.drawPath(shackle);
        }
        break;
    case Icon::Plus:
        d.line({12, 5}, {12, 19});
        d.line({5, 12}, {19, 12});
        break;
    case Icon::Rename:
        d.lines({{4, 20}, {5, 15}, {16, 4}, {20, 8}, {9, 19}, {4, 20}});
        d.line({13, 7}, {17, 11});
        break;  // a pencil
    case Icon::Copy:
        p.drawRoundedRect(QRectF(8, 8, 12, 12), 1, 1);
        d.lines({{4, 16}, {4, 4}, {16, 4}});
        break;
    case Icon::Instance:
        p.drawRect(QRectF(4, 4, 10, 10));
        p.drawRect(QRectF(10, 10, 10, 10));
        break;
    case Icon::Delete:
        d.line({4, 7}, {20, 7});
        d.lines({{9, 7}, {9, 4}, {15, 4}, {15, 7}});
        d.lines({{6, 7}, {7, 20}, {17, 20}, {18, 7}});
        break;
    case Icon::Folder: d.lines({{3, 7}, {10, 7}, {12, 9}, {21, 9}, {21, 19}, {3, 19}, {3, 7}}); break;
    case Icon::FormulaToNumber: {  // f(x) above, and an arrow to 39 under it
        QFont font = d.p.font();
        font.setPixelSize(10);
        font.setBold(true);
        d.p.setFont(font);
        font.setItalic(true);
        d.p.save();
        d.p.setFont(font);
        d.p.drawText(QRectF(0, 0, 24, 12), Qt::AlignCenter, QStringLiteral("f(x)"));
        d.p.restore();
        d.p.save();
        d.p.setPen(QPen(d.colour, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        d.line({2, 18}, {8, 18});
        d.lines({{6, 16}, {8, 18}, {6, 20}});
        d.p.restore();
        d.p.drawText(QRectF(9, 12, 15, 12), Qt::AlignCenter, QStringLiteral("39"));
    } break;
    case Icon::Fabric:  // a swatch, its side cut with pinking shears
        d.lines({{18, 5}, {4, 5}, {4, 19}, {18, 19}, {20, 17}, {18, 15}, {20, 13}, {18, 11}, {20, 9}, {18, 7}, {18, 5}});
        break;
    }
}

}  // namespace

namespace {

QPixmap picture(Icon which,
                int size,
                QColor colour) {
    QPixmap pixmap(size, size);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(size / 24.0, size / 24.0);
    const QPen pen(colour, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);
    Pen d{painter, colour};
    draw(which, d);
    return pixmap;
}

}  // namespace

QIcon icon(Icon which,
           QColor colour) {
    QIcon made;
    // Drawn at the sizes the window asks for, so it is sharp on a 4K screen too.
    for (const int size : {16, 24, 32, 48, 64}) {
        made.addPixmap(picture(which, size, colour));
        // Switched off: grey and faint, so that it is not taken for one that can be clicked. Faded as a whole,
        // or lines that cross would show darker where they do.
        QPixmap off(size, size);
        off.fill(Qt::transparent);
        QPainter painter(&off);
        painter.setOpacity(0.35);
        painter.drawPixmap(0, 0, picture(which, size, theme::quiet));
        painter.end();
        made.addPixmap(off, QIcon::Disabled);
    }
    return made;
}

QIcon swatch(QColor colour) {
    QPixmap picture(64, 64);
    picture.fill(Qt::transparent);
    QPainter painter(&picture);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(theme::quiet, 4));
    painter.setBrush(colour);
    painter.drawRoundedRect(QRectF(8, 8, 48, 48), 8, 8);
    painter.end();
    return picture;
}

QToolButton* smallButton(Icon which,
                         QColor colour,
                         const QString& tip,
                         QWidget* parent) {
    auto* button = new QToolButton(parent);
    button->setIcon(icon(which, colour));
    button->setToolTip(tip);
    button->setAutoRaise(true);
    return button;
}

}  // namespace twintailor::ui
