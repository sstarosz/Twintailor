#pragma once

#include <array>

#include "twintailor/ui/Card.h"

class QToolButton;

namespace twintailor::ui {

class ValueField;

class PleatsCard : public CardFor<session::Outcome::PleatsField> {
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
    // Marks the kind the pleats have, without saying it was chosen: a choice that was refused goes back.
    void showKind(Pleats::Kind kind) const;
    ValueField* countField() const { return count_; }
    ValueField* depthField() const { return depth_; }
    ValueField* hipDownField() const { return hipDown_; }
    ValueField* hipWidthField() const { return hipWidth_; }
    QToolButton* kindButton(Pleats::Kind kind) const { return kinds_[static_cast<std::size_t>(kind)]; }
    ValueField* stitchedDownField() const { return stitchedDown_; }
    ValueField* angleField() const { return angle_; }
    ValueField* holdField() const { return hold_; }
    ValueField* opensField() const { return opens_; }

signals:
    void kindChosen(twintailor::Pleats::Kind kind);

private:
    ValueField* count_ = nullptr;
    ValueField* depth_ = nullptr;
    ValueField* hipDown_ = nullptr;
    ValueField* hipWidth_ = nullptr;
    std::array<QToolButton*, 4> kinds_{};  // in Pleats::Kind's order
    ValueField* stitchedDown_ = nullptr;
    ValueField* angle_ = nullptr;
    ValueField* hold_ = nullptr;
    ValueField* opens_ = nullptr;
};

} // namespace twintailor::ui
