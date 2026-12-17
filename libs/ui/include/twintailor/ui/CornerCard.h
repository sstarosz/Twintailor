#pragma once
// The card that opens on the table by a corner of a shape that is double-clicked: where the corner is
// on the table, x and y, each a number with its unit. Typed, the corner goes there. Enter or apply
// keeps it; Escape or cancel takes the changes back, and a click elsewhere keeps it. A number that
// cannot be used is said on a line under them, and Enter waits until there is none.
// The numbers are ValueFields, as in the Attribute Editor: type them, or press on one and pull
// sideways (Shift: faster, Alt: finer).
// It only reports; whoever owns the document decides. Every change is reported at once, so that the
// table shows the corner as it is typed.
//
//   auto* card = new CornerCard(table);
//   connect(card, &CornerCard::edited, [&](QString x, QString y) { ...; card->showProblem(why); });
//   connect(card, &CornerCard::kept, [&] { ... });
//   connect(card, &CornerCard::cancelled, [&] { ... });
//   card->open(what, "12 cm", "40 cm");

#include <QFrame>
#include <optional>

#include "twintailor/session/Drafting.h"

class QToolButton;
class QLabel;

namespace twintailor::ui {

class ValueField;

class CornerCard : public QFrame {
    Q_OBJECT
public:
    explicit CornerCard(QWidget* parent = nullptr);

    // Shows the card for this corner, with where it is now; x is selected for typing.
    void open(const session::Outcome::CornerField& what, const QString& x, const QString& y);
    // Closes it without a word to anyone: the window did it.
    void dismiss();
    // As Enter: closes it and says kept, unless a problem is showing. Nothing happens if it is not open.
    void keep();
    // A click elsewhere: closes it and says kept, whatever is typed. Nothing happens if it is not open.
    void leave();
    // As Escape: closes it and says cancelled.
    void cancel();
    // Says what is wrong with what was typed, under the fields; empty: nothing is.
    void showProblem(const QString& problem);
    QString problem() const;
    // The corner being placed, while the card is open.
    const std::optional<session::Outcome::CornerField>& what() const { return what_; }
    ValueField* xField() const { return x_; }
    ValueField* yField() const { return y_; }
    bool eventFilter(QObject* watched, QEvent* event) override;

signals:
    void edited(const QString& x, const QString& y);  // every change of either number's text
    void kept();       // Enter or apply with no problem showing, or a click elsewhere
    void cancelled();  // Escape or cancel

protected:
    // The wheel stays on the card, as clicks do: the table zoomed under it would move what is being set.
    void wheelEvent(QWheelEvent* event) override;

private:
    std::optional<session::Outcome::CornerField> what_;
    ValueField* x_ = nullptr;
    ValueField* y_ = nullptr;
    QToolButton* apply_ = nullptr;
    QToolButton* cancel_ = nullptr;
    QLabel* problem_ = nullptr;
};

} // namespace twintailor::ui
