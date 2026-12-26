#pragma once

#include "twintailor/ui/Card.h"

namespace twintailor::ui {

class ValueField;

class CornerCard : public CardFor<session::Outcome::CornerField> {
    Q_OBJECT
public:
    explicit CornerCard(QWidget* parent = nullptr);

    // Shows the card for this corner, with where it is now; x is selected for typing.
    void open(const session::Outcome::CornerField& what, const QString& x, const QString& y);
    ValueField* xField() const { return x_; }
    ValueField* yField() const { return y_; }

private:
    ValueField* x_ = nullptr;
    ValueField* y_ = nullptr;
};

} // namespace twintailor::ui
