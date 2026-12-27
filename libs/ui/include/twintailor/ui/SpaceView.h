#pragma once
// Where the system lets Vulkan draw into a window, the picture goes straight
// to the screen. Where it does not (the off-screen platform the tests use),
// the same picture is drawn off screen and painted.

#include <QWidget>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "twintailor/render/Camera.h"
#include "twintailor/render/Gizmo.h"
#include "twintailor/render/Picking.h"
#include "twintailor/render/Scene.h"
#include "twintailor/render/SceneOf.h"
#include "twintailor/session/Drafting.h"
#include "twintailor/session/TableGizmo.h"

class QLabel;
class QVulkanInstance;

namespace twintailor::render {
struct Picture;
class Renderer;
}  // namespace twintailor::render

namespace twintailor::session {
class Session;
}  // namespace twintailor::session

namespace twintailor::ui {

class SpaceWindow;
class SpacePicture;

class SpaceView : public QWidget {
    Q_OBJECT
public:
    explicit SpaceView(QWidget* parent = nullptr);
    ~SpaceView() override;

    // What to show, and with which tool: it says which gizmo the selected panel shows.
    // How wide a pixel is the view says itself (SceneOptions::pixel).
    void show(const session::Session& session,
              session::Tool tool,
              render::SceneOptions options);
    void showTime(std::optional<double> seconds,
                  bool sewing);
    void frame();  // everything in view

    // How the view draws, for the help line and for tests.
    enum class Drawing : uint8_t { Window, Picture, Nothing };
    Drawing drawing() const { return m_drawing; }
    QString problem() const { return m_problem; }
    const render::OrbitCamera& camera() const { return m_camera; }
    // A picture could not be drawn, and why: told once, until one is drawn again.
    void couldNotDraw(const QString& why);
    // The last picture drawn off screen (Drawing::Picture), for tests.
    const render::Picture* picture() const;

    // What the hands do to the camera, from whichever surface they are on.
    void press(QPointF at,
               Qt::MouseButton button,
               Qt::KeyboardModifiers keys);
    void moveTo(QPointF at,
                Qt::MouseButtons held,
                Qt::KeyboardModifiers keys);
    void release(Qt::MouseButton button);
    void cancel();  // forgets a drag of a panel or of the cloth
    void wheel(double steps);
    void key(QKeyCombination pressed);

    // What a picture is drawn from: the scene, which stays the same one until
    // what it shows changes, how a picture of this many pixels sees it, and what
    // is in front of it (the gizmo and the axes in the corner).
    const std::shared_ptr<const render::Scene>& scene() const { return m_scene; }
    render::View view(render::ViewSize size) const { return m_camera.view(size); }
    std::vector<render::Surface> overlay(const render::View& view) const;
    render::Renderer* renderer() const { return m_renderer.get(); }

    // Where a place given in the view's own coordinates (as press() takes
    // them) is in the picture, the picture's size, and how it sees space: for
    // picking, and for tests.
    render::PicturePoint inPicture(QPointF at) const;
    render::ViewSize pictureSize() const;
    render::View view() const { return view(pictureSize()); }
    // The selected panel's gizmo, as it is drawn now; empty when no panel is
    // selected or the tool has no gizmo.
    std::optional<render::Gizmo> gizmo() const;

signals:
    // A click (not a drag) with the left button: the panel under it, if any. With Shift or Ctrl held it is
    // Toggle: the panel joins the selected ones, or goes out of them.
    void panelClicked(std::optional<twintailor::PanelId> panel,
                      twintailor::session::Pick how);
    // The selected panel dragged by its gizmo or by itself: carried
    // (MoveInSpace), turned (TurnInSpace) or scaled (ScalePanel).
    void gestured(const twintailor::session::Gesture& gesture);
    // The draped cloth pulled by a particle (an index into its panel's mesh) towards `to`, in space.
    void clothPulled(twintailor::PanelId panel,
                     std::uint32_t point,
                     twintailor::Vec3 to,
                     twintailor::session::DragPhase phase);
    // The left button pressed on the cloth, or on a panel where it is arranged, with any tool but a measuring one,
    // playing or paused, before any drag: the spot pressed.
    void clothPressed(const twintailor::render::ClothHit& hit);
    // What the handle under the mouse does.
    void hinted(const QString& next);
    void told(const QString& why);  // why the view cannot draw, and what to do
    // A key the view does not use itself (Q, W, E, R, Space, Delete, Ctrl+C ...): the window may.
    void keyed(QKeyCombination pressed);
    // A new picture was drawn, which took that long (View > Developer).
    void drawn(double milliseconds);

private:
    void redraw();
    // Pixels of the picture per pixel of the screen's own scale.
    double pixelScale() const;
    // The surface the picture is drawn on and the mouse is reported from.
    QSize surfaceSize() const;

