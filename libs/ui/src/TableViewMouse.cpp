// The mouse on the table: what it takes hold of, selects and drags, and panning.

#include "twintailor/ui/TableView.h"

#include <QMouseEvent>
#include <algorithm>
#include <cmath>

#include "twintailor/core/Text.h"
#include "twintailor/session/TablePanels.h"
#include "TableViewShared.h"

namespace twintailor::ui {

namespace {

constexpr double axisChosenAfter = 6.0;  // how far, in pixels, a corner is dragged with Shift before x or y is chosen

QString signedCm(double v) { return (v >= 0 ? "+" : "") + QString::number(v, 'f', 1); }

} // namespace

std::optional<TableView::Grab> TableView::grabAt(QPointF screen, std::string& locked) const {
    locked.clear();
    const Drawn* d = chosen();
    if (!d) return std::nullopt;
    // The gizmo first: it stands over the panel's corners.
    if (const std::optional<session::TableGizmo> shown = gizmo())
        if (const std::optional<session::TableHandle> handle = session::handleAt(*shown, toTable(screen)))
            return Grab{Grab::Kind::Gizmo, d->panel, {}, {}, false, d->place, *handle};
    if (grouped()) return std::nullopt;  // no corners or handles to take hold of: the panels go together
    for (std::size_t i = 0; i < d->pattern.edges.size(); ++i) {
        const Edge& edge = d->pattern.edges[i];
        if (!edge.cubic) continue;
        for (const bool end : {false, true}) {
            const Vec2 at = end ? edge.cubic->control2 : edge.cubic->control1;
            if (distance(screen, toScreen(at)) >= reach) continue;
            const std::string& why = end ? d->handleLocks[i].second : d->handleLocks[i].first;
            if (!why.empty()) {
                locked = why;
                return std::nullopt;
            }
            return Grab{Grab::Kind::Handle, d->panel, {}, edge.name, end, at, session::TableHandle::Middle};
        }
    }
    for (std::size_t i = 0; i < d->pattern.vertices.size(); ++i) {
        const Vertex& vertex = d->pattern.vertices[i];
        if (distance(screen, toScreen(vertex.position)) >= reach) continue;
        if (!d->cornerLocks[i].empty()) {
            locked = d->cornerLocks[i];
            return std::nullopt;
        }
        return Grab{Grab::Kind::Corner, d->panel, vertex.name, {}, false, vertex.position, session::TableHandle::Middle};
    }
    for (const InnerPoint& point : d->pattern.points)
        if (distance(screen, toScreen(point.position)) < reach)
            return Grab{Grab::Kind::Corner, d->panel, point.name, {}, false, point.position, session::TableHandle::Middle};
    // The middle of a line that can be bent: one drawn by the Line tool.
    for (const InternalLine& line : d->pattern.lines) {
        if (!line.startCorner) continue;
        const Vec2 middle = pointOnLine(line, 0.5);
        if (distance(screen, toScreen(middle)) < reach)
            return Grab{Grab::Kind::Bend, d->panel, {}, {}, false, middle, session::TableHandle::Middle, line.name};
    }
    return std::nullopt;
}

std::optional<PanelEdge> TableView::edgeLabelAt(QPointF screen) const {
    const auto label = std::ranges::find_if(edgeLabels_, [&](const auto& painted) { return painted.first.contains(screen); });
    if (label == edgeLabels_.end()) return std::nullopt;
    return label->second;
}

std::optional<EdgeRef> TableView::edgeAt(QPointF screen) const {
    const Drawn* d = chosen();
    if (!d) return std::nullopt;
    std::optional<EdgeRef> nearest;
    double best = reach;
    for (const Edge& edge : d->pattern.edges)
        if (const double off = pixelsFrom(screen, edgePoints(d->pattern, edge)); off < best) best = off, nearest = edge.name;
    return nearest;
}

void TableView::mousePressEvent(QMouseEvent* event) {
    panFrom_ = event->position();
    pointer_ = event->position();
    if (event->button() != Qt::LeftButton) return;
    if (typing_) {
        if (const std::optional<SetLength::Keeping> keeps = anchorAt(event->position())) {
            emit keepingChosen(typing_->operation, *keeps);  // what is shown follows what the document took (showKeeping)
            card_->field()->setFocus();  // typing goes on
            update();
            return;
        }
        card_->cancel();  // a click elsewhere leaves it, and does what it was going to do
    }
    nameCard_->keep();  // a click elsewhere leaves the bar, keeping the name, and does what it was going to do
    pleatsCard_->leave();  // the same for pleats being set: they stay as they are
    if (choosing_) {
        // Only the candidates can be clicked while a layer's reference is chosen.
        if (const std::optional<Reference> picked = choiceAt(event->position())) emit referencePicked(*picked);
        return;
    }
    if (!selecting()) {
        pressWithTool(event->position(), event->modifiers() & Qt::ControlModifier);
        return;
    }
    const Vec2 at = toTable(event->position());
    // The selected seam's handles: a notch turns its stretch round at once; an end ring is held, to be dragged.
    if (pickingSeams() && selectedSeam_)
        if (const std::optional<SeamHandle> handle = seamHandleAt(event->position())) {
            const SeamId seam = selectedSeam_->id;
            offered_.reset();
            if (handle->kind != SeamHandle::Kind::Notch) endHeld_ = EndHeld{*handle, event->position()};
            else if (const std::optional<Seam> turned = seamTurnedAt(*handle))
                emit gestured(session::Sew{.a = turned->a, .b = turned->b, .replacing = seam});
            update();
            return;
        }
    if (picking()) {
        // A corner is clicked or dragged; anywhere else it is a click or a box. Which is told on release.
        Grab grab{Grab::Kind::Box, PanelId{}, {}, {}, false, at, session::TableHandle::Middle};
        if (pickingCorners())
            if (const std::optional<session::TableCorner> corner = session::cornerAt(allCorners_, at, reach / scale_, selected_))
                grab = Grab{Grab::Kind::Corner, corner->panel, corner->corner, {}, false, corner->at, session::TableHandle::Middle};
        drag_ = Drag{grab, at, event->position(), 0.0, false, std::nullopt};
        drag_->adds = event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier);
        offered_.reset();
        update();
        return;
    }
    const bool shift = event->modifiers() & Qt::ShiftModifier;
    const bool additive = shift || (event->modifiers() & Qt::ControlModifier);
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
        if (!grouped())
            for (const auto& [box, edge] : lengthLabels_)
                if (box.contains(event->position())) return;
        if (!grouped())
            for (const auto& [box, line] : lineLabels_)
                if (box.contains(event->position())) return;
        if (const Drawn* inside = under(at)) {
            grab = Grab{Grab::Kind::Panel, inside->panel, {}, {}, false, inside->place, session::TableHandle::Middle};
            // A panel that is selected stays so for now: a drag moves it with the others, and what a click
            // does is told on release. One that is not selected is added (Shift or Ctrl) or chosen alone at
            // once, so that a drag moves it.
            if (isSelected(inside->panel)) onClick = additive ? session::Pick::Toggle : session::Pick::Replace;
            else emit gestured(session::SelectPanel{inside->panel, additive ? session::Pick::Add : session::Pick::Replace});
        } else {
            // On empty table a drag draws a box. Whether it was only a click (which chooses nothing)
            // is told on release; with no panel chosen the box's panel is not used.
            grab = Grab{Grab::Kind::Box, chosen() ? chosen()->panel : PanelId{}, {}, {}, false, at, session::TableHandle::Middle};
        }
    }
    if (grab) drag_ = Drag{*grab, at, event->position(), 0.0, false, grab->kind == Grab::Kind::Gizmo ? gizmo() : std::nullopt};
    if (drag_) drag_->onClick = onClick, drag_->adds = additive;
    if (drag_ && drag_->grab.kind == Grab::Kind::Gizmo)
        if (const Drawn* d = drawnOf(drag_->grab.panel)) drag_->angleWas = d->angle;
    offered_.reset();
    update();
}

