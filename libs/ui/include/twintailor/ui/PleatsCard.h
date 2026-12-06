#pragma once
// The card that opens on the table by an edge the Pleats tool has just pleated: how
// many pleats and how deep, each a number with its unit, and which way they turn: an
// arrow for knife pleats laid each way along the edge as the screen shows it, and box
// pleats. Under them, for a skirt, the hips: how far below the edge the hip line is and how wide the panel
// is there, folded; 0 cm below is no hip line. A line under them says what the avatar's tapes say of the
// hips. Enter or apply keeps them; Escape or cancel takes the pleats back, and a click elsewhere keeps them.
// A number or a kind that cannot be used is said on a line under the row of the number to change, which is
// outlined, and Enter waits until there is none. While a hips number is pointed at or typed in, the table
// draws the hip line stronger (hipPointedChanged).
// The numbers are ValueFields, as in the Attribute Editor: type them, or press on one
// and pull sideways (Shift: faster, Alt: finer).
// It only reports; whoever owns the document decides. Every change is reported at once,
// so that the table shows the pleats as they are set.
//
//   auto* card = new PleatsCard(table);
//   connect(card, &PleatsCard::edited, [&](FieldId field, QString text) { ...; card->showProblem(why); });
//   connect(card, &PleatsCard::kindChosen, [&](Pleats::Kind kind) { ... });
//   connect(card, &PleatsCard::kept, [&] { ... });
//   connect(card, &PleatsCard::cancelled, [&] { ... });
//   card->open(what, {.count = "8", .depth = "2 cm", .hipDown = "0 cm", .hipWidth = "33 cm", .kind = Pleats::Kind::TowardsEnd});

#include <QFrame>
#include <array>
#include <optional>

#include "twintailor/session/Drafting.h"

class QLabel;
class QToolButton;

namespace twintailor::ui {

class ValueField;

class PleatsCard : public QFrame {
    Q_OBJECT
public:
    explicit PleatsCard(QWidget* parent = nullptr);

    // What the card shows: the pleats' numbers as text, their kind, and the arrows that
    // say on the screen which way "towards the edge's end" and "towards its start" go.
    struct Shown {
        QString count;
        QString depth;
        QString hipDown;
        QString hipWidth;
        QString hips;  // what the avatar's tapes say of the hips (Outcome::PleatsField::hips)
        Pleats::Kind kind{};
        QString towardsEnd = "→";
        QString towardsStart = "←";
    };
    // Shows the card for these pleats, the count selected for typing.
    void open(const session::Outcome::PleatsField& what, const Shown& shown);
    // Closes it without a word to anyone: the window did it.
    void dismiss();
    // As Enter: closes it and says kept, unless a problem is showing. Nothing happens if it is not open.
    void keep();
    // A click elsewhere: closes it and says kept, whatever is typed. The pattern has the pleats as they were
    // last taken. Nothing happens if it is not open.
    void leave();
    // As Escape: closes it and says cancelled.
    void cancel();
    // Says what is wrong with what was typed or chosen, under the row of the number that mends it (none given:
    // the first row), and outlines that number; empty: nothing is.
    void showProblem(const QString& problem, std::optional<FieldId> field = std::nullopt);
    QString problem() const;
    // Whether a hips number is pointed at by the mouse or has the keyboard.
    bool hipPointed() const { return hover_ || focus_; }
    // Marks the kind the pleats have, without saying it was chosen: a choice that was refused goes back.
    void showKind(Pleats::Kind kind) const;
    // The pleats being set, while the card is open.
    const std::optional<session::Outcome::PleatsField>& what() const { return what_; }
    ValueField* countField() const { return count_; }
    ValueField* depthField() const { return depth_; }
    ValueField* hipDownField() const { return hipDown_; }
    ValueField* hipWidthField() const { return hipWidth_; }
    QToolButton* kindButton(Pleats::Kind kind) const { return kinds_[static_cast<std::size_t>(kind)]; }
    bool eventFilter(QObject* watched, QEvent* event) override;

signals:
    void edited(twintailor::FieldId field, const QString& text);  // every change of a number's text
    void kindChosen(twintailor::Pleats::Kind kind);
    void hipPointedChanged(bool pointed);  // a hips number is pointed at or has the keyboard, or is let go of
    void kept();       // Enter or apply with no problem showing, or a click elsewhere
    void cancelled();  // Escape or cancel

protected:
    // The wheel stays on the card, as clicks do: the table zoomed under it would move what is being set.
    void wheelEvent(QWheelEvent* event) override;

private:
    std::optional<session::Outcome::PleatsField> what_;
    QLabel* caption_ = nullptr;
    ValueField* count_ = nullptr;
    ValueField* depth_ = nullptr;
    ValueField* hipDown_ = nullptr;
    ValueField* hipWidth_ = nullptr;
    std::array<QToolButton*, 3> kinds_{};  // in Pleats::Kind's order
    QToolButton* apply_ = nullptr;
    QToolButton* cancel_ = nullptr;
    QLabel* problem_ = nullptr;     // under the count and depth
    QLabel* hipNote_ = nullptr;     // what the tapes say of the hips
    QLabel* hipProblem_ = nullptr;  // under the hips
    bool hover_ = false, focus_ = false;
    void pointedAt();
    QWidget* frameOf(FieldId field) const;
};

} // namespace twintailor::ui
