#include "twintailor/ui/AvatarDialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QPushButton>
#include <QSignalBlocker>
#include <array>

#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Expr.h"
#include "twintailor/core/Text.h"
#include "twintailor/core/Units.h"
#include "twintailor/sim/AvatarImport.h"
#include "twintailor/ui/ValueField.h"

namespace twintailor::ui {

namespace {

// 100 km: no body, and beyond it the numbers soon stop meaning anything.
constexpr double tooTall = 1e7_cm;

// The axes in the order they are offered, with their names for people.
struct Offered {
    Axis axis;
    const char* name;
};
constexpr std::array<Offered, 6> axes{
    {{Axis::Y, "Y"}, {Axis::Z, "Z"}, {Axis::X, "X"}, {Axis::MinusY, "-Y"}, {Axis::MinusZ, "-Z"}, {Axis::MinusX, "-X"}}};

Axis axisAt(const QComboBox* box) { return static_cast<Axis>(box->currentData().toInt()); }
void choose(QComboBox* box,
            Axis axis) {
    box->setCurrentIndex(box->findData(static_cast<int>(axis)));
}

}  // namespace

AvatarDialog::AvatarDialog(Vec3 fileSize,
                           const AvatarImport& guess,
                           QWidget* parent)
    : QDialog(parent), m_fileSize(fileSize), m_choice(guess) {
    setWindowTitle("Avatar");
    auto* rows = new QFormLayout(this);

    m_unit = new QComboBox(this);
    m_unit->setObjectName("avatarUnit");
    for (const sim::FileUnit& unit : sim::fileUnits) {
        m_unit->addItem(QString::fromUtf8(unit.name.data(), static_cast<qsizetype>(unit.name.size())), unit.cm);
    }
    m_scale = new ValueField(Unit::Fraction, this);
    m_scale->setObjectName("avatarScale");
    m_height = new ValueField(Unit::Length, this);
    m_height->setObjectName("avatarHeight");
    m_up = new QComboBox(this);
    m_up->setObjectName("avatarUp");
    for (const Offered& offered : axes) {
        m_up->addItem(offered.name, static_cast<int>(offered.axis));
    }
    choose(m_up, m_choice.up);
    m_facing = new QComboBox(this);
    m_facing->setObjectName("avatarFacing");
    listFacings();

    rows->addRow("File unit", m_unit);
    rows->addRow("Scale", m_scale);
    rows->addRow("Height", m_height);
    rows->addRow("Up", m_up);
    rows->addRow("Facing", m_facing);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    rows->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &AvatarDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &AvatarDialog::reject);
    // Enter is OK from the start, not the end of typing into a field.
    buttons->button(QDialogButtonBox::Ok)->setFocus();

    for (ValueField* field : {m_scale, m_height}) {
        connect(field, &ValueField::typed, this, [this, field](const QString& text) { take(field, text); });
        connect(field, &ValueField::dragged, this, [this, field](double value) { use(field, value); });
    }
    connect(m_unit, &QComboBox::currentIndexChanged, this, [this] {
        m_choice.unit = m_unit->currentData().toDouble();
        chosen();
    });
    connect(m_up, &QComboBox::currentIndexChanged, this, [this] {
        m_choice.up = axisAt(m_up);
        if (alongOneLine(m_choice.up, m_choice.facing)) {
            m_choice.facing = sim::usualFacing(m_choice.up);
        }
        listFacings();
        chosen();
    });
    connect(m_facing, &QComboBox::currentIndexChanged, this, [this] {
        m_choice.facing = axisAt(m_facing);
        chosen();
    });
    showChoice();
}

double AvatarDialog::fileHeight() const { return sim::along(m_fileSize, m_choice.up); }

void AvatarDialog::take(ValueField* field,
                        const QString& text) {
    const Document none;  // the numbers here are numbers: there are no parameters
    const std::variant<Expr, TextError> read = parseValue(text.toStdString(), field->unit(), none);
    if (const TextError* problem = std::get_if<TextError>(&read)) {
        field->refuse(QString::fromStdString(problem->message));
        return;
    }
    use(field, valueOf(std::get<Expr>(read), Result{}).value_or(0.0));
}

void AvatarDialog::use(ValueField* field,
                       double value) {
    const bool height = field == m_height;
    if (height && !(fileHeight() > 0.0)) {
        field->refuse("The body is flat this way up. Choose another up axis.");
        return;
    }
    // A height sets the scale: so many cm over what the file's unit alone would make it.
    const double rescale = height ? value / (fileHeight() * m_choice.unit) : value;
    if (!(rescale > 0.0) || !(fileHeight() * m_choice.unit * rescale <= tooTall)) {
        field->refuse(rescale > 0.0 ? "That is too large for a body. Type less." : "Type a number above 0.");
        return;
    }
    m_choice.rescale = rescale;
    chosen();
}

void AvatarDialog::chosen() {
    showChoice();
    emit changed(m_choice);
}

void AvatarDialog::showChoice() {
    for (ValueField* field : {m_scale, m_height}) {
        field->setModified(false);  // what is chosen replaces what was typed
    }
    m_scale->show(m_choice.rescale);
    m_height->show(fileHeight() * m_choice.cmPerUnit());
    const QSignalBlocker quiet(m_unit);
    m_unit->setCurrentIndex(m_unit->findData(m_choice.unit));
}

// The four ways a body can face with the chosen axis up.
void AvatarDialog::listFacings() {
    const QSignalBlocker quiet(m_facing);
    m_facing->clear();
    for (const Offered& offered : axes) {
        if (!alongOneLine(offered.axis, m_choice.up)) {
            m_facing->addItem(offered.name, static_cast<int>(offered.axis));
        }
    }
    choose(m_facing, m_choice.facing);
}

void AvatarDialog::accept() {
    if (auto* typing = qobject_cast<ValueField*>(focusWidget())) {
        typing->clearFocus();
    }
    if (m_scale->refused() || m_height->refused()) {
        return;
    }
    QDialog::accept();
}

}  // namespace twintailor::ui
