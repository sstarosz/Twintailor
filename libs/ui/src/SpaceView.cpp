#include "twintailor/ui/SpaceView.h"

#include <QElapsedTimer>
#include <QGuiApplication>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPlatformSurfaceEvent>
#include <QVBoxLayout>
#include <QWindow>
#include <cmath>

#if QT_CONFIG(vulkan)
#include <QVulkanInstance>
#endif

#include "twintailor/render/Labels.h"
#include "twintailor/render/Renderer.h"
#include "twintailor/render/SceneOf.h"
#include "twintailor/session/Session.h"
#include "twintailor/ui/Theme.h"

namespace twintailor::ui {

namespace {

// The view's background: between the two greys of the approved layout.
constexpr render::Colour background{0.2F, 0.21F, 0.235F};

// How far, in screen pixels, the mouse may move while pressed and still click.
constexpr double clickSlack = 4.0;

// What dragging a handle does, for the help line.
QString hintFor(render::GizmoHandle handle,
                session::GizmoMode mode) {
    using H = render::GizmoHandle;
    const auto axis = [](H h) { return h == H::AlongX || h == H::AboutX ? "x" : h == H::AlongY || h == H::AboutY ? "y" : "z"; };
    switch (handle) {
    case H::Middle:
        return mode == session::GizmoMode::Scale ? "Drag right to make the panel bigger, left to make it smaller. Ctrl: steps of 10 %."
                                                 : "Drag to move the panel across the view. Ctrl: whole centimetres.";
    case H::AlongX:
    case H::AlongY:
    case H::AlongZ:
        if (mode == session::GizmoMode::Scale && handle == H::AlongZ) {
            return "A panel is flat: it has no thickness to scale along z.";
        }
        if (mode == session::GizmoMode::Scale) {
            return QString("Drag to stretch the panel along its own %1. Ctrl: steps of 10 %.").arg(axis(handle));
        }
        return QString("Drag to move the panel along %1 only. Ctrl: whole centimetres.").arg(axis(handle));
    case H::PlaneYZ: return "Drag to move the panel in the y-z plane. Ctrl: whole centimetres.";
    case H::PlaneXZ: return "Drag to move the panel in the x-z plane. Ctrl: whole centimetres.";
    case H::PlaneXY:
        if (mode == session::GizmoMode::Scale) {
            return "Drag to scale the panel along its own x and y together. Ctrl: steps of 10 %.";
        }
        return "Drag to move the panel in the x-y plane. Ctrl: whole centimetres.";
    case H::AboutX:
    case H::AboutY:
    case H::AboutZ: return QString("Drag to turn the panel about %1. Ctrl: steps of 15°.").arg(axis(handle));
    case H::AboutView: return "Drag to turn the panel about the line of sight. Ctrl: steps of 15°.";
    case H::Free: return "Drag to turn the panel freely, as a ball. Ctrl: steps of 15°.";
    }
    return {};
}

// What a drag on draped cloth does, for the help line.
QString hintFor(session::ClothDrag drag) {
    switch (drag) {
    case session::ClothDrag::Pull: return "Drag to pull the cloth. Under the hand it passes through other cloth.";
    case session::ClothDrag::Carry: return "The cloth is paused: drag to move the panel, drape and all. Ctrl: whole centimetres.";
    case session::ClothDrag::Nothing:
        return "The cloth is paused: press Space to play it and pull it, or choose Move (W) to move the selected panel.";
    }
    return {};
}

}  // namespace

// ---- Drawing straight into a window ----------------------------------------

// A native window Vulkan draws into, held in the widgets by a container.
// It only forwards what the hands do, and draws when asked.
class SpaceWindow : public QWindow {
public:
    explicit SpaceWindow(SpaceView& view) : m_view(view) { setSurfaceType(QSurface::VulkanSurface); }
    ~SpaceWindow() override { m_swapchain.reset(); }

