// The seams of the panel, one card each.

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
        QLabel* label = seamCards_[i].open;
        if (!label) continue;
        QString words;
        for (const sim::OpenSeam& open : openSeams_)
            if (open.seam == seams_[i]) {
                const double rounded = std::round(open.widest * 10.0) / 10.0;  // a tenth of a cm: it settles quietly
                words = QString::fromStdString("Left open: " + formatValue(rounded, Unit::Length) + " apart. Move the panels closer, then Reset.");
            }
        if (label->text() != words) label->setText(words);
        label->setVisible(!words.isEmpty());
    }
}

QString AttributeEditor::openShown(SeamId seam) const {
    for (std::size_t i = 0; i < seamCards_.size() && i < seams_.size(); ++i)
        if (seams_[i] == seam && seamCards_[i].open && !seamCards_[i].open->isHidden()) return seamCards_[i].open->text();
    return {};
}

// The seams that touch the panel, one small card each: the panel it is sewn
// to, both lengths and what is gathered, and a button that twists it. Which
// edges are sewn is in the card's tooltip; removing a seam is the Outliner's.
void AttributeEditor::rebuildSeams(const Document& doc, const Result& shapes, PanelId own) {
    std::vector<SeamId> mine;
    for (const SeamId id : doc.seams())
        if (doc.get(id).a.panel == own || doc.get(id).b.panel == own) mine.push_back(id);
    const auto sewnOf = [&](SeamId id) -> const SeamResult* {
        for (const SeamResult& r : shapes.seams)
            if (r.seam == id) return &r;
        return nullptr;
    };
    const auto edgeName = [&](const SeamSide& side) {
        const std::string panel = doc.contains(side.panel) ? doc.get(side.panel).name : std::string("a removed panel");
        return QString::fromStdString(nameOf(Reference(side.edge), doc) + " on " + panel);
    };
    // The words each card shows; the cards are made again only when they change.
    struct Shown {
        SeamId id;
        QString partner, lengths, gathered, edges;
        bool broken, reversed;
        bool uneven = false;  // the edges differ in length: one side is gathered
    };
    std::vector<Shown> rows;
    std::string signature = std::to_string(own.value);
    for (const SeamId id : mine) {
        const Seam& seam = doc.get(id);
        const bool swap = !(seam.a.panel == own);  // this panel's edge first
        const SeamSide& here = swap ? seam.b : seam.a;
        const SeamSide& there = swap ? seam.a : seam.b;
        const SeamResult* sewn = sewnOf(id);
        Shown row{.id = id,
                  .partner = there.panel == own       ? QString("Itself")
                             : doc.contains(there.panel) ? QString::fromStdString(doc.get(there.panel).name)
                                                         : QString("A removed panel"),
                  .edges = edgeName(here) + "\nsewn to " + edgeName(there),
                  .broken = sewn && !sewn->sewn(),
                  .reversed = seam.reversed};
        if (row.broken) {
            row.lengths = QString::fromStdString("Broken: " + sewn->problem + ".");
            row.gathered = "It comes back if the edge does.";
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
        // The numbers are not in it: a card whose only change is its numbers is set in place.
        signature += "," + std::to_string(id.value) + row.partner.toStdString() + row.edges.toStdString() + (row.reversed ? "r" : "") + (row.broken ? "b" : "") + (row.uneven ? "u" : "");
        rows.push_back(row);
    }
    seamsSection_->setVisible(!rows.empty());
    if (signature == shownSeams_) {
        for (std::size_t i = 0; i < rows.size() && i < seamCards_.size(); ++i) {
            if (seamCards_[i].lengths->text() != rows[i].lengths) seamCards_[i].lengths->setText(rows[i].lengths);
            if (seamCards_[i].gathered->text() != rows[i].gathered) seamCards_[i].gathered->setText(rows[i].gathered);
        }
        return;
    }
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
        card->setToolTip(row.edges);
        auto* grid = new QGridLayout(card);
        grid->setContentsMargins(6, 4, 4, 4);
        grid->setHorizontalSpacing(6);
        grid->setVerticalSpacing(0);
        auto* sew = new QLabel(card);
        sew->setPixmap(icon(Icon::Sew, row.broken ? theme::error : theme::seam).pixmap(16, 16));
        auto* partner = new QLabel(row.partner, card);
        partner->setStyleSheet(theme::textColour(row.broken ? theme::error : theme::seam));
        // Uneven lengths in orange, so a gathered seam stands out from an even one.
        const QColor said = row.broken ? theme::error : row.uneven ? theme::uneven : theme::text;
        auto* lengths = new QLabel(row.lengths, card);
        lengths->setObjectName("seamLengths");
        lengths->setWordWrap(true);
        lengths->setStyleSheet(theme::textColour(said));
        auto* gathered = new QLabel(row.gathered, card);
        gathered->setWordWrap(true);
        gathered->setStyleSheet(theme::textColour(row.uneven ? theme::uneven : theme::quiet));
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
        grid->addWidget(sew, 0, 0, Qt::AlignVCenter);
        grid->addWidget(partner, 0, 1);
        grid->addWidget(reversed, 0, 2, 2, 1, Qt::AlignVCenter);
        auto* numbers = new QHBoxLayout();
        numbers->setSpacing(10);
        numbers->addWidget(lengths);
        numbers->addWidget(gathered, 1);
        grid->addLayout(numbers, 1, 1);
        grid->setColumnStretch(1, 1);
        // A broken seam sews nothing, so the cloth has nothing to say of it.
        QLabel* open = nullptr;
        if (!row.broken) {
            open = new QLabel(card);
            open->setObjectName("seamOpen");
            open->setWordWrap(true);
            open->setStyleSheet(theme::textColour(theme::error));
            open->hide();
            grid->addWidget(open, 2, 1, 1, 2);
        }
        seamRows_->addWidget(card);
        seamCards_.push_back({lengths, gathered, open});
    }
    sayOpenSeams();
}

void AttributeEditor::reverseSeam(SeamId seam, bool reversed) { emit seamReversed(seam, reversed); }

} // namespace twintailor::ui
