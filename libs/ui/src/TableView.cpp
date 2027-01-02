#include "twintailor/ui/TableView.h"

#include <QElapsedTimer>
#include <QFontMetricsF>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLineEdit>
#include <QLineF>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointF>
#include <QPolygonF>
#include <QWheelEvent>
#include <algorithm>
#include <array>
#include <cmath>
#include <concepts>
#include <optional>
#include <type_traits>
#include <utility>
#include <vector>

#include "twintailor/cloth/Scene.h"
#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Fields.h"
#include "twintailor/core/Find.h"
#include "twintailor/core/Text.h"
#include "twintailor/core/Units.h"
#include "twintailor/session/Drafting.h"
#include "twintailor/session/DrawingCommands.h"
#include "twintailor/session/Lengths.h"
#include "twintailor/session/Locks.h"
#include "twintailor/session/TablePanels.h"
#include "twintailor/session/Tools.h"
#include "twintailor/sim/Mesh.h"
#include "twintailor/ui/LengthCard.h"
#include "twintailor/ui/NameCard.h"
#include "twintailor/ui/Theme.h"
#include "twintailor/ui/ValueField.h"
#include "Icons.h"

namespace twintailor::ui {

using session::Tool;

namespace {

// A thick smoothed line is slow when it is long and drawn as one polygon or
// polyline, or with round caps: 10 ms for the four sides of a panel that fills
// a 4K table. The same segments drawn one by one with square caps (which also
// fill the outer corner where two meet) cost a twentieth of that. A pen with
// round caps is drawn so as well, flat, with a dot at each end and where the
// line turns: a long curved edge 6 px wide at 4K costs 0.3 ms that way, against
// 2.5 ms as a polyline and 1.4 ms as segments with round caps.
void strokeSegments(QPainter& painter,
                    const QPolygonF& points,
                    bool closed) {
    QVector<QLineF> segments;
    segments.reserve(points.size());
    for (qsizetype i = 1; i < points.size(); ++i) {
        segments.append(QLineF(points[i - 1], points[i]));
    }
    if (closed && points.size() > 2) {
        segments.append(QLineF(points.back(), points.front()));
    }
    const QPen pen = painter.pen();
    if (pen.capStyle() != Qt::RoundCap || pen.style() != Qt::SolidLine || segments.isEmpty()) {
        painter.drawLines(segments);
        return;
    }
    QPen flat = pen;
    flat.setCapStyle(Qt::FlatCap);
    painter.setPen(flat);
    painter.drawLines(segments);
    // Where one segment meets the next at more than a few degrees, a flat cap leaves a notch on the outer side.
    QVector<QPointF> dots;
    if (!closed) {
        dots << segments.front().p1() << segments.back().p2();
    }
    const auto turns = [](const QLineF& in, const QLineF& out) {
        const double lengths = in.length() * out.length();
        if (lengths <= 0.0) {
            return false;
        }
        const double cosine = (in.dx() * out.dx() + in.dy() * out.dy()) / lengths;
        return cosine < 0.985;  // about 10 degrees
    };
    for (qsizetype i = 1; i < segments.size(); ++i) {
        if (turns(segments[i - 1], segments[i])) {
            dots << segments[i].p1();
        }
    }
    if (closed && segments.size() > 2 && turns(segments.back(), segments.front())) {
        dots << segments.front().p1();
    }
    const QBrush brushBefore = painter.brush();
    painter.setPen(Qt::NoPen);
    painter.setBrush(pen.brush());
    const double radius = pen.widthF() / 2.0;
    for (const QPointF& dot : dots) {
        painter.drawEllipse(dot, radius, radius);
    }
    painter.setBrush(brushBefore);
    painter.setPen(pen);
}

constexpr double reach = 10.0;  // how close, in pixels, the pointer must be to take hold of something

double distance(QPointF a,
                QPointF b) {
    return std::hypot(a.x() - b.x(), a.y() - b.y());
}

double roundTo(double value,
               double step) {
    return std::round(value / step) * step;
}

// A place on a line on the screen, and the way the line goes there, as a unit step.
struct AlongLine {
    QPointF at;
    QPointF ahead;
};
// The place a share of the way along a line on the screen, by length (0 its start, 1 its end).
AlongLine placeAlong(const QPolygonF& line,
                     double share) {
    double total = 0.0;
    for (qsizetype i = 1; i < line.size(); ++i) {
        total += QLineF(line[i - 1], line[i]).length();
    }
    double left = total * share;
    for (qsizetype i = 1; i < line.size(); ++i) {
        const QLineF segment(line[i - 1], line[i]);
        if (segment.length() >= left && segment.length() > 0.0) {
            return {segment.pointAt(left / segment.length()), (line[i] - line[i - 1]) / segment.length()};
        }
        left -= segment.length();
    }
    return {line.isEmpty() ? QPointF() : line.back(), {}};
}
// A fold's angle written beside a place on its line, above and to the right of it, on a box of the table's colour,
// so that a longer label ("180° − 20° = 160°") is read over the lines it crosses. In the pen's colour.
void writeOnPlate(QPainter& p,
                  QPointF at,
                  const QString& text) {
    const QFontMetricsF metrics(p.font());
    QRectF box(at + QPointF(5.0, -5.0 - metrics.ascent()), QSizeF(metrics.horizontalAdvance(text), metrics.height()));
    box.adjust(-3.0, -1.0, 3.0, 1.0);
    p.fillRect(box, theme::table);
    p.drawText(box, Qt::AlignCenter, text);
}
// The same, with the middle of the words at `middle`.
void writeAround(QPainter& p,
                 QPointF middle,
                 const QString& text) {
    const QFontMetricsF metrics(p.font());
    writeOnPlate(p, middle + QPointF(-5.0 - metrics.horizontalAdvance(text) / 2.0, 5.0 + metrics.ascent() - metrics.height() / 2.0), text);
}
// What is said by the pointer, under it to the right.
void writeByPointer(QPainter& p,
                    QPointF pointer,
                    const QString& text) {
    writeOnPlate(p, pointer + QPointF(9.0, 27.0), text);
}
// Where a seam's part shows which way it runs: a notch across it a fifth of the way from where it starts. None on
// a part under 12 pixels on the screen.
std::optional<AlongLine> notchOf(const QPolygonF& line) {
    double total = 0.0;
    for (qsizetype i = 1; i < line.size(); ++i) {
        total += QLineF(line[i - 1], line[i]).length();
    }
    if (total < 12.0) {
        return std::nullopt;  // too short on the screen to show a way
    }
    return placeAlong(line, 0.2);
}

// Where a label stands beside `at`, on the side `outward` points to.
QRectF boxBeside(const QPainter& p,
                 QPointF at,
                 QPointF outward,
                 const QString& text) {
    const QSizeF size = QFontMetricsF(p.font()).size(0, text) + QSizeF(8, 4);
    const double away = size.height() * 0.8 + std::abs(outward.x()) * size.width() * 0.5;
    return {at + outward * away - QPointF(size.width() / 2, size.height() / 2), size};
}
// Takes the place for a label, unless another has it: two edges lying on top of each other would print one over the other.
bool takePlace(std::vector<QRectF>& taken,
               const QRectF& box) {
    if (std::ranges::any_of(taken, [&](const QRectF& other) { return other.intersects(box); })) {
        return false;
    }
    taken.push_back(box);
    return true;
}
void writeInBox(QPainter& p,
                const QRectF& box,
                int opacity,
                const QColor& colour,
                const QString& text) {
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(20, 21, 23, opacity));
    p.drawRoundedRect(box, 3, 3);
    p.setPen(colour);
    p.drawText(box, Qt::AlignCenter, text);
}

// The side of a line, on the screen, that a label goes on: the one that is up, or for a line that runs
// up the screen, the right one. `across` is the line's direction on the screen.
QPointF lineSideways(QPointF across) {
    const double size = std::hypot(across.x(), across.y());
    if (size < 1e-6) {
        return {0, -1};
    }
    QPointF side(across.y() / size, -across.x() / size);
    if (side.y() > 1e-9 || (std::abs(side.y()) <= 1e-9 && side.x() < 0.0)) {
        side = -side;
    }
    return side;
}

// Where a table point is, as a unit step away from the edge's panel: the right of the edge as it runs,
// since outlines go counter-clockwise.
QPointF stepAway(const TableView& view,
                 const Pattern& pattern,
                 const Edge& edge) {
    const Vec2 a = pattern.vertices[edge.start].position;
    const Vec2 b = pattern.vertices[edge.end].position;
    const double chord = std::max(std::hypot(b.x - a.x, b.y - a.y), 1e-9);
    const Vec2 middle = midpoint(pattern, edge);
    const QPointF from = view.toScreen(middle);
    const QPointF out = view.toScreen({middle.x + (b.y - a.y) / chord, middle.y - (b.x - a.x) / chord}) - from;
    return out / std::max(std::hypot(out.x(), out.y()), 1e-9);
}

// A panel's pattern turned and moved to where the table has it.
Pattern placedOnTable(const Pattern& own,
                      double angle,
                      Vec2 place) {
    Pattern pattern = turned(own, angle);
    const auto moved = [&](Vec2 v) { return v + place; };
    for (Vertex& v : pattern.vertices) {
        v.position = moved(v.position);
    }
    for (Edge& e : pattern.edges) {
        if (e.arc) {
            e.arc->center = moved(e.arc->center);
        }
        if (e.cubic) {
            e.cubic->control1 = moved(e.cubic->control1), e.cubic->control2 = moved(e.cubic->control2);
        }
    }
    for (InnerPoint& point : pattern.points) {
        point.position = moved(point.position);
    }
    for (InternalLine& line : pattern.lines) {
        line.start = moved(line.start), line.end = moved(line.end);
        if (line.cubic) {
            line.cubic->control1 = moved(line.cubic->control1), line.cubic->control2 = moved(line.cubic->control2);
        }
        for (Vec2& p : line.flat) {
            p = moved(p);
        }
    }
    for (SymmetryAxis& axis : pattern.axes) {
        axis.start = moved(axis.start), axis.end = moved(axis.end);
    }
    for (Pleat& pleat : pattern.pleats) {
        pleat.start = moved(pleat.start), pleat.end = moved(pleat.end), pleat.hipStart = moved(pleat.hipStart),
        pleat.hipEnd = moved(pleat.hipEnd), pleat.farStart = moved(pleat.farStart), pleat.farEnd = moved(pleat.farEnd),
        pleat.farMiddle = moved(pleat.farMiddle), pleat.centre = pleat.centre ? std::optional<Vec2>(moved(*pleat.centre)) : std::nullopt;
    }
    return pattern;
}

// The points of a line inside the panel, or of a pleat's fold, from its start to its end; empty where the panel has
// neither.
std::vector<Vec2> pointsOfLine(const Pattern& pattern,
                               LineRef name) {
    for (const InternalLine& line : pattern.lines) {
        if (line.name == name) {
            return linePoints(line);
        }
    }
    for (const Pleat& pleat : pattern.pleats) {
        const PleatLines through = linesOf(pleat);
        if (pleat.folds[0] == name && through.inPanel[0]) {
            return {through.fold.begin(), through.fold.end()};
        }
        if (pleat.folds[1] == name && through.inPanel[1]) {
            return {through.inner.begin(), through.inner.end()};
        }
    }
    return {};
}

// Whether a line has a crease to set: one of its own, or as a fold of a pleat.
bool hasCrease(const Pattern& pattern,
               LineRef name) {
    for (const InternalLine& line : pattern.lines) {
        if (line.name == name) {
            return line.fold.has_value();
        }
    }
    return std::ranges::any_of(pattern.pleats, [&](const Pleat& pleat) { return std::ranges::contains(pleat.folds, name); });
}

// A colour as a seam that is off has it: faded towards the table's colour, and solid, so that the panel's outline
// does not shine through it.
QColor fadedIfOff(const QColor& full,
                  bool on) {
    if (on) {
        return full;
    }
    const auto faded = [](int own, int table) { return (own * 2 + table * 3) / 5; };
    return {faded(full.red(), theme::table.red()), faded(full.green(), theme::table.green()), faded(full.blue(), theme::table.blue())};
}

// `colour` laid over `under` as if it let `share` of itself through, as one solid colour.
QColor solidOver(const QColor& under,
                 const QColor& colour,
                 double share) {
    const auto mixed = [&](int below, int above) { return static_cast<int>(std::lround(below + (above - below) * share)); };
    return {mixed(under.red(), colour.red()), mixed(under.green(), colour.green()), mixed(under.blue(), colour.blue())};
}

// `colour` as it is drawn over `cloth`: itself where it can be read there, else so much darker over a pale cloth,
// or lighter over a dark one, that it can. Their contrast is
// then 3 to 1, WCAG's least for what is drawn.
QColor readableOn(const QColor& cloth,
                  const QColor& colour) {
    constexpr double contrast = 3.0;
    const auto linear = [](const QColor& c) {
        return std::array{std::pow(c.redF(), 2.2F), std::pow(c.greenF(), 2.2F), std::pow(c.blueF(), 2.2F)};
    };
    const auto bright = [](const std::array<float, 3>& c) { return 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2]; };
    std::array<float, 3> own = linear(colour);
    const double under = bright(linear(cloth)) + 0.05;
    const double over = bright(own) + 0.05;
    if (std::max(under, over) / std::min(under, over) >= contrast) {
        return colour;
    }
    const bool pale = under > 0.23;  // as far from white as from black
    const double wanted = std::clamp(pale ? under / contrast : under * contrast, 0.05, 1.05);
    for (float& part : own) {
        const double changed = pale ? part * (wanted - 0.05) / (over - 0.05) : part + (1.0 - part) * (wanted - over) / (1.05 - over);
        part = std::pow(static_cast<float>(std::clamp(changed, 0.0, 1.0)), 1.0F / 2.2F);
    }
    return QColor::fromRgbF(own[0], own[1], own[2], colour.alphaF());
}

// Under a line whose colour says something and so stays as it is: a dark edge on both sides of it.
QPen casingOf(double width) { return {theme::table, width + 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin}; }

}  // namespace

TableView::TableView(QWidget* parent) : QWidget(parent) {
    setObjectName("table");
    setMouseTracking(true);
    setMinimumSize(200, 200);
    setFocusPolicy(Qt::ClickFocus);
    // The bar a length is typed in, by the edge's label. It is made at once and only shown when it is wanted.
    m_card = new LengthCard(this);
    connect(m_card, &LengthCard::edited, this, [this](FieldId, const QString& text) {
        if (m_typing) {
            emit lengthEdited(m_typing->operation, m_typing->field, text);
        }
    });
    connect(m_card, &LengthCard::kept, this, [this] {
        const std::optional<session::Outcome::LengthField> was = m_typing;
        m_typing.reset();
        update();
        if (was) {
            emit lengthCommitted(was->operation, was->field, m_card->field()->text());
        }
    });
    connect(m_card, &LengthCard::cancelled, this, [this] {
        m_typing.reset();
        update();
        emit lengthCancelled();
    });
    m_nameCard = new NameCard(this);
    m_pleatsCard = new PleatsCard(this);
    m_dartCard = new DartCard(this);
    m_creaseCard = new CreaseCard(this);
    m_shapeCard = new ShapeCard(this);
    m_pointCard = new PointCard(this);
    m_cornerCard = new CornerCard(this);
    for (const Card* card : cards()) {
        // The card goes as what it sets is kept or taken back: what is under it is the pattern as it is now.
        connect(card, &Card::kept, this, qOverload<>(&TableView::update));
        connect(card, &Card::cancelled, this, qOverload<>(&TableView::update));
    }
    connect(m_nameCard, &NameCard::chosen, this, [this](const QString& name) {
        if (m_naming) {
            emit nameChosen(m_naming->parameter, name);
        }
    });
    connect(m_nameCard, &NameCard::kept, this, [this] {
        m_naming.reset();
        update();
        emit nameKept();
    });
    connect(m_card, &LengthCard::scopeChosen, this, [this](bool thisEdgeOnly) {
        const Drawn* d = chosen();
        if (!m_typing || !d) {
            return;
        }
        const EdgeRef edge = m_typing->edge;
        if (thisEdgeOnly) {
            emit gestured(session::EditLength{d->panel, edge, true});
        } else {
            emit gestured(session::UseShapeLength{d->panel, edge});
        }
    });
}

void TableView::show(const Document& doc,
                     const Result& shapes,
                     std::optional<PanelId> selected,
                     const std::vector<session::PanelCorner>& corners,
                     Tool tool,
                     const std::vector<PanelId>& others,
                     const std::vector<SeamId>& chosenSeams,
                     session::SelectionMode mode,
                     const std::vector<PanelEdge>& chosenEdges,
                     const std::vector<PanelLine>& chosenLines,
                     const std::vector<PanelId>& inactive,
                     const std::vector<PanelId>& frozen) {
    // Painted again only if something drawn here changed: a panel carried in
    // space, or a change in a dock that the table does not show, leaves it be.
    const std::vector<SeamId> chosenBefore = m_chosenSeams;
    const session::SelectionMode modeBefore = m_mode;
    const std::optional<PanelId> selectedBefore = m_selected;
    const std::vector<session::PanelCorner> cornersBefore = m_corners;
    const std::vector<PanelId> othersBefore = m_others;
    const Vec2 groupPivotBefore = m_groupPivot;
    const std::vector<Drawn> drawnBefore = std::move(m_drawn);
    const std::vector<session::TableSeam> seamsBefore = std::move(m_seams);
    const std::vector<PanelEdge> chosenEdgesBefore = m_chosenEdges;
    const std::vector<session::TableEdge> edgesBefore = std::move(m_edges);
    const std::vector<PanelLine> chosenLinesBefore = m_chosenLines;
    const std::vector<session::TableLine> linesBefore = std::move(m_lines);
    const std::vector<session::TableCorner> allCornersBefore = std::move(m_allCorners);
    m_chosenSeams = chosenSeams;
    m_chosenEdges = chosenEdges;
    m_chosenLines = chosenLines;
    const bool toolChosen = tool != m_tool || mode != m_mode;
    if (toolChosen) {
        m_tool = tool;
        m_mode = mode;
        cancel();
    }
    m_selected = selected;
    m_corners = corners;
    m_others = others;
    m_drawn.clear();
    if (!others.empty() && selected) {
        std::vector<PanelId> all{*selected};
        all.insert(all.end(), others.begin(), others.end());
        m_groupPivot = session::middleOfPanels(doc, shapes, all).value_or(Vec2{});
    }
    for (const PanelResult& result : shapes.panels) {
        if (!doc.contains(result.panel) || result.pattern.vertices.empty()) {
            continue;
        }
        const Panel& panel = doc.get(result.panel);
        Drawn d{result.panel,
                panel.name,
                placedOnTable(result.pattern, panel.angle, panel.at),
                {},
                false,
                doc.get(doc.fabricOf(result.panel)).front,
                panel.at,
                panel.angle,
                doc.grainOf(result.panel),
                {},
                {},
                {},
                {}};
        for (const SymmetryAxis& axis : d.pattern.axes) {
            d.axes.emplace_back(axis.start, axis.end);
        }
        d.instance = doc.instanceOf(result.panel).has_value();
        d.active = !std::ranges::contains(inactive, result.panel);
        d.frozen = std::ranges::contains(frozen, result.panel);
        d.pivot = session::middleOfPanels(doc, shapes, {result.panel}).value_or(panel.at);
        if (selected && *selected == result.panel && others.empty()) {
            d.cornerLocks = session::cornerLocks(doc, shapes, result.panel);
            for (const Edge& e : d.pattern.edges) {
                d.handleLocks.push_back(e.cubic ? std::pair{session::handleLock(doc, result.panel, e.name, false),
                                                            session::handleLock(doc, result.panel, e.name, true)}
                                                : std::pair<std::string, std::string>{});
                d.bulgeLocks.push_back(e.arc ? session::bulgeLock(doc, result.panel, e.name) : std::nullopt);
            }
            d.lineLengths = session::lineLengthsOf(doc, shapes, result.panel);
        }
        for (const Vertex& tip : d.pattern.vertices) {
            if (tip.name.role != std::to_underlying(Dart::Corner::Tip) || !doc.contains(tip.name.op) ||
                !std::holds_alternative<Dart>(doc.get(tip.name.op))) {
                continue;
            }
            // The ends of the same dart: the drawn one's, or those of the same image of it.
            CornerRef start = tip.name;
            CornerRef end = tip.name;
            start.role = std::to_underlying(Dart::Corner::Start);
            end.role = std::to_underlying(Dart::Corner::End);
            if (!d.pattern.contains(start) || !d.pattern.contains(end)) {
                continue;
            }
            d.darts.push_back({d.pattern.position(start), tip.position, d.pattern.position(end)});
            CornerRef tail = tip.name;
            CornerRef foot = tip.name;
            tail.role = std::to_underlying(Dart::Corner::Tail);
            foot.role = std::to_underlying(Dart::Corner::Foot);
            if (d.pattern.contains(tail) && d.pattern.contains(foot)) {
                d.darts.back().tail = d.pattern.position(tail), d.darts.back().foot = d.pattern.position(foot);
            }
        }
        d.lengths = session::lengthsOf(doc, shapes, result.panel);
        for (const Error& error : shapes.errors) {
            if (const OpId* layer = std::get_if<OpId>(&error.where); layer && doc.contains(*layer) && doc.panelOf(*layer) == result.panel) {
                d.problems.push_back(QString::fromStdString(layerName(*layer, doc) + ": " + error.message));
            }
        }
        m_drawn.push_back(std::move(d));
    }
    m_seams = session::tableSeams(doc, shapes);
    m_edges = mode == session::SelectionMode::Edge ? session::tableEdges(doc, shapes) : std::vector<session::TableEdge>{};
    m_lines = mode == session::SelectionMode::Edge ? session::tableLines(doc, shapes) : std::vector<session::TableLine>{};
    m_allCorners = mode == session::SelectionMode::Corner ? session::tableCorners(doc, shapes) : std::vector<session::TableCorner>{};
    if (!m_fitted && !m_drawn.empty()) {
        fit();
    }
    m_selectedSeam.reset();
    if (mode == session::SelectionMode::Seam && chosenSeams.size() == 1 && doc.contains(chosenSeams.front())) {
        m_selectedSeam = SelectedSeam{chosenSeams.front(), doc.get(chosenSeams.front())};
    }
    // Sew several chosen with one seam selected opens that seam, to change it.
    if (toolChosen && m_tool == Tool::SewSeveral && chosenSeams.size() == 1 && doc.contains(chosenSeams.front())) {
        const Seam& open = doc.get(chosenSeams.front());
        m_sewing = Sewing{{open.a, open.b}, true, chosenSeams.front()};
        emit hinted(sewingHint());
        update();
    }
    if (m_chosenSeams != chosenBefore || m_mode != modeBefore || m_selected != selectedBefore || m_corners != cornersBefore ||
        m_others != othersBefore || !(m_groupPivot == groupPivotBefore) || m_drawn != drawnBefore || m_seams != seamsBefore ||
        m_chosenEdges != chosenEdgesBefore || m_edges != edgesBefore || m_chosenLines != chosenLinesBefore || m_lines != linesBefore ||
        m_allCorners != allCornersBefore) {
        update();
    }
    tellSewing();
}

bool TableView::event(QEvent* event) {
    const bool handled = QWidget::event(event);
    // The pointer, a key or leaving the table can change the seam a click would make.
    if (event->type() != QEvent::Paint) {
        tellSewing();
    }
    return handled;
}

std::vector<std::vector<Vec2>> TableView::litSeamEdges() const {
    std::vector<std::vector<Vec2>> lit;
    for (const session::TableSeam& seam : m_seams) {
        if (isLit(seam.seam)) {
            for (const session::TableSeam::Part& part : seam.parts) {
                lit.push_back(part.along);
            }
        }
    }
    return lit;
}

std::vector<const session::TableSeam*> TableView::pointedSeams() const {
    const std::optional<session::Gesture> box = boxTakes();
    const session::SelectSeams* boxed = box ? std::get_if<session::SelectSeams>(&*box) : nullptr;
    std::vector<const session::TableSeam*> pointed;
    for (const session::TableSeam& seam : m_seams) {
        if (m_hovered == seam.seam || m_lit == seam.seam || (boxed && std::ranges::contains(boxed->seams, seam.seam))) {
            pointed.push_back(&seam);
        }
    }
    return pointed;
}

std::vector<std::vector<Vec2>> TableView::pointedSeamEdges() const {
    std::vector<std::vector<Vec2>> pointed;
    for (const session::TableSeam* seam : pointedSeams()) {
        for (const session::TableSeam::Part& part : seam->parts) {
            pointed.push_back(part.along);
        }
    }
    return pointed;
}

std::vector<std::pair<Vec2, Vec2>> TableView::seamLinks() const {
    std::vector<std::pair<Vec2, Vec2>> links;
    for (const session::TableSeam& seam : m_seams) {
        links.insert(links.end(), seam.links.begin(), seam.links.end());
    }
    return links;
}

bool TableView::isFilled(PanelId panel,
                         const CornerRef& corner) const {
    return std::ranges::contains(m_corners, session::PanelCorner{panel, corner});
}

bool TableView::isLit(SeamId seam) const { return std::ranges::contains(m_chosenSeams, seam); }

void TableView::lightLayer(session::LitByLayer lit) {
    if (lit.edges == m_litLayer.edges && lit.lines == m_litLayer.lines && lit.corners == m_litLayer.corners) {
        return;
    }
    m_litLayer = std::move(lit);
    update();
}

void TableView::lightSeam(std::optional<SeamId> seam) {
    if (seam == m_lit) {
        return;
    }
    m_lit = seam;
    update();
}

QString TableView::gridKey() const { return QString::fromStdString("grid " + formatValue(gridStep(), Unit::Length)); }

void TableView::setMesh(std::shared_ptr<const cloth::ClothRestShape> mesh) {
    if (mesh == m_mesh) {
        return;
    }
    m_mesh = std::move(mesh);
    update();
}

void TableView::showClothSpot(std::optional<session::ClothSpot> spot) {
    if (spot == m_clothSpot) {
        return;
    }
    m_clothSpot = spot;
    update();
}

void TableView::cancel() {
    m_nameCard->keep();  // the name it has stays
    for (Card* card : cards()) {
        card->leave();  // and what a card sets as it is
    }
    m_cutting.reset();  // and nothing is cut
    m_pasting = false;
    m_drag.reset();
    m_drawFrom.reset();
    m_sewFrom.reset();
    m_sewing.reset();
    m_alongOutline.reset();
    m_dartDrawn.reset();
    if (m_endHeld || m_grainHeld) {
        unsetCursor();
    }
    m_endHeld.reset();
    m_grainHeld.reset();
    m_lineFrom.reset();
    m_offer.reset();
    m_offered.reset();
    m_gizmoOffered.reset();
    m_hovered.reset();
    m_pointedEdge.reset();
    m_pointedLine.reset();
    m_readout.clear();
    update();
    tellSewing();
}

