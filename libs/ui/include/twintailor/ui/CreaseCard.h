#pragma once

#include <QFrame>
#include <optional>

#include "twintailor/session/Drafting.h"

class QLabel;
class QToolButton;

namespace twintailor::ui {

class ValueField;

class CreaseCard : public QFrame {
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
    // Closes it without a word to anyone: the window did it.
    void dismiss();
    // As Enter: closes it and says kept, unless a problem is showing. Nothing happens if it is not open.
    void keep();
    // A click elsewhere: closes it and says kept, whatever is typed. The pattern has the crease as it was
    // last taken. Nothing happens if it is not open.
    void leave();
    // As Escape: closes it and says cancelled.
    void cancel();
    // Says what is wrong with what was typed, under the fields; empty: nothing is.
    void showProblem(const QString& problem);
    QString problem() const;
    // The crease being set, while the card is open.
    const std::optional<session::Outcome::CreaseField>& what() const { return what_; }
    ValueField* angleField() const { return angle_; }
    ValueField* holdField() const { return hold_; }
    ValueField* opensField() const { return opens_; }
    QToolButton* removeButton() const { return remove_; }
    bool eventFilter(QObject* watched, QEvent* event) override;

signals:
    void edited(twintailor::FieldId field, const QString& text);  // every change of a number's text
    void kept();       // Enter or apply with no problem showing, or a click elsewhere
    void cancelled();  // Escape or cancel
    void removed(twintailor::OpId crease);  // Delete: the card is closed, and the crease is to go

protected:
    // The wheel stays on the card, as clicks do: the table zoomed under it would move what is being set.
    void wheelEvent(QWheelEvent* event) override;

private:
    std::optional<session::Outcome::CreaseField> what_;
    QLabel* caption_ = nullptr;
    ValueField* angle_ = nullptr;
    ValueField* hold_ = nullptr;
    ValueField* opens_ = nullptr;
    QToolButton* apply_ = nullptr;
    QToolButton* cancel_ = nullptr;
    QToolButton* remove_ = nullptr;
    QLabel* problem_ = nullptr;
};

} // namespace twintailor::ui
