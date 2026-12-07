// The table painted: its floor and grid, the panels, their lengths and corners,
// the gizmo, and what a drag is doing.

#include "twintailor/ui/TableView.h"

#include <QElapsedTimer>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#include "twintailor/core/Text.h"
#include "twintailor/ui/Theme.h"
#include "TableViewShared.h"

namespace twintailor::ui {

namespace {

// The dot of the spot of the cloth pressed last in 3D, in pixels: as big as the 3D view's.
constexpr double spotRadius = 6.6;

// A thick smoothed line is slow when it is long and drawn as one polygon or
// polyline, or with round caps: 10 ms for the four sides of a panel that fills
// a 4K table. The same segments drawn one by one with square caps (which also
// fill the outer corner where two meet) cost a twentieth of that.
void strokeSegments(QPainter& painter, const QPolygonF& points, bool closed) {
    QVector<QLineF> segments;
    segments.reserve(points.size());
    for (qsizetype i = 1; i < points.size(); ++i) segments.append(QLineF(points[i - 1], points[i]));
    if (closed && points.size() > 2) segments.append(QLineF(points.back(), points.front()));
    painter.drawLines(segments);
}

// A colour as a seam that is off has it: faded towards the table's colour, and solid, so that the panel's outline
// does not shine through it.
QColor fadedIfOff(const QColor& full, bool on) {
    if (on) return full;
    const auto faded = [](int own, int table) { return (own * 2 + table * 3) / 5; };
    return {faded(full.red(), theme::table.red()), faded(full.green(), theme::table.green()), faded(full.blue(), theme::table.blue())};
}

// A seam is blue; where its two sides are told apart (it is pointed at or selected, or being sewn), its second
// side is green.
QColor seamColour(bool sideB, bool twoSides, bool on) { return fadedIfOff(sideB && twoSides ? theme::seamSecond : theme::seam, on); }

// A notch: a short bar across a line, as a filled shape; `half` how far it reaches either side of the line, `thick`
// how thick it is along it, in pixels.
void addNotch(QPainterPath& path, QPointF at, QPointF ahead, double half, double thick) {
    const QPointF across(-ahead.y(), ahead.x());
    path.addPolygon(QPolygonF{at + across * half + ahead * (thick / 2), at - across * half + ahead * (thick / 2), at - across * half - ahead * (thick / 2),
                              at + across * half - ahead * (thick / 2)});
    path.closeSubpath();
}

double lengthOf(const std::vector<Vec2>& line) {
    double sum = 0.0;
    for (std::size_t i = 1; i < line.size(); ++i) sum += length(line[i] - line[i - 1]);
    return sum;
}

// The piece of a line between two distances along it from its start.
std::vector<Vec2> between(const std::vector<Vec2>& line, double from, double to) {
    std::vector<Vec2> piece;
    double walked = 0.0;
    for (std::size_t i = 1; i < line.size(); ++i) {
        const double span = length(line[i] - line[i - 1]), start = walked;
        walked += span;
        if (span <= 0.0 || walked < from || start > to) continue;
        const auto at = [&](double distance) { return line[i - 1] + (line[i] - line[i - 1]) * ((distance - start) / span); };
        if (piece.empty()) piece.push_back(at(std::max(from, start)));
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
    if (seam.links.empty()) return pieces;
    std::array<double, 2> total{};
    for (const Part& part : seam.parts) total[part.sideB ? 1 : 0] += lengthOf(part.along);
    if (total[0] <= 0.0 || total[1] <= 0.0) return pieces;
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
            if (part.sideB != (side == 1)) continue;
            const double own = lengthOf(part.along);
            for (std::size_t k = 0; k + 1 < cuts.size(); ++k) {
                const double from = cuts[k] * total[side] - walked, to = cuts[k + 1] * total[side] - walked;
                if (to > 1e-6 && from < own - 1e-6) pieces[side].push_back(between(part.along, std::max(from, 0.0), std::min(to, own)));
            }
            walked += own;
        }
    }
    return pieces;
}

// What a length's label says: "30 cm", "35 cm  = waist / 2", and for a length that is a parameter alone,
// which typing it changes, the parameter first: "hem = 30 cm".
QString lengthText(double length, const std::string& formula, const std::string& named) {
    const std::string number = formatValue(length, Unit::Length);
    if (!named.empty()) return QString::fromStdString(named + " = " + number);
    return QString::fromStdString(number + (formula.empty() ? "" : "  = " + formula));
}

// A corner's square: filled when selected, in the formula colour when it cannot be dragged.
void paintCorner(QPainter& painter, QPointF at, bool selected, bool locked) {
    const QColor colour = selected ? theme::selected : locked ? theme::formula : theme::text;
    painter.setPen(QPen(colour, 1.5));
    painter.setBrush(selected ? colour : theme::table);
    painter.drawRect(QRectF(at - QPointF(4, 4), QSizeF(8, 8)));
}

} // namespace