void TableView::fit() {
    std::optional<Bounds> all;
    for (const Drawn& d : m_drawn) {
        if (const std::optional<Bounds> b = bounds(d.pattern)) {
            if (!all) {
                all = b;
            }
            all->include(b->min);
            all->include(b->max);
        }
    }
    if (all) {
        frameOn(*all);
    }
}

void TableView::frameOn(const Bounds& box) {
    if (width() <= 0) {
        return;
    }
    m_centre = box.middle();
    const double w = std::max(box.max.x - box.min.x, 1.0);
    const double h = std::max(box.max.y - box.min.y, 1.0);
    m_scale = std::clamp(0.85 * std::min(width() / w, height() / h), 0.2, 200.0);
    m_fitted = true;
    update();
}

std::optional<Bounds> TableView::chosenBounds() const {
    std::vector<Vec2> points;
    for (const session::PanelCorner& chosen : m_corners) {
        if (const Drawn* d = drawnOf(chosen.panel); d && d->pattern.contains(chosen.corner)) {
            points.push_back(d->pattern.position(chosen.corner));
        }
    }
    if (!points.empty()) {
        return bounds(points);
    }
    for (const session::TableEdge& edge : m_edges) {
        if (std::ranges::contains(m_chosenEdges, edge.side)) {
            points.append_range(edge.along);
        }
    }
    for (const session::TableLine& line : m_lines) {
        if (std::ranges::contains(m_chosenLines, line.line)) {
            points.append_range(line.along);
        }
    }
    if (!points.empty()) {
        return bounds(points);
    }
    for (const session::TableSeam& seam : m_seams) {
        if (isLit(seam.seam)) {
            for (const session::TableSeam::Part& part : seam.parts) {
                points.append_range(part.along);
            }
        }
    }
    if (!points.empty()) {
        return bounds(points);
    }
    for (const Drawn& d : m_drawn) {
        if (isSelected(d.panel)) {
            if (const std::optional<Bounds> b = bounds(d.pattern)) {
                points.insert(points.end(), {b->min, b->max});
            }
        }
    }
    return bounds(points);
}

QPointF TableView::toScreen(Vec2 tablePoint) const {
    return {width() / 2.0 + (tablePoint.x - m_centre.x) * m_scale, height() / 2.0 - (tablePoint.y - m_centre.y) * m_scale};
}

Vec2 TableView::toTable(QPointF s) const {
    return {m_centre.x + (s.x() - width() / 2.0) / m_scale, m_centre.y - (s.y() - height() / 2.0) / m_scale};
}

bool TableView::isSelected(PanelId panel) const { return m_selected == panel || std::ranges::contains(m_others, panel); }

const TableView::Drawn* TableView::chosen() const { return m_selected ? drawnOf(*m_selected) : nullptr; }

const TableView::Drawn* TableView::drawnOf(PanelId panel) const { return findBy(m_drawn, panel, &Drawn::panel); }

const TableView::Drawn* TableView::under(Vec2 at) const {
    const Drawn* found = nullptr;
    for (const Drawn& d : m_drawn) {
        if (encloses(d.pattern, at) && (!found || m_selected == d.panel)) {
            found = &d;
        }
    }
    return found;
}

QPolygonF TableView::onScreen(std::span<const Vec2> points) const {
    QPolygonF screen;
    for (const Vec2& point : points) {
        screen << toScreen(point);
    }
    return screen;
}

double TableView::pixelsFrom(QPointF screen,
                             std::span<const Vec2> shape) const {
    const Vec2 at = toTable(screen);
    double off = shape.size() == 1 ? length(at - shape.front()) : 1e300;
    for (std::size_t i = 1; i < shape.size(); ++i) {
        off = std::min(off, distanceToSegment(at, shape[i - 1], shape[i]));
    }
    return off * m_scale;
}

bool TableView::selecting() const { return m_tool == Tool::Select || session::gizmoOf(m_tool).has_value(); }

bool TableView::pickingCorners() const { return m_mode == session::SelectionMode::Corner && selecting(); }

bool TableView::pickingEdges() const { return m_mode == session::SelectionMode::Edge && selecting(); }

bool TableView::pickingSeams() const { return m_mode == session::SelectionMode::Seam && selecting(); }

std::optional<session::TableGizmo> TableView::gizmo() const {
    const Drawn* d = chosen();
    const std::optional<session::GizmoMode> mode = session::gizmoOf(m_tool);
    // Move has none on the table: the panel itself is dragged, and Shift holds it to an axis.
    if (!d || !mode || *mode == session::GizmoMode::Move || m_choosing) {
        return std::nullopt;
    }
    return session::TableGizmo{
        .mode = *mode, .centre = grouped() ? m_groupPivot : d->pivot, .angle = d->angle, .cmPerPixel = 1.0 / m_scale};
}

// The grid's spacing: the smallest of 1 mm, 1 cm, 10 cm, 1 m whose lines
// are still comfortably apart on screen.
void TableView::setLengthsShown(bool shown) {
    if (shown == m_lengthsShown) {
        return;
    }
    m_lengthsShown = shown;
    update();
}

void TableView::setGrainShown(bool shown) {
    if (shown == m_grainShown) {
        return;
    }
    m_grainShown = shown;
    update();
}

std::optional<std::array<QPointF, 2>> TableView::grainArrow(PanelId panel) const {
    const Drawn* d = m_grainShown ? drawnOf(panel) : nullptr;
    if (!d) {
        return std::nullopt;
    }
    const double turned = (d->angle + d->grain) * std::numbers::pi / 180.0;
    // As long as fits along the grain in the panel, but never too short for its two ends to be taken apart.
    Bounds box{d->pivot, d->pivot};
    for (const Vertex& corner : d->pattern.vertices) {
        box.include(corner.position);
    }
    const Vec2 size = box.max - box.min;
    const double fits = std::min(size.x / std::max(std::abs(std::sin(turned)), 1e-6), size.y / std::max(std::abs(std::cos(turned)), 1e-6));
    const double half = std::clamp(0.35 * m_scale * fits, isSelected(panel) ? 24.0 : 6.0, 120.0);
    const QPointF middle = toScreen(d->pivot);
    const QPointF up(-std::sin(turned) * half, -std::cos(turned) * half);
    return std::array{middle + up, middle - up};
}

std::optional<TableView::GrainHeld> TableView::grainEndAt(QPointF screen) const {
    if (m_tool != Tool::Select || picking()) {
        return std::nullopt;
    }
    for (const Drawn& d : m_drawn) {
        if (!isSelected(d.panel)) {
            continue;
        }
        const std::optional<std::array<QPointF, 2>> ends = grainArrow(d.panel);
        if (!ends) {
            return std::nullopt;
        }
        for (const bool tail : {false, true}) {
            if (distance(screen, (*ends)[tail ? 1 : 0]) <= reach) {
                return GrainHeld{d.panel, tail};
            }
        }
    }
    return std::nullopt;
}

void TableView::turnGrain(GrainHeld& held,
                          QPointF to,
                          bool snapping) {
    const Drawn* d = drawnOf(held.panel);
    if (!d) {
        return;
    }
    QPointF way = to - toScreen(d->pivot);
    if (held.tail) {
        way = -way;
    }
    if (std::hypot(way.x(), way.y()) < 3.0) {
        return;  // too near the middle to say a way
    }
    const double turned = std::atan2(-way.x(), -way.y()) * 180.0 / std::numbers::pi - d->angle;
    const double grain = std::remainder(roundTo(turned, snapping ? 15.0 : 1.0), 360.0);
    if (held.to == grain) {
        return;
    }
    const session::DragPhase phase = held.to ? session::DragPhase::Continue : session::DragPhase::Begin;
    held.to = grain;
    emit grainDragged(held.panel, grain, phase);
}

void TableView::setAllSeamsShown(bool shown) {
    if (shown == m_allSeamsShown) {
        return;
    }
    m_allSeamsShown = shown;
    update();
}

bool TableView::drawnInFull(SeamId seam) const {
    const session::TableSeam* drawn = findBy(m_seams, seam, &session::TableSeam::seam);
    return drawn != nullptr && drawnInFull(*drawn, pointedSeams());
}

bool TableView::drawsLinksOf(SeamId seam) const {
    const session::TableSeam* drawn = findBy(m_seams, seam, &session::TableSeam::seam);
    return drawn != nullptr && (m_allSeamsShown || isLit(seam) || m_seamNear == seam || std::ranges::contains(pointedSeams(), drawn));
}

bool TableView::drawnInFull(const session::TableSeam& seam,
                            std::span<const session::TableSeam* const> pointed) const {
    if (m_allSeamsShown || isLit(seam.seam) || pickingSeams() || sewing() || m_seamNear == seam.seam) {
        return true;
    }
    return std::ranges::contains(pointed, &seam) ||
           std::ranges::any_of(seam.parts, [&](const session::TableSeam::Part& part) { return isSelected(part.panel); });
}

std::vector<const session::TableSeam*> TableView::stitchedSeams() const {
    const std::vector<const session::TableSeam*> pointed = pointedSeams();
    std::vector<const session::TableSeam*> stitched;
    for (const session::TableSeam& seam : m_seams) {
        if (drawnAsSewn(seam.seam) && (m_allSeamsShown || isLit(seam.seam) || std::ranges::contains(pointed, &seam))) {
            stitched.push_back(&seam);
        }
    }
    return stitched;
}

std::vector<std::pair<Vec2, Vec2>> TableView::stitchLines() const {
    std::vector<std::pair<Vec2, Vec2>> lines;
    if (!m_allSeamsShown) {
        return lines;
    }
    for (const session::TableSeam* seam : stitchedSeams()) {
        lines.insert(lines.end(), seam->stitches.begin(), seam->stitches.end());
    }
    if (const std::optional<session::TableSeam> preview = sewPreview()) {
        lines.insert(lines.end(), preview->stitches.begin(), preview->stitches.end());
    }
    return lines;
}

void TableView::setGridShown(bool shown) {
    if (shown == m_gridShown) {
        return;
    }
    m_gridShown = shown;
    update();
}

double TableView::gridStep() const {
    double step = 0.1;
    while (step * m_scale < 12.0 && step < 1000.0) {
        step *= 10.0;
    }
    return step;
}

Vec2 TableView::snapped(Vec2 point,
                        bool snapping) const {
    if (!snapping) {
        return point;
    }
    const double step = gridStep();
    return {roundTo(point.x, step), roundTo(point.y, step)};
}

void TableView::keyOverBox(const QKeyEvent& event,
                           bool down) {
    const bool shift = event.key() == Qt::Key_Shift;
    if (!m_drag || m_drag->grab.kind != Grab::Kind::Box || (!shift && event.key() != Qt::Key_Control)) {
        return;
    }
    m_drag->adds =
        down || ((event.modifiers() & (shift ? Qt::ControlModifier : Qt::ShiftModifier)) != 0);  // or the other of the two is down
    update();
}

void TableView::keyReleaseEvent(QKeyEvent* event) {
    keyOverBox(*event, false);
    QWidget::keyReleaseEvent(event);
}

void TableView::keyPressEvent(QKeyEvent* event) {
    keyOverBox(*event, true);
    if (sewingKey(*event)) {
        return;
    }
    if (event->key() == Qt::Key_Escape && m_choosing) {
        choose(std::nullopt);
        emit choosingDropped();
    } else if (event->key() == Qt::Key_Escape) {
        // What is held or half done is dropped; with nothing of that, the panel mode comes back.
        const bool back = !m_drag && !m_endHeld && !m_grainHeld && !m_pasting && picking();
        if (m_drag || m_pasting || m_grainHeld) {
            emit gestured(session::CancelDrag{});
        }
        cancel();
        if (back) {
            emit gestured(session::ChooseMode{session::SelectionMode::Panel});
        }
    } else if (event->key() == Qt::Key_F) {  // as in Maya
        if (std::optional<Bounds> chosen = chosenBounds()) {
            // A single corner or a short edge keeps what is round it in view.
            constexpr Vec2 around{5.0_cm, 5.0_cm};
            const Vec2 middle = chosen->middle();
            chosen->include(middle - around);
            chosen->include(middle + around);
            frameOn(*chosen);
        } else {
            fit();
        }
    }
    // While a click is wanted or a drag is in the hands there is no editing.
    else if (m_choosing || m_drag || !edit(*event)) {
        QWidget::keyPressEvent(event);
    }
}

bool TableView::edit(const QKeyEvent& event) {
    if (event.key() == Qt::Key_Delete || event.key() == Qt::Key_Backspace) {
        emit gestured(session::DeleteSelection{});
    } else if (event.matches(QKeySequence::Copy)) {
        emit gestured(session::CopySelection{});
    } else if (event.matches(QKeySequence::Paste)) {
        // Where the pointer is, and they follow it until a click puts them down; with the pointer away from the
        // table there is no place, so beside the original.
        m_pasting = m_pointerInside;
        emit gestured(session::PastePanel{m_pointerInside ? std::optional<Vec2>(toTable(m_pointer)) : std::nullopt});
    } else if (event.key() == Qt::Key_D && event.modifiers() == Qt::ControlModifier) {
        emit gestured(session::DuplicateSelection{});
    } else {
        return false;
    }
    return true;
}

void TableView::leaveEvent(QEvent*) {
    m_pointerInside = false;
    if (!m_hovered && !m_pointedEdge && !m_pointedLine && !m_seamNear) {
        return;
    }
    m_hovered.reset();
    m_seamNear.reset();
    m_pointedEdge.reset();
    m_pointedLine.reset();
    update();
}

void TableView::wheelEvent(QWheelEvent* event) {
    // Zoom about the point under the mouse, so it stays under it.
    const Vec2 before = toTable(event->position());
    m_scale = std::clamp(m_scale * std::pow(1.0015, event->angleDelta().y()), 0.2, 200.0);
    m_centre = m_centre + before - toTable(event->position());
    update();
}

void TableView::resizeEvent(QResizeEvent*) {
    if (!m_fitted) {
        fit();
    }
}

//----------------------------------------------------------------------------
// The mouse on the table: what it takes hold of, selects and drags, and panning.

namespace {

constexpr double axisChosenAfter = 6.0;  // how far, in pixels, a corner is dragged with Shift before x or y is chosen

QString signedCm(double v) { return (v >= 0 ? "+" : "") + QString::number(v, 'f', 1); }

}  // namespace

std::vector<TableView::Grab> TableView::lineEnds() const {
    if (!pickingEdges() || m_chosenLines.size() != 1 || !m_chosenEdges.empty()) {
        return {};
    }
    const auto& [panel, name] = m_chosenLines.front();
    const Drawn* d = drawnOf(panel);
    if (!d || !d->pattern.contains(name)) {
        return {};
    }
    const InternalLine& line = d->pattern.line(name);
    if (!line.startCorner || !line.endCorner) {
        return {};  // drawn at an angle: its layer says where it ends
    }
    return {Grab{Grab::Kind::LineEnd, panel, *line.startCorner, {}, false, line.start, session::TableHandle::Middle, name},
            Grab{Grab::Kind::LineEnd, panel, *line.endCorner, {}, true, line.end, session::TableHandle::Middle, name}};
}

std::optional<TableView::Grab> TableView::lineEndAt(QPointF screen) const {
    for (const Grab& end : lineEnds()) {
        if (distance(screen, toScreen(end.thingWasAt)) < reach) {
            return end;
        }
    }
    return std::nullopt;
}

session::ClickedPlace TableView::lineEndGoes(Drag& drag,
                                             QPointF screen,
                                             Vec2 free) const {
    const Pattern& was = drag.patternWas;
    drag.onto.reset();
    std::optional<CornerRef> nearest;
    double best = reach;
    const auto near = [&](const CornerRef& name, Vec2 at) {
        if (const double off = distance(screen, toScreen(at)); off < best) {
            best = off, nearest = name, drag.onto = at;
        }
    };
    for (const Vertex& vertex : was.vertices) {
        if (!vertex.seam) {
            near(vertex.name, vertex.position);
        }
    }
    // Not its own ends, nor a point that hangs on them: it would go along.
    const auto itsOwn = [&](const InnerPoint* point) {
        for (std::size_t steps = 0; point && steps <= was.points.size(); ++steps) {
            if (point->name.op == drag.grab.line.op) {
                return true;
            }
            const auto anchor = point->anchor ? std::ranges::find(was.points, *point->anchor, &InnerPoint::name) : was.points.end();
            point = anchor == was.points.end() ? nullptr : &*anchor;
        }
        return false;
    };
    for (const InnerPoint& point : was.points) {
        if (!itsOwn(&point)) {
            near(point.name, point.position);
        }
    }
    if (nearest) {
        return *nearest;
    }
    if (std::optional<OutlinePoint> edge = nearestOnOutline(was, toTable(screen));
        edge && distance(screen, toScreen(edge->position)) < reach) {
        edge->along = roundTo(edge->along, 0.001);
        if (edge->along > 0.0 && edge->along < 1.0) {
            drag.onto = edge->position;
            return *edge;
        }
    }
    return free;
}

std::optional<TableView::Grab> TableView::grabAt(QPointF screen,
                                                 std::string& locked) const {
    locked.clear();
    const Drawn* d = chosen();
    if (!d) {
        return std::nullopt;
    }
    // The gizmo first: it stands over the panel's corners.
    if (const std::optional<session::TableGizmo> shown = gizmo()) {
        if (const std::optional<session::TableHandle> handle = session::handleAt(*shown, toTable(screen))) {
            return Grab{Grab::Kind::Gizmo, d->panel, {}, {}, false, d->place, *handle};
        }
    }
    if (grouped()) {
        return std::nullopt;  // no corners or handles to take hold of: the panels go together
    }
    // A free curve's handle is taken only when it is nearer than every corner: a handle on or next to its corner
    // leaves the corner to be dragged.
    double nearestCorner = reach;
    for (const Vertex& vertex : d->pattern.vertices) {
        if (!vertex.seam) {
            nearestCorner = std::min(nearestCorner, distance(screen, toScreen(vertex.position)));
        }
    }
    std::optional<std::pair<std::size_t, bool>> handle;
    double nearestHandle = nearestCorner;
    for (std::size_t i = 0; i < d->pattern.edges.size(); ++i) {
        const Edge& edge = d->pattern.edges[i];
        if (!edge.cubic) {
            continue;
        }
        for (const bool end : {false, true}) {
            if (const double off = distance(screen, toScreen(end ? edge.cubic->control2 : edge.cubic->control1)); off < nearestHandle) {
                nearestHandle = off, handle = std::pair{i, end};
            }
        }
    }
    if (handle) {
        const auto [i, end] = *handle;
        const Edge& edge = d->pattern.edges[i];
        const std::string& why = end ? d->handleLocks[i].second : d->handleLocks[i].first;
        if (!why.empty()) {
            locked = why;
            return std::nullopt;
        }
        if (const std::optional<CubicCurve>& cubic = edge.cubic) {  // as every edge with handles to be near has
            return Grab{Grab::Kind::Handle,          d->panel, {}, edge.name, end, end ? cubic->control2 : cubic->control1,
                        session::TableHandle::Middle};
        }
    }
    for (std::size_t i = 0; i < d->pattern.vertices.size(); ++i) {
        const Vertex& vertex = d->pattern.vertices[i];
        if (vertex.seam || distance(screen, toScreen(vertex.position)) >= reach) {
            continue;
        }
        if (!d->cornerLocks[i].empty()) {
            locked = d->cornerLocks[i];
            return std::nullopt;
        }
        return Grab{Grab::Kind::Corner, d->panel, vertex.name, {}, false, vertex.position, session::TableHandle::Middle};
    }
    for (const InnerPoint& point : d->pattern.points) {
        if (distance(screen, toScreen(point.position)) < reach) {
            return Grab{Grab::Kind::Corner, d->panel, point.name, {}, false, point.position, session::TableHandle::Middle};
        }
    }
    // The circle in the middle of an edge an arc layer bends.
    for (std::size_t i = 0; i < d->pattern.edges.size(); ++i) {
        const std::optional<std::string>& why = d->bulgeLocks[i];
        if (!why) {
            continue;
        }
        const Edge& edge = d->pattern.edges[i];
        const Vec2 middle = midpoint(d->pattern, edge);
        if (distance(screen, toScreen(middle)) >= reach) {
            continue;
        }
        if (!why->empty()) {
            locked = *why;
            return std::nullopt;
        }
        return Grab{Grab::Kind::Bend, d->panel, {}, edge.name, false, middle, session::TableHandle::Middle};
    }
    // The middle of a line that can be bent: one drawn by the Line tool.
    for (const InternalLine& line : d->pattern.lines) {
        if (!line.startCorner) {
            continue;
        }
        const Vec2 middle = topOfLine(line);
        if (distance(screen, toScreen(middle)) < reach) {
            return Grab{Grab::Kind::Bend, d->panel, {}, {}, false, middle, session::TableHandle::Middle, line.name};
        }
    }
    return std::nullopt;
}

std::optional<PanelEdge> TableView::edgeLabelAt(QPointF screen) const {
    const auto label = std::ranges::find_if(m_edgeLabels, [&](const auto& painted) { return painted.first.contains(screen); });
    if (label == m_edgeLabels.end()) {
        return std::nullopt;
    }
    return label->second;
}

std::optional<EdgeRef> TableView::edgeAt(QPointF screen) const {
    const Drawn* d = chosen();
    if (!d) {
        return std::nullopt;
    }
    std::optional<EdgeRef> nearest;
    double best = reach;
    for (const Edge& edge : d->pattern.edges) {
        if (const double off = pixelsFrom(screen, edgePoints(d->pattern, edge)); off < best) {
            best = off, nearest = edge.name;
        }
    }
    return nearest;
}

void TableView::mousePressEvent(QMouseEvent* event) {
    m_panFrom = event->position();
    m_pointer = event->position();
    if (event->button() != Qt::LeftButton) {
        return;
    }
    if (m_pasting) {
        m_pasting = false;
        emit gestured(session::PastePanel{toTable(event->position()), session::DragPhase::End});
        return;
    }
    if (m_typing) {
        if (const std::optional<SetLength::Keeping> keeps = anchorAt(event->position())) {
            emit keepingChosen(m_typing->operation, *keeps);  // what is shown follows what the document took (showKeeping)
            m_card->field()->setFocus();                      // typing goes on
            update();
            return;
        }
        m_card->cancel();  // a click elsewhere leaves it, and does what it was going to do
    }
    m_nameCard->keep();  // a click elsewhere leaves the bar, keeping the name, and does what it was going to do
    // The same for what a card sets, but for a point that is pressed: it is dragged under its card.
    for (Card* card : cards()) {
        if (card != m_pointCard || !onThePointBeingSet(event->position())) {
            card->leave();
        }
    }
    if (m_cutting) {
        // The click that chooses the piece that stays; off the panel it cuts nothing.
        const Cutting cutting = *m_cutting;
        const std::optional<Cut::Side> keep = sideOfCut(event->position());
        m_cutting.reset();
        if (keep) {
            emit gestured(session::CutAway{cutting.panel, cutting.line, *keep});
        } else {
            emit hinted({});
        }
        update();
        return;
    }
    if (m_choosing) {
        // Only the candidates can be clicked while a layer's reference is chosen.
        if (const std::optional<Reference> picked = choiceAt(event->position())) {
            emit referencePicked(*picked);
        }
        return;
    }
    if (!selecting()) {
        pressWithTool(event->position(), event->modifiers().testFlag(Qt::ControlModifier));
        return;
    }
    const Vec2 at = toTable(event->position());
    // The selected seam's handles: a notch turns its stretch round at once; a grip at an end is held, to be dragged.
    if (pickingSeams() && m_selectedSeam) {
        if (const std::optional<SeamHandle> handle = seamHandleAt(event->position())) {
            const SeamId seam = m_selectedSeam->id;
            m_offered.reset();
            if (handle->kind != SeamHandle::Kind::Notch) {
                m_endHeld = EndHeld{*handle, event->position()};
                setCursor(Qt::ClosedHandCursor);
            } else if (const std::optional<Seam> turned = seamTurnedAt(*handle)) {
                emit gestured(session::Sew{.a = turned->a, .b = turned->b, .replacing = seam});
            }
            update();
            return;
        }
    }
    if (picking()) {
        // A corner is clicked or dragged; anywhere else it is a click or a box. Which is told on release.
        Grab grab{Grab::Kind::Box, PanelId{}, {}, {}, false, at, session::TableHandle::Middle};
        if (pickingCorners()) {
            if (const std::optional<session::TableCorner> corner = session::cornerAt(m_allCorners, at, reach / m_scale, m_selected)) {
                grab = Grab{Grab::Kind::Corner, corner->panel, corner->corner, {}, false, corner->at, session::TableHandle::Middle};
                // A length label keeps the corners chosen, as it keeps the panel in the panel mode: its double-click types it.
            } else if (std::ranges::any_of(m_lengthLabels, [&](const auto& label) { return label.first.contains(event->position()); })) {
                return;
            }
        }
        if (const std::optional<Grab> end = lineEndAt(event->position())) {
            grab = *end;
        }
        m_drag = Drag{grab, at, event->position(), 0.0, false, std::nullopt};
        m_drag->adds = event->modifiers().testAnyFlags(Qt::ShiftModifier | Qt::ControlModifier);
        m_offered.reset();
        update();
        return;
    }
    if (const std::optional<GrainHeld> end = grainEndAt(event->position())) {
        m_grainHeld = end;
        m_offered.reset();
        setCursor(Qt::ClosedHandCursor);
        update();
        return;
    }
    const bool shift = event->modifiers().testFlag(Qt::ShiftModifier);
    const bool additive = shift || event->modifiers().testFlag(Qt::ControlModifier);
    std::optional<session::Pick> onClick;
    std::string locked;
    std::optional<Grab> grab = grabAt(event->position(), locked);
    if (!locked.empty()) {
        emit told(QString::fromStdString(locked));
        return;
    }
    if (!grab) {
        // A length label stands outside the outline, on empty table, where a click chooses nothing. The
        // labels are shown for the chosen panel only, so pressing one must keep the panel chosen: else
        // they are gone before the second click of a double-click arrives. A corner or handle under
        // the label is taken first, above.
        if (!grouped()) {
            for (const auto& [box, edge] : m_lengthLabels) {
                if (box.contains(event->position())) {
                    return;
                }
            }
        }
        if (!grouped()) {
            for (const auto& [box, line] : m_lineLabels) {
                if (box.contains(event->position())) {
                    return;
                }
            }
        }
        if (const Drawn* inside = under(at)) {
            grab = Grab{Grab::Kind::Panel, inside->panel, {}, {}, false, inside->place, session::TableHandle::Middle};
            // A panel that is selected stays so for now: a drag moves it with the others, and what a click
            // does is told on release. One that is not selected is added (Shift or Ctrl) or chosen alone at
            // once, so that a drag moves it.
            if (isSelected(inside->panel)) {
                onClick = additive ? session::Pick::Toggle : session::Pick::Replace;
            } else {
                emit gestured(session::SelectPanel{inside->panel, additive ? session::Pick::Add : session::Pick::Replace});
            }
        } else {
            // On empty table a drag draws a box. Whether it was only a click (which chooses nothing)
            // is told on release; with no panel chosen the box's panel is not used.
            grab = Grab{Grab::Kind::Box, chosen() ? chosen()->panel : PanelId{}, {}, {}, false, at, session::TableHandle::Middle};
        }
    }
    if (grab) {
        m_drag = Drag{*grab, at, event->position(), 0.0, false, grab->kind == Grab::Kind::Gizmo ? gizmo() : std::nullopt};
    }
    if (m_drag) {
        m_drag->onClick = onClick, m_drag->adds = additive;
    }
    if (m_drag && m_drag->grab.kind == Grab::Kind::Gizmo) {
        if (const Drawn* d = drawnOf(m_drag->grab.panel)) {
            m_drag->angleWas = d->angle;
        }
    }
    m_offered.reset();
    update();
}