    void draw() { requestUpdate(); }

protected:
    bool event(QEvent* event) override {
        switch (event->type()) {
        case QEvent::UpdateRequest: present(); return true;
        case QEvent::PlatformSurface:
            // The surface is about to go: so must the swapchain on it.
            if (static_cast<QPlatformSurfaceEvent*>(event)->surfaceEventType() == QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed) {
                m_swapchain.reset();
            }
            break;
        default: break;
        }
        return QWindow::event(event);
    }
    void exposeEvent(QExposeEvent*) override {
        if (isExposed()) {
            present();
        }
    }
    void mousePressEvent(QMouseEvent* event) override { m_view.press(event->position(), event->button(), event->modifiers()); }
    void mouseMoveEvent(QMouseEvent* event) override { m_view.moveTo(event->position(), event->buttons(), event->modifiers()); }
    void mouseReleaseEvent(QMouseEvent* event) override { m_view.release(event->button()); }
    void wheelEvent(QWheelEvent* event) override { m_view.wheel(event->angleDelta().y() / 120.0); }
    void keyPressEvent(QKeyEvent* event) override { m_view.key(event->keyCombination()); }

private:
    void present() {
#if QT_CONFIG(vulkan)
        if (!isExposed() || !m_view.renderer()) {
            return;
        }
        if (!m_swapchain) {
            VkSurfaceKHR surface = QVulkanInstance::surfaceForWindow(this);
            if (!surface) {
                m_view.couldNotDraw("The window gave Vulkan no surface to draw in.");
                return;
            }
            auto made = m_view.renderer()->swapchainFor(surface);
            if (!made) {
                m_view.couldNotDraw(QString::fromStdString(made.error()));
                return;
            }
            m_swapchain = std::move(*made);
        }
        QElapsedTimer took;
        took.start();
        const render::View view = m_view.view(m_view.pictureSize());
        if (const auto shown = m_swapchain->present(m_view.scene(), view, m_view.overlay(view)); !shown) {
            m_view.couldNotDraw(QString::fromStdString(shown.error()));
        } else {
            emit m_view.drawn(static_cast<double>(took.nsecsElapsed()) / 1e6);
        }
#endif
    }

    SpaceView& m_view;
    std::unique_ptr<render::Swapchain> m_swapchain;
};

// ---- Drawing off screen and painting the picture ---------------------------

class SpacePicture : public QWidget {
public:
    explicit SpacePicture(SpaceView& view,
                          QWidget* parent)
        : QWidget(parent), m_view(view) {
        setMouseTracking(true);  // the gizmo's handles light up under the mouse
        setFocusPolicy(Qt::ClickFocus);
        setObjectName("spacePicture");  // for tests, which send it real mouse events
    }
    void draw() {
        if (!m_view.renderer() || width() <= 0 || height() <= 0) {
            return;
        }
        QElapsedTimer took;
        took.start();
        const render::View view = m_view.view(m_view.pictureSize());
        auto drawn = m_view.renderer()->draw(m_view.scene(), view, m_view.overlay(view));
        if (!drawn) {
            m_view.couldNotDraw(QString::fromStdString(drawn.error()));
            return;
        }
        m_picture = std::move(*drawn);
        m_image =
            QImage(m_picture->pixels.data(), m_picture->width, m_picture->height, qsizetype{m_picture->width} * 4, QImage::Format_RGBA8888);
        m_image.setDevicePixelRatio(devicePixelRatioF());
        update();
        emit m_view.drawn(static_cast<double>(took.nsecsElapsed()) / 1e6);
    }
    const render::Picture* picture() const { return m_picture ? &*m_picture : nullptr; }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        if (m_image.isNull()) {
            painter.fillRect(rect(), QColor::fromRgbF(background.red, background.green, background.blue));
        } else {
            painter.drawImage(QPointF(0, 0), m_image);
        }
    }
    void resizeEvent(QResizeEvent*) override { draw(); }
    void mousePressEvent(QMouseEvent* event) override { m_view.press(event->position(), event->button(), event->modifiers()); }
    void mouseMoveEvent(QMouseEvent* event) override { m_view.moveTo(event->position(), event->buttons(), event->modifiers()); }
    void mouseReleaseEvent(QMouseEvent* event) override { m_view.release(event->button()); }
    void wheelEvent(QWheelEvent* event) override { m_view.wheel(event->angleDelta().y() / 120.0); }
    void keyPressEvent(QKeyEvent* event) override { m_view.key(event->keyCombination()); }

private:
    SpaceView& m_view;
    std::optional<render::Picture> m_picture;
    QImage m_image;  // shares the picture's pixels
};