AlongLine placeAlong(const QPolygonF& line, double share) {
    double total = 0.0;
    for (qsizetype i = 1; i < line.size(); ++i) total += QLineF(line[i - 1], line[i]).length();
    double left = total * share;
    for (qsizetype i = 1; i < line.size(); ++i) {
        const QLineF segment(line[i - 1], line[i]);
        if (segment.length() >= left && segment.length() > 0.0)
            return {segment.pointAt(left / segment.length()), (line[i] - line[i - 1]) / segment.length()};
        left -= segment.length();
    }
    return {line.isEmpty() ? QPointF() : line.back(), {}};
}

std::optional<AlongLine> notchOf(const QPolygonF& line) {
    double total = 0.0;
    for (qsizetype i = 1; i < line.size(); ++i) total += QLineF(line[i - 1], line[i]).length();
    if (total < 12.0) return std::nullopt;  // too short on the screen to show a way
    return placeAlong(line, 0.2);
}

void TableView::paintFloor(QPainter& painter) {
    const qreal ratio = devicePixelRatioF();
    const bool current = !floor_.image.isNull() && floor_.size == size() && floor_.ratio == ratio && floor_.centre.x == centre_.x && floor_.centre.y == centre_.y &&
                         floor_.scale == scale_ && floor_.grid == gridShown_;
    if (!current) {
        floor_ = {QImage(size() * ratio, QImage::Format_RGB32), size(), ratio, centre_, scale_, gridShown_};
        floor_.image.setDevicePixelRatio(ratio);
        // The grid, in real measurements; every tenth line stronger. Each
        // pixel row of the picture is copied from one of three prepared rows
        // (no line, a fine line, a strong line), so the picture is written
        // once: stroking hundreds of lines took most of a frame.
        const int wide = floor_.image.width(), tall = floor_.image.height();
        const QRgb background = theme::table.rgb(), fineColour = QColor(32, 34, 39).rgb(), strongColour = QColor(44, 47, 54).rgb();
        std::vector<QRgb> plain(static_cast<std::size_t>(wide), background), fineRow(static_cast<std::size_t>(wide), fineColour), strongRow(static_cast<std::size_t>(wide), strongColour);
        std::vector<std::uint8_t> kind(static_cast<std::size_t>(tall), 0);  // of each pixel row: 0 no line, 1 a fine one, 2 a strong one
        const int thickness = std::max(1, static_cast<int>(std::lround(ratio)));
        if (gridShown_) {
            const double step = gridStep();
            const Vec2 low = toTable({0, static_cast<double>(height())}), high = toTable({static_cast<double>(width()), 0});
            const auto onGrid = [&](double at) { return std::abs(roundTo(at, step * 10) - at) < step * 0.01; };
            // Each line's place between two on the table, counted in whole steps.
            const auto eachLine = [step](double from, double to, const auto& draw) {
                for (long long line = std::llround(std::floor(from / step)); static_cast<double>(line) * step <= to; ++line)
                    draw(static_cast<double>(line) * step);
            };
            eachLine(low.x, high.x, [&](double x) {
                const int column = static_cast<int>(std::lround(std::round(toScreen({x, 0}).x()) * ratio));
                for (int pixel = column; pixel < column + thickness; ++pixel)
                    if (pixel >= 0 && pixel < wide) plain[static_cast<std::size_t>(pixel)] = fineRow[static_cast<std::size_t>(pixel)] = onGrid(x) ? strongColour : fineColour;
            });
            eachLine(low.y, high.y, [&](double y) {
                const int row = static_cast<int>(std::lround(std::round(toScreen({0, y}).y()) * ratio));
                for (int pixel = row; pixel < row + thickness; ++pixel)
                    if (pixel >= 0 && pixel < tall) kind[static_cast<std::size_t>(pixel)] = std::max<std::uint8_t>(kind[static_cast<std::size_t>(pixel)], onGrid(y) ? 2 : 1);
            });
        }
        // The origin: the x axis (the line y = 0) in red and the y axis (x = 0)
        // in green, quieter than the panels. They come with the grid, and are
        // written into the same picture, so they cost nothing more per frame.
        const auto dimmed = [&](const QColor& axis) { return QColor((axis.red() * 6 + theme::table.red() * 4) / 10, (axis.green() * 6 + theme::table.green() * 4) / 10, (axis.blue() * 6 + theme::table.blue() * 4) / 10).rgb(); };
        const QRgb xAxis = dimmed(theme::axisX), yAxis = dimmed(theme::axisY);
        const QPointF origin = toScreen({0, 0});
        const int originRow = static_cast<int>(std::lround(std::round(origin.y()) * ratio)), originColumn = static_cast<int>(std::lround(std::round(origin.x()) * ratio));
        for (int y = 0; y < tall; ++y) {
            const std::vector<QRgb>& from = kind[static_cast<std::size_t>(y)] == 2 ? strongRow : kind[static_cast<std::size_t>(y)] == 1 ? fineRow : plain;
            QRgb* line = reinterpret_cast<QRgb*>(floor_.image.scanLine(y));
            std::ranges::copy(from, line);
            if (!gridShown_) continue;
            if (y >= originRow && y < originRow + thickness) std::fill(line, line + wide, xAxis);
            else
                for (int t = 0; t < thickness; ++t)
                    if (originColumn + t >= 0 && originColumn + t < wide) line[originColumn + t] = yAxis;
        }
    }
    painter.drawImage(QPointF(0, 0), floor_.image);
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
    const bool cornersStay = selectedStay && !(panelled && std::ranges::any_of(panelled->panels, [&](PanelId panel) { return selected_ != panel; }));
    const auto drawnSelected = [&](SeamId seam) { return selectedStay && isLit(seam); };
    const std::vector<const session::TableSeam*> pointed = pointedSeams();
    const auto twoSided = [&](const session::TableSeam& seam) { return drawnSelected(seam.seam) || std::ranges::contains(pointed, &seam); };

    for (const Drawn& d : drawn_) {
        // A box of corners in the panel mode leaves its panel chosen.
        const bool isChosen = isSelected(d.panel) && (selectedStay || (cornered && !pickingCorners()));
        const bool isTaken = panelled && std::ranges::contains(panelled->panels, d.panel);
        const QPolygonF outline = onScreen(outlinePoints(d.pattern));
        const QColor line = isChosen ? theme::selected : d.instance ? theme::instance : QColor(196, 199, 206);
        // A panel a box would take is filled in the colour of what is lit.
        QColor fill = isTaken ? theme::offered : line;
        fill.setAlpha(isTaken ? 75 : isChosen ? 40 : 22);
        // The fill without smoothing, and the outline over its edge with it:
        // smoothing a fill of millions of pixels takes tens of milliseconds
        // when the panel fills a 4K table.
        p.setRenderHint(QPainter::Antialiasing, false);
        p.setPen(Qt::NoPen);
        p.setBrush(fill);
        p.drawPolygon(outline);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(QPen(line, isChosen ? 2.5 : 1.8, Qt::SolidLine, Qt::SquareCap));
        p.setBrush(Qt::NoBrush);
        strokeSegments(p, outline, true);
        // The cloth mesh: triangle sides, or why there are none.
        if (const sim::PanelMesh* mesh = mesh_ ? mesh_->find(d.panel) : nullptr) {
            std::vector<QPointF> at;
            at.reserve(mesh->points.size());
            for (const Vec2& point : mesh->points) at.push_back(toScreen(turned(point, d.angle) + d.place));
            // Thousands of thin lines: one batch, without smoothing.
            QVector<QLineF> sides;
            sides.reserve(static_cast<qsizetype>(mesh->triangles.size() * 2));
            for (const std::array<std::uint32_t, 3>& t : mesh->triangles)
                for (int i = 0; i < 3; ++i)
                    if (t[i] < t[(i + 1) % 3]) sides.append(QLineF(at[t[i]], at[t[(i + 1) % 3]]));  // a side inside two triangles once
            p.setRenderHint(QPainter::Antialiasing, false);
            p.setPen(QPen(QColor(200, 205, 215, 70), 1));
            p.drawLines(sides);
            p.setRenderHint(QPainter::Antialiasing, true);
            if (!mesh->problem.empty())
                if (const std::optional<Bounds> b = bounds(d.pattern)) {
                    p.setPen(theme::error);
                    p.drawText(QRectF(toScreen({b->min.x, b->max.y}), toScreen({b->max.x, b->min.y})).normalized(), Qt::AlignCenter | Qt::TextWordWrap,
                               QString::fromStdString("No mesh: " + mesh->problem));
                }
        }
        for (const InternalLine& internal : d.pattern.lines) {
            const QPolygonF shape = onScreen(linePoints(internal));
            if (!internal.fold) {
                p.setPen(QPen(theme::quiet, 1.2, Qt::DashLine));
                p.drawPolyline(shape);
                continue;
            }
            // A crease as a pattern is marked: dashes for a fold towards the front, dashes and dots for one towards
            // the back, its angle by it, or by each end of one that opens.
            p.setPen(QPen(theme::crease, 1.8, internal.fold->angle > 0.0 ? Qt::DashLine : Qt::DashDotLine));
            p.drawPolyline(shape);
            const auto angleBy = [&](QPointF at, Vec2 place) { p.drawText(at + QPointF(5, -5), QString::fromStdString(formatValue(std::abs(foldAngleAt(internal, place)), Unit::Angle))); };
            if (internal.fold->opens != 0.0) {
                const QPointF start = toScreen(internal.start), end = toScreen(internal.end);
                angleBy(start + (end - start) * 0.12, internal.start);
                angleBy(end + (start - end) * 0.12, internal.end);
            } else if (shape.size() >= 2) {
                angleBy(shape[shape.size() / 2], internal.start);
            }
        }
        paintPleats(p, d.pattern, outline);
        // The end of a line that is off the outline; one on it is the outline's corner already.
        p.setPen(Qt::NoPen);
        p.setBrush(theme::quiet);
        for (const InnerPoint& point : d.pattern.points)
            if (const std::optional<OutlinePoint> near = nearestOnOutline(d.pattern, point.position); !near || length(near->position - point.position) > 1e-5)
                p.drawEllipse(toScreen(point.position), 3.0, 3.0);
        p.setPen(QPen(theme::symmetry, 1.5, Qt::DashLine));
        for (const auto& [from, to] : d.axes) p.drawLine(toScreen(from), toScreen(to));
        // Seams that are off first and the selected ones last, so that those lie over any other seam on an edge.
        for (const bool lit : {false, true})
            for (const bool on : {false, true})
                for (const session::TableSeam& seam : seams_) {
                    if (drawnSelected(seam.seam) != lit || seam.on != on || !drawnAsSewn(seam.seam)) continue;
                    const session::TableSeam::Part* before = nullptr;
                    for (const session::TableSeam::Part& part : seam.parts) {
                        if (part.panel == d.panel) {
                            QColor colour = seamColour(part.sideB, twoSided(seam), on);
                            p.setPen(QPen(colour, lit ? 6 : 4, Qt::SolidLine, Qt::SquareCap));
                            strokeSegments(p, onScreen(part.along), false);
                            // The cloth folded away between two parts of one edge is caught in the seam too.
                            const bool folds = !d.pattern.pleats.empty() || std::ranges::any_of(d.pattern.lines, [](const InternalLine& line) { return line.fold.has_value(); });
                            if (folds && before && before->panel == part.panel && before->sideB == part.sideB && before->stretch == part.stretch && !before->along.empty() && !part.along.empty()) {
                                colour.setAlpha(140);
                                p.setPen(QPen(colour, 2, Qt::SolidLine, Qt::FlatCap));
                                p.drawLine(toScreen(before->along.back()), toScreen(part.along.front()));
                            }
                        }
                        before = &part;
                    }
                }
        p.setPen(isChosen ? theme::selectedText : theme::text);
        if (const std::optional<Bounds> b = bounds(d.pattern)) {
            QFont font = p.font();
            font.setBold(true);
            p.setFont(font);
            p.drawText(toScreen({b->min.x, b->min.y}) + QPointF(4, 18), QString::fromStdString(d.name));
        }
    }

    // Which places of a seam's sides meet: thin dashed links, amber for a selected seam.
    for (const bool lit : {false, true})
        for (const bool on : {false, true}) {
            QColor link = fadedIfOff(lit ? theme::selected : theme::seam, on);
            if (!lit && on) link.setAlpha(150);
            p.setPen(QPen(link, lit ? 1.5 : 1.0, Qt::DashLine));
            for (const session::TableSeam& seam : seams_)
                if (drawnSelected(seam.seam) == lit && seam.on == on && drawnAsSewn(seam.seam))
                    for (const auto& [from, to] : seam.links) p.drawLine(toScreen(from), toScreen(to));
        }
    // The pieces sewn to each other and the stitch lines of those looked at, the light of the one under the pointer,
    // and over it which way each seam runs, in one batch for each kind.
    for (const session::TableSeam* seam : stitchedSeams()) paintMatching(p, *seam, twoSided(*seam), seam->on, drawnSelected(seam->seam) ? 6.0 : 4.0);
    paintPointedSeams(p);
    for (const bool two : {false, true})
        for (const bool on : {false, true}) {
            std::vector<const session::TableSeam*> alike;
            for (const session::TableSeam& seam : seams_)
                if (twoSided(seam) == two && seam.on == on && drawnAsSewn(seam.seam)) alike.push_back(&seam);
            paintSeamWays(p, alike, two, on);
        }
    paintEdges(p, holding);

    // The spot of the cloth pressed last in 3D, where it lies on its flat panel: a plain blue dot, as the 3D view
    // draws it on the cloth, over the seams.
    if (const Drawn* d = clothSpot_ ? drawnOf(clothSpot_->panel) : nullptr) {
        const QPointF at = toScreen(turned(clothSpot_->flat, d->angle) + d->place);
        p.setPen(Qt::NoPen);
        p.setBrush(theme::clothSpot);
        p.drawEllipse(at, spotRadius, spotRadius);
    }

    // The selected panel's lengths, beside each edge, outside the outline; one
    // set by a formula in the formula colour, with its formula.
    lengthLabels_.clear();
    lineLabels_.clear();
    std::vector<QRectF> taken;
    const bool ownLabels = chosen() && (!picking() || typing_);
    if (const Drawn* d = chosen(); ownLabels) {
        const QFontMetricsF metrics(p.font());
        for (const session::EdgeLength& l : d->lengths) {
            if (!d->pattern.contains(l.edge)) continue;
            const Edge& edge = d->pattern.edge(l.edge);
            const QString text = lengthText(l.length, l.formula, l.named);
            const QPointF at = toScreen(midpoint(d->pattern, edge)), outward = stepAway(*this, d->pattern, edge);
            const QSizeF size = metrics.size(0, text) + QSizeF(8, 4);
            const double away = size.height() * 0.8 + std::abs(outward.x()) * size.width() * 0.5;
            const QRectF box(at + outward * away - QPointF(size.width() / 2, size.height() / 2), size);
            // Two edges lying on top of each other would print one label over the other.
            if (std::ranges::any_of(taken, [&](const QRectF& other) { return other.intersects(box); })) continue;
            taken.push_back(box);
            lengthLabels_.emplace_back(box, l.edge);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(20, 21, 23, 200));
            p.drawRoundedRect(box, 3, 3);
            p.setPen(l.formula.empty() ? theme::text : theme::formula);
            p.drawText(box, Qt::AlignCenter, text);
        }
        // The distance between the ends of each line, beside its middle, on the side that is up on the screen.
        for (const session::LineLength& l : d->lineLengths) {
            const auto line = std::ranges::find(d->pattern.lines, l.line, &InternalLine::name);
            if (line == d->pattern.lines.end()) continue;
            const QString text = lengthText(l.length, l.formula, l.named);
            const QPointF at = toScreen(pointOnLine(*line, 0.5)), across = toScreen(line->end) - toScreen(line->start);
            const QPointF aside = lineSideways(across);
            const QSizeF size = metrics.size(0, text) + QSizeF(8, 4);
            const double away = size.height() * 0.8 + std::abs(aside.x()) * size.width() * 0.5;
            const QRectF box(at + aside * away - QPointF(size.width() / 2, size.height() / 2), size);
            if (std::ranges::any_of(taken, [&](const QRectF& other) { return other.intersects(box); })) continue;
            taken.push_back(box);
            lineLabels_.emplace_back(box, l.line);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(20, 21, 23, 200));
            p.drawRoundedRect(box, 3, 3);
            p.setPen(l.formula.empty() ? theme::text : theme::formula);
            p.drawText(box, Qt::AlignCenter, text);
        }
    }

    paintEdgeLengths(p, taken, ownLabels);

    // The grid's step, for reading sizes off the table.
    if (gridShown_) {
        p.setPen(theme::quiet);
        p.drawText(QPointF(8, height() - 8), gridKey());
    }

    // The selected panel's handles and corners.
    if (const Drawn* d = chosen(); d && selecting() && !picking() && !choosing_ && !grouped()) {
        for (std::size_t i = 0; i < d->pattern.edges.size(); ++i) {
            const Edge& edge = d->pattern.edges[i];
            if (!edge.cubic) continue;
            const std::array ends{d->pattern.vertices[edge.start].position, d->pattern.vertices[edge.end].position};
            const std::array controls{edge.cubic->control1, edge.cubic->control2};
            for (std::size_t which = 0; which < ends.size(); ++which) {
                const bool locked = !(which ? d->handleLocks[i].second : d->handleLocks[i].first).empty();
                const QColor colour = locked ? theme::formula : theme::text;
                p.setPen(QPen(colour, 1));
                p.drawLine(toScreen(ends[which]), toScreen(controls[which]));
                p.setBrush(colour);
                p.drawEllipse(toScreen(controls[which]), 3.5, 3.5);
            }
        }
        // The handle in the middle of a line that can be bent.
        p.setPen(QPen(theme::text, 1));
        p.setBrush(Qt::NoBrush);
        for (const InternalLine& line : d->pattern.lines)
            if (line.startCorner) p.drawEllipse(toScreen(pointOnLine(line, 0.5)), 3.5, 3.5);
        for (std::size_t i = 0; i < d->pattern.vertices.size(); ++i) {
            const Vertex& vertex = d->pattern.vertices[i];
            paintCorner(p, toScreen(vertex.position), cornersStay && isFilled(d->panel, vertex.name), !d->cornerLocks[i].empty());
        }
        for (const InnerPoint& point : d->pattern.points)
            if (const std::optional<OutlinePoint> near = nearestOnOutline(d->pattern, point.position); !near || length(near->position - point.position) > 1e-5)
                paintCorner(p, toScreen(point.position), cornersStay && isFilled(d->panel, point.name), false);
    }
    if (pickingCorners()) paintCorners(p, cornersStay);
    if (cornered) paintTaken(p, *cornered);
    paintGizmo(p);

    if (choosing_) paintChoice(p);
    else paintTool(p);

    // What the pointer would take hold of, and what a drag is doing.
    if (offered_ && !drag_) {
        p.setPen(QPen(theme::offered, 2.5));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(*offered_, 9, 9);
    }
    if (drag_ && drag_->moved) {
        p.setBrush(Qt::NoBrush);
        if (drag_->grab.kind == Grab::Kind::Box) {
            p.setPen(QPen(theme::selected, 1.5));
            QColor inside = theme::selected;
            inside.setAlpha(30);
            p.setBrush(inside);
            p.drawRect(QRectF(toScreen(drag_->pressedAt), pointer_).normalized());
        } else if (drag_->grab.kind == Grab::Kind::Gizmo && drag_->gizmo && drag_->gizmo->mode == session::GizmoMode::Rotate) {
            p.setPen(QPen(theme::offered, 1.5));
            p.drawLine(toScreen(drag_->gizmo->centre), pointer_);
            p.setBrush(theme::offered);
            p.drawEllipse(toScreen(drag_->gizmo->centre), 4, 4);
        } else if (drag_->grab.kind != Grab::Kind::Panel && drag_->grab.kind != Grab::Kind::Gizmo) {
            p.setPen(QPen(theme::quiet, 1.5));
            p.drawEllipse(toScreen(drag_->grab.thingWasAt), 5, 5);  // where it was
        }
        if (drag_->along != session::Along::Both) {
            // The line it is held to, in the colour of its axis: through the corner, or through where a panel was taken hold of.
            const bool ofPanel = drag_->grab.kind == Grab::Kind::Panel || drag_->grab.kind == Grab::Kind::Gizmo;
            const QPointF was = toScreen(ofPanel ? drag_->pressedAt : drag_->grab.thingWasAt);
            const bool alongX = drag_->along == session::Along::X;
            p.setPen(QPen(alongX ? theme::axisX : theme::axisY, 1.0, Qt::DashLine));
            if (alongX) p.drawLine(QPointF(0, was.y()), QPointF(width(), was.y()));
            else p.drawLine(QPointF(was.x(), 0), QPointF(was.x(), height()));
        }
        if (!readout_.isEmpty()) {
            p.setPen(theme::offered);
            p.drawText(pointer_ + QPointF(14, 22), readout_);
        }
    }
    paintLengthEdit(p);
    p.end();
    placeEditor();  // the labels have their places now
    placeNameCard();
    placePleatsCard();
    emit painted(static_cast<double>(took.nsecsElapsed()) / 1e6);
}