void TableView::dragTo(QPointF screen,
                       bool snapping,
                       bool oneAxis,
                       bool released) {
    if (!m_drag) {
        return;
    }
    Drag& drag = *m_drag;
    if (!drag.moved && !released && distance(screen, drag.pressedOnScreen) < 3.0) {
        return;  // a click, so far
    }
    if (released && !drag.moved) {
        return;
    }
    if (!drag.moved) {
        // The end of a line dragged by itself can be put on a corner or an edge; among other corners it moves as they do.
        Grab& grab = drag.grab;
        const Drawn* d = drawnOf(grab.panel);
        const bool withOthers = m_corners.size() > 1 && isFilled(grab.panel, grab.corner);
        if (grab.kind == Grab::Kind::Corner && d && !withOthers) {
            for (const InternalLine& line : d->pattern.lines) {
                if (line.startCorner == grab.corner || line.endCorner == grab.corner) {
                    if (std::ranges::contains(d->pattern.points, grab.corner, &InnerPoint::name)) {
                        grab.kind = Grab::Kind::LineEnd, grab.line = line.name, grab.endHandle = line.endCorner == grab.corner;
                    }
                }
            }
        }
        if (grab.kind == Grab::Kind::LineEnd && d) {
            drag.patternWas = d->pattern;
        }
    }
    const session::DragPhase phase = released     ? session::DragPhase::End
                                     : drag.moved ? session::DragPhase::Continue
                                                  : session::DragPhase::Begin;
    drag.moved = true;
    const Vec2 at = toTable(screen);
    const Grab grab = drag.grab;  // the handler below may redraw the table
    // Shift: what is dragged goes along the axis the pointer first moved furthest along, and stays
    // where it is until it has. Letting go of Shift frees it again.
    const auto holdToAxis = [&](double& dx, double& dy) {
        if (!oneAxis) {
            drag.along = session::Along::Both;
        } else if (drag.along == session::Along::Both && distance(screen, drag.pressedOnScreen) >= axisChosenAfter) {
            drag.along = session::axisOf(at - drag.pressedAt);
        }
        if (oneAxis && drag.along == session::Along::Both) {
            dx = dy = 0.0;
        }
        if (drag.along == session::Along::X) {
            dy = 0.0;
        }
        if (drag.along == session::Along::Y) {
            dx = 0.0;
        }
    };
    // How far it has gone, and along which axis Shift holds it.
    const auto moveSaid = [&](double dx, double dy) {
        const QString held = drag.along == session::Along::X ? "  x only" : drag.along == session::Along::Y ? "  y only" : "";
        return signedCm(dx) + ", " + signedCm(dy) + " cm" + held;
    };
    switch (grab.kind) {
    case Grab::Kind::Box:   // only drawn; what it takes is chosen on release
        m_hovered.reset();  // a box takes more than what was under the pointer
        m_pointedEdge.reset();
        m_pointedLine.reset();
        break;
    case Grab::Kind::Gizmo: {
        // The gizmo as it stood when it was taken hold of: what it stands on changes as it is dragged.
        if (!drag.gizmo) {
            break;
        }
        const session::TableGizmo& held = *drag.gizmo;
        if (held.mode == session::GizmoMode::Rotate) {
            double angle = drag.angleWas + session::turnBy(held, drag.pressedAt, at);
            angle = std::remainder(roundTo(angle, snapping ? 15.0 : 0.1), 360.0);
            m_readout = QString::fromStdString(formatValue(angle, Unit::Angle));
            emit gestured(session::RotatePanel{grab.panel, angle, phase});
        } else {
            // Whole hundredths, or tenths when snapping.
            const double step = snapping ? 0.1 : 0.01;
            const session::Factors by = session::scaleBy(held, grab.handle, drag.pressedAt, at);
            const double x = std::max(roundTo(by.x, step), step);
            const double y = std::max(roundTo(by.y, step), step);
            m_readout = QString::fromStdString(formatValue(x, Unit::Fraction) + " × " + formatValue(y, Unit::Fraction));
            emit gestured(session::ScalePanel{grab.panel, x, y, phase});
        }
        break;
    }
    default: {
        // Where the thing ends up: on the grid when snapping; otherwise whole
        // millimetres, so the recorded numbers stay readable.
        const Vec2 target = snapped(grab.thingWasAt + at - drag.pressedAt, snapping);
        double dx = roundTo(target.x - grab.thingWasAt.x, snapping ? 1e-6 : 0.1);
        double dy = roundTo(target.y - grab.thingWasAt.y, snapping ? 1e-6 : 0.1);
        holdToAxis(dx, dy);
        m_readout = moveSaid(dx, dy);
        if (grab.kind == Grab::Kind::Panel) {
            emit gestured(session::MovePanel{grab.panel, grab.thingWasAt + Vec2{dx, dy}, phase});
        }
        if (grab.kind == Grab::Kind::Corner) {
            emit gestured(session::MoveCorner{grab.panel, grab.corner, {dx, dy}, phase, drag.along});
        }
        if (grab.kind == Grab::Kind::LineEnd) {
            const Vec2 free = grab.thingWasAt + Vec2{dx, dy};
            // Held to an axis it goes only along it.
            const session::ClickedPlace to = oneAxis ? session::ClickedPlace(free) : lineEndGoes(drag, screen, free);
            if (oneAxis) {
                drag.onto.reset();
            }
            if (drag.onto) {
                m_readout = std::holds_alternative<CornerRef>(to) ? "onto this corner" : "onto this edge";
            }
            emit gestured(session::MoveLineEndTo{grab.panel, grab.line,
                                                 grab.endHandle ? LineBetween::Corner::End : LineBetween::Corner::Start, to, phase});
        }
        if (grab.kind == Grab::Kind::Handle) {
            emit gestured(session::MoveHandle{grab.panel, grab.edge, grab.endHandle, {dx, dy}, phase});
        }
        if (grab.kind == Grab::Kind::Bend && grab.line != LineRef{}) {
            emit gestured(session::MoveLineBend{grab.panel, grab.line, grab.thingWasAt + Vec2{dx, dy}, phase});
        }
        if (grab.kind == Grab::Kind::Bend && grab.line == LineRef{}) {
            emit gestured(session::MoveEdgeBend{grab.panel, grab.edge, grab.thingWasAt + Vec2{dx, dy}, phase});
        }
    }
    }
    update();
}

void TableView::mouseMoveEvent(QMouseEvent* event) {
    m_pointer = event->position();
    m_pointerInside = true;
    if (m_pasting && !(event->buttons() & (Qt::RightButton | Qt::MiddleButton))) {
        emit gestured(session::PastePanel{toTable(event->position()), session::DragPhase::Continue});
        return;
    }
    if (event->buttons().testAnyFlags(Qt::RightButton | Qt::MiddleButton)) {
        const QPointF moved = event->position() - m_panFrom;
        m_centre = {m_centre.x - moved.x() / m_scale, m_centre.y + moved.y() / m_scale};
        m_panFrom = event->position();
        update();
    } else if (m_choosing) {
        const std::optional<Reference> was = m_choiceOffered;
        m_choiceOffered = choiceAt(event->position());
        setCursor(m_choiceOffered ? Qt::PointingHandCursor : Qt::ArrowCursor);
        if (was != m_choiceOffered) {
            update();
        }
    } else if (m_alongOutline && event->buttons().testFlag(Qt::LeftButton)) {
        dragAlongOutline(event->position());
    } else if (m_dartDrawn && event->buttons().testFlag(Qt::LeftButton)) {
        if (m_dartDrawn->to || distance(event->position(), m_dartDrawn->pressedOnScreen) >= 6.0) {
            const Vec2 to = toTable(event->position());
            m_dartDrawn->to = Vec2{roundTo(to.x, 0.1), roundTo(to.y, 0.1)};
            m_dartDrawn->snapping = event->modifiers().testFlag(Qt::ControlModifier);
        }
        update();
    } else if (m_grainHeld && event->buttons().testFlag(Qt::LeftButton)) {
        turnGrain(*m_grainHeld, event->position(), event->modifiers().testFlag(Qt::ControlModifier));
        update();
    } else if (m_endHeld && event->buttons().testFlag(Qt::LeftButton)) {
        // The held end goes to the place on its panel's outline nearest the pointer, once the pointer has moved.
        const SeamHandle& handle = m_endHeld->handle;
        const std::vector<SeamStretch>* side = m_selectedSeam ? &(handle.sideB ? m_selectedSeam->seam.b : m_selectedSeam->seam.a) : nullptr;
        if (side && handle.stretch < side->size() && (m_endHeld->to || distance(event->position(), m_endHeld->pressedOnScreen) >= 3.0)) {
            if (const Drawn* d = drawnOf((*side)[handle.stretch].panel)) {
                m_endHeld->to = outlinePlaceAt(*d, event->position());
            }
        }
        update();
    } else if (m_cutting) {
        Cutting& cutting = *m_cutting;
        const std::optional<Cut::Side> was = cutting.keep;
        cutting.keep = sideOfCut(event->position());
        setCursor(cutting.keep ? Qt::PointingHandCursor : Qt::ArrowCursor);
        if (was != cutting.keep) {
            update();
        }
    } else if (!selecting()) {
        m_offer = m_drawFrom ? std::nullopt : offerAt(event->position());
        setCursor(m_offer && (m_offer->edge || m_offer->place || m_offer->line) ? Qt::PointingHandCursor : Qt::CrossCursor);
        update();
    } else if (m_drag && event->buttons().testFlag(Qt::LeftButton)) {
        m_drag->adds = event->modifiers().testAnyFlags(Qt::ShiftModifier | Qt::ControlModifier);
        dragTo(event->position(), event->modifiers().testFlag(Qt::ControlModifier), event->modifiers().testFlag(Qt::ShiftModifier), false);
    } else if (pickingCorners()) {
        const std::optional<QPointF> was = m_offered;
        const std::optional<session::TableCorner> corner =
            session::cornerAt(m_allCorners, toTable(event->position()), reach / m_scale, m_selected);
        m_offered = corner ? std::optional<QPointF>(toScreen(corner->at)) : std::nullopt;
        if (corner) {
            setCursor(Qt::PointingHandCursor);
        } else {
            unsetCursor();
        }
        if (was != m_offered) {
            update();
        }
    } else if (pickingEdges()) {
        // An edge first; a line inside a panel, a pleat's fold too, where no edge is near.
        const std::optional<PanelEdge> was = m_pointedEdge;
        const std::optional<PanelLine> wasLine = m_pointedLine;
        // The ends of the one line selected are held first.
        const std::optional<QPointF> wasOffered = m_offered;
        const std::optional<Grab> end = lineEndAt(event->position());
        m_offered = end ? std::optional<QPointF>(toScreen(end->thingWasAt)) : std::nullopt;
        m_pointedEdge = end ? std::nullopt : session::edgeAt(m_edges, toTable(event->position()), reach / m_scale);
        m_pointedLine = end || m_pointedEdge ? std::nullopt : session::lineAt(m_lines, toTable(event->position()), reach / m_scale);
        if (end || m_pointedEdge || m_pointedLine) {
            setCursor(Qt::PointingHandCursor);
        } else {
            unsetCursor();
        }
        if (was != m_pointedEdge || wasLine != m_pointedLine || wasOffered != m_offered) {
            update();
        }
    } else if (pickingSeams()) {
        // A handle of the selected seam is ringed; else the seam a click would take is lit.
        const std::optional<SeamId> was = m_hovered;
        const std::optional<QPointF> wasOffered = m_offered;
        const std::optional<SeamHandle> handle = seamHandleAt(event->position());
        m_offered = handle ? std::optional<QPointF>(handle->at) : std::nullopt;
        m_hovered = handle ? std::nullopt : session::seamAt(m_seams, toTable(event->position()), reach / m_scale, linksDrawn());
        if (handle && handle->kind != SeamHandle::Kind::Notch) {
            setCursor(Qt::OpenHandCursor);
        } else if (handle || m_hovered) {
            setCursor(Qt::PointingHandCursor);
        } else {
            unsetCursor();
        }
        if (was != m_hovered || wasOffered != m_offered) {
            update();
        }
    } else {
        // Ring what the pointer would take hold of, or light the gizmo's handle.
        std::string locked;
        const std::optional<GrainHeld> grain = grainEndAt(event->position());
        const std::optional<Grab> grab = grain ? std::nullopt : grabAt(event->position(), locked);
        const std::optional<QPointF> was = m_offered;
        const std::optional<session::TableHandle> wasHandle = m_gizmoOffered;
        const bool onGizmo = grab && grab->kind == Grab::Kind::Gizmo;
        m_offered = grab && !onGizmo ? std::optional<QPointF>(toScreen(grab->thingWasAt)) : std::nullopt;
        if (const auto arrow = grain ? grainArrow(grain->panel) : std::nullopt) {
            m_offered = (*arrow)[grain->tail ? 1 : 0];
        }
        m_gizmoOffered = onGizmo ? std::optional(grab->handle) : std::nullopt;
        if (grain) {
            setCursor(Qt::OpenHandCursor);
        } else if (grab) {
            setCursor(Qt::PointingHandCursor);
        } else {
            unsetCursor();
        }
        const std::optional<SeamId> wasNear = m_seamNear;
        m_seamNear = session::seamAt(m_seams, toTable(event->position()), reach / m_scale, session::Links::NotDrawn);
        if (was != m_offered || wasHandle != m_gizmoOffered || wasNear != m_seamNear) {
            update();
        }
    }
    emit pointerAt(toTable(event->position()));
}

void TableView::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && m_grainHeld) {
        const GrainHeld held = *m_grainHeld;
        m_grainHeld.reset();
        unsetCursor();
        if (held.to) {
            emit grainDragged(held.panel, *held.to, session::DragPhase::End);
        }
        update();
        return;
    }
    if (event->button() == Qt::LeftButton && m_endHeld) {
        // A grip let go where it was dragged: the seam changed in one step. Let go where it was taken, nothing changes.
        const std::optional<Seam> moved = seamAsHeld();
        m_endHeld.reset();
        unsetCursor();
        if (moved && m_selectedSeam && !(*moved == m_selectedSeam->seam)) {
            emit gestured(session::Sew{.a = moved->a, .b = moved->b, .replacing = m_selectedSeam->id});
        }
        update();
        return;
    }
    if (event->button() == Qt::LeftButton && m_alongOutline) {
        const std::optional<SeamStretch> dragged = candidate();
        const AlongOutline held = *m_alongOutline;
        m_alongOutline.reset();
        take(dragged ? *dragged : sewnFrom({held.panel, held.from.edge}, held.along));
        update();
        return;
    }
    if (event->button() == Qt::LeftButton && m_dartDrawn) {
        const DartDrawn drawn = *m_dartDrawn;
        m_dartDrawn.reset();
        emit gestured(session::AddDartOn{.panel = drawn.panel,
                                         .at = {},
                                         .inside = drawn.from,
                                         .toward = drawn.to,
                                         .snapping = drawn.to && event->modifiers().testFlag(Qt::ControlModifier)});
        update();
        return;
    }
    if (event->button() == Qt::LeftButton && m_drawFrom) {
        // Half centimetres, or the grid's lines when snapping.
        const bool snapping = event->modifiers().testFlag(Qt::ControlModifier);
        const double step = snapping ? gridStep() : 0.5;
        const Vec2 from = *m_drawFrom;
        const Vec2 to = snapped(toTable(event->position()), snapping);
        m_drawFrom.reset();
        update();
        if (m_tool == Tool::Rectangle) {
            const double width = roundTo(std::abs(to.x - from.x), step);
            const double height = roundTo(std::abs(to.y - from.y), step);
            if (width >= 1.0 && height >= 1.0) {
                emit gestured(
                    session::DrawRect{{roundTo(std::min(from.x, to.x), step), roundTo(std::min(from.y, to.y), step)}, width, height});
            }
        } else if (m_tool == Tool::Circle) {
            const double radius = roundTo(std::hypot(to.x - from.x, to.y - from.y), step);
            if (radius >= 1.0) {
                emit gestured(session::DrawCircle{from, radius});
            }
        } else if (m_tool == Tool::Ring) {
            const double radius = roundTo(std::hypot(to.x - from.x, to.y - from.y), step);
            if (radius >= 2.0) {
                emit gestured(session::DrawRing{from, radius});
            }
        }
        return;
    }
    if (event->button() != Qt::LeftButton || !m_drag) {
        return;
    }
    m_pointer = event->position();
    const bool shift = event->modifiers().testFlag(Qt::ShiftModifier);
    const bool adding = shift || event->modifiers().testFlag(Qt::ControlModifier);
    m_drag->adds = adding;
    const std::optional<session::Gesture> boxed = boxTakes();  // what was lit
    const Drag drag = *m_drag;
    if (drag.grab.kind == Grab::Kind::Box) {
        m_drag.reset();
        if (!drag.moved) {
            clickOn(drag.pressedAt, adding);
        } else if (boxed) {
            emit gestured(*boxed);
        }
    } else if (drag.moved) {
        // Shift let go a moment before the button must not make the corner jump at the last event.
        dragTo(event->position(), event->modifiers().testFlag(Qt::ControlModifier), shift || drag.along != session::Along::Both, true);
    } else if (drag.grab.kind == Grab::Kind::LineEnd) {
        m_drag.reset();
        clickOn(drag.pressedAt, adding);  // a click on it is one on the line or the edge there
    } else if (drag.grab.kind == Grab::Kind::Corner) {
        m_drag.reset();
        // A click on a corner selects it. In the corner mode Ctrl adds too, as it does to edges and seams.
        const bool toggles = shift || (pickingCorners() && event->modifiers().testFlag(Qt::ControlModifier));
        emit gestured(
            session::SelectCorners{{{drag.grab.panel, drag.grab.corner}}, toggles ? session::Pick::Toggle : session::Pick::Replace});
    } else if (drag.grab.kind == Grab::Kind::Panel && drag.onClick) {
        m_drag.reset();
        emit gestured(session::SelectPanel{drag.grab.panel, *drag.onClick});  // a click on a selected panel
    }
    m_drag.reset();
    m_readout.clear();
    update();
}

std::optional<session::Gesture> TableView::boxTakes() const {
    if (!m_drag || !m_drag->moved || m_drag->grab.kind != Grab::Kind::Box) {
        return std::nullopt;
    }
    const Vec2 from = m_drag->pressedAt;
    const Vec2 to = toTable(m_pointer);
    const session::Pick how = m_drag->adds ? session::Pick::Add : session::Pick::Replace;
    if (pickingEdges()) {
        return session::SelectEdges{session::edgesIn(m_edges, from, to), how, session::linesIn(m_lines, from, to)};
    }
    if (pickingSeams()) {
        return session::SelectSeams{session::seamsIn(m_seams, from, to), how};
    }
    if (pickingCorners()) {
        const std::vector<session::TableCorner> taken = session::cornersIn(m_allCorners, from, to);
        std::vector<session::PanelCorner> corners(taken.size());
        std::ranges::transform(taken, corners.begin(),
                               [](const session::TableCorner& c) { return session::PanelCorner{c.panel, c.corner}; });
        return session::SelectCorners{std::move(corners), how};
    }
    std::vector<PanelId> touched;
    for (const Drawn& d : m_drawn) {
        if (session::boxTouches(d.pattern, from, to)) {
            touched.push_back(d.panel);
        }
    }
    // One panel selected, and the box touches only it: the box is for its corners. Anything else: panels.
    const Drawn* only = chosen();
    if (only == nullptr || grouped() || touched != std::vector<PanelId>{only->panel}) {
        return session::SelectPanels{std::move(touched), how};
    }
    const auto [left, right] = std::minmax({from.x, to.x});
    const auto [low, high] = std::minmax({from.y, to.y});
    std::vector<session::PanelCorner> inside;
    for (const Vertex& v : only->pattern.vertices) {
        if (!v.seam && v.position.x >= left && v.position.x <= right && v.position.y >= low && v.position.y <= high) {
            inside.push_back({only->panel, v.name});
        }
    }
    return session::SelectCorners{std::move(inside), how};
}

void TableView::clickOn(Vec2 at,
                        bool adding) {
    // A length stands on empty table beside its edge: a click on it, where no edge is, is not a click away from everything.
    // A drag that starts on one still draws its box.
    const QPointF screen = toScreen(at);
    if (m_edgeTotal && m_edgeTotal->contains(screen)) {
        return;
    }
    if (edgeLabelAt(screen) && !(pickingEdges() && session::edgeAt(m_edges, at, reach / m_scale))) {
        return;
    }
    const session::Pick one = adding ? session::Pick::Toggle : session::Pick::Replace;
    if (pickingEdges()) {
        if (const std::optional<PanelEdge> edge = session::edgeAt(m_edges, at, reach / m_scale)) {
            emit gestured(session::SelectEdges{{*edge}, one});
        } else if (const std::optional<PanelLine> line = session::lineAt(m_lines, at, reach / m_scale)) {
            emit gestured(session::SelectEdges{{}, one, {*line}});
        } else if (!adding) {
            emit gestured(session::SelectEdges{{}, session::Pick::Replace});  // a click away from every edge and line
        }
    } else if (pickingSeams()) {
        if (const std::optional<SeamId> seam = session::seamAt(m_seams, at, reach / m_scale, linksDrawn())) {
            emit gestured(session::SelectSeams{{*seam}, one});
        } else if (!adding) {
            emit gestured(session::SelectSeams{{}, session::Pick::Replace});  // a click away from every seam
        }
    } else if (!adding) {
        emit gestured(session::SelectPanel{std::nullopt});  // a click on the empty table, or away from every corner
    }
}

void TableView::mouseDoubleClickEvent(QMouseEvent* event) {
    // Two quick clicks with a drawing tool, or while a layer's reference is chosen, are two clicks, not a double-click.
    if (!selecting() || m_choosing) {
        mousePressEvent(event);
        return;
    }
    if (event->button() != Qt::LeftButton) {
        return;
    }
    const QPointF at = event->position();
    // A double-click on the selected panel's edge or its length types the length; a corner or handle under it is
    // taken first.
    if (!picking() && !grouped()) {
        // On a point the Point tool made, its card opens; a formula that locks it against a drag is typed there.
        if (const Drawn* d = chosen()) {
            for (const Vertex& vertex : d->pattern.vertices) {
                if (!vertex.seam && distance(at, toScreen(vertex.position)) < reach) {
                    emit gestured(session::EditPoint{d->panel, vertex.name});
                    return;
                }
            }
        }
        std::string locked;
        if (grabAt(at, locked) || !locked.empty()) {
            return;
        }
        for (const auto& [box, edge] : m_lengthLabels) {
            if (m_selected && box.contains(at)) {
                emit gestured(session::EditLength{*m_selected, edge});
                return;
            }
        }
        for (const auto& [box, line] : m_lineLabels) {
            if (m_selected && box.contains(at)) {
                emit gestured(session::EditLineLength{*m_selected, line});
                return;
            }
        }
    }
    // A double-click on any panel's length, in every mode, types it: that panel is chosen.
    if (const std::optional<PanelEdge> labelled = edgeLabelAt(at)) {
        emit gestured(session::EditLength{labelled->panel, labelled->edge});
        return;
    }
    // In the edge mode a double-click on an edge types its length; with Shift or Ctrl it is two clicks, that pick edges.
    // On a line with a crease, or a pleat's fold, it opens the crease's card; on any other line it types its length.
    if (pickingEdges() && !(event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier))) {
        if (const std::optional<PanelEdge> edge = session::edgeAt(m_edges, toTable(at), reach / m_scale)) {
            emit gestured(session::EditLength{edge->panel, edge->edge});
            return;
        }
        if (const std::optional<PanelLine> line = session::lineAt(m_lines, toTable(at), reach / m_scale)) {
            const Drawn* d = drawnOf(line->panel);
            if (d && hasCrease(d->pattern, line->line)) {
                emit gestured(session::EditCrease{line->panel, line->line});
            } else {
                emit gestured(session::EditLineLength{line->panel, line->line});
            }
            return;
        }
    }
    // In the corner mode a double-click on a length of the chosen panel types it.
    if (pickingCorners() && m_selected) {
        for (const auto& [box, edge] : m_lengthLabels) {
            if (m_selected && box.contains(at)) {
                emit gestured(session::EditLength{*m_selected, edge});
                return;
            }
        }
    }
    // In the corner mode a double-click on a corner asks for its place, as in the panel mode; with Shift or
    // Ctrl it is two clicks, which choose more corners.
    if (pickingCorners() && !(event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier))) {
        if (const std::optional<session::TableCorner> corner = session::cornerAt(m_allCorners, toTable(at), reach / m_scale, m_selected)) {
            emit gestured(session::EditPoint{corner->panel, corner->corner});
            return;
        }
    }
    // On seams, and on corners with Shift or Ctrl, two quick clicks are two clicks.
    if (picking()) {
        mousePressEvent(event);
        return;
    }
    if (grouped()) {
        return;
    }
    if (const std::optional<EdgeRef> edge = edgeAt(at); edge && m_selected) {
        emit gestured(session::EditLength{*m_selected, *edge});
        // Inside a panel drawn as a rectangle, circle or ring, its card opens again.
    } else if (const Drawn* d = under(toTable(at))) {
        emit gestured(session::EditShape{d->panel});
    }
}

//----------------------------------------------------------------------------
// The drawing tools: what each would act on under the pointer, what a click
// does, and what is half drawn.

