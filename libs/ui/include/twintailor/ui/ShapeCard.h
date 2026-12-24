#pragma once

#include <vector>

#include "twintailor/ui/Card.h"

class QHBoxLayout;
class QToolButton;

namespace twintailor::ui {

class ValueField;

class ShapeCard : public CardFor<session::Outcome::ShapeField> {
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
    // What the circle's first number is: its radius, diameter or circumference.
    session::RoundSize roundSize() const { return size_; }
    // Whether the shape is a circle, whose size can be typed three ways.
    bool isRound() const { return round_; }
    // Whether the shape was drawn just before the card opened, and Escape takes it back.
    bool isJustDrawn() const { return justDrawn_; }
    // The field of the shape's number at this place in the layer's order.
    ValueField* numberField(std::size_t place) const { return entries_.at(place).field; }
    std::size_t numbers() const { return entries_.size(); }
    QToolButton* radiusButton() const { return radius_; }
    QToolButton* diameterButton() const { return diameterButton_; }
    QToolButton* circumferenceButton() const { return circumferenceButton_; }
    bool eventFilter(QObject* watched, QEvent* event) override;

signals:
    void sizeChosen(twintailor::session::RoundSize size);  // the radius is to be typed as this

private:
    QHBoxLayout* row_ = nullptr;          // the numbers, made for each shape as it opens, and a circle's sizes
    QToolButton* radius_ = nullptr;
    QToolButton* diameterButton_ = nullptr;
    QToolButton* circumferenceButton_ = nullptr;
    session::RoundSize size_ = session::RoundSize::Radius;
    bool justDrawn_ = true;
    bool round_ = false;
};

} // namespace twintailor::ui
