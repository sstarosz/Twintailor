#pragma once

#include <QFrame>
#include <optional>

#include "twintailor/session/Drafting.h"

class QComboBox;
class QLabel;
class QLineEdit;
class QToolButton;

namespace twintailor::ui {

class ValueField;


class LengthCard : public QFrame {
    Q_OBJECT
public:
    explicit LengthCard(QWidget* parent = nullptr);

    // Shows the bar for this length with `text` in it, selected for typing. Opened again for
    // another field (the other of the two settings), it keeps its place and says nothing of it.
    void open(const session::Outcome::LengthField& what, const QString& text);
    // Closes it without a word to anyone: the window did it.
    void dismiss();
    // As Escape: closes it and says cancelled.
    void cancel();
    // Says what is wrong with what is typed, under the field; empty: nothing is. Apply waits for that.
    void showProblem(const QString& problem);
    QString problem() const;
    // The length being typed, while the bar is open.
    const std::optional<session::Outcome::LengthField>& what() const { return what_; }
    QLineEdit* field() const;
    bool eventFilter(QObject* watched, QEvent* event) override;

signals:
    void edited(const QString& text);     // every change of the text
    void committed(const QString& text);  // Enter or apply, with no problem showing
    void cancelled();                     // Escape, cancel, or a click elsewhere
    void scopeChosen(bool thisEdgeOnly);

protected:
    // The wheel stays on the bar, as clicks do: the table zoomed under it would move what is being typed about.
    void wheelEvent(QWheelEvent* event) override;

private:
    void commit();

    std::optional<session::Outcome::LengthField> what_;
    QLabel* caption_ = nullptr;
    QLabel* named_ = nullptr;  // "hem =", for a length that is a parameter alone
    ValueField* field_ = nullptr;
    QComboBox* scope_ = nullptr;
    QToolButton* apply_ = nullptr;
    QToolButton* cancel_ = nullptr;
    QLabel* problem_ = nullptr;
};

} // namespace twintailor::ui