namespace {

constexpr double snapPixels = 8.0;      // how near an end or the middle of an edge, in pixels, a dragged end snaps to it
constexpr double wayChosenAfter = 6.0;  // how far, in pixels, a drag along an outline goes before its way round is chosen

// Whether a stretch is one edge from end to end.
bool wholeEdge(const SeamStretch& stretch) {
    return stretch.from.edge == stretch.to.edge && std::abs(std::abs(stretch.to.at - stretch.from.at) - 1.0) < 1e-9;
}

// How far along a panel's outline a place is, counter-clockwise from the start of its first edge, in cm.
double roundTheOutline(const Pattern& pattern,
                       const OnEdge& place) {
    double before = 0.0;
    for (const Edge& edge : pattern.edges) {
        if (edge.name == place.edge) {
            return before + place.at * pattern.length(edge.name);
        }
        before += pattern.length(edge.name);
    }
    return before;
}

// The stretch walked forwards round its panel's outline, or against it.
SeamStretch walked(const SeamStretch& stretch,
                   bool forwards) {
    return stretch.forwards == forwards ? stretch : stretch.turned();
}

// The way a stretch added to a side walks so that the seam is sewn straight: every outline runs counter-clockwise
// and every panel lies front up on the table, so a straight seam's two sides run opposite ways round their panels.
// Each stretch walks the way of the first of its side; the first of the second side, the other way from the first
// side's. Empty for the very first stretch, whose way the click chooses.
std::optional<bool> straightWay(const std::array<std::vector<SeamStretch>, 2>& sides,
                                std::size_t side) {
    if (!sides[side].empty()) {
        return sides[side].front().forwards;
    }
    if (side == 1 && !sides[0].empty()) {
        return !sides[0].front().forwards;
    }
    return std::nullopt;
}

double lengthOf(const Pattern& pattern,
                const SeamStretch& stretch) {
    double sum = 0.0;
    for (const SewnPart& part : partsOf(pattern, stretch)) {
        sum += part.length;
    }
    return sum;
}

// Whether a stretch starts where another ends round the same outline, so that the seam walks on from the one into
// the other.
bool walksOnInto(const Pattern& pattern,
                 const SeamStretch& earlier,
                 const SeamStretch& later) {
    if (!(earlier.panel == later.panel)) {
        return false;
    }
    double total = 0.0;
    for (const Edge& edge : pattern.edges) {
        total += pattern.length(edge.name);
    }
    if (total <= 0.0) {
        return false;
    }
    const double gap = std::fmod(std::abs(roundTheOutline(pattern, earlier.to) - roundTheOutline(pattern, later.from)), total);
    return gap < 1e-6 || total - gap < 1e-6;
}

// Whether a stretch passes an edge.
bool passes(const Pattern& pattern,
            const SeamStretch& stretch,
            const PanelEdge& edge) {
    return stretch.panel == edge.panel &&
           std::ranges::any_of(partsOf(pattern, stretch), [&](const SewnPart& part) { return part.edge.edge == edge.edge; });
}

}  // namespace

std::optional<TableView::Offer> TableView::offerAt(QPointF screen) const {
    const Vec2 at = toTable(screen);
    std::optional<Offer> best;
    double nearest = reach * 1.5;
    switch (m_tool) {
    case Tool::Curve:
    case Tool::FreeCurve:
    case Tool::Length:
    case Tool::Mirror:
    case Tool::Pleats:
    case Tool::Sew:
    case Tool::SewSeveral:
        nearest = reach;
        for (const Drawn& d : m_drawn) {
            for (const Edge& edge : d.pattern.edges) {
                if (edge.seam) {
                    continue;  // a ring's closing slit is not an edge of the cloth
                }
                if (m_tool == Tool::Mirror && (edge.arc || edge.cubic)) {
                    continue;  // a mirror needs a straight edge
                }
                if (m_tool == Tool::Pleats && edge.cubic) {
                    continue;  // pleats a straight edge or an arc
                }
                if (m_sewFrom && m_sewFrom->panel == d.panel && m_sewFrom->from.edge == edge.name && wholeEdge(*m_sewFrom)) {
                    continue;
                }
                if (const double off = pixelsFrom(screen, edgePoints(d.pattern, edge)); off < nearest) {
                    nearest = off;
                    best = Offer{.panel = d.panel, .edge = edge.name};
                    if (m_tool == Tool::Sew || m_tool == Tool::SewSeveral) {
                        best->note = QString::fromStdString(formatValue(d.pattern.length(edge.name), Unit::Length));
                        if (m_tool == Tool::SewSeveral && chosenToSew({d.panel, edge.name})) {
                            best->note += ": a click turns it round";
                        }
                        best->along = fractionAlong(d.pattern, edge, at);
                    }
                }
            }
        }
        // The Curve tool bends a line of the Line tool, and the Length tool gives it the distance between its ends.
        if (m_tool == Tool::Curve || m_tool == Tool::Length) {
            for (const Drawn& d : m_drawn) {
                for (const InternalLine& line : d.pattern.lines) {
                    if (!line.startCorner) {
                        continue;
                    }
                    if (const double off = pixelsFrom(screen, linePoints(line)); off < nearest) {
                        nearest = off;
                        best = Offer{.panel = d.panel, .line = line.name};
                    }
                }
            }
        }
        return best;

    case Tool::Point:
    case Tool::Dart:
    case Tool::Line: {
        // A corner or a point inside that is near, a place on an edge that is near, or else a place inside the
        // panel the pointer is in.
        const Drawn* inside = under(at);
        for (const Drawn& d : m_drawn) {
            if (m_tool == Tool::Line && m_lineFrom && !(m_lineFrom->panel == d.panel)) {
                continue;  // the second end goes on the same panel
            }
            bool onACorner = false;
            const auto here = [&](const CornerRef& name, Vec2 position) {
                const double off = distance(screen, toScreen(position));
                if (off >= std::min(nearest, reach)) {
                    return;
                }
                onACorner = true;
                nearest = off;
                best = Offer{.panel = d.panel};
                if (m_tool == Tool::Line) {
                    best->place = name;
                    best->placeAt = position;
                } else {
                    best->note = "A corner is here already.";
                }
            };
            for (const Vertex& vertex : d.pattern.vertices) {
                if (!vertex.seam) {
                    here(vertex.name, vertex.position);
                }
            }
            if (m_tool == Tool::Line) {
                for (const InnerPoint& point : d.pattern.points) {
                    here(point.name, point.position);
                }
            }
            if (onACorner) {
                continue;  // a corner under the pointer is what is meant, not the edge beside it
            }
            if (std::optional<OutlinePoint> point = nearestOnOutline(d.pattern, at)) {
                point->along = roundTo(point->along, 0.001);
                const double off = distance(screen, toScreen(point->position));
                if (off < nearest) {
                    nearest = off;
                    best = Offer{.panel = d.panel};
                    best->place = *point;
                    best->placeAt = point->position;
                    best->note = QString::fromStdString(formatValue(point->along, Unit::Fraction) + " along");
                }
            }
        }
        // Nothing of the outline is near: with the Dart tool a place inside a panel, for a dart inside it.
        if (!best && inside && m_tool == Tool::Dart) {
            best = Offer{.panel = inside->panel};
            best->placeAt = {roundTo(at.x, 0.1), roundTo(at.y, 0.1)};
            best->place = best->placeAt;
            best->note = "press and drag: a dart inside the panel";
        }
        // Nothing of the outline is near: a place inside a panel, for a line to start or end on.
        if (!best && inside && m_tool == Tool::Line && (!m_lineFrom || m_lineFrom->panel == inside->panel)) {
            best = Offer{.panel = inside->panel};
            best->placeAt = {roundTo(at.x, 0.1), roundTo(at.y, 0.1)};
            best->place = best->placeAt;
            best->note = "a point inside";
        }
        return best;
    }

    case Tool::Crease:
        // Any line near the pointer, whatever drew it and wherever it ends.
        for (const Drawn& d : m_drawn) {
            for (const InternalLine& line : d.pattern.lines) {
                if (const double off = pixelsFrom(screen, linePoints(line)); off < nearest) {
                    nearest = off;
                    best = Offer{.panel = d.panel, .line = line.name};
                }
            }
        }
        // And a pleat's two folds, each a line of its Pleats layer.
        for (const Drawn& d : m_drawn) {
            for (const Pleat& pleat : d.pattern.pleats) {
                for (const LineRef fold : pleat.folds) {
                    if (const std::vector<Vec2> along = pointsOfLine(d.pattern, fold); !along.empty()) {
                        if (const double off = pixelsFrom(screen, along); off < nearest) {
                            nearest = off;
                            best = Offer{.panel = d.panel, .line = fold};
                        }
                    }
                }
            }
        }
        return best;

    case Tool::Cut:
    case Tool::Split: {
        // Split takes any line near the pointer; Cut a line of the panel the pointer is in.
        const Drawn* inside = under(at);
        if (m_tool == Tool::Cut) {
            nearest = 1e300;
        }
        for (const Drawn& d : m_drawn) {
            if (m_tool == Tool::Cut && &d != inside) {
                continue;
            }
            for (const InternalLine& line : d.pattern.lines) {
                // A line that ends inside the panel goes from nowhere to nowhere: it cuts nothing.
                const auto onOutline = [&](Vec2 end) {
                    const std::optional<OutlinePoint> there = nearestOnOutline(d.pattern, end);
                    return there && length(there->position - end) < 1e-5;
                };
                if (!onOutline(line.start) || !onOutline(line.end)) {
                    continue;
                }
                const std::vector<Vec2> shape = linePoints(line);
                const double off = pixelsFrom(screen, shape);
                if (off >= nearest) {
                    continue;
                }
                nearest = off;
                best = Offer{.panel = d.panel, .line = line.name};
            }
        }
        if (!best && inside && m_tool == Tool::Cut) {
            best = Offer{.panel = inside->panel, .note = "Draw a line across it first."};
        }
        return best;
    }
    default: return std::nullopt;
    }
}

void TableView::pressWithTool(QPointF screen,
                              bool snapping) {
    const Vec2 at = toTable(screen);
    switch (m_tool) {
    case Tool::Rectangle: m_drawFrom = snapped(at, snapping); break;
    case Tool::Circle:
    case Tool::Ring: m_drawFrom = snapped({roundTo(at.x, 0.5), roundTo(at.y, 0.5)}, snapping); break;
    default: {
        const std::optional<Offer> offer = offerAt(screen);
        m_offer.reset();
        if (!offer) {
            break;
        }
        if (offer->edge) {
            const PanelEdge side{offer->panel, *offer->edge};
            if (m_tool == Tool::Curve || m_tool == Tool::FreeCurve) {
                emit gestured(session::BendEdge{side.panel, side.edge, m_tool == Tool::FreeCurve});
            }
            if (m_tool == Tool::Length) {
                emit gestured(session::EditLength{side.panel, side.edge, true});
            }
            if (m_tool == Tool::Mirror) {
                emit gestured(session::MirrorAcross{side.panel, side.edge});
            }
            if (m_tool == Tool::Pleats) {
                emit gestured(session::PleatEdge{side.panel, side.edge});
            }
            // A Sew tool's press is told on release: a click takes the whole edge, a drag along the outline part of it.
            if (m_tool == Tool::Sew || m_tool == Tool::SewSeveral) {
                const OnEdge pressed{side.edge, roundTo(offer->along, 0.001)};
                m_alongOutline = AlongOutline{side.panel, pressed, pressed, offer->along, screen, std::nullopt};
            }
        } else if (offer->place) {
            if (m_tool == Tool::Point) {
                if (const OutlinePoint* onEdge = std::get_if<OutlinePoint>(&*offer->place)) {
                    emit gestured(session::AddPointOn{offer->panel, *onEdge});
                }
            }
            if (m_tool == Tool::Dart) {
                if (const OutlinePoint* onEdge = std::get_if<OutlinePoint>(&*offer->place)) {
                    emit gestured(session::AddDartOn{offer->panel, *onEdge});
                } else if (const Vec2* within = std::get_if<Vec2>(&*offer->place)) {
                    m_dartDrawn = DartDrawn{offer->panel, *within, std::nullopt, false, screen};
                }
            }
            if (m_tool == Tool::Line && !m_lineFrom) {
                m_lineFrom = LineStart{offer->panel, *offer->place, offer->placeAt};
                emit hinted("Now click where the line ends: a corner, a place on an edge, or inside the panel. Esc cancels.");
            } else if (m_tool == Tool::Line && m_lineFrom) {
                const LineStart first = *m_lineFrom;
                m_lineFrom.reset();
                emit gestured(session::DrawLine{first.panel, first.place, *offer->place});
            }
        } else if (offer->line) {
            if (m_tool == Tool::Curve) {
                emit gestured(session::BendLineAt{offer->panel, *offer->line});
            }
            if (m_tool == Tool::Length) {
                emit gestured(session::EditLineLength{offer->panel, *offer->line});
            }
            if (m_tool == Tool::Crease) {
                emit gestured(session::FoldAt{offer->panel, *offer->line});
            }
            if (m_tool == Tool::Cut) {
                m_cutting = Cutting{offer->panel, *offer->line};
                m_offer.reset();
                emit hinted("Click the piece that stays. Esc cuts nothing.");
            }
            if (m_tool == Tool::Split) {
                emit gestured(session::SplitAt{offer->panel, *offer->line});
            }
        } else if (!offer->note.isEmpty()) {
            emit told(offer->note);
        }
    }
    }
    update();
}

SeamStretch TableView::sewnFrom(const PanelEdge& edge,
                                double along) {
    return SeamStretch::whole(edge, along < 0.5);
}

session::TableSeam TableView::placedSeam(const std::vector<SeamStretch>& a,
                                         const std::vector<SeamStretch>& b) const {
    // The parts of the stretches on the panels as the table has them: the same names and lengths, turned and moved.
    const auto partsOfSide = [&](const std::vector<SeamStretch>& side) {
        std::vector<SewnPart> parts;
        for (const SeamStretch& stretch : side) {
            if (const Drawn* d = drawnOf(stretch.panel)) {
                const std::vector<SewnPart> here = partsOf(d->pattern, stretch);
                parts.insert(parts.end(), here.begin(), here.end());
            }
        }
        return parts;
    };
    const session::EdgeOnTable edgeAt = [&](const PanelEdge& edge) -> std::vector<Vec2> {
        const Drawn* d = drawnOf(edge.panel);
        return d && d->pattern.contains(edge.edge) ? edgePoints(d->pattern, d->pattern.edge(edge.edge)) : std::vector<Vec2>{};
    };
    return session::tableSeamOf(edgeAt, partsOfSide(a), partsOfSide(b));
}

std::optional<SeamStretch> TableView::candidate() const {
    if (m_alongOutline) {
        const AlongOutline& held = *m_alongOutline;
        const Drawn* d = drawnOf(held.panel);
        if (!held.forwards || !d) {
            return std::nullopt;  // not dragged yet: a click
        }
        const SeamStretch dragged{held.panel, held.from, held.to, *held.forwards};
        return lengthOf(d->pattern, dragged) >= 0.1 ? std::optional(dragged) : std::nullopt;  // under a millimetre is a click
    }
    if (m_offer && m_offer->edge) {
        return sewnFrom({m_offer->panel, *m_offer->edge}, m_offer->along);
    }
    return std::nullopt;
}

std::array<std::vector<SeamStretch>, 2> TableView::sidesWith(const SeamStretch& stretch) const {
    std::array<std::vector<SeamStretch>, 2> sides = m_sewing ? m_sewing->sides : std::array<std::vector<SeamStretch>, 2>{};
    // A click (a whole edge) on an edge that a chosen stretch of either side passes turns that stretch round.
    const PanelEdge clicked{stretch.panel, stretch.from.edge};
    const auto passesClicked = [&](const SeamStretch& chosen) {
        const Drawn* d = drawnOf(chosen.panel);
        return d && passes(d->pattern, chosen, clicked);
    };
    if (wholeEdge(stretch)) {
        for (std::vector<SeamStretch>& side : sides) {
            if (const auto chosen = std::ranges::find_if(side, passesClicked); chosen != side.end()) {
                *chosen = chosen->turned();
                return sides;
            }
        }
    }
    const std::size_t side = m_sewing && m_sewing->second ? 1 : 0;
    const std::optional<bool> way = straightWay(sides, side);
    sides[side].push_back(way ? walked(stretch, *way) : stretch);
    return sides;
}

bool TableView::chosenToSew(const PanelEdge& edge) const {
    if (!m_sewing) {
        return false;
    }
    for (const std::vector<SeamStretch>& side : m_sewing->sides) {
        for (const SeamStretch& chosen : side) {
            if (const Drawn* d = drawnOf(chosen.panel); d && passes(d->pattern, chosen, edge)) {
                return true;
            }
        }
    }
    return false;
}

std::vector<SeamStretch> TableView::walkOrdered(const std::vector<SeamStretch>& side) const {
    const auto follows = [&](const SeamStretch& earlier, const SeamStretch& later) {
        const Drawn* d = drawnOf(earlier.panel);
        return d && walksOnInto(d->pattern, earlier, later);
    };
    // Runs of stretches that walk on into each other, in the order their first was clicked. Where the side goes on
    // to other panels, as round a neck, the side starts where the first clicked starts: nothing goes before it,
    // and a stretch that ends where the side starts closes the ring at the end.
    std::vector<std::vector<SeamStretch>> runs;
    for (std::size_t i = 0; i < side.size(); ++i) {
        const SeamStretch& stretch = side[i];
        const bool goesRound = std::ranges::any_of(side.begin(), side.begin() + static_cast<std::ptrdiff_t>(i),
                                                   [&](const SeamStretch& before) { return !(before.panel == stretch.panel); });
        const auto startsFirst = [&](const std::vector<SeamStretch>& run) { return goesRound && !runs.empty() && &run == &runs.front(); };
        const auto endsBefore =
            std::ranges::find_if(runs, [&](const std::vector<SeamStretch>& run) { return follows(run.back(), stretch); });
        const auto startsAfter = std::ranges::find_if(
            runs, [&](const std::vector<SeamStretch>& run) { return !startsFirst(run) && follows(stretch, run.front()); });
        std::size_t joined = 0;
        if (endsBefore != runs.end()) {
            endsBefore->push_back(stretch);
            joined = static_cast<std::size_t>(endsBefore - runs.begin());
        } else if (startsAfter != runs.end()) {
            startsAfter->insert(startsAfter->begin(), stretch);
            joined = static_cast<std::size_t>(startsAfter - runs.begin());
        } else {
            runs.push_back({stretch});
            continue;
        }
        // The stretch may fill the gap between two runs: they become one, in the place of the earlier.
        for (std::size_t r = 0; r < runs.size(); ++r) {
            if (r == joined) {
                continue;
            }
            const bool after = follows(runs[joined].back(), runs[r].front());
            const bool before = follows(runs[r].back(), runs[joined].front());
            if (!after && !before) {
                continue;
            }
            std::vector<SeamStretch> one = after ? runs[joined] : runs[r];
            const std::vector<SeamStretch>& rest = after ? runs[r] : runs[joined];
            one.insert(one.end(), rest.begin(), rest.end());
            if (goesRound && std::min(r, joined) == 0 && !(one.front() == runs.front().front())) {
                continue;
            }
            runs[std::min(r, joined)] = std::move(one);
            runs.erase(runs.begin() + static_cast<std::ptrdiff_t>(std::max(r, joined)));
            break;
        }
    }
    std::vector<SeamStretch> ordered;
    for (const std::vector<SeamStretch>& run : runs) {
        ordered.insert(ordered.end(), run.begin(), run.end());
    }
    return ordered;
}

void TableView::take(const SeamStretch& stretch) {
    if (m_tool == Tool::Sew && !m_sewFrom) {
        m_sewFrom = stretch;
        emit hinted("Now click the edge to sew it to, or drag along an outline: it runs the way that sews the two straight. Esc cancels.");
    } else if (m_tool == Tool::Sew && m_sewFrom) {
        const SeamStretch first = *m_sewFrom;
        m_sewFrom.reset();
        emit gestured(session::Sew{.a = {first}, .b = {walked(stretch, !first.forwards)}});
    } else if (m_tool == Tool::SewSeveral) {
        const bool second = m_sewing && m_sewing->second;
        const std::optional<SeamId> replacing = m_sewing ? m_sewing->replacing : std::nullopt;
        m_sewing = Sewing{sidesWith(stretch), second, replacing};
        emit hinted(sewingHint());
    }
}

std::optional<OnEdge> TableView::outlinePlaceAt(const Drawn& d,
                                                QPointF screen) const {
    const Edge* nearest = nullptr;
    double off = 1e300;
    for (const Edge& edge : d.pattern.edges) {
        if (!edge.seam) {
            if (const double here = pixelsFrom(screen, edgePoints(d.pattern, edge)); here < off) {
                off = here, nearest = &edge;
            }
        }
    }
    if (!nearest) {
        return std::nullopt;
    }
    double at = fractionAlong(d.pattern, *nearest, toTable(screen));
    const double pixels = d.pattern.length(nearest->name) * m_scale;
    for (const double snap : {0.0, 0.5, 1.0}) {
        if (std::abs(at - snap) * pixels < snapPixels) {
            at = snap;
        }
    }
    return OnEdge{nearest->name, roundTo(at, 0.001)};
}

void TableView::dragAlongOutline(QPointF screen) {
    if (!m_alongOutline) {
        return;
    }
    AlongOutline& held = *m_alongOutline;
    const Drawn* d = drawnOf(held.panel);
    if (!d) {
        return;
    }
    const std::optional<OnEdge> place = outlinePlaceAt(*d, screen);
    if (!place) {
        return;
    }
    held.to = *place;
    // Which way round: the shorter way to where the pointer first went, and that way from then on.
    if (!held.forwards && distance(screen, held.pressedOnScreen) >= wayChosenAfter) {
        double total = 0.0;
        for (const Edge& edge : d->pattern.edges) {
            total += d->pattern.length(edge.name);
        }
        const double ahead = std::fmod(roundTheOutline(d->pattern, held.to) - roundTheOutline(d->pattern, held.from) + total, total);
        held.forwards = ahead <= total / 2.0;
    }
    m_offer.reset();
    update();
}

bool TableView::takeBack() {
    if (m_tool == Tool::Sew && m_sewFrom) {
        m_sewFrom.reset();
        emit hinted(QString::fromUtf8(hintFor(Tool::Sew)));
        update();
        tellSewing();
        return true;
    }
    if (m_tool != Tool::SewSeveral || !m_sewing) {
        return false;
    }
    std::vector<SeamStretch>& side = m_sewing->sides[m_sewing->second ? 1 : 0];
    if (!side.empty()) {
        side.pop_back();
    } else if (m_sewing->second) {
        m_sewing->second = false;
    }
    if (m_sewing->sides[0].empty() && !m_sewing->second && !m_sewing->replacing) {
        m_sewing.reset();
    }
    emit hinted(sewingHint());
    update();
    tellSewing();
    return true;
}

bool TableView::sewingKey(const QKeyEvent& event) {
    if (m_tool != Tool::SewSeveral || !m_sewing) {
        return false;
    }
    if (event.key() == Qt::Key_Backspace) {
        return takeBack();
    }
    const std::vector<SeamStretch>& side = m_sewing->sides[m_sewing->second ? 1 : 0];
    if ((event.key() != Qt::Key_Return && event.key() != Qt::Key_Enter) || side.empty()) {
        return false;
    }
    if (m_sewing->second) {
        const Sewing made = *m_sewing;
        m_sewing.reset();
        emit gestured(session::Sew{.a = walkOrdered(made.sides[0]), .b = walkOrdered(made.sides[1]), .replacing = made.replacing});
        update();
        return true;
    }
    m_sewing->second = true;
    emit hinted(sewingHint());
    update();
    return true;
}

QString TableView::sewingHint() const {
    if (!m_sewing) {
        return QString::fromUtf8(hintFor(Tool::SewSeveral));
    }
    // Each side's length, from the drawn panels' own lengths.
    const auto lengthOf = [&](const std::vector<SeamStretch>& side) {
        double sum = 0.0;
        for (const SeamStretch& stretch : side) {
            if (const Drawn* d = drawnOf(stretch.panel)) {
                for (const SewnPart& part : partsOf(d->pattern, stretch)) {
                    sum += part.length;
                }
            }
        }
        return sum;
    };
    const double first = lengthOf(m_sewing->sides[0]);
    const double second = lengthOf(m_sewing->sides[1]);
    QString lengths = QString::fromStdString("side 1: " + formatValue(first, Unit::Length));
    if (m_sewing->second) {
        lengths += QString::fromStdString(" · side 2: " + formatValue(second, Unit::Length));
        if (!m_sewing->sides[1].empty() && std::abs(first - second) >= 0.05) {
            lengths += QString::fromStdString(", " + formatValue(std::abs(first - second), Unit::Length) + " gathered");
        }
    }
    if (!m_sewing->second) {
        return lengths +
               ". Click more edges of this side, then Enter: each runs the way the first does, and edges that meet are sewn in the order round the outline. A chosen edge clicked again turns round; Backspace or Ctrl+Z takes the last back.";
    }
    if (m_sewing->sides[1].empty()) {
        return lengths +
               ". Now click the edges of the other side: they run the way that sews the two straight, starting where the first side starts.";
    }
    if (m_sewing->replacing) {
        return lengths +
               ". Click a sewn edge to turn its stretch round, more edges to add them, Backspace or Ctrl+Z to take the last back; Enter puts the changed seam in its place, Esc leaves it as it was.";
    }
    return lengths +
           ". Click more edges of this side, or Enter to sew. A chosen edge clicked again turns round; Backspace or Ctrl+Z takes the last back.";
}

std::optional<Seam> TableView::sewingNow() const {
    if (std::optional<Seam> held = seamAsHeld()) {
        return held;
    }
    const std::optional<SeamStretch> next = candidate();
    if (m_tool == Tool::SewSeveral) {
        if (!m_sewing && !next) {
            return std::nullopt;
        }
        // A stretch the pointer is over is shown added; one that a click would turn round is shown as it is, so that
        // what a click changes is seen when it is made.
        std::array<std::vector<SeamStretch>, 2> sides = m_sewing ? m_sewing->sides : std::array<std::vector<SeamStretch>, 2>{};
        if (next && !(wholeEdge(*next) && chosenToSew({next->panel, next->from.edge}))) {
            sides = sidesWith(*next);
        }
        return Seam{.a = walkOrdered(sides[0]), .b = walkOrdered(sides[1])};
    }
    if (m_tool != Tool::Sew) {
        return std::nullopt;
    }
    if (m_sewFrom) {
        return Seam{.a = {*m_sewFrom}, .b = next ? std::vector{walked(*next, !m_sewFrom->forwards)} : std::vector<SeamStretch>{}};
    }
    if (next) {
        return Seam{.a = {*next}, .b = {}};
    }
    return std::nullopt;
}

std::optional<session::TableSeam> TableView::sewPreview() const {
    const std::optional<Seam> seam = sewingNow();
    return seam ? std::optional(placedSeam(seam->a, seam->b)) : std::nullopt;
}

void TableView::tellSewing() {
    std::optional<Seam> now = sewingNow();
    if (now == m_sewingTold) {
        return;
    }
    m_sewingTold = std::move(now);
    emit sewingChanged();
}

bool TableView::drawnAsSewn(SeamId seam) const {
    if (m_sewing && m_sewing->replacing == seam) {
        return false;
    }
    return !(m_endHeld && m_endHeld->to && m_selectedSeam && m_selectedSeam->id == seam);
}

std::vector<TableView::SeamHandle> TableView::seamHandles() const {
    using Part = session::TableSeam::Part;
    if (!pickingSeams() || !m_selectedSeam) {
        return {};
    }
    const session::TableSeam* seam = findBy(m_seams, m_selectedSeam->id, &session::TableSeam::seam);
    if (!seam) {
        return {};
    }
    std::vector<SeamHandle> handles = endsOf(*seam);
    if (seam->fromOnePlace) {
        return handles;  // it has no notches: turned round, a side would not start where the other does
    }
    for (const Part& part : seam->parts) {
        if (const std::optional<AlongLine> notch = notchOf(onScreen(part.along))) {
            handles.push_back({SeamHandle::Kind::Notch, part.sideB, part.stretch, notch->at});
        }
    }
    return handles;
}