    std::unique_ptr<render::Renderer> m_renderer;
    std::unique_ptr<QVulkanInstance> m_vulkan;  // Qt's view of the renderer's instance; goes before it
    SpaceWindow* m_window = nullptr;
    QWidget* m_windowHolder = nullptr;
    SpacePicture* m_picture = nullptr;
    QLabel* m_time = nullptr;
    QLabel* m_why = nullptr;
    Drawing m_drawing = Drawing::Nothing;
    QString m_problem;

    render::OrbitCamera m_camera;
    std::shared_ptr<const render::Scene> m_scene = std::make_shared<const render::Scene>();
    render::BodyShape m_body;  // made once for a body, however often the scene is
    std::optional<Bounds3> m_extent;
    std::optional<PanelId> m_selected;  // the panel the gizmo moves
    // What a drag on cloth does depends on these (session::clothDrag).
    session::Tool m_tool = session::Tool::Select;
    bool m_draped = false;                     // the cloth is simulated
    bool m_playing = false;                    // and it runs
    std::optional<render::Gizmo> m_gizmo;      // its gizmo where it stands, turned as it is
    std::optional<session::GizmoMode> m_mode;  // which gizmo it shows; none: Select
    bool m_framed = false;
    // What the scene was made from, to make it again only when that changed.
    struct Shown {
        std::uint64_t version = 0;
        render::SceneOptions options;
        bool operator==(const Shown&) const = default;
    };
    std::optional<Shown> m_shown;

    enum class Hand : uint8_t { None, Orbit, Pan, Dolly, Pick };
    Hand m_hand = Hand::None;
    Qt::MouseButton m_held = Qt::NoButton;  // the button that does it
    QPointF m_handAt;
    QPointF m_pressedAt;
    TapeLie m_lie = TapeLie::Level;  // how a measurement clicked now would lie: Shift says across
    bool m_more = false;             // Ctrl: the tape along the skin goes on through another spot
    bool m_joins = false;            // Shift or Ctrl: a click on a panel adds it to the selected ones, or takes it out
    bool m_movedFromPress = false;   // the button held has moved beyond a click

    // The selected panel held, by a handle of its gizmo or by a spot on it
    // (then `gizmo` is a Move gizmo at that spot and `handle` is its Middle).
    struct Carrying {
        PanelId panel;
        render::Gizmo gizmo;
        render::GizmoHandle handle;
        bool byGizmo = true;
        Vec3 by;                 // the last move reported
        render::Turn turn;       // the last turn reported
        session::Factors scale;  // the last scale reported
        bool started = false;    // the drag has been reported to begin
    };
    std::optional<Carrying> m_carrying;
    // What such a drag reports: all of it so far, as the gizmo's mode has it.
    static session::Gesture reportOf(const Carrying& held,
                                     session::DragPhase phase);
    // The draped cloth held by a particle.
    struct Pulling {
        render::ClothHit held;
        Vec3 to;  // where the hand was last reported
        bool started = false;
    };
    std::optional<Pulling> m_pulling;
    void letGo();
    std::optional<render::GizmoHandle> m_hovered;
};

}  // namespace twintailor::ui
