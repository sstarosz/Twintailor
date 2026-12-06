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
    nameCard_ = new NameCard(this);
    pleatsCard_ = new PleatsCard(this);
    // The card goes as the pleats are kept or taken back: what is under it is the pattern as it is now.
    connect(pleatsCard_, &PleatsCard::kept, this, qOverload<>(&TableView::update));
    connect(pleatsCard_, &PleatsCard::cancelled, this, qOverload<>(&TableView::update));
    connect(pleatsCard_, &PleatsCard::hipPointedChanged, this, [this](bool pointed) {
        hipPointed_ = pointed;
        update();
    });
    problemNote_ = new ProblemNote(this);
    connect(problemNote_, &ProblemNote::closed, this, [this] { clearProblem(); });
    connect(nameCard_, &NameCard::chosen, this, [this](const QString& name) {
        if (naming_) emit nameChosen(naming_->parameter, name);
    });
    connect(nameCard_, &NameCard::kept, this, [this] {
        naming_.reset();
        update();
        emit nameKept();
    });
    connect(card_, &LengthCard::scopeChosen, this, [this](bool thisEdgeOnly) {
        const Drawn* d = chosen();
        if (!typing_ || !d) return;
        const EdgeRef edge = typing_->edge;
        if (thisEdgeOnly) emit gestured(session::EditLength{d->panel, edge, true});
        else emit gestured(session::UseShapeLength{d->panel, edge});
    });
}

void TableView::show(const Document& doc, const Result& shapes, std::optional<PanelId> selected, const std::vector<session::PanelCorner>& corners, Tool tool,
                     const std::vector<PanelId>& others, const std::vector<SeamId>& chosenSeams, session::SelectionMode mode,
                     const std::vector<PanelEdge>& chosenEdges) {
    // Painted again only if something drawn here changed: a panel carried in
    // space, or a change in a dock that the table does not show, leaves it be.
    const std::vector<SeamId> chosenBefore = chosenSeams_;
    const session::SelectionMode modeBefore = mode_;
    const std::optional<PanelId> selectedBefore = selected_;
    const std::vector<session::PanelCorner> cornersBefore = corners_;
    const std::vector<PanelId> othersBefore = others_;
    const Vec2 groupPivotBefore = groupPivot_;
    const std::vector<Drawn> drawnBefore = std::move(drawn_);
    const std::vector<session::TableSeam> seamsBefore = std::move(seams_);
    const std::vector<PanelEdge> chosenEdgesBefore = chosenEdges_;
    const std::vector<session::TableEdge> edgesBefore = std::move(edges_);
    const std::vector<session::TableCorner> allCornersBefore = std::move(allCorners_);
    chosenSeams_ = chosenSeams;
    chosenEdges_ = chosenEdges;
    const bool toolChosen = tool != tool_ || mode != mode_;
    if (toolChosen) {
        tool_ = tool;
        mode_ = mode;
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
        Drawn d{result.panel, panel.name, placedOnTable(result.pattern, panel.angle, panel.at), {}, false, panel.at, panel.angle, {}, {}, {}, {}};
        for (const SymmetryAxis& axis : d.pattern.axes)
            d.axes.emplace_back(axis.start, axis.end);
        d.instance = doc.instanceOf(result.panel).has_value();
        d.pivot = session::middleOfPanels(doc, shapes, {result.panel}).value_or(panel.at);
        if (selected && *selected == result.panel && others.empty()) {
            for (const Vertex& v : d.pattern.vertices) d.cornerLocks.push_back(session::cornerLock(doc, shapes, result.panel, v.name));
            for (const Edge& e : d.pattern.edges)
                d.handleLocks.push_back(e.cubic ? std::pair{session::handleLock(doc, result.panel, e.name, false), session::handleLock(doc, result.panel, e.name, true)}
                                                : std::pair<std::string, std::string>{});
            d.lineLengths = session::lineLengthsOf(doc, shapes, result.panel);
        }
        d.lengths = session::lengthsOf(doc, shapes, result.panel);
        drawn_.push_back(std::move(d));
    }
    seams_ = session::tableSeams(doc, shapes);
    edges_ = mode == session::SelectionMode::Edge ? session::tableEdges(doc, shapes) : std::vector<session::TableEdge>{};
    allCorners_ = mode == session::SelectionMode::Corner ? session::tableCorners(doc, shapes) : std::vector<session::TableCorner>{};
    if (!fitted_ && !drawn_.empty()) fit();
    selectedSeam_.reset();
    if (mode == session::SelectionMode::Seam && chosenSeams.size() == 1 && doc.contains(chosenSeams.front()))
        selectedSeam_ = SelectedSeam{chosenSeams.front(), doc.get(chosenSeams.front())};
    // Sew several chosen with one seam selected opens that seam, to change it.
    if (toolChosen && tool_ == Tool::SewSeveral && chosenSeams.size() == 1 && doc.contains(chosenSeams.front())) {
        const Seam& open = doc.get(chosenSeams.front());
        sewing_ = Sewing{{open.a, open.b}, true, chosenSeams.front()};
        emit hinted(sewingHint());
        update();
    }
    if (chosenSeams_ != chosenBefore || mode_ != modeBefore || selected_ != selectedBefore || corners_ != cornersBefore || others_ != othersBefore ||
        !(groupPivot_ == groupPivotBefore) || drawn_ != drawnBefore || seams_ != seamsBefore || chosenEdges_ != chosenEdgesBefore || edges_ != edgesBefore ||
        allCorners_ != allCornersBefore)
        update();
    tellSewing();
}

