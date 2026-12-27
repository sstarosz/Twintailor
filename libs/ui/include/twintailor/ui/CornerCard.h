#pragma once

#include "twintailor/ui/Card.h"

namespace twintailor::ui {

class ValueField;

class CornerCard : public CardFor<session::Outcome::CornerField> {
    Q_OBJECT
public:
    explicit CornerCard(QWidget* parent = nullptr);

    // Shows the card for this corner, with where it is now; x is selected for typing.
    void open(const session::Outcome::CornerField& what,
              const QString& x,
              const QString& y);
    ValueField* xField() const { return m_x; }
    ValueField* yField() const { return m_y; }

private:
    ValueField* m_x = nullptr;
    ValueField* m_y = nullptr;
};

}  // namespace twintailor::ui
