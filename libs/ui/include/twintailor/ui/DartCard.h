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
    void open(const session::Outcome::DartField& what, const Shown& shown);
    // Shows the kind of legs and their bow as the document has them, without saying the bow was typed;
    // the bow can be set only for curved legs.
    void showLegs(Dart::Legs legs, const QString& bow);
    ValueField* widthField() const { return width_; }
    ValueField* heightField() const { return height_; }
    ValueField* depthField() const { return depth_; }
    ValueField* bowField() const { return bow_; }
    ValueField* fromEdgeField() const { return fromEdge_; }
    ValueField* tailField() const { return tail_; }
    ValueField* leanField() const { return lean_; }
    QToolButton* legsButton(Dart::Legs legs) const { return legs_[static_cast<std::size_t>(legs)]; }
    QToolButton* removeButton() const { return remove_; }

signals:
    void legsChosen(twintailor::Dart::Legs legs);

private:
    ValueField* width_ = nullptr;
    ValueField* height_ = nullptr;
    ValueField* depth_ = nullptr;
    ValueField* bow_ = nullptr;
    ValueField* fromEdge_ = nullptr;
    ValueField* tail_ = nullptr;
    ValueField* lean_ = nullptr;
    std::array<QToolButton*, 3> legs_{};  // in Dart::Legs's order
    QToolButton* remove_ = nullptr;
};

} // namespace twintailor::ui
