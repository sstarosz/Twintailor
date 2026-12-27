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
    void open(const session::Outcome::PleatsField& what,
              const Shown& shown);
    // Marks the kind the pleats have, without saying it was chosen: a choice that was refused goes back.
    void showKind(Pleats::Kind kind) const;
    ValueField* countField() const { return m_count; }
    ValueField* depthField() const { return m_depth; }
    ValueField* hipDownField() const { return m_hipDown; }
    ValueField* hipWidthField() const { return m_hipWidth; }
    QToolButton* kindButton(Pleats::Kind kind) const { return m_kinds[static_cast<std::size_t>(kind)]; }
    ValueField* stitchedDownField() const { return m_stitchedDown; }
    ValueField* angleField() const { return m_angle; }
    ValueField* holdField() const { return m_hold; }
    ValueField* opensField() const { return m_opens; }

signals:
    void kindChosen(twintailor::Pleats::Kind kind);

private:
    ValueField* m_count = nullptr;
    ValueField* m_depth = nullptr;
    ValueField* m_hipDown = nullptr;
    ValueField* m_hipWidth = nullptr;
    std::array<QToolButton*, 4> m_kinds{};  // in Pleats::Kind's order
    ValueField* m_stitchedDown = nullptr;
    ValueField* m_angle = nullptr;
    ValueField* m_hold = nullptr;
    ValueField* m_opens = nullptr;
};

}  // namespace twintailor::ui