void TableView::dragTo(QPointF screen, bool snapping, bool oneAxis, bool released) {
    Drag& drag = *drag_;
    if (!drag.moved && !released && distance(screen, drag.pressedOnScreen) < 3.0) return;  // a click, so far
    if (released && !drag.moved) return;
    const session::DragPhase phase = released ? session::DragPhase::End : drag.moved ? session::DragPhase::Continue : session::DragPhase::Begin;
    drag.moved = true;
    const Vec2 at = toTable(screen);
    const Grab grab = drag.grab;  // the handler below may redraw the table
    // Shift: what is dragged goes along the axis the pointer first moved furthest along, and stays
    // where it is until it has. Letting go of Shift frees it again.
    const auto holdToAxis = [&](double& dx, double& dy) {
        if (!oneAxis) drag.along = session::Along::Both;
        else if (drag.along == session::Along::Both && distance(screen, drag.pressedOnScreen) >= axisChosenAfter)
            drag.along = session::axisOf(at - drag.pressedAt);
        if (oneAxis && drag.along == session::Along::Both) dx = dy = 0.0;
        if (drag.along == session::Along::X) dy = 0.0;
        if (drag.along == session::Along::Y) dx = 0.0;
    };
    switch (grab.kind) {
    case Grab::Kind::Box:  // only drawn; what it takes is chosen on release
        hovered_.reset();    // a box takes more than what was under the pointer
        pointedEdge_.reset();
        break;
    case Grab::Kind::Gizmo: {
        // The gizmo as it stood when it was taken hold of: what it stands on changes as it is dragged.
        if (!drag.gizmo) break;
        const session::TableGizmo& held = *drag.gizmo;
        if (held.mode == session::GizmoMode::Move) {
            // As a drag of the panel, along one axis only for an arrow.
            const Vec2 by = session::moveBy(grab.handle, drag.pressedAt, at);
            const Vec2 target = snapped(grab.thingWasAt + by, snapping);
            double dx = grab.handle == session::TableHandle::AlongY ? 0.0 : roundTo(target.x - grab.thingWasAt.x, snapping ? 1e-6 : 0.1);
            double dy = grab.handle == session::TableHandle::AlongX ? 0.0 : roundTo(target.y - grab.thingWasAt.y, snapping ? 1e-6 : 0.1);
            if (grab.handle == session::TableHandle::Middle) holdToAxis(dx, dy);  // the arrows are held to their axis already
            readout_ = signedCm(dx) + ", " + signedCm(dy) + " cm";
            emit gestured(session::MovePanel{grab.panel, grab.thingWasAt + Vec2{dx, dy}, phase});
        } else if (held.mode == session::GizmoMode::Rotate) {
            double angle = drag.angleWas + session::turnBy(held, drag.pressedAt, at);
            angle = std::remainder(roundTo(angle, snapping ? 15.0 : 0.1), 360.0);
            readout_ = QString::fromStdString(formatValue(angle, Unit::Angle));
            emit gestured(session::RotatePanel{grab.panel, angle, phase});
        } else {
            // Whole hundredths, or tenths when snapping.
            const double step = snapping ? 0.1 : 0.01;
            const session::Factors by = session::scaleBy(held, grab.handle, drag.pressedAt, at);
            const double x = std::max(roundTo(by.x, step), step), y = std::max(roundTo(by.y, step), step);
            readout_ = QString::fromStdString(formatValue(x, Unit::Fraction) + " × " + formatValue(y, Unit::Fraction));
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
        readout_ = signedCm(dx) + ", " + signedCm(dy) + " cm";
        if (grab.kind == Grab::Kind::Panel) emit gestured(session::MovePanel{grab.panel, grab.thingWasAt + Vec2{dx, dy}, phase});
        if (grab.kind == Grab::Kind::Corner) emit gestured(session::MoveCorner{grab.panel, grab.corner, {dx, dy}, phase, drag.along});
        if (grab.kind == Grab::Kind::Handle) emit gestured(session::MoveHandle{grab.panel, grab.edge, grab.endHandle, {dx, dy}, phase});
        if (grab.kind == Grab::Kind::Bend) emit gestured(session::MoveLineBend{grab.panel, grab.line, grab.thingWasAt + Vec2{dx, dy}, phase});
    }
    }
    update();
}

void TableView::mouseMoveEvent(QMouseEvent* event) {
    pointer_ = event->position();
    pointerInside_ = true;
    if (event->buttons() & (Qt::RightButton | Qt::MiddleButton)) {
        const QPointF moved = event->position() - panFrom_;
        centre_ = {centre_.x - moved.x() / scale_, centre_.y + moved.y() / scale_};
        panFrom_ = event->position();
        update();
    } else if (choosing_) {
        const std::optional<Reference> was = choiceOffered_;
        choiceOffered_ = choiceAt(event->position());
        setCursor(choiceOffered_ ? Qt::PointingHandCursor : Qt::ArrowCursor);
        if (was != choiceOffered_) update();
    } else if (alongOutline_ && (event->buttons() & Qt::LeftButton)) {
        dragAlongOutline(event->position());
    } else if (endHeld_ && (event->buttons() & Qt::LeftButton)) {
        // The held end goes to the place on its panel's outline nearest the pointer, once the pointer has moved.
        const SeamHandle& handle = endHeld_->handle;
        const std::vector<SeamStretch>* side = selectedSeam_ ? &(handle.sideB ? selectedSeam_->seam.b : selectedSeam_->seam.a) : nullptr;
        if (side && handle.stretch < side->size() && (endHeld_->to || distance(event->position(), endHeld_->pressedOnScreen) >= 3.0))
            if (const Drawn* d = drawnOf((*side)[handle.stretch].panel)) endHeld_->to = outlinePlaceAt(*d, event->position());
        update();
    } else if (!selecting()) {
        offer_ = drawFrom_ ? std::nullopt : offerAt(event->position());
        setCursor(offer_ && (offer_->edge || offer_->place || offer_->line) ? Qt::PointingHandCursor : Qt::CrossCursor);
        update();
    } else if (drag_ && (event->buttons() & Qt::LeftButton)) {
        drag_->adds = event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier);
        dragTo(event->position(), event->modifiers() & Qt::ControlModifier, event->modifiers() & Qt::ShiftModifier, false);
    } else if (pickingCorners()) {
        const std::optional<QPointF> was = offered_;
        const std::optional<session::TableCorner> corner = session::cornerAt(allCorners_, toTable(event->position()), reach / scale_, selected_);
        offered_ = corner ? std::optional<QPointF>(toScreen(corner->at)) : std::nullopt;
        if (corner) setCursor(Qt::PointingHandCursor);
        else unsetCursor();
        if (was != offered_) update();
    } else if (pickingEdges()) {
        const std::optional<PanelEdge> was = pointedEdge_;
        pointedEdge_ = session::edgeAt(edges_, toTable(event->position()), reach / scale_);
        if (pointedEdge_) setCursor(Qt::PointingHandCursor);
        else unsetCursor();
        if (was != pointedEdge_) update();
    } else if (pickingSeams()) {
        // A handle of the selected seam is ringed; else the seam a click would take is lit.
        const std::optional<SeamId> was = hovered_;
        const std::optional<QPointF> wasOffered = offered_;
        const std::optional<SeamHandle> handle = seamHandleAt(event->position());
        offered_ = handle ? std::optional<QPointF>(handle->at) : std::nullopt;
        hovered_ = handle ? std::nullopt : session::seamAt(seams_, toTable(event->position()), reach / scale_);
        if (handle || hovered_) setCursor(Qt::PointingHandCursor);
        else unsetCursor();
        if (was != hovered_ || wasOffered != offered_) update();
    } else {
        // Ring what the pointer would take hold of, or light the gizmo's handle.
        std::string locked;
        const std::optional<Grab> grab = grabAt(event->position(), locked);
        const std::optional<QPointF> was = offered_;
        const std::optional<session::TableHandle> wasHandle = gizmoOffered_;
        const bool onGizmo = grab && grab->kind == Grab::Kind::Gizmo;
        offered_ = grab && !onGizmo ? std::optional<QPointF>(toScreen(grab->thingWasAt)) : std::nullopt;
        gizmoOffered_ = onGizmo ? std::optional(grab->handle) : std::nullopt;
        if (grab) setCursor(Qt::PointingHandCursor);
        else unsetCursor();
        if (was != offered_ || wasHandle != gizmoOffered_) update();
    }
    emit pointerAt(toTable(event->position()));
}

