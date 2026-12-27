#pragma once

#include <array>

#include "twintailor/ui/Card.h"

class QToolButton;

namespace twintailor::ui {

class ValueField;

class PointCard : public CardFor<session::Outcome::PointField> {
    Q_OBJECT
public:
    explicit PointCard(QWidget* parent = nullptr);

    // What the card shows: the point's numbers as text, how its place is measured, how long its edge
    // is (0: not known), and the arrows that say on the screen which way the distance runs from the
    // edge's start and from its end (empty: as they were).
    struct Shown {
        QString place;
        AddPoint::Measured measured{};
        QString moveX;
        QString moveY;
        double edgeLength = 0.0;
        QString fromStart{};
        QString fromEnd{};
    };
    // Shows the card for this point, its place selected for typing.
    void open(const session::Outcome::PointField& what,
              const Shown& shown);
    // While it is open, shows the point's numbers as the document has them, without saying they were typed or chosen:
    // after a drag of the point under the card, or a choice that was refused.
    void showNumbers(const Shown& shown);
    // A place brought to where a point can be: not on a corner of its edge and not past one, but a
    // millimetre (or a thousandth of the edge) inside it at the least.
    double placeWithin(double value) const;
    // The field the place is typed in: one in cm, one a share, whichever the measure shows.
    ValueField* placeField() const;
    ValueField* moveXField() const { return m_moveX; }
    ValueField* moveYField() const { return m_moveY; }
    QToolButton* measureButton(AddPoint::Measured measured) const { return m_measures[static_cast<std::size_t>(measured)]; }

signals:
    void measureChosen(twintailor::AddPoint::Measured measured);

protected:
    double stopped(const ValueField& field,
                   double value) const override;

private:
    void showOtherMeasure();

    ValueField* m_inCm = nullptr;              // the place, when it is measured from an end
    ValueField* m_asShare = nullptr;           // the place, when it is a share of the edge
    std::array<QToolButton*, 3> m_measures{};  // in AddPoint::Measured's order
    ValueField* m_moveX = nullptr;
    ValueField* m_moveY = nullptr;
    double m_edgeLength = 0.0;  // of the point's edge, in cm; 0: not known
};

}  // namespace twintailor::ui