std::vector<TableView::SeamHandle> TableView::endsOf(const session::TableSeam& seam) const {
    using Part = session::TableSeam::Part;
    std::vector<SeamHandle> ends;
    // Each stretch's ends: where its first part starts and where its last part ends, with the way the edge runs there.
    const auto same = [](const Part& one, const Part& other) { return one.sideB == other.sideB && one.stretch == other.stretch; };
    const auto add = [&](SeamHandle::Kind kind, const Part& part) {
        const QPolygonF line = onScreen(part.along);
        const bool first = kind == SeamHandle::Kind::Start;
        SeamHandle handle{kind, part.sideB, part.stretch, first ? line.front() : line.back()};
        for (qsizetype n = 1; n < line.size(); ++n) {
            const QPointF way = first ? line[n] - line.front() : line.back() - line[line.size() - 1 - n];
            if (const double size = std::hypot(way.x(), way.y()); size > 1.0) {
                handle.along = way / size;
                break;
            }
        }
        ends.push_back(handle);
    };
    for (std::size_t i = 0; i < seam.parts.size(); ++i) {
        const Part& part = seam.parts[i];
        if (part.along.empty()) {
            continue;
        }
        if (i == 0 || !same(seam.parts[i - 1], part)) {
            add(SeamHandle::Kind::Start, part);
        }
        if (i + 1 == seam.parts.size() || !same(seam.parts[i + 1], part)) {
            add(SeamHandle::Kind::End, part);
        }
    }
    return ends;
}

std::optional<TableView::SeamHandle> TableView::seamHandleAt(QPointF screen) const {
    // A grip before a notch: a grip sits at an end, where a notch may be near.
    std::optional<SeamHandle> best;
    double nearest = reach;
    for (const bool grips : {true, false}) {
        for (const SeamHandle& handle : seamHandles()) {
            if ((handle.kind != SeamHandle::Kind::Notch) == grips) {
                if (const double off = distance(screen, handle.at); off < nearest) {
                    nearest = off, best = handle;
                }
            }
        }
        if (best) {
            return best;
        }
    }
    return std::nullopt;
}

std::optional<Seam> TableView::seamTurnedAt(const SeamHandle& notch) const {
    if (!m_selectedSeam) {
        return std::nullopt;
    }
    Seam seam = m_selectedSeam->seam;
    std::vector<SeamStretch>& side = notch.sideB ? seam.b : seam.a;
    if (notch.stretch >= side.size()) {
        return std::nullopt;
    }
    side[notch.stretch] = side[notch.stretch].turned();
    return seam;
}

std::optional<Seam> TableView::seamAsHeld() const {
    if (!m_selectedSeam || !m_endHeld || !m_endHeld->to) {
        return std::nullopt;
    }
    Seam seam = m_selectedSeam->seam;
    std::vector<SeamStretch>& side = m_endHeld->handle.sideB ? seam.b : seam.a;
    if (m_endHeld->handle.stretch >= side.size()) {
        return std::nullopt;
    }
    SeamStretch& stretch = side[m_endHeld->handle.stretch];
    (m_endHeld->handle.kind == SeamHandle::Kind::Start ? stretch.from : stretch.to) = *m_endHeld->to;
    return seam;
}

std::vector<std::pair<Vec2, Vec2>> TableView::previewLinks() const {
    const std::optional<session::TableSeam> preview = sewPreview();
    return preview ? preview->links : std::vector<std::pair<Vec2, Vec2>>{};
}

void TableView::paintTool(QPainter& p) const {
    const auto polyline = [&](const Drawn& d, const EdgeRef& edge) {
        return d.pattern.contains(edge) ? onScreen(edgePoints(d.pattern, d.pattern.edge(edge))) : QPolygonF();
    };
    p.setBrush(Qt::NoBrush);
    if (m_drawFrom) {
        const Vec2 to = toTable(m_pointer);
        p.setPen(QPen(theme::offered, 2));
        if (m_tool == Tool::Rectangle) {
            p.drawRect(QRectF(toScreen(*m_drawFrom), toScreen(to)).normalized());
            writeByPointer(p, m_pointer,
                           QString::number(std::abs(to.x - m_drawFrom->x), 'f', 1) + " × " +
                               QString::number(std::abs(to.y - m_drawFrom->y), 'f', 1) + " cm");
        } else if (m_tool == Tool::Ring) {
            // Half a turn hanging down from the centre, its inner edge a quarter of the way out, as DrawRing makes it.
            const double radius = std::hypot(to.x - m_drawFrom->x, to.y - m_drawFrom->y);
            constexpr int steps = 48;
            QPolygonF ring;
            for (int i = 0; i <= steps; ++i) {
                ring << toScreen(*m_drawFrom + unitAt(-pi + pi * i / steps) * radius);
            }
            for (int i = steps; i >= 0; --i) {
                ring << toScreen(*m_drawFrom + unitAt(-pi + pi * i / steps) * radius * 0.25);
            }
            p.drawPolygon(ring);
            writeByPointer(p, m_pointer, "outer radius " + QString::fromStdString(formatValue(roundTo(radius, 0.5), Unit::Length)));
        } else {
            const double radius = std::hypot(to.x - m_drawFrom->x, to.y - m_drawFrom->y);
            p.drawEllipse(toScreen(*m_drawFrom), radius * m_scale, radius * m_scale);
            writeByPointer(p, m_pointer, "radius " + QString::fromStdString(formatValue(roundTo(radius, 0.5), Unit::Length)));
        }
    }
    // The seam as a click would make it: its notches, its pieces and their numbers, drawn over the edges below, the
    // first side blue and the second green.
    const std::optional<session::TableSeam> preview = sewPreview();
    const auto paintSides = [&](const session::TableSeam& seam, double width) {
        for (const session::TableSeam::Part& part : seam.parts) {
            p.setPen(QPen(part.sideB ? theme::seamSecond : theme::seam, width, Qt::SolidLine, Qt::RoundCap));
            strokeSegments(p, onScreen(part.along), false);
        }
    };
    if (m_sewing && preview) {
        // Sew several: what is chosen, thick, as the first edge of Sew is.
        paintSides(*preview, 6);
        p.setPen(QPen(theme::seam, 1.5, Qt::DashLine));
        for (const auto& [from, to] : preview->links) {
            p.drawLine(toScreen(from), toScreen(to));
        }
    }
    if (m_sewFrom && preview) {
        // Sew's first stretch, thick. Over a second, links show which ends would meet; else a line follows the pointer.
        paintSides(*preview, 6);
        QPolygonF first;
        for (const session::TableSeam::Part& part : preview->parts) {
            if (!part.sideB) {
                first += onScreen(part.along);
            }
        }
        p.setPen(QPen(theme::seam, 1.5, Qt::DashLine));
        for (const auto& [from, to] : preview->links) {
            p.drawLine(toScreen(from), toScreen(to));
        }
        if (preview->links.empty() && !first.isEmpty()) {
            p.drawLine(first[first.size() / 2], m_pointer);
        }
    }
    // The grips at the selected seam's ends, bars across the edge to take hold of; the one under the pointer has arrows
    // for the two ways it goes, and the length of its stretch by the pointer. While one is dragged, the seam as it
    // will be, with its grips and that length.
    const auto paintGrip = [&](const SeamHandle& end, bool held) {
        const QPointF across(-end.along.y(), end.along.x());
        const double reaches = held ? 11.0 : 9.0;
        for (const auto& [colour, width] : {std::pair{theme::table, 8.0}, std::pair{held ? theme::offered : theme::selected, 5.0}}) {
            p.setPen(QPen(colour, width, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(end.at - across * reaches, end.at + across * reaches);
        }
        if (!held) {
            return;
        }
        p.setPen(QPen(theme::offered, 2, Qt::SolidLine, Qt::RoundCap));
        for (const double way : {-1.0, 1.0}) {
            const QPointF tip = end.at + end.along * (way * 19.0);
            const QPointF back = end.along * (way * 5.0);
            p.drawPolyline(QPolygonF({tip - back + across * 5.0, tip, tip - back - across * 5.0}));
        }
    };
    const auto paintLength = [&](const Seam& seam, const SeamHandle& end) {
        const std::vector<SeamStretch>& side = end.sideB ? seam.b : seam.a;
        if (end.stretch >= side.size()) {
            return;
        }
        if (const Drawn* d = drawnOf(side[end.stretch].panel)) {
            p.setPen(theme::offered);
            writeByPointer(p, m_pointer, QString::fromStdString(formatValue(lengthOf(d->pattern, side[end.stretch]), Unit::Length)));
        }
    };
    if (const std::optional<Seam> held = seamAsHeld(); held && preview && m_endHeld) {
        paintSides(*preview, 6);
        p.setPen(QPen(theme::selected, 1.5, Qt::DashLine));
        for (const auto& [from, to] : preview->links) {
            p.drawLine(toScreen(from), toScreen(to));
        }
        const SeamHandle& handle = m_endHeld->handle;
        for (const SeamHandle& end : endsOf(*preview)) {
            paintGrip(end, end.kind == handle.kind && end.sideB == handle.sideB && end.stretch == handle.stretch);
        }
        paintLength(*held, handle);
    } else {
        for (const SeamHandle& handle : seamHandles()) {
            if (handle.kind == SeamHandle::Kind::Notch) {
                continue;
            }
            const bool pointed = m_offered == handle.at;
            paintGrip(handle, pointed);
            if (pointed && m_selectedSeam) {
                paintLength(m_selectedSeam->seam, handle);
            }
        }
    }
    // A stretch being dragged along an outline: its length by the pointer.
    if (m_alongOutline) {
        if (const std::optional<SeamStretch> dragged = candidate()) {
            if (const Drawn* d = drawnOf(dragged->panel)) {
                const bool second = (m_sewing && m_sewing->second) || m_sewFrom.has_value();
                p.setPen(QPen(second ? theme::seamSecond : theme::seam, 6, Qt::SolidLine, Qt::RoundCap));
                for (const session::TableSeam::Part& part : placedSeam({*dragged}, {}).parts) {
                    strokeSegments(p, onScreen(part.along), false);
                }
                p.setPen(theme::offered);
                writeByPointer(p, m_pointer, QString::fromStdString(formatValue(lengthOf(d->pattern, *dragged), Unit::Length)));
            }
        }
    }
    if (m_lineFrom) {
        if (drawnOf(m_lineFrom->panel)) {
            const QPointF from = toScreen(m_lineFrom->at);
            for (const QPen& pen : {casingOf(2.0), QPen(theme::offered, 2, Qt::DashLine)}) {
                p.setPen(pen);
                p.drawLine(from, m_offer && m_offer->place ? toScreen(m_offer->placeAt) : m_pointer);
            }
            p.setBrush(theme::offered);
            p.drawEllipse(from, 5, 5);
            p.setBrush(Qt::NoBrush);
        }
    }
    // The preview's pieces, stitch lines and ways, over the edges below.
    const auto paintPreview = [&] {
        if (!preview) {
            return;
        }
        paintMatching(p, *preview, true, true, 6.0);
        const std::array<const session::TableSeam*, 1> one{&*preview};
        paintSeamWays(p, one, true, true);
    };
    if (!m_offer) {
        paintPreview();
        return;
    }
    if (const Drawn* d = drawnOf(m_offer->panel)) {
        // With edges chosen to sew, the edge under the pointer is in the preview already, in its side's colour.
        const bool inPreview = preview && (m_sewing || m_sewFrom);
        for (const QPen& pen : {casingOf(6.0), QPen(theme::offered, 6, Qt::SolidLine, Qt::RoundCap)}) {
            p.setPen(pen);
            if (m_offer->edge && !inPreview) {
                strokeSegments(p, polyline(*d, *m_offer->edge), false);
            }
            if (m_offer->line) {
                strokeSegments(p, onScreen(pointsOfLine(d->pattern, *m_offer->line)), false);
            }
        }
        if (m_offer->place) {
            p.setPen(Qt::NoPen);
            p.setBrush(theme::offered);
            p.drawEllipse(toScreen(m_offer->placeAt), 5, 5);
        }
    }
    if (!m_offer->note.isEmpty()) {
        p.setPen(m_offer->edge || m_offer->place || m_offer->line ? theme::offered : theme::quiet);
        writeByPointer(p, m_pointer, m_offer->note);
    }
    paintPreview();
}

//----------------------------------------------------------------------------
// An edge, corner or line chosen by a click, for a layer's reference.

void TableView::choose(std::optional<Choice> choice) {
    std::optional<std::vector<Candidate>> now;
    if (choice) {
        if (const Drawn* d = drawnOf(choice->panel)) {
            const Pattern placed = placedOnTable(choice->candidates, d->angle, d->place);
            now.emplace();
            switch (choice->kind) {
            case Choice::Kind::Edge:
                for (const Edge& edge : placed.edges) {
                    if (!edge.seam) {
                        now->push_back({Reference(edge.name), edgePoints(placed, edge)});
                    }
                }
                break;
            case Choice::Kind::Corner:
                for (const Vertex& vertex : placed.vertices) {
                    if (!vertex.seam) {
                        now->push_back({Reference(vertex.name), {vertex.position}});
                    }
                }
                for (const InnerPoint& point : placed.points) {
                    now->push_back({Reference(point.name), {point.position}});
                }
                break;
            case Choice::Kind::Line:
                for (const InternalLine& line : placed.lines) {
                    now->push_back({Reference(line.name), linePoints(line)});
                }
                break;
            }
        }
    }
    if (now == m_choosing) {
        return;  // offered again after every change: painted only when it is another choice
    }
    m_choosing = std::move(now);
    if (!m_choosing) {
        m_choiceOffered.reset();
    }
    update();
}

std::optional<Reference> TableView::choiceAt(QPointF screen) const {
    if (!m_choosing) {
        return std::nullopt;
    }
    std::optional<Reference> nearest;
    double best = reach;
    for (const Candidate& candidate : *m_choosing) {
        if (const double off = pixelsFrom(screen, candidate.shape); off < best) {
            best = off, nearest = candidate.reference;
        }
    }
    return nearest;
}

void TableView::paintChoice(QPainter& p) const {
    if (!m_choosing) {
        return;
    }
    // Every candidate in faint teal; the one under the pointer brighter and thicker.
    QColor faint = theme::formula;
    faint.setAlpha(150);
    for (const auto& [reference, shape] : *m_choosing) {
        const bool lit = m_choiceOffered && *m_choiceOffered == reference;
        if (shape.size() == 1) {
            p.setPen(Qt::NoPen);
            p.setBrush(lit ? theme::offered : faint);
            p.drawEllipse(toScreen(shape.front()), lit ? 8 : 6, lit ? 8 : 6);
            continue;
        }
        p.setBrush(Qt::NoBrush);
        for (const QPen& pen : {casingOf(lit ? 6.0 : 3.0), QPen(lit ? theme::offered : faint, lit ? 6 : 3, Qt::SolidLine, Qt::RoundCap)}) {
            p.setPen(pen);
            strokeSegments(p, onScreen(shape), false);
        }
    }
}

//----------------------------------------------------------------------------
// A length typed on the table: the bar by the edge's label, the anchors that say
// which end stays, and the outline as it was.

QLineEdit* TableView::lengthEditor() const { return m_card && m_card->isVisible() ? m_card->field() : nullptr; }

void TableView::showLengthProblem(const QString& problem) { m_card->showProblem(problem); }

QLineEdit* TableView::nameEditor() const { return m_nameCard && m_nameCard->isOpen() ? m_nameCard->field() : nullptr; }

void TableView::showNameProblem(const QString& problem) { m_nameCard->showProblem(problem); }

void TableView::closeLength() {
    m_card->dismiss();
    m_typing.reset();
    update();
}

void TableView::nameLength(const session::Outcome::NameField& what) {
    m_naming = what;
    m_nameCard->open(QString::fromStdString(what.name));
    placeNameCard();
    update();
}

void TableView::closeName() {
    m_nameCard->dismiss();
    m_naming.reset();
    update();
}

void TableView::showKeeping(SetLength::Keeping keeping) {
    if (!m_typing || !m_typing->keeping) {
        return;
    }
    m_typing->keeping = keeping;
    update();
}

void TableView::typeLength(const session::Outcome::LengthField& what,
                           const QString& text) {
    // The panel as it is when the bar first opens is what the preview is shown against.
    if (!m_card->isVisible()) {
        const Drawn* d = chosen();
        m_ghost = d ? d->pattern : Pattern{};
    }
    m_typing = what;
    m_card->open(what, text);
    placeEditor();
    update();
}

std::optional<TableView::Anchors> TableView::anchors() const {
    const Drawn* d = chosen();
    if (!m_typing || !m_typing->keeping || !m_card->isVisible() || !d) {
        return std::nullopt;
    }
    // The two ends of what is typed, on the screen: those of an edge, or of a line.
    QPointF start;
    QPointF end;
    QPointF outward;
    if (m_typing->line) {
        const auto line = std::ranges::find(d->pattern.lines, *m_typing->line, &InternalLine::name);
        if (line == d->pattern.lines.end()) {
            return std::nullopt;
        }
        start = toScreen(line->start);
        end = toScreen(line->end);
        outward = lineSideways(end - start);
    } else {
        if (!d->pattern.contains(m_typing->edge)) {
            return std::nullopt;
        }
        const Edge& edge = d->pattern.edge(m_typing->edge);
        start = toScreen(d->pattern.vertices[edge.start].position);
        end = toScreen(d->pattern.vertices[edge.end].position);
        outward = stepAway(*this, d->pattern, edge);
    }
    const QPointF along = end - start;
    // The ends are told apart by where they are on the screen: left and right for an edge that runs
    // across, top and bottom for one that runs up.
    const bool across = std::abs(along.x()) >= std::abs(along.y());
    const bool startFirst = across ? along.x() >= 0.0 : along.y() >= 0.0;
    Anchors set;
    set.at[0] = startFirst ? start : end;
    set.at[2] = startFirst ? end : start;
    set.at[1] = (start + end) / 2.0;
    set.keeps[0] = startFirst ? SetLength::Keeping::Start : SetLength::Keeping::End;
    set.keeps[1] = SetLength::Keeping::Middle;
    set.keeps[2] = startFirst ? SetLength::Keeping::End : SetLength::Keeping::Start;
    set.word[0] = across ? "Left" : "Top";
    set.word[1] = "Midpoint";
    set.word[2] = across ? "Right" : "Bottom";
    set.outward = outward;
    // On a short edge the three would lie on top of each other: they go in a row beside it, with a line from each.
    const double length = std::hypot(along.x(), along.y());
    set.beside = length < 190.0;
    if (!set.beside) {
        for (int i = 0; i < 3; ++i) {
            set.target[i] = set.at[i];
        }
    } else {
        const QPointF unit = length > 1e-6
                                 ? (set.at[2] - set.at[0]) / std::hypot(set.at[2].x() - set.at[0].x(), set.at[2].y() - set.at[0].y())
                                 : QPointF(1, 0);
        const QPointF centre = set.at[1] - set.outward * 44.0;
        set.target[0] = centre - unit * 68.0;
        set.target[1] = centre;
        set.target[2] = centre + unit * 68.0;
    }
    return set;
}

QString TableView::anchorWord(SetLength::Keeping keeping) const {
    const std::optional<Anchors> set = anchors();
    if (set) {
        for (int i = 0; i < 3; ++i) {
            if (set->keeps[i] == keeping) {
                return set->word[i];
            }
        }
    }
    return {};
}

QPointF TableView::anchorPosition(SetLength::Keeping keeping) const {
    const std::optional<Anchors> set = anchors();
    if (set) {
        for (int i = 0; i < 3; ++i) {
            if (set->keeps[i] == keeping) {
                return set->target[i];
            }
        }
    }
    return {};
}

std::optional<SetLength::Keeping> TableView::anchorAt(QPointF screen) const {
    const std::optional<Anchors> set = anchors();
    if (!set) {
        return std::nullopt;
    }
    for (int i = 0; i < 3; ++i) {
        if (QLineF(screen, set->target[i]).length() <= 16.0) {
            return set->keeps[i];
        }
    }
    return std::nullopt;
}

void TableView::placeEditor() {
    if (!m_typing || !m_card->isVisible()) {
        return;
    }
    // By the edge's label, on the side away from the panel; where it has none (it was left out for
    // lying over another), by the pointer.
    QPointF anchor = m_pointer;
    QPointF outward(0, -1);
    const Drawn* d = chosen();
    if (m_typing->line) {
        for (const auto& [box, line] : m_lineLabels) {
            if (!(line == *m_typing->line)) {
                continue;
            }
            anchor = box.center();
            const auto drawn =
                d ? std::ranges::find(d->pattern.lines, line, &InternalLine::name) : std::vector<InternalLine>::const_iterator{};
            if (d != nullptr && drawn != d->pattern.lines.end()) {
                outward = lineSideways(toScreen(drawn->end) - toScreen(drawn->start));
            }
        }
    } else {
        for (const auto& [box, edge] : m_lengthLabels) {
            if (!(edge == m_typing->edge)) {
                continue;
            }
            anchor = box.center();
            if (d && d->pattern.contains(edge)) {
                outward = stepAway(*this, d->pattern, d->pattern.edge(edge));
            }
        }
    }
    placeBeside(*m_card, anchor, outward);
}

void TableView::placeBeside(QWidget& card,
                            QPointF anchor,
                            QPointF outward,
                            std::span<const Bounds> clearOf) {
    const QSize size = card.size();
    // Where the card would be, beside a place on one side of it and pushed in from the view's border.
    const auto placed = [&](QPointF by, QPointF side) {
        QPointF at = by - QPointF(size.width() / 2.0, size.height() / 2.0);
        if (std::abs(side.y()) >= std::abs(side.x())) {
            at.ry() += side.y() * (size.height() / 2.0 + 18);
        } else {
            at.rx() += side.x() * (size.width() / 2.0 + 24);
        }
        const int margin = 6;
        return QRect(QPoint(std::clamp(qRound(at.x()), margin, std::max(margin, width() - size.width() - margin)),
                            std::clamp(qRound(at.y()), margin, std::max(margin, height() - size.height() - margin))),
                     size);
    };
    const auto onScreen = [&](const Bounds& box) {
        return QRectF(toScreen(box.min), toScreen(box.max)).normalized().adjusted(-12, -12, 12, 12);
    };
    const auto covers = [&](const QRect& there) {
        return std::ranges::any_of(clearOf, [&](const Bounds& box) { return QRectF(there).intersects(onScreen(box)); });
    };
    QRect best = placed(anchor, outward);
    if (covers(best)) {
        // Pushed back over what it sets: the first side of that where it covers nothing it must not.
        const QRectF own = onScreen(clearOf.front());
        const std::array<std::pair<QPointF, QPointF>, 4> sides{{
            {{own.right(), own.center().y()}, {1, 0}},
            {{own.left(), own.center().y()}, {-1, 0}},
            {{own.center().x(), own.bottom()}, {0, 1}},
            {{own.center().x(), own.top()}, {0, -1}},
        }};
        for (const auto& [by, side] : sides) {
            if (const QRect there = placed(by, side); !covers(there)) {
                best = there;
                break;
            }
        }
    }
    if (card.pos() != best.topLeft()) {
        card.move(best.topLeft());
    }
}

namespace {

// The arrow for a way on the screen: across or up and down, whichever it goes more.
QString arrowFor(QPointF way) {
    if (std::abs(way.x()) >= std::abs(way.y())) {
        return way.x() >= 0.0 ? "→" : "←";
    }
    return way.y() >= 0.0 ? "↓" : "↑";
}

}  // namespace

void TableView::openBeside(Card& card,
                           CardPlace place) {
    placeCard(card, place);
    m_cardPlaces.insert_or_assign(&card, std::move(place));
    update();
}

void TableView::placeCard(Card& card,
                          const CardPlace& place) {
    if (card.isOpen() && card.isVisible()) {
        placeBeside(card, toScreen(place.by), place.outward, place.clearOf);
    }
}

void TableView::openPleats(const session::Outcome::PleatsField& what,
                           PleatsCard::Shown shown) {
    if (const Drawn* d = drawnOf(what.edge.panel); d && d->pattern.contains(what.edge.edge)) {
        const Edge& edge = d->pattern.edge(what.edge.edge);
        const QPointF runs = toScreen(d->pattern.vertices[edge.end].position) - toScreen(d->pattern.vertices[edge.start].position);
        shown.towardsEnd = arrowFor(runs);
        shown.towardsStart = arrowFor(-runs);
        shown.hipLine = !edge.arc;
    }
    m_pleatsCard->open(what, shown);
    placePleatsCard();
    update();
}

void TableView::placePleatsCard() {
    const std::optional<session::Outcome::PleatsField>& what = m_pleatsCard->what();
    if (!what || !m_pleatsCard->isVisible()) {
        return;
    }
    // By the middle of the edge, on the side away from the panel; where it is gone, by the pointer.
    QPointF anchor = m_pointer;
    QPointF outward(0, -1);
    if (const Drawn* d = drawnOf(what->edge.panel); d && d->pattern.contains(what->edge.edge)) {
        const Edge& edge = d->pattern.edge(what->edge.edge);
        anchor = toScreen(midpoint(d->pattern, edge));
        outward = stepAway(*this, d->pattern, edge);
    }
    placeBeside(*m_pleatsCard, anchor, outward);
}

void TableView::openPoint(const session::Outcome::PointField& what,
                          PointCard::Shown shown) {
    const CornerRef corner = what.layer.corner();
    if (const Drawn* d = drawnOf(what.panel); d && d->pattern.contains(corner)) {
        // The edge runs from its start through the point to the end of the piece after it.
        // An arrow says which way the distance runs: from the edge's start towards the point, or from its end.
        const QPointF at = toScreen(d->pattern.position(corner));
        for (const Edge& edge : d->pattern.edges) {
            if (d->pattern.vertices[edge.end].name == corner) {
                shown.fromStart = arrowFor(at - toScreen(d->pattern.vertices[edge.start].position));
            }
            if (d->pattern.vertices[edge.start].name == corner) {
                shown.fromEnd = arrowFor(at - toScreen(d->pattern.vertices[edge.end].position));
            }
        }
    }
    // By the point as it is now, on the side away from the panel; where it is gone, by the pointer.
    CardPlace place{toTable(m_pointer), QPointF(0, -1)};
    if (const Drawn* d = drawnOf(what.panel); d && d->pattern.contains(corner)) {
        place.by = d->pattern.position(corner);
        for (const Edge& edge : d->pattern.edges) {
            if (d->pattern.vertices[edge.end].name == corner) {
                place.outward = stepAway(*this, d->pattern, edge);
            }
        }
        place.clearOf.push_back(Bounds{place.by, place.by});  // the card does not cover the point
    }
    m_pointCard->open(what, shown);
    openBeside(*m_pointCard, std::move(place));
}

void TableView::openCorner(const session::Outcome::CornerField& what) {
    // By the corner, on the side away from the panel, as the point's card is.
    CardPlace place{what.at, QPointF(0, -1)};
    if (const Drawn* d = drawnOf(what.panel); d && d->pattern.contains(what.corner)) {
        for (const Edge& edge : d->pattern.edges) {
            if (d->pattern.vertices[edge.end].name == what.corner) {
                place.outward = stepAway(*this, d->pattern, edge);
            }
        }
    }
    place.clearOf.push_back(Bounds{what.at, what.at});  // the card does not cover the corner
    m_cornerCard->open(what, fieldText(what.at.x, Unit::Length), fieldText(what.at.y, Unit::Length));
    openBeside(*m_cornerCard, std::move(place));
}

void TableView::showPointMeasure(std::optional<PointMeasure> measure) {
    if (measure == m_pointMeasure) {
        return;
    }
    m_pointMeasure = std::move(measure);
    update();
}

bool TableView::onThePointBeingSet(QPointF screen) const {
    if (!m_pointMeasure || !m_pointCard->what()) {
        return false;
    }
    const Drawn* d = drawnOf(m_pointMeasure->panel);
    return d != nullptr && d->pattern.contains(m_pointMeasure->corner) &&
           distance(screen, toScreen(d->pattern.position(m_pointMeasure->corner))) < reach;
}

void TableView::paintPointMeasure(QPainter& p) const {
    if (!m_pointMeasure || !m_pointCard->what()) {
        return;
    }
    const Drawn* d = drawnOf(m_pointMeasure->panel);
    if (!d || !d->pattern.contains(m_pointMeasure->corner)) {
        return;
    }
    const auto onScreen = [&](Vec2 own) { return toScreen(turned(own, d->angle) + d->place); };
    const QColor measure = readableOn(clothOf(*d), theme::formula);
    const QPointF from = onScreen(m_pointMeasure->from);
    const QPointF place = onScreen(m_pointMeasure->place);
    const QPointF point = toScreen(d->pattern.position(m_pointMeasure->corner));
    p.setBrush(Qt::NoBrush);
    const QPointF along = place - from;
    if (const double far = std::hypot(along.x(), along.y()); far > 1.0) {
        // Inside the panel, where the edges' own lengths are not written.
        const QPointF way = along / far;
        QPointF in(-way.y(), way.x());
        if (const auto placed = m_cardPlaces.find(m_pointCard);
            placed != m_cardPlaces.end() && QPointF::dotProduct(in, placed->second.outward) > 0.0) {
            in = -in;
        }
        const QPointF a = from + in * 12.0;
        const QPointF b = place + in * 12.0;
        p.setPen(QPen(measure, 1.5));
        p.drawLine(a, b);
        p.drawLine(from + in * 6.0, from + in * 18.0);    // where it is measured from
        p.drawLine(place + in * 6.0, place + in * 18.0);  // and where it ends, as clearly
        p.drawLine(b, b - way * 8.0 + in * 4.0);          // and the arrow's head at the point's place
        p.drawLine(b, b - way * 8.0 - in * 4.0);
        const QRectF words = QRectF(p.fontMetrics().boundingRect(m_pointMeasure->label)).adjusted(-4, -2, 4, 2);
        const QPointF middle = (a + b) / 2.0 + in * (words.height() / 2.0 + 6.0);
        QRectF box = words;
        box.moveCenter(middle);
        p.fillRect(box, theme::table);
        p.setPen(theme::formula);
        p.drawText(box, Qt::AlignCenter, m_pointMeasure->label);
    }
    if (distance(place, point) > 2.0) {
        p.setPen(QPen(measure, 1.0, Qt::DashLine));
        p.drawLine(place, point);
    }
    p.setPen(QPen(measure, 2.0));
    p.drawEllipse(point, 9.0, 9.0);
}

void TableView::openDart(const session::Outcome::DartField& what,
                         const DartCard::Shown& shown) {
    // By the middle of the dart's opening as it is now, on the side away from its tip; where it is gone, by the pointer.
    CardPlace place{toTable(m_pointer), QPointF(0, -1)};
    if (const Drawn* d = drawnOf(what.panel); d != nullptr && d->pattern.contains(what.layer.start()) &&
                                              d->pattern.contains(what.layer.end()) && d->pattern.contains(what.layer.tip())) {
        place.by = (d->pattern.position(what.layer.start()) + d->pattern.position(what.layer.end())) * 0.5;
        const QPointF out = toScreen(place.by) - toScreen(d->pattern.position(what.layer.tip()));
        if (const double far = std::hypot(out.x(), out.y()); far > 1e-6) {
            place.outward = out / far;
        }
        // The card covers no part of the dart, of the panel's other darts or of their images on a mirrored panel.
        const auto boxOf = [](Vec2 start, Vec2 tip, Vec2 end, Vec2 tail) { return *bounds(std::array{start, tip, end, tail}); };
        const Vec2 tip = d->pattern.position(what.layer.tip());
        place.clearOf.push_back(boxOf(d->pattern.position(what.layer.start()), tip, d->pattern.position(what.layer.end()),
                                      d->pattern.contains(what.layer.tail()) ? d->pattern.position(what.layer.tail()) : tip));
        for (const Drawn::DrawnDart& dart : d->darts) {
            place.clearOf.push_back(boxOf(dart.start, dart.tip, dart.end, dart.tail.value_or(dart.tip)));
        }
    }
    m_dartCard->open(what, shown);
    openBeside(*m_dartCard, std::move(place));
}

void TableView::openCrease(const session::Outcome::CreaseField& what,
                           const CreaseCard::Shown& shown) {
    // By the middle of the line as it is now, beside it, covering none of it; where it is gone, by the pointer.
    CardPlace place{toTable(m_pointer), QPointF(0, -1)};
    const Drawn* d = drawnOf(what.line.panel);
    if (const std::vector<Vec2> along = d ? pointsOfLine(d->pattern, what.line.line) : std::vector<Vec2>{}; along.size() >= 2) {
        const QPolygonF onTheScreen = onScreen(along);
        const AlongLine middle = placeAlong(onTheScreen, 0.5);
        place.by = toTable(middle.at);
        place.outward = lineSideways(middle.ahead);
        place.clearOf.push_back(bounds(along).value_or(Bounds{}));
    }
    m_creaseCard->open(what, shown);
    openBeside(*m_creaseCard, std::move(place));
}

void TableView::openShape(const session::Outcome::ShapeField& what,
                          const ShapeCard::Shown& shown,
                          bool hangsDown) {
    CardPlace place{toTable(m_pointer), QPointF(0, 1)};
    if (const Drawn* d = drawnOf(what.panel)) {
        if (const std::optional<Bounds> box = bounds(d->pattern)) {
            place.by = hangsDown ? Vec2{(box->min.x + box->max.x) / 2.0, box->max.y} : Vec2{(box->min.x + box->max.x) / 2.0, box->min.y};
            place.outward = hangsDown ? QPointF(0, -1) : QPointF(0, 1);
            place.clearOf.push_back(*box);
        }
    }
    m_shapeCard->open(what, shown);
    openBeside(*m_shapeCard, std::move(place));
}

void TableView::paintShapeMeasure(QPainter& p) const {
    // A circle's size as its card has it typed: the radius, the diameter or the length once round.
    const std::optional<session::Outcome::ShapeField>& what = m_shapeCard->what();
    if (!what || !m_shapeCard->isVisible() || !m_shapeCard->isRound()) {
        return;
    }
    const Drawn* d = drawnOf(what->panel);
    const CornerRef start = OpRef<Circle>(what->layer).start();
    if (!d || !d->pattern.contains(start)) {
        return;
    }
    const Vec2 centre = d->place;
    const Vec2 edge = d->pattern.position(start);
    const double radius = length(edge - centre);
    if (radius * m_scale < 4.0) {
        return;
    }
    const session::RoundSize size = m_shapeCard->roundSize();
    const QPointF middle = toScreen(centre);
    const QPointF out = toScreen(edge);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(readableOn(clothOf(*d), theme::formula), 2.0));
    QString label;
    QPointF place;
    if (size == session::RoundSize::Circumference) {
        p.drawEllipse(middle, radius * m_scale, radius * m_scale);
        label = "C " + QString::fromStdString(formatValue(2.0 * pi * radius, Unit::Length));
        place = middle - QPointF(0.0, radius * m_scale + 14.0);
    } else {
        const QPointF from = size == session::RoundSize::Diameter ? middle * 2.0 - out : middle;
        p.drawLine(from, out);
        p.drawEllipse(middle, 3.0, 3.0);
        label = size == session::RoundSize::Diameter ? "⌀ " + QString::fromStdString(formatValue(2.0 * radius, Unit::Length))
                                                     : "r " + QString::fromStdString(formatValue(radius, Unit::Length));
        place = (from + out) / 2.0;
    }
    const QRectF words = QRectF(p.fontMetrics().boundingRect(label)).adjusted(-4, -2, 4, 2);
    QRectF box = words;
    box.moveCenter(place);
    p.fillRect(box, theme::table);
    p.setPen(theme::formula);
    p.drawText(box, Qt::AlignCenter, label);
}

std::vector<QString> TableView::problemsUnder(PanelId panel) const {
    const Drawn* d = drawnOf(panel);
    return d ? d->problems : std::vector<QString>{};
}

std::optional<QPointF> TableView::placeOf(const std::variant<PanelEdge, session::PanelCorner, PanelLine>& about) const {
    return std::visit(
        [&](const auto& place) -> std::optional<QPointF> {
            const Drawn* d = drawnOf(place.panel);
            if (!d) {
                return std::nullopt;
            }
            using Place = std::decay_t<decltype(place)>;
            if constexpr (std::same_as<Place, PanelEdge>) {
                if (!d->pattern.contains(place.edge)) {
                    return std::nullopt;
                }
                return toScreen(midpoint(d->pattern, d->pattern.edge(place.edge)));
            } else if constexpr (std::same_as<Place, session::PanelCorner>) {
                if (!d->pattern.contains(place.corner)) {
                    return std::nullopt;
                }
                return toScreen(d->pattern.position(place.corner));
            } else {
                if (!d->pattern.contains(place.line)) {
                    return std::nullopt;
                }
                return toScreen(topOfLine(d->pattern.line(place.line)));
            }
        },
        about);
}

std::optional<Cut::Side> TableView::sideOfCut(QPointF screen) const {
    if (!m_cutting) {
        return std::nullopt;
    }
    const Cutting& cutting = *m_cutting;
    const Vec2 at = toTable(screen);
    const Drawn* d = drawnOf(cutting.panel);
    if (!d || under(at) != d) {
        return std::nullopt;
    }
    const std::vector<Vec2> along = pointsOfLine(d->pattern, cutting.line);
    if (along.size() < 2) {
        return std::nullopt;
    }
    // Looking along the line, left is where the turn is positive; for a curved line, the side of the piece of
    // it nearest the pointer.
    std::size_t piece = 0;
    for (std::size_t k = 1; k + 1 < along.size(); ++k) {
        if (distanceToSegment(at, along[k], along[k + 1]) < distanceToSegment(at, along[piece], along[piece + 1])) {
            piece = k;
        }
    }
    const Vec2 from = along[piece];
    const Vec2 to = along[piece + 1];
    const double side = (to.x - from.x) * (at.y - from.y) - (to.y - from.y) * (at.x - from.x);
    return side > 0 ? Cut::Side::Left : Cut::Side::Right;
}

void TableView::paintCutAway(QPainter& p) const {
    if (!m_cutting) {
        return;
    }
    const Cutting& cutting = *m_cutting;
    const Drawn* d = drawnOf(cutting.panel);
    const std::vector<Vec2> along = d ? pointsOfLine(d->pattern, cutting.line) : std::vector<Vec2>{};
    if (along.size() < 2) {
        return;
    }
    for (const QPen& pen : {casingOf(2.0), QPen(theme::offered, 2.0)}) {
        p.setPen(pen);
        p.drawPolyline(onScreen(along));
    }
    const std::optional<Cut::Side> keep = cutting.keep;
    if (!keep) {
        return;
    }
    // The side that goes, as far as the panel reaches: the line drawn on past both ends, closed round on that
    // side by a box larger than the panel, and cut down to the panel's outline.
    const std::optional<Bounds> box = bounds(outlinePoints(d->pattern));
    if (!box) {
        return;
    }
    const double far = 2.0 * (box->max.x - box->min.x + box->max.y - box->min.y) + 1.0;
    const Vec2 first = normalized(along[1] - along[0]);
    const Vec2 last = normalized(along.back() - along[along.size() - 2]);
    const Vec2 ahead = normalized(along.back() - along.front());
    const Vec2 goes = *keep == Cut::Side::Left ? Vec2{ahead.y, -ahead.x} : Vec2{-ahead.y, ahead.x};  // the side that is cut away
    std::vector<Vec2> side{along.front() - first * far};
    side.insert(side.end(), along.begin(), along.end());
    side.push_back(along.back() + last * far);
    side.push_back(along.back() + last * far + goes * far);
    side.push_back(along.front() - first * far + goes * far);
    QPainterPath away;
    away.addPolygon(onScreen(side));
    away.closeSubpath();
    QPainterPath panel;
    panel.addPolygon(onScreen(outlinePoints(d->pattern)));
    panel.closeSubpath();
    // The piece under the pointer is the one a click keeps: it lights up, and the one that would go is dimmed.
    QColor stays = theme::selected;
    stays.setAlpha(70);
    p.fillPath(panel.subtracted(away), stays);
    p.fillPath(panel.intersected(away), QColor(0, 0, 0, 140));
}

void TableView::paintDarts(QPainter& p) const {
    const Drawn* selected = chosen();
    for (const Drawn& d : m_drawn) {
        for (const Drawn::DrawnDart& dart : d.darts) {
            const QPointF start = toScreen(dart.start);
            const QPointF end = toScreen(dart.end);
            const QPointF tip = toScreen(dart.tip);
            const QPointF middle = (start + end) / 2.0;
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(theme::quiet, 1.0, Qt::DashLine));  // in its opening, where there is no cloth
            p.drawLine(middle, tip);
            if (dart.tail) {
                p.drawLine(middle, toScreen(*dart.tail));
            }
            // From the foot of a dart inside the panel to the middle of its widest place: where it is measured from.
            if (dart.tail && dart.foot && &d == selected) {
                p.setPen(QPen(readableOn(clothOf(d), theme::quiet), 1.0, Qt::DotLine));
                p.drawLine(toScreen(*dart.foot), middle);
            }
            if (&d != selected) {
                continue;
            }
            // How wide and how high.
            const QPointF down = tip - middle;
            const double deep = std::hypot(down.x(), down.y());
            if (deep < 24.0) {
                continue;  // too small on the screen to write on
            }
            const QPointF in = down / deep;
            p.setPen(QPen(theme::formula, 1.0));
            const auto words = [&](const QString& text, QPointF at) {
                QRectF box = QRectF(p.fontMetrics().boundingRect(text)).adjusted(-4, -2, 4, 2);
                box.moveCenter(at);
                p.fillRect(box, theme::table);
                p.drawText(box, Qt::AlignCenter, text);
            };
            const Vec2 widest = (dart.start + dart.end) * 0.5;
            const QString depth = QString::fromStdString(formatValue(length(dart.tip - widest), Unit::Length));
            if (!dart.tail || !dart.foot) {
                // Into an edge: a dashed line across its opening too, and each number on the line it measures.
                p.setPen(QPen(theme::quiet, 1.0, Qt::DashLine));
                p.drawLine(start, end);
                p.setPen(QPen(theme::formula, 1.0));
                words(depth, (middle + tip) / 2.0);
                words(QString::fromStdString(formatValue(length(dart.end - dart.start), Unit::Length)), middle);
                continue;
            }
            // Inside the panel: its height and its width drawn as measured lines, from the tail to the tip and
            // across its widest place, ticked at their ends, each with its number on it.
            const QPointF tail = toScreen(*dart.tail);
            const QPointF across = (end - start) / std::max(1e-6, std::hypot((end - start).x(), (end - start).y()));
            const auto measured = [&](QPointF from, QPointF to, QPointF side) {
                p.drawLine(from, to);
                p.drawLine(from - side * 5.0, from + side * 5.0);
                p.drawLine(to - side * 5.0, to + side * 5.0);
            };
            measured(tail, tip, across);
            measured(start, end, in);
            words(QString::fromStdString(formatValue(length(dart.tip - *dart.tail), Unit::Length)), (middle + tip) / 2.0);
            words(QString::fromStdString(formatValue(length(dart.end - dart.start), Unit::Length)), (start + middle) / 2.0);
            const QPointF past = tip + in * 14.0;  // its lean, past its height
            // How far in the widest place is from the edge, on the line from the foot, and how many degrees it
            // leans, if it does.
            const Vec2 inward = normalized(widest - *dart.foot);
            const Vec2 onward{inward.y, -inward.x};
            // On the part of that line the dart leaves clear.
            const double clear = std::max(0.0, dot(*dart.tail - *dart.foot, inward));
            if (clear * m_scale > 30.0) {
                words(QString::fromStdString(formatValue(length(widest - *dart.foot), Unit::Length)),
                      toScreen(*dart.foot + inward * (clear / 2.0)));
            }
            const double lean = degrees(std::atan2(dot(dart.tip - widest, onward), dot(dart.tip - widest, inward)));
            if (const QString leans = QString::fromStdString(formatValue(std::round(lean * 10.0) / 10.0, Unit::Angle));
                std::abs(lean) >= 0.05) {
                words(leans, past);
            }
        }
    }
    // A dart being drawn inside a panel, as it would be put: one tip where it was pressed, the other at the
    // pointer (with Ctrl square to its edge or leaning 45 degrees), and the line from its foot on the edge it
    // would be measured from.
    if (!m_dartDrawn || !m_dartDrawn->to) {
        return;
    }
    const Vec2 from = m_dartDrawn->from;
    const Vec2 to = *m_dartDrawn->to;
    const Drawn* d = drawnOf(m_dartDrawn->panel);
    const std::optional<session::DartFoot> under = d ? session::dartFootFor(d->pattern, from, to, m_dartDrawn->snapping) : std::nullopt;
    if (!under || length(to - from) < 1.0) {
        return;
    }
    const Vec2 widest = under->widest;
    if (length(widest - under->foot.position) < 1e-6) {
        return;
    }
    // The outline runs counter-clockwise: the edge runs on to the right of the way in.
    const Vec2 in = normalized(widest - under->foot.position);
    const Vec2 ahead{in.y, -in.x};
    const Vec2 way = in * std::cos(radians(under->lean)) + ahead * std::sin(radians(under->lean));
    const Vec2 across{-way.y, way.x};
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(readableOn(clothOf(*d), theme::quiet), 1.0, Qt::DotLine));
    p.drawLine(toScreen(under->foot.position), toScreen(widest));
    p.setPen(QPen(readableOn(clothOf(*d), theme::formula), 1.5));
    p.drawPolygon(QPolygonF({toScreen(widest - way * under->tail), toScreen(widest + across), toScreen(widest + way * under->depth),
                             toScreen(widest - across)}));
}

