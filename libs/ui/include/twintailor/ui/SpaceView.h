#pragma once
// The 3D view: the body, the cloth and the floor, drawn with our own Vulkan
// renderer (libs/render). The camera works as Maya's: Alt with the left
// button orbits, with the middle button pans, with the right button dollies;
// the wheel dollies too. F frames what is selected, the panels and seams lit
// amber (render::Scene::chosen), or everything where nothing is.
//
// A click with the left button picks the panel under it (or none, on the
// body or the floor; through a see-through body, the panel behind it); with Shift or Ctrl it joins the selected
// panels, or goes out of them. With Move (W), Rotate (E) or Scale (R) the selected
// panel shows that gizmo (render/Gizmo): arrows and squares move it, rings
// turn it, handles scale it; Ctrl moves in whole centimetres, turns in steps
// of 15° and scales in steps of 10 %. With Move, dragging the selected panel
// itself carries it too. Select (Q) shows no gizmo and only selects. While the
// cloth plays, dragging it pulls it by the particle under the mouse,
// whatever the tool; paused, Select (Q) does,
// and Move carries the selected panel, drape and all (session::clothDrag). With
// Measure (T) a click is for the body under it, with Shift across a limb. With
// any other tool a press on the cloth reports the spot pressed, which gets a
// blue dot (render::SceneOptions::clothSpot). The
// view only reports these; the main window hands them to session::Drafting.
// While one button holds something another changes nothing, and Escape reports
// that the drag of a panel or of the cloth is taken back.
//
// Where the system lets Vulkan draw into a window, the picture goes straight
// to the screen. Where it does not (the off-screen platform the tests use),
// the same picture is drawn off screen and painted. Without Vulkan at all,
// the view says why.
//
//   space->show(session, drafting.tool, {.selected = panel, .mesh = true});  // each frame; draws only what changed
//   connect(space, &SpaceView::gestured, [&](const session::Gesture& g) { ... });
//   space->showTime(seconds, sewing);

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
#include "twintailor/sim/Step.h"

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
    void show(const session::Session& session, session::Tool tool, render::SceneOptions options);
    void showTime(std::optional<double> seconds, bool sewing);
    void frame();  // everything in view

    // How the view draws, for the help line and for tests.
    enum class Drawing { Window, Picture, Nothing };
    Drawing drawing() const { return drawing_; }
    QString problem() const { return problem_; }
    const render::OrbitCamera& camera() const { return camera_; }
    // A picture could not be drawn, and why: told once, until one is drawn again.
    void couldNotDraw(const QString& why);
    // The last picture drawn off screen (Drawing::Picture), for tests.
    const render::Picture* picture() const;

    // What the hands do to the camera, from whichever surface they are on.
    void press(QPointF at, Qt::MouseButton button, Qt::KeyboardModifiers keys);
    void moveTo(QPointF at, Qt::MouseButtons held, Qt::KeyboardModifiers keys);
    void release(Qt::MouseButton button);
    void cancel();  // forgets a drag of a panel or of the cloth
    void wheel(double steps);
    void key(QKeyCombination pressed);

    // What a picture is drawn from: the scene, which stays the same one until
    // what it shows changes, how a picture of this many pixels sees it, and what
    // is in front of it (the gizmo and the axes in the corner).
    const std::shared_ptr<const render::Scene>& scene() const { return scene_; }
    render::View view(render::ViewSize size) const { return camera_.view(size); }
    std::vector<render::Surface> overlay(const render::View& view) const;
    render::Renderer* renderer() const { return renderer_.get(); }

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
    void panelClicked(std::optional<twintailor::PanelId> panel, twintailor::session::Pick how);
    // The selected panel dragged by its gizmo or by itself: carried
    // (MoveInSpace), turned (TurnInSpace) or scaled (ScalePanel).
    void gestured(const twintailor::session::Gesture& gesture);
    // The draped cloth pulled by a particle (an index into its panel's mesh) towards `to`, in space.
    void clothPulled(twintailor::PanelId panel, std::uint32_t point, twintailor::Vec3 to, twintailor::sim::Pull pull, twintailor::session::DragPhase phase);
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

    std::unique_ptr<render::Renderer> renderer_;
    std::unique_ptr<QVulkanInstance> vulkan_;  // Qt's view of the renderer's instance; goes before it
    SpaceWindow* window_ = nullptr;
    QWidget* windowHolder_ = nullptr;
    SpacePicture* picture_ = nullptr;
    QLabel* time_ = nullptr;
    QLabel* why_ = nullptr;
    Drawing drawing_ = Drawing::Nothing;
    QString problem_;

    render::OrbitCamera camera_;
    std::shared_ptr<const render::Scene> scene_ = std::make_shared<const render::Scene>();
    render::BodyShape body_;  // made once for a body, however often the scene is
    std::optional<Bounds3> extent_;
    std::optional<PanelId> selected_;          // the panel the gizmo moves
    // What a drag on cloth does depends on these (session::clothDrag).
    session::Tool tool_ = session::Tool::Select;
    bool draped_ = false;                      // the cloth is simulated
    bool playing_ = false;                     // and it runs
    std::optional<render::Gizmo> gizmo_;       // its gizmo where it stands, turned as it is
    std::optional<session::GizmoMode> mode_;   // which gizmo it shows; none: Select
    bool framed_ = false;
    // What the scene was made from, to make it again only when that changed.
    struct Shown {
        std::uint64_t version = 0;
        render::SceneOptions options;
        bool operator==(const Shown&) const = default;
    };
    std::optional<Shown> shown_;

    enum class Hand { None, Orbit, Pan, Dolly, Pick };
    Hand hand_ = Hand::None;
    Qt::MouseButton held_ = Qt::NoButton;  // the button that does it
    QPointF handAt_;
    QPointF pressedAt_;
    TapeLie lie_ = TapeLie::Level;  // how a measurement clicked now would lie: Shift says across
    bool more_ = false;             // Ctrl: the tape along the skin goes on through another spot
    bool joins_ = false;            // Shift or Ctrl: a click on a panel adds it to the selected ones, or takes it out
    bool movedFromPress_ = false;  // the button held has moved beyond a click

    // The selected panel held, by a handle of its gizmo or by a spot on it
    // (then `gizmo` is a Move gizmo at that spot and `handle` is its Middle).
    struct Carrying {
        PanelId panel;
        render::Gizmo gizmo;
        render::GizmoHandle handle;
        bool byGizmo = true;
        Vec3 by;               // the last move reported
        render::Turn turn;          // the last turn reported
        session::Factors scale;     // the last scale reported
    };
    std::optional<Carrying> carrying_;
    // What such a drag reports: all of it so far, as the gizmo's mode has it.
    static session::Gesture reportOf(const Carrying& held, session::DragPhase phase);
    // The draped cloth held by a particle.
    struct Pulling {
        render::ClothHit held;
        Vec3 to;  // where the hand was last reported
    };
    std::optional<Pulling> pulling_;
    bool pullingStarted_ = false;
    bool carryingStarted_ = false;  // the drag of the gizmo has been reported to begin
    std::optional<render::GizmoHandle> hovered_;
};

} // namespace twintailor::ui