void TableView::paintPleats(QPainter& p, const Pattern& pattern, const QPolygonF& outline) const {
    const QColor mark(196, 199, 206);
    // A piece split from a pleated panel has every pleat, to fold as the whole does: what is past its outline is the
    // other piece's.
    p.save();
    if (std::ranges::any_of(pattern.pleats, [](const Pleat& pleat) { return std::ranges::contains(pleat.lines, false); })) {
        QPainterPath inside;
        inside.addPolygon(outline);
        p.setClipPath(inside);
    }
    // The cloth each pleat hides, darker: from its visible fold to where that is laid on. Of a pleat that
    // opens it narrows towards the side across, by as much as its folds turn less there.
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 105));
    for (const Pleat& pleat : pattern.pleats) {
        const PleatLines lines = linesOf(pleat);
        if (pleat.opens > 0.0) {
            const Vec2 far = lines.fold[2] + (lines.laidOn[2] - lines.fold[2]) * (1.0 - pleat.opens / 180.0);
            const std::array<QPointF, 4> hidden{toScreen(lines.fold[0]), toScreen(lines.fold[2]), toScreen(far), toScreen(lines.laidOn[0])};
            p.drawPolygon(hidden.data(), static_cast<int>(hidden.size()));
            continue;
        }
        const std::array<QPointF, 6> hidden{toScreen(lines.fold[0]),   toScreen(lines.fold[1]),   toScreen(lines.fold[2]),
                                            toScreen(lines.laidOn[2]), toScreen(lines.laidOn[1]), toScreen(lines.laidOn[0])};
        p.drawPolygon(hidden.data(), static_cast<int>(hidden.size()));
    }
    // The hip line, with how wide the panel is there folded.
    for (const HipLine& hips : hipLinesOf(pattern)) {
        const QLineF line(toScreen(hips.from), toScreen(hips.to));
        p.setPen(QPen(theme::formula, 1.5, Qt::DashDotLine));
        p.drawLine(line);
        const QString text = QString::fromStdString("hip line · " + formatValue(hips.folded, Unit::Length) + " folded");
        const QFontMetricsF metrics(p.font());
        const QPointF left = line.p1().x() <= line.p2().x() ? line.p1() : line.p2();
        p.setPen(theme::formula);
        p.drawText(left + QPointF(8.0, -6.0 - metrics.descent()), text);
    }
    // How far they open, once for each layer of pleats, in the middle of the side across.
    std::vector<OpId> told;
    for (const Pleat& first : pattern.pleats) {
        if (first.opens <= 0.0 || std::ranges::contains(told, first.layer)) continue;
        told.push_back(first.layer);
        Vec2 sum{};
        double count = 0.0;
        for (const Pleat& pleat : pattern.pleats)
            if (pleat.layer == first.layer) sum = sum + pleat.farStart + pleat.farEnd, count += 2.0;
        const QString text = QString::fromStdString("opens " + formatValue(first.opens, Unit::Angle));
        const QFontMetricsF metrics(p.font());
        const QPointF at = toScreen(sum * (1.0 / count)) + QPointF(-metrics.horizontalAdvance(text) / 2.0, -6.0 - metrics.descent());
        p.fillRect(metrics.boundingRect(text).translated(at).adjusted(-4.0, -1.0, 4.0, 1.0), theme::panel);
        p.setPen(theme::formula);
        p.drawText(at, text);
    }
    p.setPen(Qt::NoPen);
    p.setBrush(Qt::NoBrush);
    for (const Pleat& pleat : pattern.pleats) {
        const PleatLines lines = linesOf(pleat);
        // Each line runs from the pleated edge through the hip line to the side across.
        const auto through = [&](const std::array<Vec2, 3>& line) {
            const std::array<QPointF, 3> points{toScreen(line[0]), toScreen(line[1]), toScreen(line[2])};
            p.drawPolyline(points.data(), static_cast<int>(points.size()));
        };
        // Its two folds in the colour of creases: dashes for the one that shows, dashes and dots for the one inside.
        p.setPen(QPen(theme::crease, 1.5, Qt::DashLine));
        if (lines.inPanel[0]) through(lines.fold);
        p.setPen(QPen(theme::crease, 1.0, Qt::DashDotLine));
        if (lines.inPanel[1]) through(lines.inner);
        p.setPen(QPen(theme::quiet, 1.2, Qt::DotLine));
        if (lines.inPanel[2]) through(lines.laidOn);
        if (!lines.inPanel[0]) continue;  // the way it turns is shown where its fold is
        // 2 cm in from the pleated edge, or less on a short panel; towards the hip line, or the side
        // across when there is none.
        const std::size_t next = length(lines.fold[1] - lines.fold[0]) > 1e-9 ? 1 : 2;
        const double across = length(lines.fold[next] - lines.fold[0]);
        const double in = across > 0.0 ? std::min(0.08, 2.0 / across) : 0.0;
        const QPointF from = toScreen(lines.fold[0] + (lines.fold[next] - lines.fold[0]) * in);
        const QPointF to = toScreen(lines.laidOn[0] + (lines.laidOn[next] - lines.laidOn[0]) * in);
        const QLineF arrow(from, to);
        if (arrow.length() < 8.0) continue;  // too short on the screen to be read
        const QPointF back = (from - to) / arrow.length() * 5.0;
        const QPointF side(-back.y() * 0.6, back.x() * 0.6);
        p.setPen(QPen(mark, 1.2));
        p.drawLine(arrow);
        p.drawLine(to, to + back + side);
        p.drawLine(to, to + back - side);
    }
    p.restore();
}

