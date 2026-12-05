// The panel's layers, newest on top: their rows, and the fields and choices of
// the open ones.

#include "twintailor/ui/AttributeEditor.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>

#include "twintailor/core/Text.h"
#include "twintailor/ui/ValueField.h"
#include "AttributeEditorShared.h"
#include "Icons.h"
#include "Lists.h"
#include "Retire.h"

namespace twintailor::ui {

namespace {

Icon iconOf(const OpData& op) {
    return std::visit([](const auto& typed) {
        using T = std::decay_t<decltype(typed)>;
        if constexpr (std::is_same_v<T, Rect>) return Icon::Rectangle;
        else if constexpr (std::is_same_v<T, Circle>) return Icon::Circle;
        else if constexpr (std::is_same_v<T, RingSector>) return Icon::Ring;
        else if constexpr (std::is_same_v<T, Instance>) return Icon::Instance;
        else if constexpr (std::is_same_v<T, Offcut>) return Icon::Split;
        else if constexpr (std::is_same_v<T, Curve> || std::is_same_v<T, Bezier>) return Icon::Curve;
        else if constexpr (std::is_same_v<T, Line> || std::is_same_v<T, LineBetween>) return Icon::Line;
        else if constexpr (std::is_same_v<T, Cut>) return Icon::Cut;
        else if constexpr (std::is_same_v<T, Mirror>) return Icon::Mirror;
        else if constexpr (std::is_same_v<T, AddPoint>) return Icon::Point;
        else if constexpr (std::is_same_v<T, Scale>) return Icon::Scale;
        else if constexpr (std::is_same_v<T, SetLength> || std::is_same_v<T, SetLineLength>) return Icon::Lengths;  // an edge with its ends marked
        else if constexpr (std::is_same_v<T, Pleats>) return Icon::Pleats;
        else {
            // Every layer names its icon: a new kind of layer stops the build here until it has one.
            static_assert(std::is_same_v<T, AdjustPoint>, "give this kind of layer an icon");
            return Icon::Select;  // a corner moved
        }
    }, op);
}

bool appliedLast(const OpData& op) {
    const Mirror* mirror = std::get_if<Mirror>(&op);
    return mirror && mirror->appliedLast;
}

// A layer's value at a glance: its first field with its unit, and a rectangle's two.
QString summaryOf(const OpData& op, const Result& shapes) {
    if (appliedLast(op)) return "on top";
    const std::vector<Field> all = fields(op);
    if (all.empty()) return {};
    const std::optional<double> value = valueOf(all[0].value, shapes);
    if (!value) return "?";
    if (std::holds_alternative<Rect>(op))
        if (const std::optional<double> second = valueOf(all[1].value, shapes))
            return QString::fromStdString(formatValue(*value, Unit::None) + " × " + formatValue(*second, Unit::Length));
    return QString::fromStdString(formatValue(*value, all[0].unit));
}

// The colour of a layer's summary: a value set by a formula is in the formula colour.
QString summaryStyleOf(const OpData& op) {
    const std::vector<Field> all = fields(op);
    return theme::textColour(!all.empty() && !asNumber(all[0].value) ? theme::formula : theme::quiet);
}

// What a layer uses and chooses, in words: when it changes (undo, a choice),
// the rows are made again so that they show it.
std::string choicesOf(const OpData& op, const Document& doc) {
    std::string words;
    for (const ReferenceField& reference : references(op)) {
        words += "|" + nameOf(reference.value, doc);
        // A panel is chosen from a list of them: with another list, the row is another.
        if (std::holds_alternative<PanelId>(reference.value))
            for (const PanelId panel : doc.panels()) words += "," + std::to_string(panel.value) + doc.get(panel).name;
    }
    if (const Cut* cut = std::get_if<Cut>(&op)) words += cut->keep == Cut::Side::Left ? "|L" : "|R";
    if (const SetLength* set = std::get_if<SetLength>(&op)) words += "|keeps" + std::to_string(static_cast<int>(set->keeping));
    if (const SetLineLength* set = std::get_if<SetLineLength>(&op)) words += "|keeps" + std::to_string(static_cast<int>(set->keeping));
    if (const Mirror* mirror = std::get_if<Mirror>(&op)) words += mirror->appliedLast ? "|last" : "|inplace";
    if (const Instance* instance = std::get_if<Instance>(&op)) words += instance->mirrored ? "|mirrored" : "|plain";
    if (const Pleats* pleats = std::get_if<Pleats>(&op)) words += "|kind" + std::to_string(static_cast<int>(pleats->kind));
    return words;
}

} // namespace

void AttributeEditor::rebuildLayers(const Document& doc, const Result& shapes) {
    // Newest on top; a mirror applied last is on top of everything.
    std::vector<OpId> order = doc.operations(*panel_);
    std::ranges::reverse(order);
    std::ranges::stable_partition(order, [&](OpId op) { return appliedLast(doc.get(op)); });
    const std::vector<OpId> made = doc.operations(*panel_);  // oldest first: the order they are applied in
    // What each layer's problem is now, if it has one.
    std::vector<std::pair<OpId, QString>> problems;
    for (const Error& error : shapes.errors)
        if (const OpId* where = std::get_if<OpId>(&error.where); where && doc.contains(*where) && doc.panelOf(*where) == *panel_)
            problems.emplace_back(*where, QString::fromStdString(error.message));
    const auto problemOf = [&](OpId op) {
        for (const auto& [which, words] : problems)
            if (which == op) return words;
        return QString();
    };
    // A number does not say which operation it is: numbers start again in another pattern, and after an undo.
    // So each row's kind is part of what it was made from, or its fields would be read from another operation.
    std::string signature = std::to_string(panel_->value) + "@" + (viewed_ ? std::to_string(viewed_->value) : "-");
    for (const OpId op : order)
        signature += "," + std::to_string(op.value) + ":" + std::to_string(doc.get(op).index()) + (doc.enabled(op) ? "+" : "-") + (isOpen(op) ? "o" : "c") +
                     problemOf(op).toStdString() + choicesOf(doc.get(op), doc);
    if (signature != shownLayers_) {
        // Everything is made, laid out and then painted at once, so that the rows never show blank.
        page_->setUpdatesEnabled(false);
        shownLayers_ = signature;
        rows_.clear();
        made_ = made;
        onTop_.clear();
        for (const OpId op : order)
            if (appliedLast(doc.get(op))) onTop_.push_back(op);
        problems_ = problems;
        for (const QPointer<QPropertyAnimation>& slide : slides_)
            if (slide) slide->stop();  // its row is about to go
        slides_.clear();
        while (const QLayoutItem* item = layerRows_->takeAt(0)) {
            retire(item->widget());
            delete item;
        }
        openFields_.clear();
        const OpId base = made.empty() ? OpId{} : made.front();
        const auto indexOf = [&](OpId op) { return static_cast<int>(std::ranges::find(made, op) - made.begin()); };
        const int viewedIndex = viewed_ ? indexOf(*viewed_) : static_cast<int>(made.size());
        if (viewed_) {
            // Looking back: say so, and how to come back.
            auto* words = new QLabel("Showing an earlier step  ·  Esc shows all", layerPage_);
            words->setContentsMargins(6, 2, 2, 4);
            words->setStyleSheet(theme::textColour(theme::formula));
            layerRows_->addWidget(words);
        }
        for (const OpId op : order) {
            const OpData& operation = doc.get(op);
            const bool on = doc.enabled(op);
            const bool showsFields = isOpen(op);
            const int index = indexOf(op);
            const bool afterViewed = index > viewedIndex;  // left out of what the table shows now
            const QString problem = problemOf(op);
            // Every layer is a card: a little lighter when it shows its fields.
            auto* box = new QFrame(layerPage_);
            box->setObjectName(QString("layer%1").arg(op.value));
            box->setStyleSheet(cardStyle("#" + box->objectName(), showsFields, viewed_ && *viewed_ == op));
            auto* boxColumn = new QVBoxLayout(box);
            boxColumn->setContentsMargins(0, 0, 0, showsFields ? 8 : 0);
            boxColumn->setSpacing(4);
            // The icon and the name sit on a band a little darker than the card.
            auto* head = new QFrame(box);
            head->setObjectName("layerHead");
            head->setStyleSheet(QString("#layerHead { background: %1; border-radius: 5px; }").arg((showsFields ? theme::cardBandOpen : theme::cardBand).name()));
            auto* row = new QHBoxLayout(head);
            row->setContentsMargins(8, 2, 4, 2);
            row->setSpacing(4);
            boxColumn->addWidget(head);
            QToolButton* eye = op == base ? smallButton(Icon::Lock, theme::quiet, "The base shape", box)
                                          : smallButton(on ? Icon::Eye : Icon::EyeShut, on ? theme::text : theme::quiet, on ? "Switch off" : "Switch on", box);
            eye->setObjectName("eye");
            eye->setEnabled(op != base);
            connect(eye, &QToolButton::clicked, this, [this, op, on] { emit layerSwitched(op, !on); });
            const QColor colour = !problem.isEmpty() ? theme::error : appliedLast(operation) ? theme::symmetry : on && !afterViewed ? theme::text : theme::quiet;
            auto* name = new QPushButton(icon(iconOf(operation), colour), QString::fromUtf8(label(operation)), box);
            name->setObjectName("layerName");
            name->setFlat(true);
            name->setStyleSheet(QString("text-align: left; color: %1; %2").arg(colour.name(), on ? "" : "text-decoration: line-through;"));
            const QString how = "Click: close or open.  Alt+click: show the panel as it was at this step.  Drag: move the layer.";
            name->setToolTip(problem.isEmpty() ? how : problem + "\n" + how);
            // The name gives way before the buttons beside it, so a narrow dock needs no scroll bar.
            name->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            // Taken by its name and moved; the base shape and a mirror applied last stay where they are.
            if (op != base && !appliedLast(operation)) {
                name->setCursor(Qt::OpenHandCursor);
                name->installEventFilter(this);
            }
            connect(name, &QPushButton::clicked, this, [this, op] {
                if (QGuiApplication::keyboardModifiers() & Qt::AltModifier) viewStep(op);
                else toggleLayer(op);
            });
            // A layer with a problem has a warning sign where its value is, and says what is wrong in its
            // tooltip: its card keeps its height, so that no layer below it moves.
            auto* summary = new QLabel(box);
            summary->setObjectName("layerSummary");
            if (problem.isEmpty()) {
                summary->setText(summaryOf(operation, shapes));
                summary->setStyleSheet(summaryStyleOf(operation));
            } else {
                summary->setPixmap(icon(Icon::Problem, theme::error).pixmap(16, 16));
            }
            box->setToolTip(problem);
            rows_.push_back({op, box, name, summary});
            // The base shape stays first and stays.
            QToolButton* bin = smallButton(Icon::Delete, theme::quiet, "Remove this layer", box);
            bin->setObjectName("remove");
            bin->setEnabled(op != base);
            connect(bin, &QToolButton::clicked, this, [this, op] { removeLayer(op); });
            row->addWidget(name, 1);
            row->addWidget(summary);
            row->addWidget(bin);
            row->addWidget(eye);  // top right, where the eye of a layer is expected
            if (showsFields) {
                auto* grid = new QGridLayout();
                grid->setContentsMargins(26, 2, 8, 0);
                grid->setSpacing(4);
                grid->setColumnStretch(1, 1);  // what is chosen or typed has the room the names leave
                int line = 0;
                for (const ReferenceField& reference : references(operation)) {
                    grid->addWidget(new QLabel(QString::fromUtf8(reference.label), box), line, 0);
                    const QString used = QString::fromStdString(nameOf(reference.value, doc));
                    if (std::holds_alternative<PanelId>(reference.value)) {
                        // Any other panel can be chosen; one that would follow itself is refused when chosen.
                        auto* list = new QComboBox(box);
                        list->setObjectName("panelReference");
                        const PanelId own = *panel_;
                        int current = -1;
                        for (PanelId other : doc.panels()) {
                            if (other == own) continue;
                            if (Reference(other) == reference.value) current = list->count();
                            list->addItem(QString::fromStdString(doc.get(other).name), QVariant::fromValue(other.value));
                        }
                        if (current < 0) list->insertItem(0, used), current = 0;  // nothing chosen, or a panel removed
                        list->setCurrentIndex(current);
                        takeWheelOnlyWithFocus(*list);
                        fitItsPlace(*list);
                        const ReferenceId id = reference.id;
                        connect(list, &QComboBox::activated, this, [this, op, id, list](int chosen) {
                            const QVariant value = list->itemData(chosen);
                            if (!value.isValid()) return;
                            chooseFromDocument();
                            emit panelReferenceChosen(op, id, PanelId{value.toUInt()});
                        });
                        grid->addWidget(list, line++, 1);
                        continue;
                    }
                    // An edge, corner or line: clicking it chooses another on the table.
                    auto* what = new QPushButton(used, box);
                    what->setFlat(true);
                    what->setCursor(Qt::PointingHandCursor);
                    what->setToolTip(used + "\nClick, then click another on the table");
                    // A long name is cut off at the dock's edge (the tooltip has it all), not scrolled to.
                    what->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
                    what->setStyleSheet(QString("text-align: left; color: %1; text-decoration: underline;").arg(theme::seam.name()));
                    const ReferenceId id = reference.id;
                    connect(what, &QPushButton::clicked, this, [this, op, id] { emit referenceClicked(op, id); });
                    grid->addWidget(what, line++, 1);
                }
                // Settings that are one of a few choices.
                if (const Cut* cut = std::get_if<Cut>(&operation)) {
                    grid->addWidget(new QLabel("Keep", box), line, 0);
                    auto* keep = new QComboBox(box);
                    keep->setObjectName("keep");
                    keep->addItems({"left of the line", "right of the line"});
                    keep->setCurrentIndex(cut->keep == Cut::Side::Left ? 0 : 1);
                    takeWheelOnlyWithFocus(*keep);
                    fitItsPlace(*keep);
                    connect(keep, &QComboBox::activated, this, [this, op](int chosen) { chooseFromDocument(); emit cutSideChosen(op, chosen == 0 ? Cut::Side::Left : Cut::Side::Right); });
                    grid->addWidget(keep, line++, 1);
                }
                if (const SetLength* set = std::get_if<SetLength>(&operation)) {
                    // The ends of the edge are named by their corners, where the outline still has the edge: in
                    // few words in the list, which layer they come from in an entry's tooltip.
                    QString start = "start", end = "end", startInFull = "the start corner", endInFull = "the end corner";
                    const PanelId panel = doc.panelOf(op);
                    if (doc.contains(panel) && shapes[panel].contains(set->edge)) {
                        const Pattern& shape = shapes[panel];
                        const Edge& edge = shape.edge(set->edge);
                        const CornerRef& first = shape.vertices[edge.start].name;
                        const CornerRef& last = shape.vertices[edge.end].name;
                        startInFull = "the " + QString::fromStdString(nameOf(Reference(first), doc));
                        endInFull = "the " + QString::fromStdString(nameOf(Reference(last), doc));
                        start = QString::fromStdString(shortName(first, doc));
                        end = QString::fromStdString(shortName(last, doc));
                        // Two that are alike in few words, as two added points are, are told apart by their layers.
                        if (start == end) start = startInFull, end = endInFull;
                    }
                    grid->addWidget(new QLabel("Keeps", box), line, 0);
                    auto* keeps = new QComboBox(box);
                    keeps->setObjectName("keeps");
                    keeps->addItems({"both ends move evenly", start + " stays", end + " stays"});
                    keeps->setItemData(1, startInFull + " stays", Qt::ToolTipRole);
                    keeps->setItemData(2, endInFull + " stays", Qt::ToolTipRole);
                    keeps->setCurrentIndex(static_cast<int>(set->keeping));
                    takeWheelOnlyWithFocus(*keeps);
                    fitItsPlace(*keeps);
                    keeps->setToolTip("Which corner of the edge stays where it is while the edge gets its length. "
                                      "On a half panel mirrored across an edge, keep the corner on the mirror.");
                    connect(keeps, &QComboBox::activated, this, [this, op](int chosen) { chooseFromDocument(); emit lengthKeepingChosen(op, static_cast<SetLength::Keeping>(chosen)); });
                    grid->addWidget(keeps, line++, 1);
                }
                if (const SetLineLength* set = std::get_if<SetLineLength>(&operation)) {
                    grid->addWidget(new QLabel("Keeps", box), line, 0);
                    auto* keeps = new QComboBox(box);
                    keeps->setObjectName("keeps");
                    keeps->addItems({"both ends move evenly", "the start of the line stays", "the end of the line stays"});
                    keeps->setCurrentIndex(static_cast<int>(set->keeping));
                    takeWheelOnlyWithFocus(*keeps);
                    fitItsPlace(*keeps);
                    keeps->setToolTip("Which end of the line stays where it is while the distance between its ends is set.");
                    connect(keeps, &QComboBox::activated, this, [this, op](int chosen) { chooseFromDocument(); emit lengthKeepingChosen(op, static_cast<SetLength::Keeping>(chosen)); });
                    grid->addWidget(keeps, line++, 1);
                }
                if (const Pleats* pleats = std::get_if<Pleats>(&operation)) {
                    grid->addWidget(new QLabel("Kind", box), line, 0);
                    auto* kind = new QComboBox(box);
                    kind->setObjectName("pleatKind");
                    kind->addItems({"knife, towards the end", "knife, towards the start", "box"});
                    kind->setCurrentIndex(static_cast<int>(pleats->kind));
                    takeWheelOnlyWithFocus(*kind);
                    fitItsPlace(*kind);
                    kind->setToolTip("Knife pleats are all laid one way along the edge: towards its end or its start.\n"
                                     "A box pleat is two knife pleats laid away from each other, with a box between them.");
                    connect(kind, &QComboBox::activated, this, [this, op](int chosen) { chooseFromDocument(); emit pleatKindChosen(op, static_cast<Pleats::Kind>(chosen)); });
                    grid->addWidget(kind, line++, 1);
                    auto* underFolds = new QCheckBox("Sides under folds", box);
                    underFolds->setObjectName("sidesUnderFolds");
                    underFolds->setChecked(pleats->sidesUnderFolds);
                    underFolds->setToolTip("Ticked: knife pleats start with a face at one side and end where the last pleat's cloth comes out under its fold, "
                                           "at the other.\nSew that side to the face of a panel pleated the same way: the seam is hidden behind the fold.\n"
                                           "Unticked: they are spread evenly, half a face at each side.");
                    connect(underFolds, &QCheckBox::clicked, this, [this, op](bool ticked) { chooseFromDocument(); emit sidesUnderFoldsChanged(op, ticked); });
                    grid->addWidget(underFolds, line++, 0, 1, 2);
                }
                if (const Mirror* mirror = std::get_if<Mirror>(&operation)) {
                    auto* last = new QCheckBox("Applied last", box);
                    last->setObjectName("appliedLast");
                    last->setChecked(mirror->appliedLast);
                    last->setToolTip("Ticked: the mirror waits for every other step, so later edits stay symmetric.\n"
                                     "Unticked: it runs in its place, and later steps work on the whole panel.");
                    connect(last, &QCheckBox::clicked, this, [this, op](bool ticked) { chooseFromDocument(); emit mirrorLastChanged(op, ticked); });
                    grid->addWidget(last, line++, 0, 1, 2);
                }
                if (const Instance* instance = std::get_if<Instance>(&operation)) {
                    auto* mirrored = new QCheckBox("Mirrored", box);
                    mirrored->setObjectName("mirrored");
                    mirrored->setChecked(instance->mirrored);
                    mirrored->setToolTip("Follows the source flipped left to right, as the other sleeve does.");
                    connect(mirrored, &QCheckBox::clicked, this, [this, op](bool ticked) { chooseFromDocument(); emit instanceMirroredChanged(op, ticked); });
                    grid->addWidget(mirrored, line++, 0, 1, 2);
                }
                for (const Field& f : fields(operation)) {
                    grid->addWidget(new QLabel(QString::fromUtf8(f.label), box), line, 0);
                    auto* value = new ValueField(f.unit, box);
                    value->show(f.value, doc, shapes);
                    const FieldId id = f.id;
                    connect(value, &ValueField::typed, this, [this, op, id](const QString& text) { emit fieldTyped(op, id, text); });
                    connect(value, &ValueField::dragged, this,
                            [this, op, id](double number, session::DragPhase phase) { emit fieldDragged(op, id, number, phase); });
                    grid->addWidget(value, line++, 1);
                    openFields_.push_back({op, id, value});
                }
                boxColumn->addLayout(grid);
            }
            layerRows_->addWidget(box);
        }
        layerPage_->layout()->activate();
        page_->layout()->activate();
        page_->setUpdatesEnabled(true);
    } else {
        // Same rows: only the values change, and the open fields keep what is being typed.
        for (const OpenField& open : openFields_)
            if (doc.contains(open.layer)) open.value->show(fields(doc.get(open.layer))[open.id.index].value, doc, shapes);
        for (const LayerRow& row : rows_) {
            if (!doc.contains(row.layer) || !problemOf(row.layer).isEmpty()) continue;
            const QString words = summaryOf(doc.get(row.layer), shapes), style = summaryStyleOf(doc.get(row.layer));
            if (row.summary->text() != words) row.summary->setText(words);
            if (row.summary->styleSheet() != style) row.summary->setStyleSheet(style);
        }
    }
}

std::vector<OpId> AttributeEditor::layersShown() const {
    std::vector<OpId> shown;
    shown.reserve(rows_.size());
    for (const LayerRow& row : rows_) shown.push_back(row.layer);
    return shown;
}

// A list or a tick shows what was chosen at once, but a choice that would break the pattern is refused
// and the document stays as it was: then nothing that the rows are made from changes, and without this
// the list would go on showing the choice refused (Box, while the pleats stay knife pleats).
void AttributeEditor::chooseFromDocument() { shownLayers_.clear(); }

bool AttributeEditor::isOpen(OpId layer) const { return !std::ranges::contains(closed_, layer); }

void AttributeEditor::openLayer(OpId layer) {
    if (isOpen(layer)) return;
    toggleLayer(layer);
}

void AttributeEditor::toggleLayer(OpId layer) {
    if (isOpen(layer)) closed_.push_back(layer);
    else std::erase(closed_, layer);
    shownLayers_.clear();
    emit layerOpened();
}

void AttributeEditor::switchLayer(OpId layer, bool on) { emit layerSwitched(layer, on); }

void AttributeEditor::moveLayer(OpId layer, std::size_t to) { emit layerMoved(layer, to); }

void AttributeEditor::removeLayer(OpId layer) { emit layerRemoved(layer); }

QString AttributeEditor::problemShown(OpId layer) const {
    for (const auto& [which, words] : problems_)
        if (which == layer) return words;
    return {};
}

} // namespace twintailor::ui