// ---- The view ------------------------------------------------------------------

SpaceView::SpaceView(QWidget* parent) : QWidget(parent) {
    setObjectName("space");
    setMinimumSize(200, 200);
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    m_time = new QLabel(this);
    m_time->setObjectName("spaceTime");
    m_time->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_time->setContentsMargins(8, 2, 8, 2);
    m_time->setStyleSheet(theme::textColour(theme::quiet));
    column->addWidget(m_time);

    // A window of its own where the system has one for Vulkan; the off-screen
    // platform has none, so there the picture is read back and painted.
    const bool windows = QGuiApplication::platformName() != "offscreen";
    auto made = render::Renderer::create({.forWindows = windows});
    if (!made) {
        m_problem = QString::fromStdString(made.error());
    } else {
        m_renderer = std::move(*made);
#if QT_CONFIG(vulkan)
        if (windows) {
            m_vulkan = std::make_unique<QVulkanInstance>();
            m_vulkan->setVkInstance(reinterpret_cast<VkInstance>(m_renderer->instance()));
            if (m_vulkan->create()) {
                m_window = new SpaceWindow(*this);
                m_window->setVulkanInstance(m_vulkan.get());
                m_windowHolder = QWidget::createWindowContainer(m_window, this);
                m_windowHolder->setFocusPolicy(Qt::ClickFocus);
                column->addWidget(m_windowHolder, 1);
                m_drawing = Drawing::Window;
            } else {
                m_vulkan.reset();
            }
        }
#endif
        if (m_drawing == Drawing::Nothing) {
            m_picture = new SpacePicture(*this, this);
            column->addWidget(m_picture, 1);
            m_drawing = Drawing::Picture;
        }
    }
    if (m_drawing == Drawing::Nothing) {
        m_why = new QLabel("The 3D view needs Vulkan. " + m_problem, this);
        m_why->setWordWrap(true);
        m_why->setAlignment(Qt::AlignCenter);
        m_why->setStyleSheet(QString("color: %1; padding: 24px").arg(theme::quiet.name()));
        column->addWidget(m_why, 1);
    }
    // A picture drawn: what stood in the way is over, and failing again is news.
    connect(this, &SpaceView::drawn, this, [this] { m_problem.clear(); });
}

void SpaceView::couldNotDraw(const QString& why) {
    if (why == m_problem) {
        return;  // said already: it is tried again with every picture
    }
    m_problem = why;
    emit told(why + (why.endsWith('.') ? "" : ".") + " Save your work and start Twintailor again.");
}

SpaceView::~SpaceView() {
    // The window and its swapchain go first, then Qt's view of the instance, then the renderer.
    delete m_windowHolder;
    m_windowHolder = nullptr;
    m_window = nullptr;
    m_vulkan.reset();
}

const render::Picture* SpaceView::picture() const { return m_picture != nullptr ? m_picture->picture() : nullptr; }

void SpaceView::show(const session::Session& session,
                     session::Tool tool,
                     render::SceneOptions options) {
    if (const std::optional<session::GizmoMode> mode = session::gizmoOf(tool); mode != m_mode) {
        m_mode = mode;
        m_hovered.reset();
        redraw();
    }
    // The scene is kept even where nothing can be drawn: a click is picked in it.
    m_tool = tool;
    m_draped = session.clothDraped();
    m_playing = session.simulating();
    options.pixel = pixelScale();
    const Shown now{session.sceneVersion(), options};
    if (m_shown == now) {
        return;
    }
    m_shown = now;
    m_selected = options.selected;
    // A hidden panel has nothing to take hold of.
    m_gizmo = m_selected && session.panelShown(*m_selected) ? render::gizmoOf(session, *m_selected) : std::nullopt;
    render::Scene made = render::sceneOf(session, options, &m_body);
    made.background = background;
    m_scene = std::make_shared<const render::Scene>(std::move(made));
    m_extent = render::extentOf(session, &m_body);
    if (!m_framed && m_extent) {
        m_camera.frame(*m_extent, pictureSize());
        m_framed = true;
    }
    redraw();
}

