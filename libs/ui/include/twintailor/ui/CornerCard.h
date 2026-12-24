#pragma once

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
