#pragma once
// The card that opens on the table by a shape just drawn with the Rectangle, Circle or Ring tool, and again
// on a double-click inside it: every number of its starting layer, each with its unit, in the layer's order
// (a rectangle's width and height; a circle's radius, diameter or circumference, and its sweep; a ring's
// inner length, sweep and depth). Tab moves to the next number. Enter or apply keeps the shape; Escape or
// cancel takes it back, panel and all, or, opened again, leaves it as it was; a click elsewhere keeps it. A number that cannot be used is said on a line under it, and Enter waits until there
// is none. The numbers are ValueFields, as in the Attribute Editor: type them, or press on one and pull
// sideways (Shift: faster, Alt: finer).
// It only reports; whoever owns the document decides. Every change is reported at once, so that the table
// shows the shape as it is typed.
//
//   auto* card = new ShapeCard(table);
//   connect(card, &ShapeCard::edited, [&](FieldId field, QString text) { ...; card->showProblem(why); });
//   connect(card, &ShapeCard::sizeChosen, [&](session::RoundSize size) { ...; card->showNumbers(shown); });
//   connect(card, &ShapeCard::kept, [&] { ... });
//   connect(card, &ShapeCard::cancelled, [&] { ... });
//   card->open(what, {.caption = "Rectangle", .numbers = {{FieldId{0}, "width", "30", Unit::Length, Limits::moreThan(0.0)}, ...}});

#include <QFrame>
#include <optional>
#include <vector>

#include "twintailor/core/Fields.h"
#include "twintailor/session/Drafting.h"

class QHBoxLayout;
class QLabel;
class QToolButton;

namespace twintailor::ui {

class ValueField;

class ShapeCard : public QFrame {
    Q_OBJECT
public:
    explicit ShapeCard(QWidget* parent = nullptr);

    // One number of the shape: the layer's field it sets, the word before it, its text and what it takes.
    struct Number {
        FieldId field;
        QString word;
        QString text;
        Unit unit{};
        Limits limits = Limits::any();
    };
    // What the card shows: the shape's name and its numbers. A circle's radius (`round`) can be typed
    // as its diameter or its circumference; `size` says which its first number is.
    struct Shown {
        QString caption;
        std::vector<Number> numbers;
        bool round = false;
        session::RoundSize size = session::RoundSize::Radius;
        bool justDrawn = true;  // false: opened again, and Escape leaves the shape as it was
    };
    // Shows the card for this shape, its first number selected for typing.
    void open(const session::Outcome::ShapeField& what, const Shown& shown);
    // Shows the numbers again, without saying they were typed: after the radius, diameter or circumference was chosen.
    void showNumbers(const Shown& shown);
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
    // The shape being set, while the card is open.
    const std::optional<session::Outcome::ShapeField>& what() const { return what_; }
    // What the circle's first number is: its radius, diameter or circumference.
    session::RoundSize roundSize() const { return size_; }
    // Whether the shape is a circle, whose size can be typed three ways.
    bool isRound() const { return round_; }
    // Whether the shape was drawn just before the card opened, and Escape takes it back.
    bool isJustDrawn() const { return justDrawn_; }
    // The field of the shape's number at this place in the layer's order.
    ValueField* numberField(std::size_t place) const { return fields_.at(place); }
    std::size_t numbers() const { return fields_.size(); }
    QToolButton* radiusButton() const { return radius_; }
    QToolButton* diameterButton() const { return diameterButton_; }
    QToolButton* circumferenceButton() const { return circumferenceButton_; }
    bool eventFilter(QObject* watched, QEvent* event) override;

signals:
    void edited(twintailor::FieldId field, const QString& text);  // every change of a number's text
    void sizeChosen(twintailor::session::RoundSize size);  // the radius is to be typed as this
    void kept();       // Enter or apply with no problem showing, or a click elsewhere
    void cancelled();  // Escape or cancel

protected:
    // The wheel stays on the card, as clicks do: the table zoomed under it would move what is being set.
    void wheelEvent(QWheelEvent* event) override;

private:
    void put(const Shown& shown);
    // The number after `from` (or before it, `back`) that shows, its text selected for typing.
    void moveFocus(const ValueField* from, bool back);

    std::optional<session::Outcome::ShapeField> what_;
    QLabel* caption_ = nullptr;
    QHBoxLayout* row_ = nullptr;          // the numbers, made for each shape as it opens, and a circle's sizes
    std::vector<QFrame*> frames_;
    std::vector<QLabel*> words_;
    std::vector<ValueField*> fields_;
    std::vector<FieldId> ids_;            // the layer's field each number sets
    QToolButton* radius_ = nullptr;
    QToolButton* diameterButton_ = nullptr;
    QToolButton* circumferenceButton_ = nullptr;
    session::RoundSize size_ = session::RoundSize::Radius;
    bool justDrawn_ = true;
    bool round_ = false;
    QToolButton* apply_ = nullptr;
    QToolButton* cancel_ = nullptr;
    QLabel* problem_ = nullptr;
};

} // namespace twintailor::ui