void TableView::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && endHeld_) {
        // An end dot let go where it was dragged: the seam changed in one step. Let go where it was taken, nothing changes.
        const std::optional<Seam> moved = seamAsHeld();
        endHeld_.reset();
        if (moved && selectedSeam_ && !(*moved == selectedSeam_->seam)) emit gestured(session::Sew{.a = moved->a, .b = moved->b, .replacing = selectedSeam_->id});
        update();
        return;
    }
    if (event->button() == Qt::LeftButton && alongOutline_) {
        const std::optional<SeamStretch> dragged = candidate();
        const AlongOutline held = *alongOutline_;
        alongOutline_.reset();
        take(dragged ? *dragged : sewnFrom({held.panel, held.from.edge}, held.along));
        update();
        return;
    }
    if (event->button() == Qt::LeftButton && drawFrom_) {
        // Half centimetres, or the grid's lines when snapping.
        const bool snapping = event->modifiers() & Qt::ControlModifier;
        const double step = snapping ? gridStep() : 0.5;
        const Vec2 from = *drawFrom_, to = snapped(toTable(event->position()), snapping);
        drawFrom_.reset();
        update();
        if (tool_ == Tool::Rectangle) {
            const double width = roundTo(std::abs(to.x - from.x), step), height = roundTo(std::abs(to.y - from.y), step);
            if (width >= 1.0 && height >= 1.0)
                emit gestured(session::DrawRect{{roundTo(std::min(from.x, to.x), step), roundTo(std::min(from.y, to.y), step)}, width, height});
        } else if (tool_ == Tool::Circle) {
            const double radius = roundTo(std::hypot(to.x - from.x, to.y - from.y), step);
            if (radius >= 1.0) emit gestured(session::DrawCircle{from, radius});
        }
        return;
    }
    if (event->button() != Qt::LeftButton || !drag_) return;
    pointer_ = event->position();
    const bool shift = event->modifiers() & Qt::ShiftModifier;
    const bool adding = shift || (event->modifiers() & Qt::ControlModifier);
    drag_->adds = adding;
    const std::optional<session::Gesture> boxed = boxTakes();  // what was lit
    const Drag drag = *drag_;
    if (drag.grab.kind == Grab::Kind::Box) {
        drag_.reset();
        if (!drag.moved) clickOn(drag.pressedAt, adding);
        else if (boxed) emit gestured(*boxed);
    } else if (drag.moved) {
        // Shift let go a moment before the button must not make the corner jump at the last event.
        dragTo(event->position(), event->modifiers() & Qt::ControlModifier, shift || drag.along != session::Along::Both, true);
    } else if (drag.grab.kind == Grab::Kind::Corner) {
        drag_.reset();
        // A click on a corner selects it. In the corner mode Ctrl adds too, as it does to edges and seams.
        const bool toggles = shift || (pickingCorners() && (event->modifiers() & Qt::ControlModifier));
        emit gestured(session::SelectCorners{{{drag.grab.panel, drag.grab.corner}}, toggles ? session::Pick::Toggle : session::Pick::Replace});
    } else if (drag.grab.kind == Grab::Kind::Panel && drag.onClick) {
        drag_.reset();
        emit gestured(session::SelectPanel{drag.grab.panel, *drag.onClick});  // a click on a selected panel
    }
    drag_.reset();
    readout_.clear();
    update();
}

