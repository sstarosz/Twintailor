#pragma once
// The card that opens on the table by a line the Cut tool clicked, before anything is cut: which of the
// panel's two sides stays, or both as two panels (a split). Nothing changes until a button is pressed, so
// a cut is chosen once and not taken back and done again the other way, which would remesh the cloth twice.
// The words of the two sides say where they are on the screen ("upper", "lower", "left", "right"). The
// button under the pointer is told, so that the table can shade the cloth that would go. Escape, the
// cross or a click elsewhere closes it and cuts nothing.
// It only reports; whoever owns the document decides.
//
//   auto* card = new CutCard(table);
//   connect(card, &CutCard::chosen, [&](PanelId panel, LineRef line, Cut::Side keep) { ... });
//   connect(card, &CutCard::split, [&](PanelId panel, LineRef line) { ... });
//   connect(card, &CutCard::pointed, [&](std::optional<Cut::Side> going) { table->update(); });
//   card->open(panel, line, {.left = "upper", .right = "lower"});

#include <QFrame>
#include <array>
#include <optional>

#include "twintailor/core/Operations.h"

class QToolButton;

namespace twintailor::ui {

class CutCard : public QFrame {
    Q_OBJECT
public:
    explicit CutCard(QWidget* parent = nullptr);

    // Where each side of the line is on the screen, in a word: its left side (Cut::Side::Left) and its right.
    struct Sides {
        QString left;
        QString right;
    };
    // The line it is about, while it is open.
    struct What {
        PanelId panel;
        LineRef line;
    };

    void open(PanelId panel, LineRef line, const Sides& sides);
    // Closes it without a word to anyone.
    void dismiss();
    // Escape, the cross, a click elsewhere: closes it, and nothing is cut.
    void cancel();
    const std::optional<What>& what() const { return what_; }
    // The side that would stay, while the pointer is on its button; empty on any other part of the card.
    std::optional<Cut::Side> pointedAt() const { return pointedAt_; }
    QToolButton* keepButton(Cut::Side side) const { return keep_[static_cast<std::size_t>(side)]; }
    QToolButton* bothButton() const { return both_; }
    bool eventFilter(QObject* watched, QEvent* event) override;

signals:
    void chosen(twintailor::PanelId panel, twintailor::LineRef line, twintailor::Cut::Side keep);
    void split(twintailor::PanelId panel, twintailor::LineRef line);
    void pointed(std::optional<twintailor::Cut::Side> keep);  // the button under the pointer changed
    void cancelled();

protected:
    void keyPressEvent(QKeyEvent* event) override;
    // The wheel stays on the card, as clicks do.
    void wheelEvent(QWheelEvent* event) override;

private:
    void point(std::optional<Cut::Side> keep);

    std::optional<What> what_;
    std::optional<Cut::Side> pointedAt_;
    std::array<QToolButton*, 2> keep_{};  // in Cut::Side's order
    QToolButton* both_ = nullptr;
    QToolButton* cancel_ = nullptr;
};

} // namespace twintailor::ui