void SpaceView::frame() {
    if (m_extent) {
        m_camera.frame(*m_extent, pictureSize());
    }
    redraw();
}

void SpaceView::showTime(std::optional<double> seconds,
                         bool sewing) {
    const QString now = seconds ? QString("%1 s%2").arg(*seconds, 0, 'f', 1).arg(sewing ? "  ·  sewing" : "") : QString();
    if (now != m_time->text()) {
        m_time->setText(now);
    }
}

std::vector<render::Surface> SpaceView::overlay(const render::View& view) const {
    std::vector<render::Surface> front;
    if (const std::optional<render::Gizmo> shown = gizmo()) {
        render::addGizmo(front, *shown, view, m_carrying && m_carrying->byGizmo ? std::optional(m_carrying->handle) : m_hovered);
    }
    render::addLabels(front, m_scene->labels, view, pixelScale());
    render::addMarkers(front, m_scene->markers, view, pixelScale());
    render::addCornerAxes(front, view, pixelScale());
    return front;
}

double SpaceView::pixelScale() const {
    if (m_window) {
        return m_window->devicePixelRatio();
    }
    if (m_picture) {
        return m_picture->devicePixelRatioF();
    }
    return devicePixelRatioF();
}

QSize SpaceView::surfaceSize() const {
    if (m_window) {
        return m_window->size();
    }
    if (m_picture) {
        return m_picture->size();
    }
    return size();
}

render::PicturePoint SpaceView::inPicture(QPointF at) const { return {at.x() * pixelScale(), at.y() * pixelScale()}; }

render::ViewSize SpaceView::pictureSize() const {
    const QSize surface = surfaceSize();
    return {std::max(1, static_cast<int>(std::lround(surface.width() * pixelScale()))),
            std::max(1, static_cast<int>(std::lround(surface.height() * pixelScale())))};
}

std::optional<render::Gizmo> SpaceView::gizmo() const {
    if (!m_gizmo || !m_mode) {
        return std::nullopt;
    }
    render::Gizmo shown = *m_gizmo;
    shown.mode = *m_mode;
    shown.pixel = pixelScale();
    // A handle that is held goes only where the hand has taken it, however the
    // cloth under it moves meanwhile.
    if (m_carrying && m_carrying->byGizmo) {
        shown.centre = shown.mode == session::GizmoMode::Move ? m_carrying->gizmo.centre + m_carrying->by : m_carrying->gizmo.centre;
    }
    return shown;
}

void SpaceView::redraw() {
    if (m_window) {
        m_window->draw();
    }
    if (m_picture) {
        m_picture->draw();
    }
}

