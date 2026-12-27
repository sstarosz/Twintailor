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
    void open(const session::Outcome::CreaseField& what,
              const Shown& shown);
    ValueField* angleField() const { return m_angle; }
    ValueField* opensField() const { return m_opens; }
    QToolButton* removeButton() const { return m_remove; }

private:
    ValueField* m_angle = nullptr;
    ValueField* m_hold = nullptr;
    ValueField* m_opens = nullptr;
    QToolButton* m_remove = nullptr;
};

}  // namespace twintailor::ui