void TableView::placeNameCard() {
    if (!m_naming || !m_nameCard->isOpen()) {
        return;
    }
    // Under the label of the edge, where it is painted; where it has none, by the pointer.
    QPointF anchor = m_pointer;
    const auto of = std::ranges::find_if(m_edgeLabels, [&](const auto& painted) { return painted.second == m_naming->edge; });
    if (of != m_edgeLabels.end()) {
        anchor = of->first.center() + QPointF(0, of->first.height() / 2.0);
    } else if (const Drawn* d = chosen(); d && d->panel == m_naming->edge.panel) {
        for (const auto& [box, edge] : m_lengthLabels) {
            if (edge == m_naming->edge.edge) {
                anchor = box.center() + QPointF(0, box.height() / 2.0);
            }
        }
    }
    const QSize size = m_nameCard->size();
    const int margin = 6;
    const int x = std::clamp(qRound(anchor.x() - size.width() / 2.0), margin, std::max(margin, width() - size.width() - margin));
    const int y = std::clamp(qRound(anchor.y() + 10), margin, std::max(margin, height() - size.height() - margin));
    if (m_nameCard->pos() != QPoint(x, y)) {
        m_nameCard->move(x, y);
    }
}

void TableView::paintLengthEdit(QPainter& p) {
    const Drawn* d = chosen();
    if (!m_typing || !m_card->isVisible() || !d) {
        return;
    }
    // The outline as it was, dashed, where the preview has moved it.
    QColor faint = readableOn(clothOf(*d), theme::quiet);
    faint.setAlpha(190);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(faint, 1.0, Qt::DashLine));
    for (const Edge& edge : m_ghost.edges) {
        if (edge.seam) {
            continue;
        }
        p.drawPolyline(onScreen(edgePoints(m_ghost, edge)));
    }
    // Where each end of what is typed was, and is now.
    std::vector<std::pair<Vec2, Vec2>> moves;
    QPointF out;
    if (m_typing->line) {
        const auto line = std::ranges::find(d->pattern.lines, *m_typing->line, &InternalLine::name);
        if (line == d->pattern.lines.end()) {
            return;
        }
        const auto was = std::ranges::find(m_ghost.lines, *m_typing->line, &InternalLine::name);
        if (was != m_ghost.lines.end()) {
            moves = {{was->start, line->start}, {was->end, line->end}};
        }
        out = lineSideways(toScreen(line->end) - toScreen(line->start));
    } else {
        if (!d->pattern.contains(m_typing->edge)) {
            return;
        }
        const Edge& edge = d->pattern.edge(m_typing->edge);
        for (const uint32_t corner : {edge.start, edge.end}) {
            const CornerRef& name = d->pattern.vertices[corner].name;
            if (m_ghost.contains(name)) {
                moves.emplace_back(m_ghost.position(name), d->pattern.vertices[corner].position);
            }
        }
        out = stepAway(*this, d->pattern, edge);
    }
    const std::optional<Anchors> set = anchors();
    if (set) {
        out = set->outward;
    }
    // How far each end has moved: an arrow from where it was.
    p.setPen(QPen(theme::selected, 1.5));
    for (const auto& [was3, now3] : moves) {
        const QPointF was = toScreen(was3);
        const QPointF now = toScreen(now3);
        const QPointF shift = now - was;
        const double length = std::hypot(shift.x(), shift.y());
        if (length < 6.0) {
            continue;
        }
        const QPointF from = was + out * 20.0;
        const QPointF to = now + out * 20.0;
        const QPointF unit = shift / length;
        p.drawLine(from, to);
        const QPointF side(-unit.y(), unit.x());
        p.drawLine(to, to - unit * 6.0 + side * 4.0);
        p.drawLine(to, to - unit * 6.0 - side * 4.0);
    }
    if (!set) {
        return;
    }
    // The anchors: which end stays where it is. The one chosen is filled and marked on the edge itself.
    QFont small = p.font();
    small.setPointSizeF(std::max(6.5, small.pointSizeF() - 2.0));
    p.setFont(small);
    const QFontMetricsF metrics(small);
    for (int i = 0; i < 3; ++i) {
        const bool on = m_typing->keeping == set->keeps[i];
        if (set->beside) {
            p.setPen(QPen(faint, 1.0));
            p.drawLine(set->at[i], set->target[i] + (set->at[i] - set->target[i]) *
                                                        (10.0 / std::max(1.0, std::hypot(set->at[i].x() - set->target[i].x(),
                                                                                         set->at[i].y() - set->target[i].y()))));
        }
        if (on) {
            p.setBrush(theme::selected);
            p.setPen(QPen(theme::table, 2.0));
            p.drawEllipse(set->at[i], 4.0, 4.0);  // fixed, on the edge
        }
        p.setBrush(on ? theme::chosenFill : theme::panel);
        p.setPen(QPen(on ? theme::selected : theme::quiet, 2.0));
        p.drawEllipse(set->target[i], on ? 9.0 : 6.5, on ? 9.0 : 6.5);
        if (on) {
            p.setBrush(theme::selected);
            p.setPen(Qt::NoPen);
            p.drawEllipse(set->target[i], 3.0, 3.0);  // the pin
        }
        const QString words = set->word[i] + (on ? " fixed" : "");
        const QSizeF size = metrics.size(0, words) + QSizeF(10, 4);
        const QRectF label(set->target[i] + QPointF(-size.width() / 2.0, 13.0), size);
        p.setPen(Qt::NoPen);
        p.setBrush(theme::table);
        p.drawRoundedRect(label, 3, 3);
        p.setPen(on ? theme::selected : theme::quiet);
        p.drawText(label, Qt::AlignCenter, words);
    }
}

//----------------------------------------------------------------------------
// The table painted: its floor and grid, the panels, their lengths and corners,
// the gizmo, and what a drag is doing.

