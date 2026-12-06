#pragma once
// A problem said on the table, beside the edge or corner it is about: the sentence of a refused change, in the
// error colour, with a ✕ to close it. It stays until the next change. Every click on it stays on it: a click
// falling through would be taken for one on the empty table, which deselects the panel.
//
//   auto* note = new ProblemNote(table);
//   note->show("A mirror needs a straight edge. Choose a straight one.");  // then placed by the edge
//   connect(note, &ProblemNote::closed, [&] { ... });

#include <QFrame>

class QLabel;
class QToolButton;

namespace twintailor::ui {

class ProblemNote : public QFrame {
    Q_OBJECT
public:
    explicit ProblemNote(QWidget* parent = nullptr);

    // Shows the sentence, wrapped to at most 340 px wide; the owner places it.
    void say(const QString& sentence);
    QString sentence() const;

signals:
    void closed();  // the ✕ was pressed

protected:
    // The wheel stays on it, as clicks do: the table zoomed under it would move what it is beside.
    void wheelEvent(QWheelEvent* event) override;

private:
    QLabel* words_ = nullptr;
    QToolButton* close_ = nullptr;
};

} // namespace twintailor::ui
