#pragma once
// Once a dragged number moves, the pointer is hidden and held still, so that a drag has no screen's edge.

#include <cstdint>
#include <QLineEdit>
#include <QStringList>
#include <optional>

#include "twintailor/core/Fields.h"
#include "twintailor/core/Units.h"

namespace twintailor {
class Document;
class Expr;
struct Result;
}  // namespace twintailor

namespace twintailor::session {
enum class DragPhase : uint8_t;
}  // namespace twintailor::session

namespace twintailor::ui {

class ValueField : public QLineEdit {
    Q_OBJECT
public:
    explicit ValueField(Unit unit,
                        QWidget* parent = nullptr);

    // Shows a value; leaves the text alone while the user is typing in it.
    void show(const Expr& value,
              const Document& doc,
              const Result& shapes);
    // Shows a number that is never a formula: a panel's place, its particle distance, a seam's fold. Whoever
    // reads what is typed into a field shown so refuses a formula (numberOnly).
    void show(double value);
    // Shows that the things it is for have different numbers: "1 to 2 cm". A number typed is for them all.
    void showRange(double low,
                   double high);
    bool numberOnly() const { return m_numberOnly; }
    // Marks what was typed as not taken, with why in words. While the number is pulled, the pull stops at
    // the last value that was taken: pulled further it stays there, pulled back it moves at once.
    void refuse(const QString& why);
    bool refused() const;  // marked so, and not shown anew or put back since
    void putBack();        // drops what is being typed, as Escape does
    Unit unit() const { return m_unit; }
    // How much a drag changes the number per pixel; by default it follows the number's size.
    void setDragStep(double perPixel) { m_dragStep = perPixel; }
    // The values the number takes (Fields.h): a drag stops at them. Every number, until it is set.
    void setLimits(const Limits& limits) { m_limits = limits; }
    const Limits& limits() const { return m_limits; }
    // A field that is open for typing from the start (a card's) is dragged as well: a press and a pull
    // sideways changes the number in it, with no text cursor, taking the number that is typed in it now,
    // if it is a plain number in the field's unit. A click without a pull is for typing: from another
    // field it selects the number, in the field being typed in it places the cursor.
    void setDragWhileTyping(bool on) { m_dragWhileTyping = on; }
    // Selects the number without a unit typed after it, so that what is typed next takes its place; all of
    // the text when it is not a plain number in the field's unit. A click into the field, Tab and a
    // double-click do this themselves.
    void selectNumber();
    // A few words written after the unit, quiet, where they cannot be typed over: the same value measured
    // another way, "58 cm (49.4 %)". Empty for none.
    void setNote(const QString& note);
    const QString& note() const { return m_note; }
    // As wide as "-000.00" and its unit and note beside it, and no wider, whatever it shows: a card is as wide as its numbers need,
    // and does not change its width while a number is typed.
    QSize sizeHint() const override;
    bool event(QEvent* event) override;

signals:
    // The user typed something different from what was shown.
    void typed(QString text);
    // The number was dragged to `value`; one drag goes Begin, Continue ..., End.
    void dragged(double value,
                 twintailor::session::DragPhase phase);

protected:
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    friend void refuseWhatIsPulled(QWidget& card,
                                   const QString& why);
    double heldToLimits(double value,
                        double grain) const;
    void showCursor();
    void showText(const QString& text,
                  std::optional<double> number,
                  std::optional<double> worked,
                  const QString& tip);
    std::optional<double> typedNumber() const;
    QString unitWord() const;
    bool showsUnit() const;
    QString beside() const;
    void keepRoomForUnit();
    int numberLength() const;

    Unit m_unit;
    QString m_note;
    QString m_shown;                 // the text as last shown, to tell whether anything was typed
    std::optional<double> m_number;  // the number shown; empty for a formula
    std::optional<double> m_worked;  // what the formula shown comes to; empty for a number, and with a problem
    QStringList m_parameters;        // the names of the parameters of the field's unit, for its menu
    QString m_parameter;             // the parameter the field shows alone, as "= chest"; empty for any other value
    std::optional<double> m_dragStep;
    Limits m_limits = Limits::any();
    bool m_dragWhileTyping = false;
    bool m_numberOnly = false;  // last shown as a number that is never a formula
    struct Drag {
        double lastX;  // where the pointer was at the last move, in the field
        double start;  // the number when the button went down
        double step;   // change per pixel
        bool moving = false;
        double value = 0.0;                             // the last value reported
        double pulled = 0.0;                            // pixels, right is more: the whole way the mouse went
        std::optional<QPoint> heldAt{};                 // on the screen, where the hidden pointer is held while the number moves
        Qt::CursorShape shownBefore = Qt::ArrowCursor;  // the pointer over the field before it was hidden
        QPointF pressedAt{};                            // in the field, where a click places the text cursor
        double taken = start;                           // the last value reported and not refused
        bool refusedNow = false;                        // the value just reported was refused
    };
    std::optional<Drag> m_drag;
    bool m_clickedIn = false;  // pressed while another widget had the focus
};

// What a field shows of a value: the number without its unit, which the field writes beside it, or a
// formula after "=". For a field's text set by its owner, as a card sets it while a number is pulled.
QString fieldText(double value,
                  Unit unit);
QString fieldText(const Expr& value,
                  Unit unit,
                  const Document& doc);

// A card's problem, while one of its numbers is pulled, is a refusal of that number: the pull stops at the
// last value taken. With no number pulled it does nothing.
void refuseWhatIsPulled(QWidget& card,
                        const QString& why);

}  // namespace twintailor::ui