std::optional<session::Gesture> TableView::boxTakes() const {
    if (!drag_ || !drag_->moved || drag_->grab.kind != Grab::Kind::Box) return std::nullopt;
    const Vec2 from = drag_->pressedAt, to = toTable(pointer_);
    const session::Pick how = drag_->adds ? session::Pick::Add : session::Pick::Replace;
    if (pickingEdges()) return session::SelectEdges{session::edgesIn(edges_, from, to), how};
    if (pickingSeams()) return session::SelectSeams{session::seamsIn(seams_, from, to), how};
    if (pickingCorners()) {
        const std::vector<session::TableCorner> taken = session::cornersIn(allCorners_, from, to);
        std::vector<session::PanelCorner> corners(taken.size());
        std::ranges::transform(taken, corners.begin(), [](const session::TableCorner& c) { return session::PanelCorner{c.panel, c.corner}; });
        return session::SelectCorners{std::move(corners), how};
    }
    std::vector<PanelId> touched;
    for (const Drawn& d : drawn_)
        if (session::boxTouches(d.pattern, from, to)) touched.push_back(d.panel);
    // One panel selected, and the box touches only it: the box is for its corners. Anything else: panels.
    const Drawn* only = chosen();
    if (!only || grouped() || touched != std::vector<PanelId>{only->panel}) return session::SelectPanels{std::move(touched), how};
    const auto [left, right] = std::minmax({from.x, to.x});
    const auto [low, high] = std::minmax({from.y, to.y});
    std::vector<session::PanelCorner> inside;
    for (const Vertex& v : only->pattern.vertices)
        if (v.position.x >= left && v.position.x <= right && v.position.y >= low && v.position.y <= high) inside.push_back({only->panel, v.name});
    return session::SelectCorners{std::move(inside), how};
}

