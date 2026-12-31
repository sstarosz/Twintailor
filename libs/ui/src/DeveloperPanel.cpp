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
#include <QSlider>
#include <QToolTip>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>
#include <span>
#include <vector>

#include "twintailor/render/SceneOf.h"
#include "twintailor/ui/Theme.h"

namespace twintailor::ui {

namespace {

// A colour for each part of a step, in cloth::StepPart's order, told apart on the dark panel. They mean
// nothing beyond this dock.
const std::array<QColor, cloth::stepParts> partColours{
    QColor{96, 110, 140},   // WeightAndAir
    QColor{255, 191, 69},   // Lengths
    QColor{57, 197, 187},   // Ground
    QColor{160, 130, 230},  // Sewing
    QColor{233, 99, 131},   // Repair
    QColor{120, 200, 120},  // NearCloth
    QColor{240, 140, 90},   // ClothOnCloth
    QColor{110, 170, 240},  // Protection
    QColor{130, 134, 142},  // Rest
};

const std::array<const char*, render::clothColourings> colouringNames{
    "Its fabric", "Length of its threads", "Sheared threads", "Bent", "Speed", "Pressed on", "Seams", "Near cloth"};

constexpr double aSixtieth = 1000.0 / 60.0;  // ms: a step that takes longer cannot keep up with the clock

QString milliseconds(double value) {
    return QString::fromStdString(value < 10.0 ? std::format("{:.2f} ms", value) : std::format("{:.1f} ms", value));
}

// What the two ends of the scale stand for, with their unit.
struct ScaleEnds {
    QString low, top;
};
ScaleEnds endsOf(render::ClothColouring colouring,
                 double top) {
    switch (colouring) {
    case render::ClothColouring::Length:
        return {QString::fromStdString(std::format("{:.2f} % shorter", 100.0 * top)),
                QString::fromStdString(std::format("{:.2f} % longer", 100.0 * top))};
    case render::ClothColouring::Sheared:
        return {"0",
                QString::fromStdString(std::format("turned by {:.2f} degrees", std::asin(std::min(top, 1.0)) * 180.0 / std::numbers::pi))};
    case render::ClothColouring::Bent: return {"flat", QString::fromStdString(std::format("bent round {:.2f} cm", 1.0 / top))};
    case render::ClothColouring::Speed: return {"0", QString::fromStdString(std::format("{:.1f} cm/s", top))};
    case render::ClothColouring::PressedOn: return {"free", QString::fromStdString(std::format("{:.1f} Pa", top))};
    case render::ClothColouring::Seams: return {"no seam", "shut, waiting, closing"};
    case render::ClothColouring::NearCloth: return {"no cloth near", "near, nearer than the fabrics need"};
    case render::ClothColouring::Fabric: break;
    }
    return {"", "The cloth has its own colours."};
}

// A strip of the colours of a scale, its low end on the left.
QPixmap stripOf(std::span<const render::Colour> scale,
                int width,
                int height) {
    QPixmap strip(width, height);
    QPainter painter(&strip);
    const auto colours = static_cast<int>(scale.size());
    for (int c = 0; c < colours; ++c) {
        const render::Colour& colour = scale[static_cast<std::size_t>(c)];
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
    // The step looked back at stands out; 0 steps back: none does.
    void showLookedAt(std::size_t stepsBack) {
        if (m_lookingBack != stepsBack) {
            m_lookingBack = stepsBack;
            update();
        }
    }
    void showSteps(std::vector<cloth::Diagnostics> steps,
                   std::vector<std::size_t> clothStarts) {
        m_steps = std::move(steps);
        m_clothStarts = std::move(clothStarts);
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
            for (std::size_t part = 0; part < cloth::stepParts; ++part) {
                const double height = m_steps[i].milliseconds[part] / top * area.height();
                if (height <= 0.0) {
                    continue;
                }
                painter.fillRect(QRectF(first + slot * static_cast<double>(i), bottom - height, std::max(slot, 1.0), height),
                                 partColours[part]);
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
        // Where each second of the cloth's time starts.
        painter.setPen(QPen(theme::quiet, 1.0));
        for (std::size_t i = 1; i < m_steps.size(); ++i) {
            const double second = std::floor(m_steps[i].seconds + 1e-9);
            if (second > std::floor(m_steps[i - 1].seconds + 1e-9) && m_steps[i].seconds >= m_steps[i - 1].seconds) {
                const double x = first + slot * static_cast<double>(i);
                painter.drawLine(QPointF(x, area.top()), QPointF(x, area.bottom()));
                painter.drawText(QPointF(x + 3.0, area.top() + 2.0 * fontMetrics().ascent() + 4.0), QString("%1 s").arg(second, 0, 'f', 0));
            }
        }
        if (m_lookingBack > 0 && m_lookingBack < m_steps.size()) {
            const double x = first + slot * (static_cast<double>(m_steps.size() - 1 - m_lookingBack) + 0.5);
            painter.setPen(QPen(theme::text, 2.0));
            painter.drawLine(QPointF(x, area.top()), QPointF(x, area.bottom()));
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
        if (const cloth::Diagnostics* const step = stepAt(event->position())) {
            QToolTip::showText(event->globalPosition().toPoint(), textOf(*step) + "\nClick to copy this.", this);
        } else {
            QToolTip::hideText();
        }
    }
    void mousePressEvent(QMouseEvent* event) override {
        if (const cloth::Diagnostics* const step = stepAt(event->position()); step && event->button() == Qt::LeftButton) {
            QApplication::clipboard()->setText(textOf(*step));
            QToolTip::showText(event->globalPosition().toPoint(), "Copied.", this);
        }
    }

private:
    // The step whose bar is at that place; none where no bar is.
    const cloth::Diagnostics* stepAt(QPointF place) const {
        const QRectF area = plotArea();
        const double slot = area.width() / static_cast<double>(session::FrameTimes::keptSteps);
        const double fromRight = (area.right() - place.x()) / slot;
        if (fromRight < 0.0 || fromRight >= static_cast<double>(m_steps.size())) {
            return nullptr;
        }
        return &m_steps[m_steps.size() - 1 - static_cast<std::size_t>(fromRight)];
    }
    static QString textOf(const cloth::Diagnostics& step) {
        QString text = QString("Step of %1, to the cloth's time %2 s").arg(milliseconds(step.whole())).arg(step.seconds, 0, 'f', 3);
        for (std::size_t part = 0; part < cloth::stepParts; ++part) {
            text += QString("\n%1  %2")
                        .arg(QString::fromUtf8(cloth::nameOf(static_cast<cloth::StepPart>(part))), milliseconds(step.milliseconds[part]));
        }
        return text + "\n" + QString::fromStdString(session::FrameTimes::looked(step));
    }
    QRectF plotArea() const {
        const double scale = fontMetrics().horizontalAdvance("100.0 ms") + 8.0;
        return {scale, 8.0, std::max(1.0, width() - scale - 4.0), std::max(1.0, height() - 16.0)};
    }
    // The height of the chart: room for a sixtieth of a second and for the slowest step kept.
    double topMilliseconds() const {
        double slowest = aSixtieth * 1.25;
        for (const cloth::Diagnostics& step : m_steps) {
            slowest = std::max(slowest, step.whole() * 1.05);
        }
        return slowest;
    }
    std::vector<cloth::Diagnostics> m_steps;
    std::vector<std::size_t> m_clothStarts;  // where in m_steps another cloth starts
    std::size_t m_lookingBack = 0;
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
    m_past = new QSlider(Qt::Horizontal, this);
    m_past->setObjectName("pastSteps");
    m_past->setToolTip("Shows the cloth as it was after each of the last steps kept, with its time. Looking back changes nothing:\n"
                       "the next step shows the cloth as it is again.");
    m_past->setEnabled(false);
    connect(m_past, &QSlider::valueChanged, this,
            [this](int value) { emit lookBackAsked(static_cast<std::size_t>(m_past->maximum() - value)); });
    column->addWidget(m_past);

    auto* side = new QVBoxLayout;
    across->addLayout(side);
    auto* table = new QGridLayout;
    table->setHorizontalSpacing(12);
    table->setVerticalSpacing(2);
    table->addWidget(quiet("Part of a step", this), 0, 0);
    table->addWidget(quiet("mean", this), 0, 1, Qt::AlignRight);
    table->addWidget(quiet("1 in 20 over", this), 0, 2, Qt::AlignRight);
    table->addWidget(quiet("share", this), 0, 3, Qt::AlignRight);
    const auto row = [&](int at, QWidget* name, std::optional<QColor> colour) {
        Row made{.name = new QWidget(this), .mean = new QLabel(this), .slowest = new QLabel(this), .share = new QLabel(this)};
        auto* line = new QHBoxLayout(made.name);
        line->setContentsMargins(0, 0, 0, 0);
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
    // The top of the bars first, as they stand.
    int at = 1;
    for (std::size_t part = cloth::stepParts; part-- > 0;) {
        const QString name = QString::fromUtf8(cloth::nameOf(static_cast<cloth::StepPart>(part)));
        m_rows[part] = row(at++, new QLabel(name, this), partColours[part]);
        m_rows[part].name->setObjectName(QString("part: %1").arg(name));
    }
    m_whole = row(at, new QLabel("Whole step", this), std::nullopt);
    table->setColumnStretch(0, 1);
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
    auto* oneStep = new QPushButton("One step", this);
    oneStep->setObjectName("oneStep");
    oneStep->setToolTip("The cloth goes one step of a sixtieth of a second on and stands: to look at what a step does.");
    connect(oneStep, &QPushButton::clicked, this, [this] { emit stepsAsked(0.0); });
    auto* oneSecond = new QPushButton("One second", this);
    oneSecond->setObjectName("oneSecond");
    oneSecond->setToolTip("The cloth goes one second of its time on, step by step, and stands. Pause stops it before.");
    connect(oneSecond, &QPushButton::clicked, this, [this] { emit stepsAsked(1.0); });
    auto* buttons = new QHBoxLayout;
    buttons->addWidget(oneStep);
    buttons->addWidget(oneSecond);
    buttons->addWidget(copy);
    buttons->addWidget(reset);
    buttons->addStretch(1);
    side->addLayout(buttons);

    // What the cloth is coloured by in 3D, and its scale.
    auto* colouring = new QHBoxLayout;
    colouring->addWidget(quiet("Colour the cloth by", this));
    m_watch = new QComboBox(this);
    m_watch->setObjectName("watch");
    for (const char* const name : colouringNames) {
        m_watch->addItem(name);
    }
    m_watch->setToolTip(
        "Colours the cloth in 3D by how far it is from how it was cut, or by how fast it moves. The scale names what its ends\n"
        "stand for: the most on the cloth now. Length: blue where warp or weft is shorter, grey where it is as cut, red where\n"
        "it is longer. Sheared: from blue (not at all) to red, where warp and weft are turned against each other.\n"
        "Bent: red where the cloth is bent most sharply, more or less than a crease is cut; the scale gives the radius.\n"
        "Speed: red where the cloth moves fastest. Cloth at rest is all blue.\n"
        "Pressed on: red where the floor or the avatar presses hardest on the cloth, blue where nothing carries it, purple where "
        "it is held between two parts of the avatar.\n"
        "Seams: green where a seam is shut and both panels are one cloth, light blue where it is still drawn together, red where it\n"
        "waits because both sides are held or frozen. Only light blue costs time in a step.\n"
        "Near cloth: yellow where other cloth, or the cloth itself, is near, red where it is nearer than the two fabrics need\n"
        "between them. It does not say that one presses on the other: nothing is done with it yet.");
    connect(m_watch, &QComboBox::activated, this,
            [this](int chosen) { emit colouringChosen(static_cast<render::ClothColouring>(chosen)); });
    colouring->addWidget(m_watch, 1);
    side->addLayout(colouring);
    auto* scale = new QHBoxLayout;
    m_scaleLow = quiet({}, this);
    m_scaleStrip = new QLabel(this);
    scale->addWidget(m_scaleLow);
    scale->addWidget(m_scaleStrip);
    m_scale = quiet({}, this);
    m_scale->setObjectName("watchScale");
    scale->addWidget(m_scale, 1);
    side->addLayout(scale);
    side->addStretch(1);
}

void DeveloperPanel::showScale(render::ClothColouring colouring,
                               double top) {
    const ScaleEnds ends = endsOf(colouring, top);
    if (m_scale->text() == ends.top && m_scaleLow->text() == ends.low) {
        return;
    }
    m_scale->setText(ends.top);
    m_scaleLow->setText(ends.low);
    m_scaleStrip->setVisible(colouring != render::ClothColouring::Fabric);
    m_scaleStrip->setPixmap(colouring == render::ClothColouring::Length  ? stripOf(render::shorterToLonger, 120, 10)
                            : colouring == render::ClothColouring::Seams ? stripOf(render::ofSewing, 120, 10)
                            : colouring == render::ClothColouring::NearCloth ? stripOf(render::ofNearness, 120, 10)
                                                                         : stripOf(render::heat, 120, 10));
}

void DeveloperPanel::showPast(std::size_t kept,
                              std::size_t lookingBack) {
    const QSignalBlocker quietly(m_past);
    const int last = static_cast<int>(std::max<std::size_t>(kept, 1) - 1);
    m_past->setEnabled(kept > 1);
    m_past->setRange(0, last);
    if (!m_past->isSliderDown()) {
        m_past->setValue(last - static_cast<int>(lookingBack));
    }
    m_chart->showLookedAt(lookingBack);
}

render::ClothColouring DeveloperPanel::chosenColouring() const { return static_cast<render::ClothColouring>(m_watch->currentIndex()); }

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
    for (std::size_t part = 0; part < cloth::stepParts; ++part) {
        show(m_rows[part], times.of(static_cast<cloth::StepPart>(part)));
    }
    show(m_whole, whole);
    const std::vector<cloth::Diagnostics> steps = times.steps();
    if (steps.empty()) {
        m_latest->setText("No cloth steps yet.");
    } else {
        const cloth::Diagnostics& last = steps.back();
        m_latest->setText(
            (cloth ? QString::fromStdString(std::format("Cloth's time {:.3f} s, step {}. ", cloth->seconds, cloth->steps)) : QString()) +
            "Latest step: " + QString::fromStdString(session::FrameTimes::looked(last)) + ".");
    }
    m_report = times.report(cloth);
}

}  // namespace twintailor::ui