// Maya's hands: Alt with the left button orbits, with the middle pans, with
// the right dollies. The left button alone picks a panel, or takes hold of
// the selected panel's gizmo.
void SpaceView::press(QPointF at,
                      Qt::MouseButton button,
                      Qt::KeyboardModifiers keys) {
    if (m_hand != Hand::None) {
        if (button != m_held) {
            return;  // another button changes nothing while one holds
        }
        release(button);  // its release never came
    }
    m_held = button;
    m_hand = Hand::None;
    m_carrying.reset();
    m_pulling.reset();
    if (keys.testFlag(Qt::AltModifier)) {
        m_hand = button == Qt::LeftButton     ? Hand::Orbit
                 : button == Qt::MiddleButton ? Hand::Pan
                 : button == Qt::RightButton  ? Hand::Dolly
                                              : Hand::None;
    } else if (button == Qt::MiddleButton) {
        m_hand = Hand::Pan;  // the middle button pans without Alt too
    } else if (button == Qt::LeftButton) {
        // The gizmo first, then the cloth under the mouse: pulled or carried
        // (session::clothDrag); anything else is a click.
        m_hand = Hand::Pick;
        m_lie = m_tool == session::Tool::MeasureAlong ? TapeLie::Along : keys & Qt::ShiftModifier ? TapeLie::Across : TapeLie::Level;
        m_more = keys.testFlag(Qt::ControlModifier);
        m_joins = keys.testAnyFlags(Qt::ShiftModifier | Qt::ControlModifier);
        const std::optional<render::Gizmo> shown = gizmo();
        const std::optional<render::GizmoHandle> handle = shown ? render::handleAt(*shown, view(), inPicture(at)) : std::nullopt;
        if (handle && m_selected) {
            m_carrying =
                Carrying{.panel = *m_selected, .gizmo = *shown, .handle = *handle, .byGizmo = true, .by = {}, .turn = {}, .scale = {}};
        } else if (const std::optional<render::ClothHit> hit = render::clothAt(*m_scene, view(), inPicture(at))) {
            if (!session::measuring(m_tool)) {
                emit clothPressed(*hit);
            }
            const session::ClothDrag drag = session::clothDrag(m_tool, m_draped, m_playing, hit->panel == m_selected);
            if (drag == session::ClothDrag::Pull) {
                m_pulling = Pulling{*hit, hit->at};
            } else if (drag == session::ClothDrag::Carry) {
                m_carrying = Carrying{.panel = hit->panel,
                                      .gizmo = {.mode = session::GizmoMode::Move, .centre = hit->at, .pixel = pixelScale()},
                                      .handle = render::GizmoHandle::Middle,
                                      .byGizmo = false,
                                      .by = {},
                                      .turn = {},
                                      .scale = {}};
            }
            if (m_draped && !session::measuring(m_tool)) {
                emit hinted(hintFor(drag));
            }
        }
    }
    m_handAt = at;
    m_pressedAt = at;
    m_movedFromPress = false;
}

void SpaceView::moveTo(QPointF at,
                       Qt::MouseButtons held,
                       Qt::KeyboardModifiers keys) {
    if (m_hand != Hand::None && !(held & m_held)) {
        release(m_held);  // its release never came
    }
    if (m_hand == Hand::None) {
        // Only hovering: light the gizmo's handle under the mouse.
        std::optional<render::GizmoHandle> under;
        if (const std::optional<render::Gizmo> shown = gizmo()) {
            under = render::handleAt(*shown, view(), inPicture(at));
        }
        if (under != m_hovered) {
            m_hovered = under;
            if (under && m_mode) {
                emit hinted(hintFor(*under, *m_mode));
            }
            redraw();
        }
        return;
    }
    const QPointF moved = at - m_handAt;
    m_handAt = at;
    if (!m_movedFromPress && std::hypot(at.x() - m_pressedAt.x(), at.y() - m_pressedAt.y()) > clickSlack) {
        m_movedFromPress = true;
    }
    switch (m_hand) {
    case Hand::Orbit: m_camera.orbit(moved.x(), moved.y()); break;
    case Hand::Pan: m_camera.pan(moved.x(), moved.y(), std::max(1, height() - m_time->height())); break;
    case Hand::Dolly: m_camera.dolly(std::pow(1.005, -(moved.x() + moved.y()))); break;  // right or down comes nearer
    case Hand::Pick:
        if (m_pulling && m_movedFromPress) {
            if (const std::optional<Vec3> by = render::acrossTheView(view(), m_pulling->held.at, inPicture(m_pressedAt), inPicture(at))) {
                m_pulling->to = m_pulling->held.at + *by;
                const session::DragPhase phase = m_pulling->started ? session::DragPhase::Continue : session::DragPhase::Begin;
                m_pulling->started = true;
                emit clothPulled(m_pulling->held.panel, m_pulling->held.point, m_pulling->to, phase);
            }
        }
        if (m_carrying && m_movedFromPress) {
            const bool snapping = keys.testFlag(Qt::ControlModifier);
            const render::PicturePoint from = inPicture(m_pressedAt);
            const render::PicturePoint to = inPicture(at);
            const session::DragPhase phase = m_carrying->started ? session::DragPhase::Continue : session::DragPhase::Begin;
            bool taken = false;  // the hand is somewhere the handle can follow
            switch (m_carrying->gizmo.mode) {
            case session::GizmoMode::Move:
                // Whole centimetres with Ctrl, else millimetres.
                if (const std::optional<Vec3> by =
                        render::moveBy(m_carrying->gizmo, m_carrying->handle, view(), from, to, snapping ? 1.0 : 0.1)) {
                    m_carrying->by = *by, taken = true;
                }
                break;
            case session::GizmoMode::Rotate:
                if (const std::optional<render::Turn> turn =
                        render::turnBy(m_carrying->gizmo, m_carrying->handle, view(), from, to, snapping ? 15.0 : 0.1)) {
                    m_carrying->turn = *turn, taken = true;
                }
                break;
            case session::GizmoMode::Scale:
                if (const std::optional<session::Factors> scale =
                        render::scaleBy(m_carrying->gizmo, m_carrying->handle, view(), from, to, snapping ? 0.1 : 0.01)) {
                    m_carrying->scale = *scale, taken = true;
                }
                break;
            }
            if (taken) {
                m_carrying->started = true;
                emit gestured(reportOf(*m_carrying, phase));
            }
        }
        return;  // the picture follows the document
    case Hand::None: break;
    }
    redraw();
}