void TableView::clickOn(Vec2 at, bool adding) {
    // A length stands on empty table beside its edge: a click on it, where no edge is, is not a click away from everything.
    // A drag that starts on one still draws its box.
    const QPointF screen = toScreen(at);
    if (edgeTotal_ && edgeTotal_->contains(screen)) return;
    if (edgeLabelAt(screen) && !(pickingEdges() && session::edgeAt(edges_, at, reach / scale_))) return;
    const session::Pick one = adding ? session::Pick::Toggle : session::Pick::Replace;
    if (pickingEdges()) {
        if (const std::optional<PanelEdge> edge = session::edgeAt(edges_, at, reach / scale_)) emit gestured(session::SelectEdges{{*edge}, one});
        else if (!adding) emit gestured(session::SelectEdges{{}, session::Pick::Replace});  // a click away from every edge
    } else if (pickingSeams()) {
        if (const std::optional<SeamId> seam = session::seamAt(seams_, at, reach / scale_)) emit gestured(session::SelectSeams{{*seam}, one});
        else if (!adding) emit gestured(session::SelectSeams{{}, session::Pick::Replace});  // a click away from every seam
    } else if (!adding) {
        emit gestured(session::SelectPanel{std::nullopt});  // a click on the empty table, or away from every corner
    }
}

