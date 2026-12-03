// The seams of the panel, or the selected seams, one card each.

#include "twintailor/ui/AttributeEditor.h"

#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QToolButton>
#include <QVBoxLayout>
#include <cmath>

#include "twintailor/core/Text.h"
#include "AttributeEditorShared.h"
#include "Icons.h"
#include "Retire.h"
#include "Section.h"

namespace twintailor::ui {

void AttributeEditor::showOpenSeams(const std::vector<sim::OpenSeam>& open) {
    if (open == openSeams_) return;
    openSeams_ = open;
    sayOpenSeams();
}

void AttributeEditor::sayOpenSeams() {
    for (std::size_t i = 0; i < seamCards_.size() && i < seams_.size(); ++i) {
        SeamCard& card = seamCards_[i];
        QString state = card.gathered;
        card.open.clear();
        // A broken seam sews nothing, nor does one that is off, so the cloth has nothing to say of them.
        for (const sim::OpenSeam& open : openSeams_)
            if (open.seam == seams_[i] && !card.broken && !card.off) {
                const double rounded = std::round(open.widest * 10.0) / 10.0;  // a tenth of a cm: it settles quietly
                const std::string apart = formatValue(rounded, Unit::Length);
                state = QString::fromStdString(apart + " open");
                card.open = QString::fromStdString("Left open: " + apart + " apart. Move the panels closer, then Reset.");
            }
        if (card.state->text() != state) card.state->setText(state);
        const QString colour = theme::textColour(!card.open.isEmpty() ? theme::error : card.uneven && !card.off ? theme::uneven : theme::quiet);
        if (card.state->styleSheet() != colour) card.state->setStyleSheet(colour);
        const QString tip = card.open.isEmpty() ? card.about : card.open + "\n" + card.about;
        if (card.card->toolTip() != tip) card.card->setToolTip(tip);
    }
}

QString AttributeEditor::openShown(SeamId seam) const {
    for (std::size_t i = 0; i < seamCards_.size() && i < seams_.size(); ++i)
        if (seams_[i] == seam) return seamCards_[i].open;
    return {};
}

// The seams that touch the panel, or the selected ones, one small card each:
// the panel it is sewn to (both panels where none is shown), both lengths and
// what is gathered or that it is off, a button that twists it, a bin that
// removes it and a switch. Which
// edges are sewn, and why a seam is broken or left open, is in the card's
// tooltip, so that every card has the same height and the layers below stay
// where they are.
void AttributeEditor::rebuildSeams(const Document& doc, const Result& shapes, std::optional<PanelId> own, const std::vector<SeamId>& selected) {
    std::vector<SeamId> mine;
    for (const SeamId id : doc.seams())
        if (own ? doc.get(id).sews(*own) : std::ranges::contains(selected, id)) mine.push_back(id);
    const auto sewnOf = [&](SeamId id) -> const SeamResult* {
        for (const SeamResult& r : shapes.seams)
            if (r.seam == id) return &r;
        return nullptr;
    };
    const auto edgeName = [&](const PanelEdge& side) {
        const std::string panel = doc.contains(side.panel) ? doc.get(side.panel).name : std::string("a removed panel");
        return QString::fromStdString(nameOf(Reference(side.edge), doc) + " on " + panel);
    };
    const auto panelName = [&](PanelId panel) {
        return doc.contains(panel) ? QString::fromStdString(doc.get(panel).name) : QString("A removed panel");
    };
    // The panels along a side, each once, and its edges one to a line.
    const auto panelsOf = [&](const std::vector<SeamEdge>& side) {
        std::vector<PanelId> panels;
        for (const SeamEdge& part : side)
            if (!std::ranges::contains(panels, part.edge.panel)) panels.push_back(part.edge.panel);
        QStringList names;
        for (const PanelId panel : panels) names << panelName(panel);
        return names.join(", ");
    };
    const auto edgesOf = [&](const std::vector<SeamEdge>& side) {
        QStringList lines;
        for (const SeamEdge& part : side) lines << edgeName(part.edge);
        return lines.join("\n");
    };
    // The words each card shows; the cards are made again only when they change.
    struct Shown {
        SeamId id;
        QString partner, lengths, gathered, about;
        bool broken, reversed, on;
        bool uneven = false;  // the edges differ in length: one side is gathered
    };
    std::vector<Shown> rows;
    std::string signature = own ? std::to_string(own->value) : "-";
    for (const SeamId id : mine) {
        const Seam& seam = doc.get(id);
        const bool swap = own && !std::ranges::any_of(seam.a, [&](const SeamEdge& part) { return part.edge.panel == *own; });  // this panel's edges first
        const std::vector<SeamEdge>& here = swap ? seam.b : seam.a;
        const std::vector<SeamEdge>& there = swap ? seam.a : seam.b;
        const bool itself = own && std::ranges::all_of(there, [&](const SeamEdge& part) { return part.edge.panel == *own; });
        const SeamResult* sewn = sewnOf(id);
        Shown row{.id = id,
                  .partner = !own ? panelsOf(here) + "  ↔  " + panelsOf(there) : itself ? QString("Itself") : panelsOf(there),
                  .about = edgesOf(here) + "\nsewn to " + edgesOf(there),
                  .broken = sewn && !sewn->sewn(),
                  .reversed = seam.reversed,
                  .on = seam.on};
        if (row.broken) {
            row.lengths = "Broken";
            row.gathered = "point here for why";
            row.about = QString::fromStdString("Broken: " + sewn->problem + ".\nIt comes back if the edge does.\n") + row.about;
        } else if (sewn) {
            const double mineLong = swap ? sewn->lengthB : sewn->lengthA, otherLong = swap ? sewn->lengthA : sewn->lengthB;
            if (std::abs(mineLong - otherLong) < 0.05) {
                row.lengths = QString::fromStdString(formatValue(mineLong, Unit::Length));
                row.gathered = "even";
            } else {
                row.lengths = QString::fromStdString(formatValue(mineLong, Unit::Length) + "  →  " + formatValue(otherLong, Unit::Length));
                row.gathered = QString::fromStdString(formatValue(std::abs(mineLong - otherLong), Unit::Length) + " gathered");
                row.uneven = true;
            }
        }
        if (!row.on) {
            if (!row.broken) row.gathered = "off";
            row.about = "Switched off: it sews nothing until its switch is clicked.\n" + row.about;
        }
        // The numbers and the tooltip are not in it: a card whose only change is in them is set in place.
        signature += "," + std::to_string(id.value) + row.partner.toStdString() + (row.reversed ? "r" : "") + (row.broken ? "b" : "") + (row.uneven ? "u" : "") + (row.on ? "" : "o");
        rows.push_back(row);
    }
    seamsSection_->setVisible(!rows.empty());
    if (signature == shownSeams_) {
        for (std::size_t i = 0; i < rows.size() && i < seamCards_.size(); ++i) {
            if (seamCards_[i].lengths->text() != rows[i].lengths) seamCards_[i].lengths->setText(rows[i].lengths);
            seamCards_[i].gathered = rows[i].gathered;
            seamCards_[i].about = rows[i].about;
        }
        sayOpenSeams();
        return;
    }
    hover(std::nullopt);  // the card pointed at goes with the others
    shownSeams_ = signature;
    seams_ = mine;
    seamCards_.clear();
    while (const QLayoutItem* item = seamRows_->takeAt(0)) {
        retire(item->widget());
        delete item;
    }
    for (const Shown& row : rows) {
        auto* card = new QFrame(seamsSection_->content());
        const QString name = QString("seam%1").arg(row.id.value);
        card->setObjectName(name);
        card->setStyleSheet(cardStyle("QFrame#" + name, false, false));
        auto* grid = new QGridLayout(card);
        grid->setContentsMargins(6, 4, 4, 4);
        grid->setHorizontalSpacing(6);
        grid->setVerticalSpacing(0);
        auto* sew = new QLabel(card);
        sew->setPixmap(icon(Icon::Sew, row.broken ? theme::error : row.on ? theme::seam : theme::quiet).pixmap(16, 16));
        auto* partner = new QLabel(row.partner, card);
        partner->setStyleSheet(theme::textColour(row.broken ? theme::error : row.on ? theme::seam : theme::quiet));
        // Uneven lengths in orange, so a gathered seam stands out from an even one.
        const QColor said = row.broken ? theme::error : !row.on ? theme::quiet : row.uneven ? theme::uneven : theme::text;
        auto* lengths = new QLabel(row.lengths, card);
        lengths->setObjectName("seamLengths");
        lengths->setStyleSheet(theme::textColour(said));
        auto* state = new QLabel(card);
        state->setObjectName("seamState");
        // One line, cut off at the dock's edge rather than wrapped or widening it.
        partner->setMinimumWidth(1);
        lengths->setMinimumWidth(1);
        state->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        // Checked: start meets start, which twists the pieces.
        auto* reversed = new QToolButton(card);
        reversed->setObjectName("reversed");
        reversed->setCheckable(true);
        reversed->setChecked(row.reversed);
        reversed->setAutoRaise(true);
        reversed->setIcon(icon(Icon::Twist, row.reversed ? theme::seam : theme::quiet));
        reversed->setToolTip("Reverse: swap which ends of the two edges meet.\n"
                             "The dotted links on the table show which do.");
        const SeamId id = row.id;
        connect(reversed, &QToolButton::clicked, this, [this, id](bool on) { reverseSeam(id, on); });
        QToolButton* bin = smallButton(Icon::Delete, theme::quiet, "Remove this seam", card);
        bin->setObjectName("remove");
        connect(bin, &QToolButton::clicked, this, [this, id] { removeSeam(id); });
        QToolButton* power = smallButton(row.on ? Icon::Active : Icon::Inactive, row.on ? theme::text : theme::quiet,
                                         row.on ? "Switch off: it sews nothing" : "Switch on", card);
        power->setObjectName("switch");
        connect(power, &QToolButton::clicked, this, [this, id, on = row.on] { switchSeam(id, !on); });
        grid->addWidget(sew, 0, 0, Qt::AlignVCenter);
        grid->addWidget(partner, 0, 1);
        grid->addWidget(reversed, 0, 2, 2, 1, Qt::AlignVCenter);
        grid->addWidget(bin, 0, 3, 2, 1, Qt::AlignVCenter);
        grid->addWidget(power, 0, 4, 2, 1, Qt::AlignVCenter);  // at the right, where a layer's eye is
        auto* numbers = new QHBoxLayout();
        numbers->setSpacing(10);
        numbers->addWidget(lengths);
        numbers->addWidget(state, 1);
        grid->addLayout(numbers, 1, 1);
        grid->setColumnStretch(1, 1);
        card->installEventFilter(this);
        seamRows_->addWidget(card);
        seamCards_.push_back({.card = card, .lengths = lengths, .state = state, .gathered = row.gathered, .about = row.about, .open = {},
                              .broken = row.broken, .uneven = row.uneven, .off = !row.on});
    }
    sayOpenSeams();
}

void AttributeEditor::reverseSeam(SeamId seam, bool reversed) { emit seamReversed(seam, reversed); }

void AttributeEditor::removeSeam(SeamId seam) { emit seamRemoved(seam); }

void AttributeEditor::switchSeam(SeamId seam, bool on) { emit seamSwitched(seam, on); }

void AttributeEditor::hover(std::optional<SeamId> seam) {
    if (seam == hovered_) return;
    hovered_ = seam;
    emit seamHovered(seam);
}

} // namespace twintailor::ui
