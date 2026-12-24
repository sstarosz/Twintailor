#pragma once

#include "twintailor/ui/Card.h"

class QComboBox;
class QLabel;
class QLineEdit;

namespace twintailor::ui {

class ValueField;

class LengthCard : public CardFor<session::Outcome::LengthField> {
    Q_OBJECT
public:
    explicit LengthCard(QWidget* parent = nullptr);

    // Shows the bar for this length with `text` in it, selected for typing. Opened again for
    // another field (the other of the two settings), it keeps its place and says nothing of it.
    void open(const session::Outcome::LengthField& what, const QString& text);
    QLineEdit* field() const;
    // A click elsewhere takes the length back: only Enter and apply keep it.
    void leave() override;

signals:
    void scopeChosen(bool thisEdgeOnly);

private:
    QLabel* named_ = nullptr;  // "hem =", for a length that is a parameter alone
    ValueField* field_ = nullptr;
    QComboBox* scope_ = nullptr;
};

} // namespace twintailor::ui
