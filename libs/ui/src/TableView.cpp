// What the table shows and how it is looked at: the panels placed on it, the
// fit, the grid's step, what is where, and the keys. Painting, the mouse, the
// drawing tools, choosing a reference and typing a length have a file each.

#include "twintailor/ui/TableView.h"

#include <QKeyEvent>
#include <QKeySequence>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

#include "twintailor/core/Find.h"
#include "twintailor/core/Text.h"
#include "twintailor/session/Locks.h"
#include "TableViewShared.h"

namespace twintailor::ui {

TableView::TableView(QWidget* parent) : QWidget(parent) {
    setObjectName("table");
    setMouseTracking(true);
    setMinimumSize(200, 200);
    setFocusPolicy(Qt::ClickFocus);
    // The bar a length is typed in, by the edge's label. It is made at once and only shown when it is wanted.
    card_ = new LengthCard(this);
    connect(card_, &LengthCard::edited, this, [this](const QString& text) {
        if (typing_) emit lengthEdited(typing_->operation, typing_->field, text);
    });
    connect(card_, &LengthCard::committed, this, [this](const QString& text) {
        const std::optional<session::Outcome::LengthField> was = typing_;
        typing_.reset();
        update();
        if (was) emit lengthCommitted(was->operation, was->field, text);
    });
    connect(card_, &LengthCard::cancelled, this, [this] {
        typing_.reset();
        update();
        emit lengthCancelled();
    });
    connect(card_, &LengthCard::scopeChosen, this, [this](bool thisEdgeOnly) {
        const Drawn* d = chosen();
        if (!typing_ || !d) return;
        const EdgeRef edge = typing_->edge;
        if (thisEdgeOnly) emit gestured(session::EditLength{d->panel, edge, true});
        else emit gestured(session::UseShapeLength{d->panel, edge});
    });
}

void TableView::show(const Document& doc, const Result& shapes, std::optional<PanelId> selected, const std::vector<CornerRef>& corners, Tool tool,
                     const std::vector<PanelId>& others, std::optional<SeamId> chosenSeam) {
    // Painted again only if something drawn here changed: a panel carried in
    // space, or a change in a dock that the table does not show, leaves it be.
    const std::optional<SeamId> seamBefore = seam_;
    const std::optional<PanelId> selectedBefore = selected_;
    const std::vector<CornerRef> cornersBefore = corners_;
    const std::vector<PanelId> othersBefore = others_;
    const Vec2 groupPivotBefore = groupPivot_;
    const std::vector<Drawn> drawnBefore = std::move(drawn_);
    const std::vector<std::pair<Vec2, Vec2>> seamLinksBefore = std::move(seamLinks_);
    const std::optional<std::size_t> litLinksBefore = litLinks_;
    seam_ = chosenSeam;
    if (tool != tool_) {
        tool_ = tool;
        cancel();
    }
    selected_ = selected;
    corners_ = corners;
    others_ = others;
    drawn_.clear();
    if (!others.empty() && selected) {
        std::vector<PanelId> all{*selected};
        all.insert(all.end(), others.begin(), others.end());
        groupPivot_ = session::middleOfPanels(doc, shapes, all).value_or(Vec2{});
    }
    for (const PanelResult& result : shapes.panels) {
        if (!doc.contains(result.panel) || result.pattern.vertices.empty()) continue;
        const Panel& panel = doc.get(result.panel);
        Drawn d{result.panel, panel.name, placedOnTable(result.pattern, panel.angle, panel.at), {}, {}, false, panel.at, panel.angle, {}, {}, {}, {}};
        for (const SymmetryAxis& axis : d.pattern.axes)
            d.axes.emplace_back(axis.start, axis.end);
        for (const SeamId id : doc.seams()) {
            const Seam& seam = doc.get(id);
            for (const SeamSide& side : {seam.a, seam.b})
                if (side.panel == result.panel && d.pattern.contains(side.edge)) d.sewn.push_back({id, edgePoints(d.pattern, d.pattern.edge(side.edge))});
        }
        d.instance = doc.instanceOf(result.panel).has_value();
        d.pivot = session::middleOfPanels(doc, shapes, {result.panel}).value_or(panel.at);
        if (selected && *selected == result.panel && others.empty()) {
            for (const Vertex& v : d.pattern.vertices) d.cornerLocks.push_back(session::cornerLock(doc, shapes, result.panel, v.name));
            for (const Edge& e : d.pattern.edges)
                d.handleLocks.push_back(e.cubic ? std::pair{session::handleLock(doc, result.panel, e.name, false), session::handleLock(doc, result.panel, e.name, true)}
                                                : std::pair<std::string, std::string>{});
            d.lengths = session::lengthsOf(doc, shapes, result.panel);
        }
        drawn_.push_back(std::move(d));
    }
    seamLinks_.clear();
    litLinks_.reset();
    for (const SeamResult& sewn : shapes.seams) {
        if (!sewn.sewn() || !doc.contains(sewn.seam)) continue;
        const Seam& seam = doc.get(sewn.seam);
        const Drawn* a = drawnOf(seam.a.panel);
        const Drawn* b = drawnOf(seam.b.panel);
        if (!a || !b || !a->pattern.contains(seam.a.edge) || !b->pattern.contains(seam.b.edge)) continue;
        const std::vector<Vec2> lineA = edgePoints(a->pattern, a->pattern.edge(seam.a.edge));
        const std::vector<Vec2> lineB = edgePoints(b->pattern, b->pattern.edge(seam.b.edge));
        if (lineA.size() < 2 || lineB.size() < 2) continue;
        if (seam_ == sewn.seam) litLinks_ = seamLinks_.size();
        for (const auto& link : linksBetween(lineA, lineB, seam.reversed)) seamLinks_.push_back(link);
    }
    if (!fitted_ && !drawn_.empty()) fit();
    if (seam_ != seamBefore || selected_ != selectedBefore || corners_ != cornersBefore || others_ != othersBefore || !(groupPivot_ == groupPivotBefore) ||
        drawn_ != drawnBefore || seamLinks_ != seamLinksBefore || litLinks_ != litLinksBefore)
        update();
}

std::vector<std::vector<Vec2>> TableView::litSeamEdges() const {
    std::vector<std::vector<Vec2>> lit;
    for (const Drawn& d : drawn_)
        for (const Drawn::Sewn& edge : d.sewn)
            if (seam_ == edge.seam) lit.push_back(edge.along);
    return lit;
}

QString TableView::gridKey() const { return QString::fromStdString("grid " + formatValue(gridStep(), Unit::Length)); }

void TableView::setMesh(std::shared_ptr<const sim::ClothMesh> mesh) {
    if (mesh == mesh_) return;
    mesh_ = std::move(mesh);
    update();
}

void TableView::cancel() {
    drag_.reset();
    drawFrom_.reset();
    sewFrom_.reset();
    lineFrom_.reset();
    offer_.reset();
    readout_.clear();
    update();
}

void TableView::fit() {
    if (width() <= 0) return;
    std::optional<Bounds> all;
    for (const Drawn& d : drawn_)
        if (const std::optional<Bounds> b = bounds(d.pattern)) {
            if (!all) all = b;
            all->include(b->min);
            all->include(b->max);
        }
    if (!all) return;
    centre_ = all->middle();
    const double w = std::max(all->max.x - all->min.x, 1.0), h = std::max(all->max.y - all->min.y, 1.0);
    scale_ = std::clamp(0.85 * std::min(width() / w, height() / h), 0.2, 200.0);
    fitted_ = true;
    update();
}

QPointF TableView::toScreen(Vec2 tablePoint) const {
    return {width() / 2.0 + (tablePoint.x - centre_.x) * scale_, height() / 2.0 - (tablePoint.y - centre_.y) * scale_};
}

Vec2 TableView::toTable(QPointF s) const {
    return {centre_.x + (s.x() - width() / 2.0) / scale_, centre_.y - (s.y() - height() / 2.0) / scale_};
}

bool TableView::isSelected(PanelId panel) const { return selected_ == panel || std::ranges::contains(others_, panel); }

const TableView::Drawn* TableView::chosen() const { return selected_ ? drawnOf(*selected_) : nullptr; }

const TableView::Drawn* TableView::drawnOf(PanelId panel) const { return findBy(drawn_, panel, &Drawn::panel); }

const TableView::Drawn* TableView::under(Vec2 at) const {
    const Drawn* found = nullptr;
    for (const Drawn& d : drawn_)
        if (encloses(d.pattern, at) && (!found || selected_ == d.panel)) found = &d;
    return found;
}

QPolygonF TableView::onScreen(std::span<const Vec2> points) const {
    QPolygonF screen;
    for (const Vec2& point : points) screen << toScreen(point);
    return screen;
}

double TableView::pixelsFrom(QPointF screen, std::span<const Vec2> shape) const {
    const Vec2 at = toTable(screen);
    double off = shape.size() == 1 ? length(at - shape.front()) : 1e300;
    for (std::size_t i = 1; i < shape.size(); ++i) off = std::min(off, distanceToSegment(at, shape[i - 1], shape[i]));
    return off * scale_;
}

bool TableView::selecting() const { return tool_ == Tool::Select || session::gizmoOf(tool_).has_value(); }

std::optional<session::TableGizmo> TableView::gizmo() const {
    const Drawn* d = chosen();
    const std::optional<session::GizmoMode> mode = session::gizmoOf(tool_);
    if (!d || !mode || choosing_) return std::nullopt;
    return session::TableGizmo{.mode = *mode, .centre = grouped() ? groupPivot_ : d->pivot, .angle = d->angle, .cmPerPixel = 1.0 / scale_};
}

// The grid's spacing: the smallest of 1 mm, 1 cm, 10 cm, 1 m whose lines
// are still comfortably apart on screen.
void TableView::setGridShown(bool shown) {
    if (shown == gridShown_) return;
    gridShown_ = shown;
    update();
}

double TableView::gridStep() const {
    double step = 0.1;
    while (step * scale_ < 12.0 && step < 1000.0) step *= 10.0;
    return step;
}

Vec2 TableView::snapped(Vec2 point, bool snapping) const {
    if (!snapping) return point;
    const double step = gridStep();
    return {roundTo(point.x, step), roundTo(point.y, step)};
}

void TableView::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape && choosing_) {
        choose(std::nullopt);
        emit choosingDropped();
    } else if (event->key() == Qt::Key_Escape) {
        if (drag_) emit gestured(session::CancelDrag{});
        cancel();
    } else if (event->key() == Qt::Key_F) fit();  // as in Maya
    // While a click is wanted or a drag is in the hands there is no editing.
    else if (choosing_ || drag_ || !edit(*event)) QWidget::keyPressEvent(event);
}

