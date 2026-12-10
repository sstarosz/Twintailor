#pragma once
// The card that opens on the table by a corner the Point tool has just added on an edge:
// how far along the edge it is, a number with its unit, and how that is measured: in cm from
// one corner of the edge or from the other, each an arrow towards that corner as the screen
// shows it, or as a share of the edge. Under it, how far the point is moved from that place.
// Enter or apply keeps it; Escape or cancel takes the point back, and a click elsewhere keeps
// it. A number that cannot be used is said on a line under it, and Enter waits until there is
// none.
// The numbers are ValueFields, as in the Attribute Editor: type them, or press on one
// and pull sideways (Shift: faster, Alt: finer).
// It only reports; whoever owns the document decides. Every change is reported at once,
// so that the table shows the point as it is set.
//
//   auto* card = new PointCard(table);
//   connect(card, &PointCard::edited, [&](FieldId field, QString text) { ...; card->showProblem(why); });
//   connect(card, &PointCard::measureChosen, [&](AddPoint::Measured measured) { ...; card->showPlace(text, measured); });
//   connect(card, &PointCard::kept, [&] { ... });
//   connect(card, &PointCard::cancelled, [&] { ... });
//   card->open(what, {.place = "8.3 cm", .measured = AddPoint::Measured::FromStart, .moveX = "0 cm", .moveY = "0 cm"});

#include <QFrame>
#include <array>
#include <optional>

#include "twintailor/session/Drafting.h"

class QLabel;
class QToolButton;

namespace twintailor::ui {

class ValueField;

class PointCard : public QFrame {
    Q_OBJECT
public:
    explicit PointCard(QWidget* parent = nullptr);

    // What the card shows: the point's numbers as text, how its place is measured, and the arrows
    // that say on the screen which way the edge's start and its end lie.
    struct Shown {
        QString place;
        AddPoint::Measured measured{};
        QString moveX;
        QString moveY;
        QString towardsStart = "←";
        QString towardsEnd = "→";
    };
    // Shows the card for this point, its place selected for typing.
    void open(const session::Outcome::PointField& what, const Shown& shown);
    // Shows the place as it is counted in a measure, without saying it was typed or chosen: a
    // choice that was refused goes back.
    void showPlace(const QString& place, AddPoint::Measured measured);
    // Closes it without a word to anyone: the window did it.
    void dismiss();
    // As Enter: closes it and says kept, unless a problem is showing. Nothing happens if it is not open.
    void keep();
    // A click elsewhere: closes it and says kept, whatever is typed. The pattern has the point as it was
    // last taken. Nothing happens if it is not open.
    void leave();
    // As Escape: closes it and says cancelled.
    void cancel();
    // Says what is wrong with what was typed or chosen, under the fields; empty: nothing is.
    void showProblem(const QString& problem);
    QString problem() const;
    // The point being set, while the card is open.
    const std::optional<session::Outcome::PointField>& what() const { return what_; }
    // The field the place is typed in: one in cm, one a share, whichever the measure shows.
    ValueField* placeField() const;
    ValueField* moveXField() const { return moveX_; }
    ValueField* moveYField() const { return moveY_; }
    QToolButton* measureButton(AddPoint::Measured measured) const { return measures_[static_cast<std::size_t>(measured)]; }
    bool eventFilter(QObject* watched, QEvent* event) override;

signals:
    void edited(twintailor::FieldId field, const QString& text);  // every change of a number's text
    void measureChosen(twintailor::AddPoint::Measured measured);
    void kept();       // Enter or apply with no problem showing, or a click elsewhere
    void cancelled();  // Escape or cancel

protected:
    // The wheel stays on the card, as clicks do: the table zoomed under it would move what is being set.
    void wheelEvent(QWheelEvent* event) override;

private:
    std::optional<session::Outcome::PointField> what_;
    QLabel* caption_ = nullptr;
    ValueField* inCm_ = nullptr;     // the place, when it is measured from an end
    ValueField* asShare_ = nullptr;  // the place, when it is a share of the edge
    QLabel* placeWord_ = nullptr;
    std::array<QToolButton*, 3> measures_{};  // in AddPoint::Measured's order
    ValueField* moveX_ = nullptr;
    ValueField* moveY_ = nullptr;
    QToolButton* apply_ = nullptr;
    QToolButton* cancel_ = nullptr;
    QLabel* problem_ = nullptr;
};

} // namespace twintailor::ui