namespace {

// The dot of the spot of the cloth pressed last in 3D, in pixels: as big as the 3D view's.
constexpr double spotRadius = 6.6;

// A seam is blue; where its two sides are told apart (it is pointed at or selected, or being sewn), its second
// side is green.
QColor seamColour(bool sideB,
                  bool twoSides,
                  bool on) {
    return fadedIfOff(sideB && twoSides ? theme::seamSecond : theme::seam, on);
}

// A notch: a short bar across a line, as a filled shape; `half` how far it reaches either side of the line, `thick`
// how thick it is along it, in pixels.
void addNotch(QPainterPath& path,
              QPointF at,
              QPointF ahead,
              double half,
              double thick) {
    const QPointF across(-ahead.y(), ahead.x());
    path.addPolygon(QPolygonF{at + across * half + ahead * (thick / 2), at - across * half + ahead * (thick / 2),
                              at - across * half - ahead * (thick / 2), at + across * half - ahead * (thick / 2)});
    path.closeSubpath();
}

double lengthOf(const std::vector<Vec2>& line) {
    double sum = 0.0;
    for (std::size_t i = 1; i < line.size(); ++i) {
        sum += length(line[i] - line[i - 1]);
    }
    return sum;
}

// The piece of a line between two distances along it from its start.
std::vector<Vec2> between(const std::vector<Vec2>& line,
                          double from,
                          double to) {
    std::vector<Vec2> piece;
    double walked = 0.0;
    for (std::size_t i = 1; i < line.size(); ++i) {
        const double span = length(line[i] - line[i - 1]);
        const double start = walked;
        walked += span;
        if (span <= 0.0 || walked < from || start > to) {
            continue;
        }
        const auto at = [&](double distance) { return line[i - 1] + (line[i] - line[i - 1]) * ((distance - start) / span); };
        if (piece.empty()) {
            piece.push_back(at(std::max(from, start)));
        }
        piece.push_back(at(std::min(to, walked)));
    }
    return piece;
}

// A seam's two sides cut into the pieces that are sewn to each other: each side is cut wherever either side goes on
// from one edge to the next, at the same share of both sides' lengths, so that its k-th piece on one side is sewn
// to the k-th on the other. Each piece as points on the table, in the order the seam walks; none while the seam is
// broken.
std::array<std::vector<std::vector<Vec2>>, 2> matchedPieces(const session::TableSeam& seam) {
    using Part = session::TableSeam::Part;
    std::array<std::vector<std::vector<Vec2>>, 2> pieces;
    if (seam.links.empty()) {
        return pieces;
    }
    std::array<double, 2> total{};
    for (const Part& part : seam.parts) {
        total[part.sideB ? 1 : 0] += lengthOf(part.along);
    }
    if (total[0] <= 0.0 || total[1] <= 0.0) {
        return pieces;
    }
    std::vector<double> cuts{0.0};
    std::array<double, 2> before{};
    for (const Part& part : seam.parts) {
        const std::size_t side = part.sideB ? 1 : 0;
        before[side] += lengthOf(part.along);
        cuts.push_back(std::min(before[side] / total[side], 1.0));
    }
    std::ranges::sort(cuts);
    const auto [same, end] = std::ranges::unique(cuts, [](double one, double other) { return other - one < 1e-6; });
    cuts.erase(same, end);
    cuts.back() = 1.0;
    for (std::size_t side = 0; side < 2; ++side) {
        double walked = 0.0;
        for (const Part& part : seam.parts) {
            if (part.sideB != (side == 1)) {
                continue;
            }
            const double own = lengthOf(part.along);
            for (std::size_t k = 0; k + 1 < cuts.size(); ++k) {
                const double from = cuts[k] * total[side] - walked;
                const double to = cuts[k + 1] * total[side] - walked;
                if (to > 1e-6 && from < own - 1e-6) {
                    pieces[side].push_back(between(part.along, std::max(from, 0.0), std::min(to, own)));
                }
            }
            walked += own;
        }
    }
    return pieces;
}

// What a length's label says: "30 cm", "35 cm  = waist / 2", and for a length that is a parameter alone,
// which typing it changes, the parameter first: "hem = 30 cm".
QString lengthText(double length,
                   const std::string& formula,
                   const std::string& named) {
    const std::string number = formatValue(length, Unit::Length);
    if (!named.empty()) {
        return QString::fromStdString(named + " = " + number);
    }
    return QString::fromStdString(number + (formula.empty() ? "" : "  = " + formula));
}

// A corner's square: filled when selected, in the formula colour when it cannot be dragged.
void paintCorner(QPainter& painter,
                 QPointF at,
                 bool selected,
                 bool locked) {
    const QColor colour = selected ? theme::selected : locked ? theme::formula : theme::text;
    painter.setPen(QPen(colour, 1.5));
    painter.setBrush(selected ? colour : theme::table);
    painter.drawRect(QRectF(at - QPointF(4, 4), QSizeF(8, 8)));
}

}  // namespace

QColor TableView::clothOf(const Drawn& d) {
    const QColor cloth(d.cloth.red, d.cloth.green, d.cloth.blue);
    return fadedIfOff(d.frozen ? theme::frozen : cloth, d.active);
}

void TableView::paintFloor(QPainter& painter) {
    const qreal ratio = devicePixelRatioF();
    const bool current = !m_floor.image.isNull() && m_floor.size == size() && m_floor.ratio == ratio && m_floor.centre.x == m_centre.x &&
                         m_floor.centre.y == m_centre.y && m_floor.scale == m_scale && m_floor.grid == m_gridShown;
    if (!current) {
        m_floor = {QImage(size() * ratio, QImage::Format_RGB32), size(), ratio, m_centre, m_scale, m_gridShown};
        m_floor.image.setDevicePixelRatio(ratio);
        // The grid, in real measurements; every tenth line stronger. Each
        // pixel row of the picture is copied from one of three prepared rows
        // (no line, a fine line, a strong line), so the picture is written
        // once: stroking hundreds of lines took most of a frame.
        const int wide = m_floor.image.width();
        const int tall = m_floor.image.height();
        const QRgb background = theme::table.rgb();
        const QRgb fineColour = QColor(32, 34, 39).rgb();
        const QRgb strongColour = QColor(44, 47, 54).rgb();
        std::vector<QRgb> plain(static_cast<std::size_t>(wide), background);
        std::vector<QRgb> fineRow(static_cast<std::size_t>(wide), fineColour);
        const std::vector<QRgb> strongRow(static_cast<std::size_t>(wide), strongColour);
        std::vector<std::uint8_t> kind(static_cast<std::size_t>(tall), 0);  // of each pixel row: 0 no line, 1 a fine one, 2 a strong one
        const int thickness = std::max(1, static_cast<int>(std::lround(ratio)));
        if (m_gridShown) {
            const double step = gridStep();
            const Vec2 low = toTable({0, static_cast<double>(height())});
            const Vec2 high = toTable({static_cast<double>(width()), 0});
            const auto onGrid = [&](double at) { return std::abs(roundTo(at, step * 10) - at) < step * 0.01; };
            // Each line's place between two on the table, counted in whole steps.
            const auto eachLine = [step](double from, double to, const auto& draw) {
                for (long long line = std::llround(std::floor(from / step)); static_cast<double>(line) * step <= to; ++line) {
                    draw(static_cast<double>(line) * step);
                }
            };
            eachLine(low.x, high.x, [&](double x) {
                const int column = static_cast<int>(std::lround(std::round(toScreen({x, 0}).x()) * ratio));
                for (int pixel = column; pixel < column + thickness; ++pixel) {
                    if (pixel >= 0 && pixel < wide) {
                        plain[static_cast<std::size_t>(pixel)] = fineRow[static_cast<std::size_t>(pixel)] =
                            onGrid(x) ? strongColour : fineColour;
                    }
                }
            });
            eachLine(low.y, high.y, [&](double y) {
                const int row = static_cast<int>(std::lround(std::round(toScreen({0, y}).y()) * ratio));
                for (int pixel = row; pixel < row + thickness; ++pixel) {
                    if (pixel >= 0 && pixel < tall) {
                        kind[static_cast<std::size_t>(pixel)] =
                            std::max<std::uint8_t>(kind[static_cast<std::size_t>(pixel)], onGrid(y) ? 2 : 1);
                    }
                }
            });
        }
        // The origin: the x axis (the line y = 0) in red and the y axis (x = 0)
        // in green, quieter than the panels. They come with the grid, and are
        // written into the same picture, so they cost nothing more per frame.
        const auto dimmed = [&](const QColor& axis) {
            return QColor((axis.red() * 6 + theme::table.red() * 4) / 10, (axis.green() * 6 + theme::table.green() * 4) / 10,
                          (axis.blue() * 6 + theme::table.blue() * 4) / 10)
                .rgb();
        };
        const QRgb xAxis = dimmed(theme::axisX);
        const QRgb yAxis = dimmed(theme::axisY);
        const QPointF origin = toScreen({0, 0});
        const int originRow = static_cast<int>(std::lround(std::round(origin.y()) * ratio));
        const int originColumn = static_cast<int>(std::lround(std::round(origin.x()) * ratio));
        for (int y = 0; y < tall; ++y) {
            const std::vector<QRgb>& from = kind[static_cast<std::size_t>(y)] == 2   ? strongRow
                                            : kind[static_cast<std::size_t>(y)] == 1 ? fineRow
                                                                                     : plain;
            QRgb* line = reinterpret_cast<QRgb*>(m_floor.image.scanLine(y));
            std::ranges::copy(from, line);
            if (!m_gridShown) {
                continue;
            }
            if (y >= originRow && y < originRow + thickness) {
                std::fill(line, line + wide, xAxis);
            } else {
                for (int t = 0; t < thickness; ++t) {
                    if (originColumn + t >= 0 && originColumn + t < wide) {
                        line[originColumn + t] = yAxis;
                    }
                }
            }
        }
    }
    painter.drawImage(QPointF(0, 0), m_floor.image);
}

void TableView::paintEvent(QPaintEvent*) {
    QElapsedTimer took;
    took.start();
    QPainter p(this);
    paintFloor(p);
    p.setRenderHint(QPainter::Antialiasing);

    // While a box is held, what is selected is drawn as it will be once the box is let go, without
    // what the box would take, which is lit.
    const std::optional<Held> holding = held();
    const session::SelectCorners* cornered = holding ? std::get_if<session::SelectCorners>(&holding->takes) : nullptr;
    const session::SelectPanels* panelled = holding ? std::get_if<session::SelectPanels>(&holding->takes) : nullptr;
    const bool selectedStay = !holding || holding->adds;
    // In the panel mode the corners are the chosen panel's: a box that takes another panel too drops them.
    const bool cornersStay =
        selectedStay && (panelled == nullptr || std::ranges::none_of(panelled->panels, [&](PanelId panel) { return m_selected != panel; }));
    const auto drawnSelected = [&](SeamId seam) { return selectedStay && isLit(seam); };
    const std::vector<const session::TableSeam*> pointed = pointedSeams();
    const auto twoSided = [&](const session::TableSeam& seam) { return drawnSelected(seam.seam) || std::ranges::contains(pointed, &seam); };
    // A seam of panels not being worked on is drawn faint, so that a whole outfit's seams do not cover its panels.
    std::vector<bool> full;
    full.reserve(m_seams.size());
    for (const session::TableSeam& seam : m_seams) {
        full.push_back(drawnInFull(seam, pointed));
    }
    const auto inFull = [&](const session::TableSeam& seam) { return full[static_cast<std::size_t>(&seam - m_seams.data())]; };

    m_nameBoxes.clear();
    for (const Drawn& d : m_drawn) {
        // A box of corners in the panel mode leaves its panel chosen.
        const bool isChosen = isSelected(d.panel) && (selectedStay || (cornered != nullptr && !pickingCorners()));
        const bool isTaken = panelled != nullptr && std::ranges::contains(panelled->panels, d.panel);
        const QPolygonF outline = onScreen(outlinePoints(d.pattern));
        // A deactivated panel is faded towards the table, as a seam that is off.
        const QColor cloth = clothOf(d);
        const bool meant = isChosen || d.instance;
        const QColor line = fadedIfOff(isChosen     ? theme::selected
                                       : d.instance ? theme::instance
                                                    : readableOn(cloth, theme::text),
                                       d.active);
        // A panel a box would take is lit.
        // Solid, over the grid: its fabric's colour. What the panel is (chosen, an instance) is the outline's to say.
        const QColor fill = isTaken ? solidOver(cloth, theme::selected, 0.45) : cloth;
        // The fill without smoothing, and the outline over its edge with it:
        // smoothing a fill of millions of pixels takes tens of milliseconds
        // when the panel fills a 4K table.
        p.setRenderHint(QPainter::Antialiasing, false);
        p.setPen(Qt::NoPen);
        p.setBrush(fill);
        p.drawPolygon(outline);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setBrush(Qt::NoBrush);
        const double thick = isChosen ? 3.0 : 2.5;
        const auto strokeOutline = [&] {
            if (std::ranges::none_of(d.pattern.edges, &Edge::seam)) {
                strokeSegments(p, outline, true);
            } else {  // a slit is not drawn: the other edges, each by itself
                for (const Edge& edge : d.pattern.edges) {
                    if (!edge.seam) {
                        strokeSegments(p, onScreen(edgePoints(d.pattern, edge)), false);
                    }
                }
            }
        };
        if (meant) {
            // Without smoothing, which is most of what a line costs.
            p.setRenderHint(QPainter::Antialiasing, false);
            p.setPen(QPen(theme::table, thick + 3.0, Qt::SolidLine, Qt::SquareCap));
            strokeOutline();
            p.setRenderHint(QPainter::Antialiasing, true);
        }
        p.setPen(QPen(line, thick, Qt::SolidLine, Qt::SquareCap));
        strokeOutline();
        // The cloth mesh: triangle sides, or why there are none.
        const cloth::PanelRestShape* const meshed = m_mesh ? m_mesh->find(d.panel) : nullptr;
        if (const PanelMesh* mesh = meshed ? meshed->mesh.get() : nullptr) {
            std::vector<QPointF> at;
            at.reserve(mesh->points.size());
            for (const Vec2& point : mesh->points) {
                at.push_back(toScreen(turned(point, d.angle) + d.place));
            }
            // Thousands of thin lines: one batch, without smoothing.
            QVector<QLineF> sides;
            sides.reserve(static_cast<qsizetype>(mesh->triangles.size()) * 2);
            for (const std::array<std::uint32_t, 3>& t : mesh->triangles) {
                for (int i = 0; i < 3; ++i) {
                    if (t[i] < t[(i + 1) % 3]) {
                        sides.append(QLineF(at[t[i]], at[t[(i + 1) % 3]]));  // a side inside two triangles once
                    }
                }
            }
            p.setRenderHint(QPainter::Antialiasing, false);
            p.setPen(QPen(readableOn(cloth, QColor(200, 205, 215, 70)), 1));
            p.drawLines(sides);
            p.setRenderHint(QPainter::Antialiasing, true);
            if (!mesh->problem.empty()) {
                if (const std::optional<Bounds> b = bounds(d.pattern)) {
                    p.setPen(theme::error);
                    p.drawText(QRectF(toScreen({b->min.x, b->max.y}), toScreen({b->max.x, b->min.y})).normalized(),
                               Qt::AlignCenter | Qt::TextWordWrap, QString::fromStdString("No mesh: " + mesh->problem));
                }
            }
        }
        // What is wrong with its layers, in red under the panel, where it is looked at.
        if (!d.problems.empty()) {
            if (const std::optional<Bounds> b = bounds(d.pattern)) {
                const QPointF under = toScreen({b->min.x, b->min.y});
                const double wide = std::max(220.0, (b->max.x - b->min.x) * m_scale);
                p.setPen(theme::error);
                QString said;
                for (const QString& problem : d.problems) {
                    said += (said.isEmpty() ? "⚠ " : "\n⚠ ") + problem;
                }
                p.drawText(QRectF(under.x(), under.y() + 22.0, wide, 400.0), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, said);
            }
        }
        // The creases' angles are written after all the lines, so that no line runs over a label.
        std::vector<std::pair<QPointF, QString>> angles;
        for (const InternalLine& internal : d.pattern.lines) {
            const QPolygonF shape = onScreen(linePoints(internal));
            if (!internal.fold) {
                p.setPen(QPen(readableOn(cloth, theme::quiet), 1.2, Qt::DashLine));
                p.drawPolyline(shape);
                continue;
            }
            // A crease in its own colour, as a pattern is marked: dashes for a fold towards the front, dashes and dots
            // for one towards the back, its angle by it with its sign, three quarters of the way up. Off the line's
            // ends and its middle, where the edges and the line have their lengths. One that opens has its angle by the end where it turns as its
            // card says, and by the other end the sum, "180° − 20° = 160°", so that the angle there is read.
            p.setPen(QPen(theme::crease, 1.8, internal.fold->angle > 0.0 ? Qt::DashLine : Qt::DashDotLine));
            p.drawPolyline(shape);
            if (shape.size() < 2) {
                continue;
            }
            const auto words = [&](double share, const std::string& text) {
                angles.emplace_back(placeAlong(shape, share).at, QString::fromStdString(text));
            };
            const double angle = internal.fold->angle;
            if (internal.fold->opens == 0.0) {
                // Three quarters of the way up the screen: high on the line, but clear of its upper end.
                words(shape.front().y() >= shape.back().y() ? 0.75 : 0.25, formatValue(angle, Unit::Angle));
                continue;
            }
            const double atStart = foldAngleAt(internal, internal.start);
            const double atEnd = foldAngleAt(internal, internal.end);
            const bool startAsCard = std::abs(atStart - angle) <= std::abs(atEnd - angle);
            words(startAsCard ? 0.25 : 0.75, formatValue(angle, Unit::Angle));
            words(startAsCard ? 0.75 : 0.25, formatChange(angle, startAsCard ? atEnd : atStart, Unit::Angle));
        }
        p.setPen(theme::crease);
        for (const auto& [at, text] : angles) {
            writeOnPlate(p, at, text);
        }
        paintPleats(p, d.pattern, outline, cloth);
        // The end of a line that is off the outline; one on it is the outline's corner already.
        p.setPen(Qt::NoPen);
        p.setBrush(readableOn(cloth, theme::quiet));
        for (const InnerPoint& point : d.pattern.points) {
            if (const std::optional<OutlinePoint> near = nearestOnOutline(d.pattern, point.position);
                !near || length(near->position - point.position) > 1e-5) {
                p.drawEllipse(toScreen(point.position), 3.0, 3.0);
            }
        }
        p.setPen(QPen(readableOn(cloth, theme::symmetry), 1.5, Qt::DashLine));
        for (const auto& [from, to] : d.axes) {
            p.drawLine(toScreen(from), toScreen(to));
        }
        // Seams that are off first and the selected ones last, so that those lie over any other seam on an edge.
        for (const bool lit : {false, true}) {
            for (const bool on : {false, true}) {
                for (const session::TableSeam& seam : m_seams) {
                    if (drawnSelected(seam.seam) != lit || seam.on != on || !drawnAsSewn(seam.seam)) {
                        continue;
                    }
                    for (const session::TableSeam::Part& part : seam.parts) {
                        if (part.panel == d.panel) {
                            // A seam not worked on is left a plain edge of the outline: colours only where they are looked at.
                            if (!inFull(seam)) {
                                continue;
                            }
                            p.setPen(QPen(seamColour(part.sideB, twoSided(seam), on), lit ? 6 : 4, Qt::SolidLine, Qt::SquareCap));
                            strokeSegments(p, onScreen(part.along), false);
                        }
                    }
                }
            }
        }
        p.setPen(isChosen ? theme::selectedText : theme::text);
        if (const std::optional<Bounds> b = bounds(d.pattern)) {
            QFont font = p.font();
            font.setBold(true);
            p.setFont(font);
            const QPointF at = toScreen({b->min.x, b->min.y}) + QPointF(4, 18);
            const QString name = QString::fromStdString(d.name);
            p.drawText(at, name);
            QRectF box = QFontMetricsF(font).boundingRect(name).translated(at).adjusted(-2, -2, 2, 2);
            if (d.frozen) {
                const QRectF flake(box.right() + 3, box.center().y() - 8, 16, 16);
                icon(Icon::Freeze, theme::frozen).paint(&p, flake.toRect());
                box = box.united(flake);
            }
            m_nameBoxes.emplace_back(box, d.panel);
        }
    }

    // Which places of a seam's sides meet: thin dashed links, amber for a selected seam.
    for (const bool lit : {false, true}) {
        for (const bool on : {false, true}) {
            QColor link = fadedIfOff(lit ? theme::selected : theme::seam, on);
            if (!lit && on) {
                link.setAlpha(150);
            }
            p.setPen(QPen(link, lit ? 1.5 : 1.0, Qt::DashLine));
            for (const session::TableSeam& seam : m_seams) {
                // Only for the seams looked at: from every seam of a panel they cross the table to the other panels.
                if (drawnSelected(seam.seam) == lit && seam.on == on && drawnAsSewn(seam.seam) &&
                    (m_allSeamsShown || twoSided(seam) || m_seamNear == seam.seam)) {
                    for (const auto& [from, to] : seam.links) {
                        p.drawLine(toScreen(from), toScreen(to));
                    }
                }
            }
        }
    }
    // The pieces sewn to each other and the stitch lines of those looked at, the light of the one under the pointer,
    // and over it which way each seam runs, in one batch for each kind.
    for (const session::TableSeam* seam : stitchedSeams()) {
        paintMatching(p, *seam, twoSided(*seam), seam->on, drawnSelected(seam->seam) ? 6.0 : 4.0);
    }
    paintPointedSeams(p);
    for (const bool two : {false, true}) {
        for (const bool on : {false, true}) {
            std::vector<const session::TableSeam*> alike;
            for (const session::TableSeam& seam : m_seams) {
                if (twoSided(seam) == two && seam.on == on && drawnAsSewn(seam.seam) && inFull(seam)) {
                    alike.push_back(&seam);
                }
            }
            paintSeamWays(p, alike, two, on);
        }
    }
    paintSeamFolds(p);
    paintLongerSides(p, full);
    paintEdges(p, holding);
    paintLitLayer(p);

    // The spot of the cloth pressed last in 3D, where it lies on its flat panel: a plain blue dot, as the 3D view
    // draws it on the cloth, over the seams.
    if (const Drawn* d = m_clothSpot ? drawnOf(m_clothSpot->panel) : nullptr) {
        const QPointF at = toScreen(turned(m_clothSpot->flat, d->angle) + d->place);
        p.setPen(Qt::NoPen);
        p.setBrush(theme::clothSpot);
        p.drawEllipse(at, spotRadius, spotRadius);
    }

    // The selected panel's lengths, beside each edge, outside the outline; one
    // set by a formula in the formula colour, with its formula.
    m_lengthLabels.clear();
    m_lineLabels.clear();
    std::vector<QRectF> taken;
    const bool ownLabels = chosen() != nullptr && (!picking() || pickingCorners() || m_typing);
    if (const Drawn* d = chosen(); ownLabels) {
        const auto write = [&](const auto& l, QPointF at, QPointF outward, auto& labels, const auto& of) {
            const QString text = lengthText(l.length, l.formula, l.named);
            const QRectF box = clearOfNames(boxBeside(p, at, outward, text), outward);
            if (!takePlace(taken, box)) {
                return;
            }
            labels.emplace_back(box, of);
            writeInBox(p, box, 200, l.formula.empty() ? theme::text : theme::formula, text);
        };
        for (const session::EdgeLength& l : d->lengths) {
            if (!d->pattern.contains(l.edge)) {
                continue;
            }
            const Edge& edge = d->pattern.edge(l.edge);
            write(l, toScreen(midpoint(d->pattern, edge)), stepAway(*this, d->pattern, edge), m_lengthLabels, l.edge);
        }
        // The distance between the ends of each line, beside its middle, on the side that is up on the screen.
        for (const session::LineLength& l : d->lineLengths) {
            const auto line = std::ranges::find(d->pattern.lines, l.line, &InternalLine::name);
            if (line != d->pattern.lines.end()) {
                write(l, toScreen(topOfLine(*line)), lineSideways(toScreen(line->end) - toScreen(line->start)), m_lineLabels, l.line);
            }
        }
    }

    paintEdgeLengths(p, taken, ownLabels);

    // The grid's step, for reading sizes off the table.
    if (m_gridShown) {
        p.setPen(theme::quiet);
        p.drawText(QPointF(8, height() - 8), gridKey());
    }

    // The selected panel's handles and corners.
    if (const Drawn* d = chosen(); d && selecting() && !picking() && !m_choosing && !grouped()) {
        const QColor cloth = clothOf(*d);
        for (std::size_t i = 0; i < d->pattern.edges.size(); ++i) {
            const Edge& edge = d->pattern.edges[i];
            if (!edge.cubic) {
                continue;
            }
            const std::array ends{d->pattern.vertices[edge.start].position, d->pattern.vertices[edge.end].position};
            const std::array controls{edge.cubic->control1, edge.cubic->control2};
            for (std::size_t which = 0; which < ends.size(); ++which) {
                const bool locked = !(which ? d->handleLocks[i].second : d->handleLocks[i].first).empty();
                const QColor colour = readableOn(cloth, locked ? theme::formula : theme::text);
                p.setPen(QPen(colour, 1));
                p.drawLine(toScreen(ends[which]), toScreen(controls[which]));
                p.setBrush(colour);
                p.drawEllipse(toScreen(controls[which]), 3.5, 3.5);
            }
        }
        // The handle in the middle of a line that can be bent, and of an edge an arc layer bends, with how far
        // the edge bulges written beside it.
        p.setPen(QPen(theme::text, 1));
        p.setBrush(Qt::NoBrush);
        for (std::size_t i = 0; i < d->pattern.edges.size(); ++i) {
            const std::optional<std::string>& why = d->bulgeLocks[i];
            const Edge& edge = d->pattern.edges[i];
            if (!why || !edge.arc) {
                continue;
            }
            const QPointF middle = toScreen(midpoint(d->pattern, edge));
            const QColor colour = why->empty() ? theme::text : theme::formula;
            p.setPen(QPen(readableOn(cloth, colour), 1));
            p.drawEllipse(middle, 3.5, 3.5);
            const Vec2 start = d->pattern.vertices[edge.start].position;
            const Vec2 end = d->pattern.vertices[edge.end].position;
            const double bulge = length(end - start) / 2.0 * std::tan(radians(edge.arc->sweep) / 4.0);
            const QPointF outward = lineSideways(toScreen(end) - toScreen(start));
            p.setPen(colour);
            writeAround(p, middle + outward * 16.0, QString::fromStdString(formatValue(roundTo(bulge, 0.1), Unit::Length)));
        }
        for (const InternalLine& line : d->pattern.lines) {
            if (line.startCorner) {
                p.setPen(QPen(readableOn(cloth, theme::text), 1));
                const Vec2 top = topOfLine(line);
                const Vec2 way = line.end - line.start;
                const QPointF at = toScreen(top);
                p.drawEllipse(at, 3.5, 3.5);
                if (std::abs(line.bulge) < 0.05) {
                    continue;
                }
                // How far it rises, and how far along the line where that is not the middle, on the side away from its length.
                QString said = QString::fromStdString(formatValue(roundTo(std::abs(line.bulge), 0.1), Unit::Length));
                if (line.cubic) {
                    said += " at " +
                            QString::fromStdString(formatValue(roundTo(dot(top - line.start, way) / dot(way, way), 0.01), Unit::Fraction));
                }
                p.setPen(theme::text);
                writeAround(p, at - lineSideways(toScreen(line.end) - toScreen(line.start)) * 16.0, said);
            }
        }
        for (std::size_t i = 0; i < d->pattern.vertices.size(); ++i) {
            const Vertex& vertex = d->pattern.vertices[i];
            if (!vertex.seam) {
                paintCorner(p, toScreen(vertex.position), cornersStay && isFilled(d->panel, vertex.name), !d->cornerLocks[i].empty());
            }
        }
        for (const InnerPoint& point : d->pattern.points) {
            if (const std::optional<OutlinePoint> near = nearestOnOutline(d->pattern, point.position);
                !near || length(near->position - point.position) > 1e-5) {
                paintCorner(p, toScreen(point.position), cornersStay && isFilled(d->panel, point.name), false);
            }
        }
    } else if (const Drawn* shown = chosen(); shown && (m_tool == Tool::Point || m_tool == Tool::Dart) && !m_choosing) {
        // With the Point and the Dart tool the corners stay drawn: a new point or a dart is put between them.
        for (const Vertex& vertex : shown->pattern.vertices) {
            if (!vertex.seam) {
                paintCorner(p, toScreen(vertex.position), false, false);
            }
        }
    }
    if (pickingCorners()) {
        paintCorners(p, cornersStay);
    }
    for (const Grab& end : lineEnds()) {
        paintCorner(p, toScreen(end.thingWasAt), false, false);
    }
    if (cornered) {
        paintTaken(p, *cornered);
    }
    paintDarts(p);
    paintCutAway(p);
    paintPointMeasure(p);
    paintShapeMeasure(p);
    paintGrain(p);
    paintGizmo(p);

    if (m_choosing) {
        paintChoice(p);
    } else {
        paintTool(p);
    }

    // What the pointer would take hold of, and what a drag is doing.
    // A seam's grip says so itself, with its arrows.
    const bool onGrip = std::ranges::any_of(
        seamHandles(), [&](const SeamHandle& handle) { return handle.kind != SeamHandle::Kind::Notch && m_offered == handle.at; });
    if (m_offered && !m_drag && !onGrip) {
        p.setPen(QPen(theme::offered, 2.5));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(*m_offered, 9, 9);
    }
    if (m_drag && m_drag->moved) {
        p.setBrush(Qt::NoBrush);
        if (m_drag->grab.kind == Grab::Kind::Box) {
            p.setPen(QPen(theme::selected, 1.5));
            QColor inside = theme::selected;
            inside.setAlpha(30);
            p.setBrush(inside);
            p.drawRect(QRectF(toScreen(m_drag->pressedAt), m_pointer).normalized());
        } else if (m_drag->grab.kind == Grab::Kind::Gizmo && m_drag->gizmo && m_drag->gizmo->mode == session::GizmoMode::Rotate) {
            p.setPen(QPen(theme::offered, 1.5));
            p.drawLine(toScreen(m_drag->gizmo->centre), m_pointer);
            p.setBrush(theme::offered);
            p.drawEllipse(toScreen(m_drag->gizmo->centre), 4, 4);
        } else if (m_drag->grab.kind != Grab::Kind::Panel && m_drag->grab.kind != Grab::Kind::Gizmo) {
            p.setPen(QPen(theme::quiet, 1.5));
            p.drawEllipse(toScreen(m_drag->grab.thingWasAt), 5, 5);  // where it was
            if (m_drag->onto) {
                p.setPen(QPen(theme::offered, 2.5));
                p.drawEllipse(toScreen(*m_drag->onto), 9, 9);  // the corner or the edge the end of a line goes to
            }
        }
        if (m_drag->along != session::Along::Both) {
            // The line it is held to, in the colour of its axis: through the corner, or through where a panel was taken hold of.
            const bool ofPanel = m_drag->grab.kind == Grab::Kind::Panel || m_drag->grab.kind == Grab::Kind::Gizmo;
            const QPointF was = toScreen(ofPanel ? m_drag->pressedAt : m_drag->grab.thingWasAt);
            const bool alongX = m_drag->along == session::Along::X;
            p.setPen(QPen(alongX ? theme::axisX : theme::axisY, 1.0, Qt::DashLine));
            if (alongX) {
                p.drawLine(QPointF(0, was.y()), QPointF(width(), was.y()));
            } else {
                p.drawLine(QPointF(was.x(), 0), QPointF(was.x(), height()));
            }
        }
        if (!m_readout.isEmpty()) {
            p.setPen(theme::offered);
            writeByPointer(p, m_pointer, m_readout);
        }
    }
    paintLengthEdit(p);
    p.end();
    placeEditor();  // the labels have their places now
    placeNameCard();
    placePleatsCard();
    for (const auto& [card, place] : m_cardPlaces) {
        placeCard(*card, place);
    }
    emit painted(static_cast<double>(took.nsecsElapsed()) / 1e6);
}