bool TableView::edit(const QKeyEvent& event) {
    if (event.key() == Qt::Key_Delete || event.key() == Qt::Key_Backspace) emit gestured(session::DeleteSelection{});
    else if (event.matches(QKeySequence::Copy)) emit gestured(session::CopySelection{});
    else if (event.matches(QKeySequence::Paste)) {
        // Where the pointer is; with the pointer away from the table there is no place, so beside the original.
        emit gestured(session::PastePanel{pointerInside_ ? std::optional<Vec2>(toTable(pointer_)) : std::nullopt});
    } else if (event.key() == Qt::Key_D && event.modifiers() == Qt::ControlModifier) {
        emit gestured(session::DuplicateSelection{});
    } else return false;
    return true;
}

void TableView::leaveEvent(QEvent*) { pointerInside_ = false; }

void TableView::wheelEvent(QWheelEvent* event) {
    // Zoom about the point under the mouse, so it stays under it.
    const Vec2 before = toTable(event->position());
    scale_ = std::clamp(scale_ * std::pow(1.0015, event->angleDelta().y()), 0.2, 200.0);
    centre_ = centre_ + before - toTable(event->position());
    update();
}

void TableView::resizeEvent(QResizeEvent*) {
    if (!fitted_) fit();
}

} // namespace twintailor::ui
