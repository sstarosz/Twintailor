#pragma once

#include <array>
#include <optional>

#include "twintailor/ui/Card.h"

class QToolButton;

namespace twintailor::ui {

class ValueField;

class DartCard : public CardFor<session::Outcome::DartField> {
    Q_OBJECT
public:
    explicit DartCard(QWidget* parent = nullptr);

    // What the card shows: the dart's numbers as text, and its kind of legs.
    struct Shown {
        QString width;
        QString height;
        QString depth;
        QString bow;
        Dart::Legs legs{};
        // Of a dart inside the panel: how far in from its edge it is, how much further its tail goes, and its lean. Not set for a
        // dart into an edge, which has neither: the card leaves their fields out.
        std::optional<QString> fromEdge{};
        std::optional<QString> tail{};
        std::optional<QString> lean{};
    };
    // Shows the card for this dart, its width selected for typing.
    void open(const session::Outcome::DartField& what,
              const Shown& shown);
    // Shows the kind of legs and their bow as the document has them, without saying the bow was typed;
    // the bow can be set only for curved legs.
    void showLegs(Dart::Legs legs,
                  const QString& bow);
    ValueField* widthField() const { return m_width; }
    ValueField* heightField() const { return m_height; }
    ValueField* depthField() const { return m_depth; }
    ValueField* bowField() const { return m_bow; }
    ValueField* fromEdgeField() const { return m_fromEdge; }
    ValueField* tailField() const { return m_tail; }
    ValueField* leanField() const { return m_lean; }
    QToolButton* legsButton(Dart::Legs legs) const { return m_legs[static_cast<std::size_t>(legs)]; }
    QToolButton* removeButton() const { return m_remove; }

signals:
    void legsChosen(twintailor::Dart::Legs legs);

private:
    ValueField* m_width = nullptr;
    ValueField* m_height = nullptr;
    ValueField* m_depth = nullptr;
    ValueField* m_bow = nullptr;
    ValueField* m_fromEdge = nullptr;
    ValueField* m_tail = nullptr;
    ValueField* m_lean = nullptr;
    std::array<QToolButton*, 3> m_legs{};  // in Dart::Legs's order
    QToolButton* m_remove = nullptr;
};

}  // namespace twintailor::ui
