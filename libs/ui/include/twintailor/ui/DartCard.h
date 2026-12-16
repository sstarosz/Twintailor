#pragma once
// The card that opens on the table by a dart the Dart tool has just put in an edge, or one whose
// corner is double-clicked: how wide it is at the edge and how high, each a number with its unit, how
// much further its tip goes than the height puts it (and its tail, inside the panel), and
// whether its legs are straight, concave or convex, with how far a curved leg bows. Enter or apply
// keeps it; Escape or cancel takes the changes back, and a click elsewhere keeps it. A number
// that cannot be used is said on a line under it, and Enter waits until there is none.
// The numbers are ValueFields, as in the Attribute Editor: type them, or press on one
// and pull sideways (Shift: faster, Alt: finer).
// It only reports; whoever owns the document decides. Every change is reported at once,
// so that the table shows the dart as it is set.
//
//   auto* card = new DartCard(table);
//   connect(card, &DartCard::edited, [&](FieldId field, QString text) { ...; card->showProblem(why); });
//   connect(card, &DartCard::legsChosen, [&](Dart::Legs legs) { ...; card->showLegs(legs); });
//   connect(card, &DartCard::kept, [&] { ... });
//   connect(card, &DartCard::cancelled, [&] { ... });
//   card->open(what, {.width = "2 cm", .height = "10 cm", .depth = "0 cm", .bow = "0.3 cm", .legs = Dart::Legs::Straight});

#include <QFrame>
#include <array>
#include <optional>

#include "twintailor/session/Drafting.h"

class QLabel;
class QToolButton;

namespace twintailor::ui {

class ValueField;

class DartCard : public QFrame {
    Q_OBJECT
public:
    explicit DartCard(QWidget* parent = nullptr);

    // What the card shows: the dart's numbers as text, and its kind of legs.
    struct Shown {
        QString width;
        QString height;
        QString depth;
        QString bow;
        Dart::Legs legs{};
        // Of a dart inside the panel: how far in from its edge it is, how much further its tail goes, and its lean. Not set for a
        // dart into an edge, which has neither: the card leaves their fields out.
        std::optional<QString> fromEdge{};
        std::optional<QString> tail{};
        std::optional<QString> lean{};
    };
    // Shows the card for this dart, its width selected for typing.
    void open(const session::Outcome::DartField& what, const Shown& shown);
    // Closes it without a word to anyone: the window did it.
    void dismiss();
    // As Enter: closes it and says kept, unless a problem is showing. Nothing happens if it is not open.
    void keep();
    // A click elsewhere: closes it and says kept, whatever is typed. The pattern has the dart as it was
    // last taken. Nothing happens if it is not open.
    void leave();
    // As Escape: closes it and says cancelled.
    void cancel();
    // Says what is wrong with what was typed or chosen, under the fields; empty: nothing is.
    void showProblem(const QString& problem);
    QString problem() const;
    // Shows the kind of legs and their bow as the document has them, without saying the bow was typed;
    // the bow can be set only for curved legs.
    void showLegs(Dart::Legs legs, const QString& bow);
    // The dart being set, while the card is open.
    const std::optional<session::Outcome::DartField>& what() const { return what_; }
    ValueField* widthField() const { return width_; }
    ValueField* heightField() const { return height_; }
    ValueField* depthField() const { return depth_; }
    ValueField* bowField() const { return bow_; }
    ValueField* fromEdgeField() const { return fromEdge_; }
    ValueField* tailField() const { return tail_; }
    ValueField* leanField() const { return lean_; }
    QToolButton* legsButton(Dart::Legs legs) const { return legs_[static_cast<std::size_t>(legs)]; }
    QToolButton* removeButton() const { return remove_; }
    bool eventFilter(QObject* watched, QEvent* event) override;

signals:
    void edited(twintailor::FieldId field, const QString& text);  // every change of a number's text
    void legsChosen(twintailor::Dart::Legs legs);
    void kept();       // Enter or apply with no problem showing, or a click elsewhere
    void cancelled();  // Escape or cancel
    void removed(twintailor::OpId dart);  // Delete: the card is closed, and the dart is to go

protected:
    // The wheel stays on the card, as clicks do: the table zoomed under it would move what is being set.
    void wheelEvent(QWheelEvent* event) override;

private:
    std::optional<session::Outcome::DartField> what_;
    ValueField* width_ = nullptr;
    ValueField* height_ = nullptr;
    ValueField* depth_ = nullptr;
    ValueField* bow_ = nullptr;
    QWidget* inside_ = nullptr;  // the row of a dart inside the panel, and its tail beside the tip's depth
    ValueField* fromEdge_ = nullptr;
    ValueField* tail_ = nullptr;
    ValueField* lean_ = nullptr;
    std::array<QToolButton*, 3> legs_{};  // in Dart::Legs's order
    QToolButton* apply_ = nullptr;
    QToolButton* cancel_ = nullptr;
    QToolButton* remove_ = nullptr;
    QLabel* problem_ = nullptr;
};

} // namespace twintailor::ui
