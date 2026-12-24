#pragma once

#include <QFrame>
#include <array>
#include <optional>

#include "twintailor/session/Drafting.h"

class QLabel;
class QToolButton;

namespace twintailor::ui {

class ValueField;

class PleatsCard : public QFrame {
    Q_OBJECT
public:
    explicit PleatsCard(QWidget* parent = nullptr);

    // What the card shows: the pleats' numbers as text, their kind, and the arrows that
    // say on the screen which way "towards the edge's end" and "towards its start" go.
    struct Shown {
        QString count;
        QString depth;
        QString hipDown;
        QString hipWidth;
        QString stitchedDown;
        QString angle;
        QString hold;
        QString opens;
        Pleats::Kind kind{};
        QString towardsEnd = "→";
        QString towardsStart = "←";
        bool hipLine = true;  // false for pleats on a curved edge, which fan out and have none: its fields are switched off
    };
    // Shows the card for these pleats, the count selected for typing.
    void open(const session::Outcome::PleatsField& what, const Shown& shown);
    // Closes it without a word to anyone: the window did it.
    void dismiss();
    // As Enter: closes it and says kept, unless a problem is showing. Nothing happens if it is not open.
    void keep();
    // A click elsewhere: closes it and says kept, whatever is typed. The pattern has the pleats as they were
    // last taken. Nothing happens if it is not open.
    void leave();
    // As Escape: closes it and says cancelled.
    void cancel();
    // Says what is wrong with what was typed or chosen, under the fields; empty: nothing is.
    void showProblem(const QString& problem);
    QString problem() const;
    // Marks the kind the pleats have, without saying it was chosen: a choice that was refused goes back.
    void showKind(Pleats::Kind kind) const;
    // The pleats being set, while the card is open.
    const std::optional<session::Outcome::PleatsField>& what() const { return what_; }
    ValueField* countField() const { return count_; }
    ValueField* depthField() const { return depth_; }
    ValueField* hipDownField() const { return hipDown_; }
    ValueField* hipWidthField() const { return hipWidth_; }
    QToolButton* kindButton(Pleats::Kind kind) const { return kinds_[static_cast<std::size_t>(kind)]; }
    ValueField* stitchedDownField() const { return stitchedDown_; }
    ValueField* angleField() const { return angle_; }
    ValueField* holdField() const { return hold_; }
    ValueField* opensField() const { return opens_; }
    bool eventFilter(QObject* watched, QEvent* event) override;

signals:
    void edited(twintailor::FieldId field, const QString& text);  // every change of a number's text
    void kindChosen(twintailor::Pleats::Kind kind);
    void kept();       // Enter or apply with no problem showing, or a click elsewhere
    void cancelled();  // Escape or cancel

protected:
    // The wheel stays on the card, as clicks do: the table zoomed under it would move what is being set.
    void wheelEvent(QWheelEvent* event) override;

private:
    std::optional<session::Outcome::PleatsField> what_;
    QLabel* caption_ = nullptr;
    ValueField* count_ = nullptr;
    ValueField* depth_ = nullptr;
    ValueField* hipDown_ = nullptr;
    ValueField* hipWidth_ = nullptr;
    std::array<QToolButton*, 4> kinds_{};  // in Pleats::Kind's order
    ValueField* stitchedDown_ = nullptr;
    ValueField* angle_ = nullptr;
    ValueField* hold_ = nullptr;
    ValueField* opens_ = nullptr;
    QToolButton* apply_ = nullptr;
    QToolButton* cancel_ = nullptr;
    QLabel* problem_ = nullptr;
};

} // namespace twintailor::ui