bool TableView::event(QEvent* event) {
    const bool handled = QWidget::event(event);
    // The pointer, a key or leaving the table can change the seam a click would make.
    if (event->type() != QEvent::Paint) tellSewing();
    return handled;
}

std::vector<std::vector<Vec2>> TableView::litSeamEdges() const {
    std::vector<std::vector<Vec2>> lit;
    for (const session::TableSeam& seam : seams_)
        if (isLit(seam.seam))
            for (const session::TableSeam::Part& part : seam.parts) lit.push_back(part.along);
    return lit;
}

std::vector<const session::TableSeam*> TableView::pointedSeams() const {
    const std::optional<session::Gesture> box = boxTakes();
    const session::SelectSeams* boxed = box ? std::get_if<session::SelectSeams>(&*box) : nullptr;
    std::vector<const session::TableSeam*> pointed;
    for (const session::TableSeam& seam : seams_)
        if (hovered_ == seam.seam || lit_ == seam.seam || (boxed && std::ranges::contains(boxed->seams, seam.seam))) pointed.push_back(&seam);
    return pointed;
}

std::vector<std::vector<Vec2>> TableView::pointedSeamEdges() const {
    std::vector<std::vector<Vec2>> pointed;
    for (const session::TableSeam* seam : pointedSeams())
        for (const session::TableSeam::Part& part : seam->parts) pointed.push_back(part.along);
    return pointed;
}

std::vector<std::pair<Vec2, Vec2>> TableView::seamLinks() const {
    std::vector<std::pair<Vec2, Vec2>> links;
    for (const session::TableSeam& seam : seams_) links.insert(links.end(), seam.links.begin(), seam.links.end());
    return links;
}

bool TableView::isFilled(PanelId panel, const CornerRef& corner) const { return std::ranges::contains(corners_, session::PanelCorner{panel, corner}); }

bool TableView::isLit(SeamId seam) const { return std::ranges::contains(chosenSeams_, seam); }

void TableView::lightSeam(std::optional<SeamId> seam) {
    if (seam == lit_) return;
    lit_ = seam;
    update();
}


QString TableView::gridKey() const { return QString::fromStdString("grid " + formatValue(gridStep(), Unit::Length)); }

void TableView::setMesh(std::shared_ptr<const sim::ClothMesh> mesh) {
    if (mesh == mesh_) return;
    mesh_ = std::move(mesh);
    update();
}

void TableView::showClothSpot(std::optional<session::ClothSpot> spot) {
    if (spot == clothSpot_) return;
    clothSpot_ = spot;
    update();
}

