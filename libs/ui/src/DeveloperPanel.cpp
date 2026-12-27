#include "twintailor/ui/DeveloperPanel.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QToolTip>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <format>
#include <vector>

#include "twintailor/render/SceneOf.h"
#include "twintailor/ui/Theme.h"

namespace twintailor::ui {

namespace {

// A colour for each part of a step, in sim::StepPart's order, told apart on the dark panel. They mean
// nothing beyond this dock.
const std::array<QColor, sim::stepParts> partColours{
    QColor{130, 134, 142},  // Start
    QColor{150, 52, 58},    // Boxes
    QColor{255, 118, 108},  // Search
    QColor{255, 178, 170},  // Order
    QColor{112, 58, 66},    // Room
    QColor{190, 100, 35},   // Crossings
    QColor{255, 190, 130},  // MoveOut
    QColor{96, 110, 140},   // Move
    QColor{191, 158, 242},  // Bends
    QColor{255, 191, 69},   // Edges
    QColor{198, 226, 92},   // Folds
    QColor{70, 120, 215},   // Stitches
    QColor{150, 195, 255},  // Layers
    QColor{200, 222, 255},  // Front
    QColor{185, 85, 145},   // StayInRoom
    QColor{255, 170, 222},  // PushApart
    QColor{30, 145, 135},   // Body
    QColor{125, 228, 218},  // Friction
    QColor{60, 165, 95},    // Speed
    QColor{150, 232, 172},  // SlowBending
    QColor{205, 246, 215},  // Turning
    QColor{200, 190, 150},  // Seams and hand-out
};
// Of each of sim::stepGroups, its parts together.
const std::array<QColor, sim::stepGroups.size()> groupColours{
    QColor{226, 82, 78},    // the search
    QColor{240, 140, 60},   // untangling
    QColor{255, 191, 69},   // the shape
    QColor{115, 173, 255},  // stitches
    QColor{242, 128, 199},  // cloth off cloth
    QColor{57, 197, 187},   // body and floor
    QColor{110, 214, 140},  // speed
};

std::size_t indexOf(const sim::StepGroup& group) { return static_cast<std::size_t>(&group - sim::stepGroups.data()); }

constexpr double aSixtieth = 1000.0 / 60.0;  // ms: a step that takes longer cannot keep up with the clock

QString milliseconds(double value) {
    return QString::fromStdString(value < 10.0 ? std::format("{:.2f} ms", value) : std::format("{:.1f} ms", value));
}

// 41200 as "41,200".
QString count(std::size_t value) {
    QString digits = QString::number(value);
    for (qsizetype at = digits.size() - 3; at > 0; at -= 3) {
        digits.insert(at, ',');
    }
    return digits;
}

// The hottest colour's meaning, with its unit.
QString topText(sim::Watched what,
                double top) {
    switch (what) {
    case sim::Watched::PairsLookedAt: return QString("%1 pairs").arg(count(static_cast<std::size_t>(std::lround(top))));
    case sim::Watched::PushedOffCloth:
    case sim::Watched::PushedOutOfBody: return QString::fromStdString(std::format("{:.2f} cm in a step", top));
    case sim::Watched::Stretch: return QString::fromStdString(std::format("{:.0f} % longer", 100.0 * top));
    case sim::Watched::Tangled: return "tangled";
    case sim::Watched::Nothing: break;
    }
    return {};
}

// A strip of the colours of heat, coolest on the left.
QPixmap heatStrip(int width,
                  int height) {
    QPixmap strip(width, height);
    QPainter painter(&strip);
    const auto colours = static_cast<int>(render::heat.size());
    for (int c = 0; c < colours; ++c) {
        const render::Colour& colour = render::heat[static_cast<std::size_t>(c)];
        painter.fillRect(QRect(c * width / colours, 0, (c + 1) * width / colours - c * width / colours, height),
                         QColor::fromRgbF(colour.red, colour.green, colour.blue));
    }
    return strip;
}

QLabel* quiet(const QString& text,
              QWidget* parent) {
    auto* label = new QLabel(text, parent);
    label->setStyleSheet(theme::textColour(theme::quiet));
    return label;
}

}  // namespace

// The kept steps as bars, oldest on the left, each made of its parts from the bottom up in StepPart's order.
// A line marks a sixtieth of a second. The bar under the pointer gives that step's parts as a tooltip.
class StepChart : public QWidget {
public:
    explicit StepChart(QWidget* parent) : QWidget(parent) {
        setObjectName("stepChart");
        setMouseTracking(true);
        setMinimumSize(300, 140);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }
    void showSteps(std::vector<sim::StepTimes> steps,
                   std::vector<std::size_t> clothStarts) {
        m_steps = std::move(steps);
        m_clothStarts = std::move(clothStarts);
        update();
    }
    // Whether a group's parts are told apart, or stand as one.
    void showParts(const sim::StepGroup& group,
                   bool shown) {
        m_opened[indexOf(group)] = shown;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.fillRect(rect(), theme::field);
        const QRectF area = plotArea();
        const double top = topMilliseconds();
        const double slot = area.width() / static_cast<double>(session::FrameTimes::keptSteps);
        // The newest step stands at the right edge: five seconds of steps fill the width.
        const double first = area.right() - slot * static_cast<double>(m_steps.size());
        for (std::size_t i = 0; i < m_steps.size(); ++i) {
            double bottom = area.bottom();
            for (std::size_t part = 0; part < sim::stepParts; ++part) {
                const double height = m_steps[i].milliseconds[part] / top * area.height();
                if (height <= 0.0) {
                    continue;
                }
                painter.fillRect(QRectF(first + slot * static_cast<double>(i), bottom - height, std::max(slot, 1.0), height),
                                 colourOf(part));
                bottom -= height;
            }
        }
        // Where another cloth starts: another sample, the cloth dropped and draped again, or carried over an edit.
        painter.setPen(QPen(theme::text, 1.5));
        for (const std::size_t start : m_clothStarts) {
            const double x = first + slot * static_cast<double>(start);
            painter.drawLine(QPointF(x, area.top()), QPointF(x, area.bottom()));
            painter.drawText(QPointF(x + 3.0, area.top() + fontMetrics().ascent()), "new cloth");
        }
        // A sixtieth of a second, and the scale.
        painter.setPen(QPen(theme::text, 1.0, Qt::DashLine));
        const double sixtieth = area.bottom() - aSixtieth / top * area.height();
        painter.drawLine(QPointF(area.left(), sixtieth), QPointF(area.right(), sixtieth));
        painter.setPen(theme::quiet);
        painter.drawText(QRectF(0.0, sixtieth - 8.0, area.left() - 4.0, 16.0), Qt::AlignRight | Qt::AlignVCenter, "16.7 ms");
        painter.drawText(QRectF(0.0, area.top() - 8.0, area.left() - 4.0, 16.0), Qt::AlignRight | Qt::AlignVCenter, milliseconds(top));
        if (m_steps.empty()) {
            painter.drawText(area, Qt::AlignCenter, "No cloth steps yet: press Play.");
        }
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        const QRectF area = plotArea();
        const double slot = area.width() / static_cast<double>(session::FrameTimes::keptSteps);
        const double fromRight = (area.right() - event->position().x()) / slot;
        if (fromRight < 0.0 || fromRight >= static_cast<double>(m_steps.size())) {
            QToolTip::hideText();
            return;
        }
        const sim::StepTimes& step = m_steps[m_steps.size() - 1 - static_cast<std::size_t>(fromRight)];
        QString text = QString("Step of %1").arg(milliseconds(step.whole()));
        for (std::size_t part = 0; part < sim::stepParts; ++part) {
            const sim::StepGroup* group = sim::groupOf(static_cast<sim::StepPart>(part));
            if (group && group->first == static_cast<sim::StepPart>(part) && step.of(*group) > 0.0) {
                text += QString("\n%1  %2").arg(QString::fromUtf8(group->name), milliseconds(step.of(*group)));
            }
            if (step.milliseconds[part] > 0.0 && !isPutAway(part)) {
                text += QString("\n%1%2  %3")
                            .arg(group ? "    " : "", QString::fromUtf8(sim::nameOf(static_cast<sim::StepPart>(part))),
                                 milliseconds(step.milliseconds[part]));
            }
        }
        QToolTip::showText(event->globalPosition().toPoint(), text, this);
    }

private:
    bool isPutAway(std::size_t part) const {
        const sim::StepGroup* group = sim::groupOf(static_cast<sim::StepPart>(part));
        return group != nullptr && !m_opened[indexOf(*group)];
    }
    QColor colourOf(std::size_t part) const {
        const sim::StepGroup* group = sim::groupOf(static_cast<sim::StepPart>(part));
        return group && !m_opened[indexOf(*group)] ? groupColours[indexOf(*group)] : partColours[part];
    }
    QRectF plotArea() const {
        const double scale = fontMetrics().horizontalAdvance("100.0 ms") + 8.0;
        return {scale, 8.0, std::max(1.0, width() - scale - 4.0), std::max(1.0, height() - 16.0)};
    }
    // The height of the chart: room for a sixtieth of a second and for the slowest step kept.
    double topMilliseconds() const {
        double slowest = aSixtieth * 1.25;
        for (const sim::StepTimes& step : m_steps) {
            slowest = std::max(slowest, step.whole() * 1.05);
        }
        return slowest;
    }
    std::vector<sim::StepTimes> m_steps;
    std::vector<std::size_t> m_clothStarts;               // where in m_steps another cloth starts
    std::array<bool, sim::stepGroups.size()> m_opened{};  // of each group, whether its parts are told apart
};

DeveloperPanel::DeveloperPanel(QWidget* parent) : QWidget(parent) {
    setObjectName("developer");
    // Laid out across: the frames and the chart of the steps on the left, as long as there is room for, and the
    // table of the parts beside it.
    auto* across = new QHBoxLayout(this);
    across->setContentsMargins(8, 6, 8, 6);
    across->setSpacing(16);
    auto* column = new QVBoxLayout;
    across->addLayout(column, 1);
    m_frames = new QLabel(this);
    m_frames->setObjectName("frameTimes");
    m_frames->setWordWrap(true);
    m_frames->setTextInteractionFlags(Qt::TextSelectableByMouse);
    column->addWidget(m_frames);
    column->addWidget(quiet("Cloth steps, the last five seconds:", this));
    m_chart = new StepChart(this);
    column->addWidget(m_chart, 1);

    auto* side = new QVBoxLayout;
    across->addLayout(side);
    auto* table = new QGridLayout;
    table->setHorizontalSpacing(12);
    table->setVerticalSpacing(2);
    table->addWidget(quiet("Part of a step", this), 0, 0);
    table->addWidget(quiet("mean", this), 0, 1, Qt::AlignRight);
    table->addWidget(quiet("1 in 20 over", this), 0, 2, Qt::AlignRight);
    table->addWidget(quiet("share", this), 0, 3, Qt::AlignRight);
    const auto row = [&](int at, QWidget* name, std::optional<QColor> colour, int inset = 0) {
        Row made{.name = new QWidget(this), .mean = new QLabel(this), .slowest = new QLabel(this), .share = new QLabel(this)};
        auto* line = new QHBoxLayout(made.name);
        line->setContentsMargins(inset, 0, 0, 0);
        line->setSpacing(8);
        auto* swatch = new QLabel(made.name);
        swatch->setFixedSize(10, 10);
        if (colour) {
            swatch->setStyleSheet(QString("background: %1;").arg(colour->name()));
        }
        line->addWidget(swatch);
        line->addWidget(name);
        line->addStretch(1);
        table->addWidget(made.name, at, 0);
        table->addWidget(made.mean, at, 1, Qt::AlignRight);
        table->addWidget(made.slowest, at, 2, Qt::AlignRight);
        table->addWidget(made.share, at, 3, Qt::AlignRight);
        return made;
    };
    // The top of the bars first, as they stand. A group is one row, a click on it shows its parts under it.
    std::array<QPushButton*, sim::stepGroups.size()> folds{};
    int at = 1;
    for (std::size_t part = sim::stepParts; part-- > 0;) {
        const auto which = static_cast<sim::StepPart>(part);
        const sim::StepGroup* group = sim::groupOf(which);
        if (group && group->last == which) {
            auto* fold = new QPushButton(this);
            fold->setObjectName(QString("fold: %1").arg(QString::fromUtf8(group->name)));
            fold->setToolTip("Shows or puts away its parts, here and in the chart.");
            fold->setCheckable(true);
            fold->setStyleSheet(
                "QPushButton, QPushButton:hover, QPushButton:checked { border: none; padding: 0; margin: 0; min-width: 0; background: transparent; text-align: left; }");
            folds[indexOf(*group)] = fold;
            m_groups[indexOf(*group)] = row(at++, fold, groupColours[indexOf(*group)]);
        }
        constexpr int insetOfAPart = 18;  // pixels: its colour stands under its group's name
        m_rows[part] = row(at++, new QLabel(QString::fromUtf8(sim::nameOf(which)), this), partColours[part], group ? insetOfAPart : 0);
        m_rows[part].name->setObjectName(QString("part: %1").arg(QString::fromUtf8(sim::nameOf(which))));
    }
    m_whole = row(at, new QLabel("Whole step", this), std::nullopt);
    table->setColumnStretch(0, 1);
    for (const sim::StepGroup& group : sim::stepGroups) {
        QPushButton* fold = folds[indexOf(group)];
        const auto showParts = [this, fold, &group](bool shown) {
            fold->setText(QString::fromUtf8(group.name) + (shown ? "  ▾" : "  ▸"));
            for (auto part = static_cast<std::size_t>(group.first); part <= static_cast<std::size_t>(group.last); ++part) {
                const Row& of = m_rows[part];
                for (QWidget* widget :
                     {of.name, static_cast<QWidget*>(of.mean), static_cast<QWidget*>(of.slowest), static_cast<QWidget*>(of.share)}) {
                    widget->setVisible(shown);
                }
            }
            m_chart->showParts(group, shown);
        };
        connect(fold, &QPushButton::toggled, this, showParts);
        showParts(false);
    }
    side->addLayout(table);

    m_latest = quiet({}, this);
    m_latest->setObjectName("latestStep");
    m_latest->setWordWrap(true);
    side->addWidget(m_latest);
    auto* copy = new QPushButton("Copy as text", this);
    copy->setObjectName("copyTimes");
    copy->setToolTip("Puts the frames and every part of the cloth's steps on the clipboard, as lines of text.");
    connect(copy, &QPushButton::clicked, this, [this] { QApplication::clipboard()->setText(QString::fromStdString(m_report)); });
    auto* reset = new QPushButton("Reset", this);
    reset->setObjectName("resetTimes");
    reset->setToolTip("Forgets the frames and steps kept so far, to time a new case from nothing.");
    connect(reset, &QPushButton::clicked, this, &DeveloperPanel::resetAsked);
    auto* buttons = new QHBoxLayout;
    buttons->addWidget(copy);
    buttons->addWidget(reset);
    buttons->addStretch(1);
    side->addLayout(buttons);

    // What the cloth is coloured by in 3D, and its scale.
    auto* colouring = new QHBoxLayout;
    colouring->addWidget(quiet("Colour the cloth by", this));
    m_watch = new QComboBox(this);
    m_watch->setObjectName("watch");
    for (std::size_t what = 0; what < sim::watchedKinds; ++what) {
        m_watch->addItem(QString::fromUtf8(sim::nameOf(static_cast<sim::Watched>(what))));
    }
    m_watch->setToolTip(
        "Colours the cloth in 3D by what each step does to each particle, from blue (nothing) to red (the most of any).\n"
        "Pairs looked at: how many pairs of cloth near cloth the search put it in. Pushed off cloth, pushed out of the body: how far,\n"
        "in all, over a step. Stretch: its most stretched side, red from 10 % on. Tangled: cloth that goes through cloth.\n"
        "Paused, it shows what the latest step did.");
    connect(m_watch, &QComboBox::activated, this, [this](int chosen) { emit watchChosen(static_cast<sim::Watched>(chosen)); });
    colouring->addWidget(m_watch, 1);
    side->addLayout(colouring);
    auto* scale = new QHBoxLayout;
    auto* strip = new QLabel(this);
    strip->setPixmap(heatStrip(120, 10));
    scale->addWidget(quiet("0", this));
    scale->addWidget(strip);
    m_scale = quiet({}, this);
    m_scale->setObjectName("watchScale");
    scale->addWidget(m_scale, 1);
    side->addLayout(scale);
    side->addStretch(1);
}

void DeveloperPanel::showScale(sim::Watched watching,
                               double top) {
    const QString text = watching == sim::Watched::Nothing ? QString("The cloth has its own colours.") : topText(watching, top);
    if (m_scale->text() != text) {
        m_scale->setText(text);
    }
}

sim::Watched DeveloperPanel::chosenWatch() const { return static_cast<sim::Watched>(m_watch->currentIndex()); }

void DeveloperPanel::showTimes(const session::FrameTimes& times,
                               const std::optional<session::FrameTimes::Cloth>& cloth) {
    m_frames->setText(QString::fromStdString(times.text(cloth)));
    m_chart->showSteps(times.steps(), times.clothStarts());
    const session::FrameTimes::Times whole = times.ofSteps();
    const auto show = [&](const Row& row, const session::FrameTimes::Times& t) {
        const bool any = t.count > 0;
        row.mean->setText(any ? milliseconds(t.mean) : "–");
        row.slowest->setText(any ? milliseconds(t.slowest) : "–");
        row.share->setText(any && whole.mean > 0.0 ? QString("%1 %").arg(100.0 * t.mean / whole.mean, 0, 'f', 0) : "–");
    };
    for (std::size_t part = 0; part < sim::stepParts; ++part) {
        show(m_rows[part], times.of(static_cast<sim::StepPart>(part)));
    }
    for (const sim::StepGroup& group : sim::stepGroups) {
        show(m_groups[indexOf(group)], times.of(group));
    }
    show(m_whole, whole);
    const std::vector<sim::StepTimes> steps = times.steps();
    if (steps.empty()) {
        m_latest->setText("No cloth steps yet.");
    } else {
        const sim::StepTimes& last = steps.back();
        m_latest->setText(QString("Latest step: %1 particles, %2 sub-steps, %3 pairs of cloth near cloth looked at, %4 particles tangled.")
                              .arg(count(last.particles))
                              .arg(last.substeps)
                              .arg(count(last.pairsLookedAt))
                              .arg(count(last.tangled)));
    }
    m_report = times.report(cloth);
}

}  // namespace twintailor::ui
