#pragma once

#include "twintailor/ui/Card.h"

class QToolButton;

namespace twintailor::ui {

class ValueField;

class CreaseCard : public CardFor<session::Outcome::CreaseField> {
    Q_OBJECT
public:
    explicit CreaseCard(QWidget* parent = nullptr);

    // What the card shows: the crease's numbers as text.
    struct Shown {
        QString angle;
        QString hold;
        QString opens;
    };
    // Shows the card for this crease, its angle selected for typing.
    void open(const session::Outcome::CreaseField& what, const Shown& shown);
    ValueField* angleField() const { return angle_; }
    ValueField* holdField() const { return hold_; }
    ValueField* opensField() const { return opens_; }
    QToolButton* removeButton() const { return remove_; }

private:
    ValueField* angle_ = nullptr;
    ValueField* hold_ = nullptr;
    ValueField* opens_ = nullptr;
    QToolButton* remove_ = nullptr;
};

} // namespace twintailor::ui