std::optional<TableView::Held> TableView::held() const {
    std::optional<session::Gesture> takes = boxTakes();
    if (!takes) return std::nullopt;
    return Held{std::move(*takes), drag_.has_value() && drag_->adds};
}

void TableView::paintTaken(QPainter& p, const session::SelectCorners& takes) const {
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(theme::offered, 2.5));
    for (const auto& [panel, corner] : takes.corners)
        if (const Drawn* d = drawnOf(panel); d && d->pattern.contains(corner))
            p.drawEllipse(toScreen(d->pattern.position(corner)), 9, 9);  // ringed, as under the pointer
}

void TableView::paintPointedSeams(QPainter& p) const {
    // Wide and see-through, so that a selected seam's line still shows under it; each side in its own colour.
    for (const session::TableSeam* seam : pointedSeams())
        for (const session::TableSeam::Part& part : seam->parts) {
            QColor bright = seamColour(part.sideB, true, true).lighter(130);
            bright.setAlpha(150);
            p.setPen(QPen(bright, 9, Qt::SolidLine, Qt::RoundCap));
            strokeSegments(p, onScreen(part.along), false);
        }
    QColor bright = theme::seam.lighter(130);
    bright.setAlpha(150);
    p.setPen(QPen(bright, 2.5, Qt::DashLine));
    for (const session::TableSeam* seam : pointedSeams())
        for (const auto& [from, to] : seam->links) p.drawLine(toScreen(from), toScreen(to));
}