void SpaceView::release(Qt::MouseButton button) {
    if (m_hand == Hand::None || button != m_held) {
        return;
    }
    if (m_hand == Hand::Pick) {
        if (m_carrying && m_carrying->started) {
            emit gestured(reportOf(*m_carrying, session::DragPhase::End));
        } else if (m_pulling && m_pulling->started) {
            emit clothPulled(m_pulling->held.panel, m_pulling->held.point, m_pulling->to, session::DragPhase::End);
        } else if (session::measuring(m_tool)) {
            if (!m_movedFromPress) {
                emit gestured(session::MeasureAt{render::bodyAt(*m_scene, view(), inPicture(m_pressedAt)), m_lie, m_more});
            }
        } else if (!(m_carrying && m_carrying->byGizmo) && !m_movedFromPress) {
            emit panelClicked(render::panelAt(*m_scene, view(), inPicture(m_pressedAt)),
                              m_joins ? session::Pick::Toggle : session::Pick::Replace);
        }
    }
    letGo();
}

session::Gesture SpaceView::reportOf(const Carrying& held,
                                     session::DragPhase phase) {
    switch (held.gizmo.mode) {
    case session::GizmoMode::Move: return session::MoveInSpace{held.panel, held.by, phase};
    case session::GizmoMode::Rotate: return session::TurnInSpace{held.panel, held.turn.axis, held.turn.degrees, phase, held.gizmo.centre};
    case session::GizmoMode::Scale: break;
    }
    return session::ScalePanel{held.panel, held.scale.x, held.scale.y, phase};
}

void SpaceView::letGo() {
    m_hand = Hand::None;
    m_carrying.reset();
    m_pulling.reset();
    redraw();
}

void SpaceView::cancel() {
    if (m_hand != Hand::Pick) {
        return;  // the camera's drags change nothing that could be taken back
    }
    letGo();
}

void SpaceView::wheel(double steps) {
    m_camera.dolly(std::pow(0.88, steps));
    redraw();
}

void SpaceView::key(QKeyCombination pressed) {
    if (pressed == QKeyCombination(Qt::Key_F)) {
        if (m_scene->chosen) {
            m_camera.frame(*m_scene->chosen, pictureSize());
            redraw();
        } else {
            frame();
        }
    } else if (pressed == QKeyCombination(Qt::Key_Escape) && ((m_carrying && m_carrying->started) || (m_pulling && m_pulling->started))) {
        emit gestured(session::CancelDrag{});
    } else {
        emit keyed(pressed);
    }
}

}  // namespace twintailor::ui