void TableView::paintPleats(QPainter& p,
                            const Pattern& pattern,
                            const QPolygonF& outline,
                            const QColor& cloth) const {
    const QColor hidden = solidOver(cloth, Qt::black, 0.38);  // between the two shades of the cloth a pleat hides
    const QColor mark = readableOn(hidden, QColor(196, 199, 206));
    // A piece split from a pleated panel has every pleat, to fold as the whole does: what is past its outline is the
    // other piece's.
    p.save();
    if (std::ranges::any_of(pattern.pleats, [](const Pleat& pleat) { return std::ranges::contains(pleat.lines, false); })) {
        QPainterPath inside;
        inside.addPolygon(outline);
        p.setClipPath(inside);
    }
    // The cloth each pleat hides, darker, in two shades: darkest from its visible fold back to the inner fold, and
    // less dark from there forward to where the fold is laid on.
    p.setPen(Qt::NoPen);
    for (const Pleat& pleat : pattern.pleats) {
        const PleatLines lines = linesOf(pleat);
        const auto between = [&](const std::array<Vec2, 3>& one, const std::array<Vec2, 3>& other, int dark) {
            const std::array<QPointF, 6> corners{toScreen(one[0]),   toScreen(one[1]),   toScreen(one[2]),
                                                 toScreen(other[2]), toScreen(other[1]), toScreen(other[0])};
            p.setBrush(QColor(0, 0, 0, dark));
            p.drawPolygon(corners.data(), static_cast<int>(corners.size()));
        };
        between(lines.fold, lines.inner, 132);
        between(lines.inner, lines.laidOn, 62);
    }
    // The hip line, with how wide the panel is there folded.
    for (const HipLine& hips : hipLinesOf(pattern)) {
        const QLineF line(toScreen(hips.from), toScreen(hips.to));
        p.setPen(QPen(readableOn(cloth, theme::formula), 1.5, Qt::DashDotLine));
        p.drawLine(line);
    }
    p.setBrush(Qt::NoBrush);
    for (const Pleat& pleat : pattern.pleats) {
        const PleatLines lines = linesOf(pleat);
        // Each line runs from the pleated edge through the hip line to the side across.
        const auto through = [&](const std::array<Vec2, 3>& line) {
            const std::array<QPointF, 3> points{toScreen(line[0]), toScreen(line[1]), toScreen(line[2])};
            p.drawPolyline(points.data(), static_cast<int>(points.size()));
        };
        // Its two folds as a crease is marked, in the crease's colour: the fold that shows turns the cloth towards
        // its back, dashes and dots; the inner fold, in the middle of the cloth the pleat hides, towards its front,
        // dashes. Each has its angle by it where the pleat is wide enough on the screen for it to be read. Where
        // the fold is laid is no fold: dots, quiet.
        // A fold with a Crease layer of its own is drawn thicker and always has its angle; one that opens has
        // its angle by the pleated edge too.
        const bool room = QLineF(toScreen(lines.fold[2]), toScreen(lines.inner[2])).length() >
                          QFontMetricsF(p.font()).horizontalAdvance(QString::fromStdString(formatValue(180.0, Unit::Angle))) + 10.0;
        const auto fold = [&](std::size_t which, const std::array<Vec2, 3>& line, Qt::PenStyle style) {
            p.setPen(QPen(theme::crease, pleat.creased[which] ? 3.0 : 1.8, style));
            through(line);
            if (!room && !pleat.creased[which]) {
                return;
            }
            // Its angle with its sign; one that opens has its angle by the pleated edge and further down the sum,
            // "180° − 20° = 160°", with what it comes to where the fold ends.
            const auto words = [&](Vec2 place, const std::string& text) { writeOnPlate(p, toScreen(place), QString::fromStdString(text)); };
            const double angle = pleat.pressed[which].angle;
            if (pleat.pressed[which].opens == 0.0) {
                words((line[1] + line[2]) * 0.5, formatValue(angle, Unit::Angle));
                return;
            }
            words(line[0] + (line[1] - line[0]) * 0.12 + (line[2] - line[1]) * 0.12, formatValue(angle, Unit::Angle));
            words((line[1] + line[2]) * 0.5, formatChange(angle, foldAngleAt(pleat, which, line[2]), Unit::Angle));
        };
        if (lines.inPanel[0]) {
            fold(0, lines.fold, Qt::DashDotLine);
        }
        if (lines.inPanel[1]) {
            fold(1, lines.inner, Qt::DashLine);
        }
        p.setPen(QPen(readableOn(cloth, theme::quiet), 1.2, Qt::DotLine));
        if (lines.inPanel[2]) {
            through(lines.laidOn);
        }
        // Where it is stitched down: a thread along its fold in the seams' colour, with a bar where it ends.
        const std::vector<PleatStitches> stitches = lines.inPanel[0] ? stitchesOf(pleat) : std::vector<PleatStitches>{};
        for (const PleatStitches& stretch : stitches) {
            const QLineF thread(toScreen(stretch.fold[0]), toScreen(stretch.fold[1]));
            p.setPen(QPen(theme::seam, 3.0, Qt::DashLine, Qt::FlatCap));
            p.drawLine(thread);
            if (&stretch != &stitches.back() || thread.length() < 1e-6) {
                continue;
            }
            const QPointF across = QPointF(-thread.dy(), thread.dx()) / thread.length() * 5.0;
            p.setPen(QPen(theme::seam, 2.0));
            p.drawLine(thread.p2() - across, thread.p2() + across);
        }
        if (!lines.inPanel[0]) {
            continue;  // the way it turns is shown where its fold is
        }
        // 2 cm in from the pleated edge, or less on a short panel; towards the hip line, or the side
        // across when there is none.
        const std::size_t next = length(lines.fold[1] - lines.fold[0]) > 1e-9 ? 1 : 2;
        const double across = length(lines.fold[next] - lines.fold[0]);
        const double in = across > 0.0 ? std::min(0.08, 2.0 / across) : 0.0;
        const QPointF from = toScreen(lines.fold[0] + (lines.fold[next] - lines.fold[0]) * in);
        const QPointF to = toScreen(lines.laidOn[0] + (lines.laidOn[next] - lines.laidOn[0]) * in);
        const QLineF arrow(from, to);
        if (arrow.length() < 8.0) {
            continue;  // too short on the screen to be read
        }
        const QPointF back = (from - to) / arrow.length() * 5.0;
        const QPointF side(-back.y() * 0.6, back.x() * 0.6);
        p.setPen(QPen(mark, 1.2));
        p.drawLine(arrow);
        p.drawLine(to, to + back + side);
        p.drawLine(to, to + back - side);
    }
    // The hip line's words last, so that no fold runs over them.
    p.setPen(theme::formula);
    for (const HipLine& hips : hipLinesOf(pattern)) {
        const QPointF from = toScreen(hips.from);
        const QPointF to = toScreen(hips.to);
        writeOnPlate(p, (from.x() <= to.x() ? from : to) + QPointF(3.0, -1.0 - QFontMetricsF(p.font()).descent()),
                     QString::fromStdString("hip line · " + formatValue(hips.folded, Unit::Length) + " folded"));
    }
    p.restore();
}

std::optional<TableView::Held> TableView::held() const {
    std::optional<session::Gesture> takes = boxTakes();
    if (!takes) {
        return std::nullopt;
    }
    return Held{std::move(*takes), m_drag.has_value() && m_drag->adds};
}

void TableView::paintTaken(QPainter& p,
                           const session::SelectCorners& takes) const {
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(theme::offered, 2.5));
    for (const auto& [panel, corner] : takes.corners) {
        if (const Drawn* d = drawnOf(panel); d && d->pattern.contains(corner)) {
            p.drawEllipse(toScreen(d->pattern.position(corner)), 9, 9);  // ringed, as under the pointer
        }
    }
}

void TableView::paintLitLayer(QPainter& p) const {
    // Wide and see-through, as an edge under the pointer is, so that what is drawn under it still shows.
    QColor lit = theme::offered;
    lit.setAlpha(170);
    p.setBrush(Qt::NoBrush);
    for (const QPen& pen : {casingOf(7.0), QPen(lit, 7, Qt::SolidLine, Qt::RoundCap)}) {
        p.setPen(pen);
        for (const session::TableEdge& edge : m_litLayer.edges) {
            strokeSegments(p, onScreen(edge.along), false);
        }
        for (const session::TableLine& line : m_litLayer.lines) {
            strokeSegments(p, onScreen(line.along), false);
        }
    }
    p.setPen(QPen(theme::offered, 3));
    for (const session::TableCorner& corner : m_litLayer.corners) {
        p.drawEllipse(toScreen(corner.at), 9, 9);
    }
}

void TableView::paintPointedSeams(QPainter& p) const {
    // Wide and see-through, so that a selected seam's line still shows under it; each side in its own colour.
    for (const session::TableSeam* seam : pointedSeams()) {
        for (const session::TableSeam::Part& part : seam->parts) {
            QColor bright = seamColour(part.sideB, true, true).lighter(130);
            bright.setAlpha(150);
            p.setPen(QPen(bright, 9, Qt::SolidLine, Qt::RoundCap));
            strokeSegments(p, onScreen(part.along), false);
        }
    }
    QColor bright = theme::seam.lighter(130);
    bright.setAlpha(150);
    p.setPen(QPen(bright, 2.5, Qt::DashLine));
    for (const session::TableSeam* seam : pointedSeams()) {
        for (const auto& [from, to] : seam->links) {
            p.drawLine(toScreen(from), toScreen(to));
        }
    }
}

void TableView::paintSeamFolds(QPainter& p) const {
    for (const session::TableSeam& seam : m_seams) {
        if (seam.fold == 0.0 || !drawnAsSewn(seam.seam)) {
            continue;
        }
        // Its angle with its sign, or, when it opens, the sum that gives the angle at its lower end: "180° − 20° = 160°".
        const double lower = seam.fold > 0.0 ? seam.fold - seam.opens : seam.fold + seam.opens;
        const QString angle =
            QString::fromStdString(seam.opens == 0.0 ? formatValue(seam.fold, Unit::Angle) : formatChange(seam.fold, lower, Unit::Angle));
        const double room = QFontMetricsF(p.font()).horizontalAdvance(angle) + 10.0;
        p.setPen(QPen(fadedIfOff(theme::crease, seam.on), 2.0, seam.fold > 0.0 ? Qt::DashLine : Qt::DashDotLine, Qt::FlatCap));
        for (const session::TableSeam::Part& part : seam.parts) {
            const QPolygonF line = onScreen(part.along);
            p.drawPolyline(line);
            double length = 0.0;
            for (qsizetype i = 1; i < line.size(); ++i) {
                length += QLineF(line[i - 1], line[i]).length();
            }
            if (length > room) {
                writeOnPlate(p, placeAlong(line, 0.35).at, angle);  // off the middle, where the edge has its length
            }
        }
    }
}

void TableView::paintLongerSides(QPainter& p,
                                 const std::vector<bool>& full) {
    m_longerSides.clear();
    p.setPen(theme::uneven);
    for (std::size_t which = 0; which < m_seams.size(); ++which) {
        const session::TableSeam& seam = m_seams[which];
        if (seam.longerBy == 0.0 || !seam.on || !full[which] || !drawnAsSewn(seam.seam)) {
            continue;
        }
        // By the middle of the longest part of the longer side: that side is gathered onto the other.
        const bool longerIsB = seam.longerBy < 0.0;
        const QPolygonF* beside = nullptr;
        double longest = 0.0;
        std::vector<QPolygonF> lines;
        for (const session::TableSeam::Part& part : seam.parts) {
            if (part.sideB == longerIsB) {
                lines.push_back(onScreen(part.along));
            }
        }
        for (const QPolygonF& line : lines) {
            double length = 0.0;
            for (qsizetype i = 1; i < line.size(); ++i) {
                length += QLineF(line[i - 1], line[i]).length();
            }
            if (!beside || length > longest) {
                beside = &line;
                longest = length;
            }
        }
        if (!beside || beside->size() < 2) {
            continue;
        }
        const QString said = QString::fromStdString("+" + formatValue(std::abs(seam.longerBy), Unit::Length));
        writeOnPlate(p, placeAlong(*beside, 0.5).at, said);
        m_longerSides.emplace_back(seam.seam, said);
    }
}

void TableView::paintSeamWays(QPainter& p,
                              std::span<const session::TableSeam* const> seams,
                              bool twoSides,
                              bool on) const {
    using Part = session::TableSeam::Part;
    if (seams.empty()) {
        return;
    }
    // A notch across each part a fifth of the way from where it starts, light, so that it shows on the line and
    // over the light of a seam under the pointer. Filled shapes, in one batch for each side: drawn as lines with a
    // pen, or one seam at a time, marks cost a third of the table's painting.
    for (const bool sideB : {false, true}) {
        QPainterPath notches;
        for (const session::TableSeam* seam : seams) {
            for (const Part& part : seam->parts) {
                if (part.sideB == sideB && !seam->fromOnePlace) {
                    if (const std::optional<AlongLine> notch = notchOf(onScreen(part.along))) {
                        addNotch(notches, notch->at, notch->ahead, 7.0, 3.0);
                    }
                }
            }
        }
        p.fillPath(notches, seamColour(sideB, twoSides, on).lighter(150));
    }
}

void TableView::paintMatching(QPainter& p,
                              const session::TableSeam& seam,
                              bool twoSides,
                              bool on,
                              double width) const {
    if (m_allSeamsShown) {
        QColor thin = seamColour(false, twoSides, on);
        thin.setAlpha(150);
        p.setPen(QPen(thin, 1.0));
        QVector<QLineF> lines;
        lines.reserve(static_cast<qsizetype>(seam.stitches.size()));
        for (const auto& [from, to] : seam.stitches) {
            lines.append(QLineF(toScreen(from), toScreen(to)));
        }
        p.drawLines(lines);
    }
    const std::array<std::vector<std::vector<Vec2>>, 2> pieces = matchedPieces(seam);
    if (pieces[0].size() < 2) {
        return;
    }
    // Every other piece darker, and each piece's number beside its middle, off the line, on both sides.
    for (const std::size_t side : {0U, 1U}) {
        for (std::size_t k = 1; k < pieces[side].size(); k += 2) {
            p.setPen(QPen(seamColour(side == 1, twoSides, on).darker(145), width, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
            p.drawPolyline(onScreen(pieces[side][k]));
        }
    }
    for (const std::size_t side : {0U, 1U}) {
        for (std::size_t k = 0; k < pieces[side].size(); ++k) {
            const auto [middle, ahead] = placeAlong(onScreen(pieces[side][k]), 0.5);
            const QRectF box(middle + QPointF(-ahead.y(), ahead.x()) * 16.0 - QPointF(8, 8), QSizeF(16, 16));
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(20, 21, 23, 220));
            p.drawRoundedRect(box, 3, 3);
            p.setPen(seamColour(side == 1, twoSides, on).lighter(150));
            p.drawText(box, Qt::AlignCenter, QString::number(k + 1));
        }
    }
}

void TableView::paintCorners(QPainter& p,
                             bool selectedStay) const {
    const Drawn* d = chosen();
    for (const session::TableCorner& corner : m_allCorners) {
        const bool onChosen = d != nullptr && corner.panel == d->panel;
        // Why a corner cannot be dragged is worked out for the chosen panel only.
        bool locked = false;
        for (std::size_t i = 0; onChosen && i < d->cornerLocks.size(); ++i) {
            locked |= d->pattern.vertices[i].name == corner.corner && !d->cornerLocks[i].empty();
        }
        paintCorner(p, toScreen(corner.at), selectedStay && isFilled(corner.panel, corner.corner), locked);
    }
}

void TableView::paintEdges(QPainter& p,
                           const std::optional<Held>& box) const {
    const session::SelectEdges* boxed = box ? std::get_if<session::SelectEdges>(&box->takes) : nullptr;
    // The one a click would take is wide and see-through, so that a selected edge shows under it.
    QColor offered = theme::offered;
    offered.setAlpha(150);
    const auto cased = [&](const QPen& own, const std::vector<Vec2>& along) {
        for (const QPen& pen : {casingOf(own.widthF()), own}) {
            p.setPen(pen);
            strokeSegments(p, onScreen(along), false);
        }
    };
    // The selected ones amber, and the one a click would take lit over them; the lines inside the panels as the edges.
    const auto light = [&](const std::vector<Vec2>& along, bool chosen, bool taken, const QPen& asChosen) {
        if ((!box || box->adds) && chosen) {
            cased(asChosen, along);
        }
        if (taken) {
            cased(QPen(offered, 9, Qt::SolidLine, Qt::RoundCap), along);
        }
    };
    for (const session::TableEdge& edge : m_edges) {
        light(edge.along, std::ranges::contains(m_chosenEdges, edge.side),
              m_pointedEdge == edge.side || (boxed != nullptr && std::ranges::contains(boxed->edges, edge.side)),
              QPen(theme::selected, 5, Qt::SolidLine, Qt::SquareCap));
    }
    for (const session::TableLine& line : m_lines) {
        light(line.along, std::ranges::contains(m_chosenLines, line.line),
              m_pointedLine == line.line || (boxed != nullptr && std::ranges::contains(boxed->lines, line.line)),
              QPen(theme::selected, 4, Qt::SolidLine, Qt::RoundCap));
    }
}

// A label over a panel's name would hide it: the label steps further out the way it already stands from its
// edge, a little at a time, until it is clear of every name, or as far as is sensible.
QRectF TableView::clearOfNames(QRectF box,
                               QPointF away) const {
    const auto overName = [&] { return std::ranges::any_of(m_nameBoxes, [&](const auto& name) { return name.first.intersects(box); }); };
    for (int step = 0; step < 6 && overName(); ++step) {
        box.translate(away * (box.height() / 2.0));
    }
    return box;
}

void TableView::paintEdgeLengths(QPainter& p,
                                 std::vector<QRectF>& taken,
                                 bool chosenIsLabelled) {
    m_edgeLabels.clear();
    m_edgeTotal.reset();
    // Held and moving, the table has a frame's time for the panel alone: the other lengths come back when it is let go.
    const bool everyEdge = m_lengthsShown && !(m_drag && m_drag->moved);
    if (!everyEdge && m_chosenEdges.empty()) {
        return;
    }
    double total = 0.0;
    std::optional<QRectF> last;
    // The selected edges first, so that their labels are not the ones left out where two meet.
    for (const bool selectedEdges : {true, false}) {
        for (const Drawn& d : m_drawn) {
            if (chosenIsLabelled && chosen() == &d) {
                continue;
            }
            for (const session::EdgeLength& l : d.lengths) {
                const bool selected = std::ranges::contains(m_chosenEdges, PanelEdge{d.panel, l.edge});
                if (selected != selectedEdges || (!selected && !everyEdge) || !d.pattern.contains(l.edge)) {
                    continue;
                }
                const Edge& edge = d.pattern.edge(l.edge);
                const QString text = lengthText(l.length, l.formula, l.named);
                const QRectF box = boxBeside(p, toScreen(midpoint(d.pattern, edge)), stepAway(*this, d.pattern, edge), text);
                if (!takePlace(taken, box)) {
                    continue;
                }
                m_edgeLabels.emplace_back(box, PanelEdge{d.panel, l.edge});
                writeInBox(p, box, selected ? 235 : 215,
                           selected            ? theme::selectedText
                           : l.formula.empty() ? theme::quiet
                                               : theme::formula,
                           text);
                if (selected) {
                    total += l.length;
                    last = box;
                }
            }
        }
    }
    // The total stands under the last selected edge's label, so that it is read where the eye is.
    if (last && m_chosenEdges.size() > 1) {
        const QString text = QString::fromStdString("In all " + formatValue(total, Unit::Length));
        const QSizeF size = QFontMetricsF(p.font()).size(0, text) + QSizeF(8, 4);
        m_edgeTotal = QRectF(QPointF(last->center().x() - size.width() / 2, last->bottom() + 2), size);
        writeInBox(p, *m_edgeTotal, 240, theme::selected, text);
    }
}

std::optional<session::TableGizmo> TableView::gizmoDrawn() const {
    // A ring or a scale handle that is dragged stays as it was taken hold of, so that the drag is measured
    // from the same place.
    return m_drag && m_drag->gizmo ? m_drag->gizmo : gizmo();
}

void TableView::paintGrain(QPainter& p) const {
    if (!m_grainShown) {
        return;
    }
    for (const Drawn& d : m_drawn) {
        const std::optional<std::array<QPointF, 2>> ends = grainArrow(d.panel);
        if (!ends) {
            return;
        }
        const auto& [head, tail] = *ends;
        const QLineF line(tail, head);
        const QPointF along = (head - tail) / std::max(line.length(), 1.0);
        const QPointF across(-along.y(), along.x());
        const double barb = std::min(8.0, line.length() / 4.0);
        QPainterPath arrow;
        arrow.moveTo(tail);
        arrow.lineTo(head);
        for (const auto& [end, way] : {std::pair{head, along}, std::pair{tail, -along}}) {
            arrow.moveTo(end - way * barb + across * barb * 0.6);
            arrow.lineTo(end);
            arrow.lineTo(end - way * barb - across * barb * 0.6);
        }
        // Light on a dark edge, so that it is seen on any cloth.
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(theme::table, 4.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(arrow);
        p.setPen(QPen(isSelected(d.panel) ? theme::selected : theme::text, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(arrow);
        if (isSelected(d.panel)) {
            writeOnPlate(p, head + QPointF(12.0, 4.0), QString::fromStdString(formatValue(d.grain, Unit::Angle)));
        }
    }
}

void TableView::paintGizmo(QPainter& p) const {
    const std::optional<session::TableGizmo> shown = gizmoDrawn();
    if (!shown) {
        return;
    }
    const std::optional<session::TableHandle> lit =
        m_drag && m_drag->grab.kind == Grab::Kind::Gizmo ? std::optional(m_drag->grab.handle) : m_gizmoOffered;
    const auto colourOf = [&](session::TableHandle handle, QColor own) { return lit == handle ? theme::selected : own; };
    const QPointF centre = toScreen(shown->centre);
    p.save();
    p.setBrush(Qt::NoBrush);
    if (shown->mode == session::GizmoMode::Rotate) {
        // The ring about z, the table's upright axis: blue, as in Maya.
        p.setPen(QPen(colourOf(session::TableHandle::Ring, theme::axisZ), 3.0));
        p.drawEllipse(centre, session::tableRingPixels, session::tableRingPixels);
        p.restore();
        return;
    }
    for (const session::TableHandle along : {session::TableHandle::AlongX, session::TableHandle::AlongY}) {
        const QColor colour = colourOf(along, along == session::TableHandle::AlongX ? theme::axisX : theme::axisY);
        const QPointF end = toScreen(session::handleEnd(*shown, along));
        const QPointF unit = (end - centre) / session::tableArrowPixels;  // one pixel along it
        const QPointF across(-unit.y(), unit.x());
        p.setPen(QPen(colour, 3.0));
        p.drawLine(centre + unit * session::tableMiddlePixels, end - unit * 6.0);
        p.setPen(Qt::NoPen);
        p.setBrush(colour);
        p.drawPolygon(QPolygonF(
            {end + (unit + across) * 6.0, end + (unit - across) * 6.0, end - (unit + across) * 6.0, end - (unit - across) * 6.0}));
        p.setBrush(Qt::NoBrush);
    }
    if (shown->mode == session::GizmoMode::Scale) {
        // The square between x and y: blue, as the axis it faces in Maya.
        p.setPen(Qt::NoPen);
        p.setBrush(colourOf(session::TableHandle::Plane, theme::axisZ));
        p.drawPolygon(onScreen(session::planeCorners(*shown)));
    }
    const double half = session::tableMiddlePixels;
    p.setPen(QPen(theme::table, 1.0));
    p.setBrush(colourOf(session::TableHandle::Middle, QColor(235, 235, 235)));
    p.drawRect(QRectF(centre - QPointF(half, half), QSizeF(2 * half, 2 * half)));
    p.restore();
}

}  // namespace twintailor::ui
