#pragma once
// The bar that opens on the table, by an edge's label, when its length has just been named: a field with
// the name it was given ("length1") selected for typing over. Enter takes the name typed; Escape, a click
// elsewhere or leaving the field keeps the name it has. A name that cannot be used is said on a line
// under the field, and the bar stays open.
// It only reports; whoever owns the document decides (it is a rename in the same undo step as the naming).
//
//   auto* card = new NameCard(table);
//   connect(card, &NameCard::chosen, [&](QString name) { ...; card->showProblem(why); });
//   connect(card, &NameCard::kept, [&] { ... });
//   card->open("length1");

#include <QFrame>

class QLabel;
class QLineEdit;

namespace twintailor::ui {

class NameCard : public QFrame {
    Q_OBJECT
public:
    explicit NameCard(QWidget* parent = nullptr);

    // Shows the bar with `name` in it, selected for typing.
    void open(const QString& name);
    // Closes it without a word to anyone: the window did it.
    void dismiss();
    // As Escape: closes it and says kept. Nothing happens if it is not open.
    void keep();
    // Says what is wrong with the name typed, under the field; empty: nothing is.
    void showProblem(const QString& problem);
    QString problem() const;
    bool isOpen() const { return open_; }
    QLineEdit* field() const { return field_; }
    bool eventFilter(QObject* watched, QEvent* event) override;

signals:
    void chosen(const QString& name);  // Enter, with a name that is not the one it has
    void kept();                       // Escape, Enter on the name it has, a click elsewhere

protected:
    // The wheel stays on the bar, as clicks do.
    void wheelEvent(QWheelEvent* event) override;

private:
    void accept();

    bool open_ = false;
    QString was_;
    QLabel* caption_ = nullptr;
    QLineEdit* field_ = nullptr;
    QLabel* problem_ = nullptr;
};

} // namespace twintailor::ui