void TableView::cancel() {
    nameCard_->keep();  // the name it has stays
    pleatsCard_->leave();  // and the pleats as they are
    drag_.reset();
    drawFrom_.reset();
    sewFrom_.reset();
    sewing_.reset();
    alongOutline_.reset();
    endHeld_.reset();
    lineFrom_.reset();
    offer_.reset();
    offered_.reset();
    gizmoOffered_.reset();
    hovered_.reset();
    pointedEdge_.reset();
    readout_.clear();
    update();
    tellSewing();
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

bool TableView::pickingCorners() const { return mode_ == session::SelectionMode::Corner && selecting(); }

bool TableView::pickingEdges() const { return mode_ == session::SelectionMode::Edge && selecting(); }

bool TableView::pickingSeams() const { return mode_ == session::SelectionMode::Seam && selecting(); }

std::optional<session::TableGizmo> TableView::gizmo() const {
    const Drawn* d = chosen();
    const std::optional<session::GizmoMode> mode = session::gizmoOf(tool_);
    if (!d || !mode || choosing_) return std::nullopt;
    return session::TableGizmo{.mode = *mode, .centre = grouped() ? groupPivot_ : d->pivot, .angle = d->angle, .cmPerPixel = 1.0 / scale_};
}

// The grid's spacing: the smallest of 1 mm, 1 cm, 10 cm, 1 m whose lines
// are still comfortably apart on screen.
void TableView::setLengthsShown(bool shown) {
    if (shown == lengthsShown_) return;
    lengthsShown_ = shown;
    update();
}

void TableView::setAllStitchesShown(bool shown) {
    if (shown == allStitchesShown_) return;
    allStitchesShown_ = shown;
    update();
}

std::vector<const session::TableSeam*> TableView::stitchedSeams() const {
    const std::vector<const session::TableSeam*> pointed = pointedSeams();
    std::vector<const session::TableSeam*> stitched;
    for (const session::TableSeam& seam : seams_)
        if (drawnAsSewn(seam.seam) && (allStitchesShown_ || isLit(seam.seam) || std::ranges::contains(pointed, &seam))) stitched.push_back(&seam);
    return stitched;
}

std::vector<std::pair<Vec2, Vec2>> TableView::stitchLines() const {
    std::vector<std::pair<Vec2, Vec2>> lines;
    if (!allStitchesShown_) return lines;
    for (const session::TableSeam* seam : stitchedSeams()) lines.insert(lines.end(), seam->stitches.begin(), seam->stitches.end());
    if (const std::optional<session::TableSeam> preview = sewPreview()) lines.insert(lines.end(), preview->stitches.begin(), preview->stitches.end());
    return lines;
}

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

void TableView::keyOverBox(const QKeyEvent& event, bool down) {
    const bool shift = event.key() == Qt::Key_Shift;
    if (!drag_ || drag_->grab.kind != Grab::Kind::Box || (!shift && event.key() != Qt::Key_Control)) return;
    drag_->adds = down || (event.modifiers() & (shift ? Qt::ControlModifier : Qt::ShiftModifier));  // or the other of the two is down
    update();
}

void TableView::keyReleaseEvent(QKeyEvent* event) {
    keyOverBox(*event, false);
    QWidget::keyReleaseEvent(event);
}

void TableView::keyPressEvent(QKeyEvent* event) {
    keyOverBox(*event, true);
    if (sewingKey(*event)) return;
    if (event->key() == Qt::Key_Escape && choosing_) {
        choose(std::nullopt);
        emit choosingDropped();
    } else if (event->key() == Qt::Key_Escape) {
        // What is held or half done is dropped; with nothing of that, the panel mode comes back.
        const bool back = !drag_ && !endHeld_ && picking();
        if (drag_) emit gestured(session::CancelDrag{});
        cancel();
        if (back) emit gestured(session::ChooseMode{session::SelectionMode::Panel});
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

void TableView::leaveEvent(QEvent*) {
    pointerInside_ = false;
    if (!hovered_ && !pointedEdge_) return;
    hovered_.reset();
    pointedEdge_.reset();
    update();
}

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