void TableView::mouseDoubleClickEvent(QMouseEvent* event) {
    // Two quick clicks with a drawing tool, or while a layer's reference is chosen, are two clicks, not a double-click.
    if (!selecting() || choosing_) {
        mousePressEvent(event);
        return;
    }
    if (event->button() != Qt::LeftButton) return;
    const QPointF at = event->position();
    // A double-click on the selected panel's edge or its length types the length; a corner or handle under it is
    // taken first.
    if (!picking() && !grouped()) {
        std::string locked;
        if (grabAt(at, locked) || !locked.empty()) return;
        for (const auto& [box, edge] : lengthLabels_)
            if (box.contains(at)) {
                emit gestured(session::EditLength{*selected_, edge});
                return;
            }
        for (const auto& [box, line] : lineLabels_)
            if (box.contains(at)) {
                emit gestured(session::EditLineLength{*selected_, line});
                return;
            }
    }
    // A double-click on any panel's length, in every mode, types it: that panel is chosen.
    if (const std::optional<PanelEdge> labelled = edgeLabelAt(at)) {
        emit gestured(session::EditLength{labelled->panel, labelled->edge});
        return;
    }
    // In the edge mode a double-click on an edge types its length; with Shift or Ctrl it is two clicks, that pick edges.
    if (pickingEdges() && !(event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier)))
        if (const std::optional<PanelEdge> edge = session::edgeAt(edges_, toTable(at), reach / scale_)) {
            emit gestured(session::EditLength{edge->panel, edge->edge});
            return;
        }
    // On corners or seams, two quick clicks are two clicks.
    if (picking()) {
        mousePressEvent(event);
        return;
    }
    if (grouped()) return;
    if (const std::optional<EdgeRef> edge = edgeAt(at)) emit gestured(session::EditLength{*selected_, *edge});
}

} // namespace twintailor::ui