void TableView::paintSeamWays(QPainter& p, std::span<const session::TableSeam* const> seams, bool twoSides, bool on) const {
    using Part = session::TableSeam::Part;
    if (seams.empty()) return;
    // A notch across each part a fifth of the way from where it starts, light, so that it shows on the line and
    // over the light of a seam under the pointer. Filled shapes, in one batch for each side: drawn as lines with a
    // pen, or one seam at a time, marks cost a third of the table's painting.
    for (const bool sideB : {false, true}) {
        QPainterPath notches;
        for (const session::TableSeam* seam : seams)
            for (const Part& part : seam->parts)
                if (part.sideB == sideB)
                    if (const std::optional<AlongLine> notch = notchOf(onScreen(part.along))) addNotch(notches, notch->at, notch->ahead, 7.0, 3.0);
        p.fillPath(notches, seamColour(sideB, twoSides, on).lighter(150));
    }
}

void TableView::paintMatching(QPainter& p, const session::TableSeam& seam, bool twoSides, bool on, double width) const {
    if (allStitchesShown_) {
        QColor thin = seamColour(false, twoSides, on);
        thin.setAlpha(150);
        p.setPen(QPen(thin, 1.0));
        QVector<QLineF> lines;
        lines.reserve(static_cast<qsizetype>(seam.stitches.size()));
        for (const auto& [from, to] : seam.stitches) lines.append(QLineF(toScreen(from), toScreen(to)));
        p.drawLines(lines);
    }
    const std::array<std::vector<std::vector<Vec2>>, 2> pieces = matchedPieces(seam);
    if (pieces[0].size() < 2) return;
    // Every other piece darker, and each piece's number beside its middle, off the line, on both sides.
    for (const std::size_t side : {0U, 1U})
        for (std::size_t k = 1; k < pieces[side].size(); k += 2) {
            p.setPen(QPen(seamColour(side == 1, twoSides, on).darker(145), width, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
            p.drawPolyline(onScreen(pieces[side][k]));
        }
    for (const std::size_t side : {0U, 1U})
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

void TableView::paintCorners(QPainter& p, bool selectedStay) const {
    const Drawn* d = chosen();
    for (const session::TableCorner& corner : allCorners_) {
        const bool onChosen = d && corner.panel == d->panel;
        // Why a corner cannot be dragged is worked out for the chosen panel only.
        bool locked = false;
        for (std::size_t i = 0; onChosen && i < d->cornerLocks.size(); ++i)
            locked |= d->pattern.vertices[i].name == corner.corner && !d->cornerLocks[i].empty();
        paintCorner(p, toScreen(corner.at), selectedStay && isFilled(corner.panel, corner.corner), locked);
    }
}

void TableView::paintEdges(QPainter& p, const std::optional<Held>& box) const {
    const session::SelectEdges* boxed = box ? std::get_if<session::SelectEdges>(&box->takes) : nullptr;
    // The one a click would take is wide and see-through, so that a selected edge shows under it.
    QColor offered = theme::offered;
    offered.setAlpha(150);
    for (const session::TableEdge& edge : edges_) {
        if ((!box || box->adds) && std::ranges::contains(chosenEdges_, edge.side)) {
            p.setPen(QPen(theme::selected, 5, Qt::SolidLine, Qt::SquareCap));
            strokeSegments(p, onScreen(edge.along), false);
        }
        if (pointedEdge_ == edge.side || (boxed && std::ranges::contains(boxed->edges, edge.side))) {
            p.setPen(QPen(offered, 9, Qt::SolidLine, Qt::RoundCap));
            strokeSegments(p, onScreen(edge.along), false);
        }
    }
}

void TableView::paintEdgeLengths(QPainter& p, std::vector<QRectF>& taken, bool chosenIsLabelled) {
    edgeLabels_.clear();
    edgeTotal_.reset();
    // Held and moving, the table has a frame's time for the panel alone: the other lengths come back when it is let go.
    const bool everyEdge = lengthsShown_ && !(drag_ && drag_->moved);
    if (!everyEdge && chosenEdges_.empty()) return;
    const QFontMetricsF metrics(p.font());
    double total = 0.0;
    std::optional<QRectF> last;
    // The selected edges first, so that their labels are not the ones left out where two meet.
    for (const bool selectedEdges : {true, false})
        for (const Drawn& d : drawn_) {
            if (chosenIsLabelled && chosen() == &d) continue;
            for (const session::EdgeLength& l : d.lengths) {
                const bool selected = std::ranges::contains(chosenEdges_, PanelEdge{d.panel, l.edge});
                if (selected != selectedEdges || (!selected && !everyEdge) || !d.pattern.contains(l.edge)) continue;
                const Edge& edge = d.pattern.edge(l.edge);
                const QString text = lengthText(l.length, l.formula, l.named);
                const QPointF at = toScreen(midpoint(d.pattern, edge)), outward = stepAway(*this, d.pattern, edge);
                const QSizeF size = metrics.size(0, text) + QSizeF(8, 4);
                const double away = size.height() * 0.8 + std::abs(outward.x()) * size.width() * 0.5;
                const QRectF box(at + outward * away - QPointF(size.width() / 2, size.height() / 2), size);
                // Two edges lying on top of each other would print one label over the other.
                if (std::ranges::any_of(taken, [&](const QRectF& other) { return other.intersects(box); })) continue;
                taken.push_back(box);
                edgeLabels_.emplace_back(box, PanelEdge{d.panel, l.edge});
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(20, 21, 23, selected ? 235 : 170));
                p.drawRoundedRect(box, 3, 3);
                p.setPen(selected ? theme::selectedText : l.formula.empty() ? theme::quiet : theme::formula);
                p.drawText(box, Qt::AlignCenter, text);
                if (selected) {
                    total += l.length;
                    last = box;
                }
            }
        }
    // The total stands under the last selected edge's label, so that it is read where the eye is.
    if (last && std::ranges::count_if(chosenEdges_, [&](const PanelEdge&) { return true; }) > 1) {
        const QString text = QString::fromStdString("In all " + formatValue(total, Unit::Length));
        const QSizeF size = metrics.size(0, text) + QSizeF(8, 4);
        const QRectF box(QPointF(last->center().x() - size.width() / 2, last->bottom() + 2), size);
        edgeTotal_ = box;
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(20, 21, 23, 240));
        p.drawRoundedRect(box, 3, 3);
        p.setPen(theme::selected);
        p.drawText(box, Qt::AlignCenter, text);
    }
}

std::optional<session::TableGizmo> TableView::gizmoDrawn() const {
    // A ring or a scale handle that is dragged stays as it was taken hold of, so that the drag is measured
    // from the same place; a move goes with the panel, so the gizmo follows the pointer.
    const bool held = drag_ && drag_->gizmo && drag_->gizmo->mode != session::GizmoMode::Move;
    return held ? drag_->gizmo : gizmo();
}

void TableView::paintGizmo(QPainter& p) const {
    const std::optional<session::TableGizmo> shown = gizmoDrawn();
    if (!shown) return;
    const std::optional<session::TableHandle> lit = drag_ && drag_->grab.kind == Grab::Kind::Gizmo ? std::optional(drag_->grab.handle) : gizmoOffered_;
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
        p.drawLine(centre + unit * session::tableMiddlePixels, end - unit * (shown->mode == session::GizmoMode::Move ? 16.0 : 6.0));
        p.setPen(Qt::NoPen);
        p.setBrush(colour);
        if (shown->mode == session::GizmoMode::Move)
            p.drawPolygon(QPolygonF({end, end - unit * 19.0 + across * 7.0, end - unit * 19.0 - across * 7.0}));  // the head
        else
            p.drawPolygon(QPolygonF({end + (unit + across) * 6.0, end + (unit - across) * 6.0, end - (unit + across) * 6.0, end - (unit - across) * 6.0}));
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

} // namespace twintailor::ui
