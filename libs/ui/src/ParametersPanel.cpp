#include "twintailor/ui/ParametersPanel.h"

#include <QFocusEvent>
#include <QGridLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QToolButton>
#include <QVBoxLayout>

#include "twintailor/core/Find.h"
#include "twintailor/ui/Theme.h"
#include "twintailor/ui/ValueField.h"
#include "Icons.h"
#include "Retire.h"

namespace twintailor::ui {

// A parameter's name: one too long for the box shows its start, not its end.
// Enter takes what was typed and Escape puts the name back; both leave the box,
// as in a value's field.
class NameField : public QLineEdit {
public:
    using QLineEdit::QLineEdit;

    // The name the document has: shown unless it is being typed over.
    void showName(const QString& name) {
        named_ = name;
        if (hasFocus()) return;
        setText(name);
        setCursorPosition(0);  // setText leaves it at the end, scrolled there
    }

protected:
    // What was typed is reported once, as the box loses the focus (editingFinished).
    void keyPressEvent(QKeyEvent* event) override {
        switch (event->key()) {
        case Qt::Key_Escape:
            setText(named_);
            setModified(false);
            [[fallthrough]];
        case Qt::Key_Return:
        case Qt::Key_Enter:
            clearFocus();
            event->accept();
            return;
        default: QLineEdit::keyPressEvent(event);
        }
    }
    void focusOutEvent(QFocusEvent* event) override {
        QLineEdit::focusOutEvent(event);
        if (event->reason() != Qt::PopupFocusReason) setCursorPosition(0);  // its menu works on what is selected
    }

private:
    QString named_;
};

ParametersPanel::ParametersPanel(QWidget* parent) : QWidget(parent) {
    setObjectName("parameters");
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(6, 4, 6, 6);
    auto* add = new QToolButton(this);
    add->setIcon(icon(Icon::Plus));
    add->setToolTip("Add a parameter");
    add->setAutoRaise(true);
    connect(add, &QToolButton::clicked, this, &ParametersPanel::addRequested);
    auto* top = new QHBoxLayout();
    top->addStretch(1);
    top->addWidget(add);
    column->addLayout(top);
    grid_ = new QGridLayout();
    grid_->setHorizontalSpacing(6);
    grid_->setVerticalSpacing(3);
    grid_->setColumnStretch(0, 1);
    column->addLayout(grid_);
    column->addStretch(1);
}

void ParametersPanel::show(const Document& doc, const Result& shapes) {
    const std::vector<Param> parameters = doc.parameters();
    // The rows are made again only when the list itself changed.
    bool same = parameters.size() == rows_.size();
    for (std::size_t i = 0; same && i < parameters.size(); ++i)
        same = rows_[i].parameter == parameters[i] && rows_[i].field->unit() == doc.get(parameters[i]).unit;
    if (!same) {
        while (const QLayoutItem* item = grid_->takeAt(0)) {
            retire(item->widget());
            delete item;
        }
        rows_.clear();
        int row = 0;
        for (const Param parameter : parameters) {
            auto* name = new NameField(this);
            name->setObjectName("parameterName");
            name->setFrame(false);
            connect(name, &QLineEdit::editingFinished, this, [this, parameter, name] {
                if (name->isModified()) emit renamed(parameter, name->text().trimmed());
                name->setModified(false);
            });
            auto* field = new ValueField(doc.get(parameter).unit, this);
            field->setMinimumWidth(96);
            connect(field, &ValueField::typed, this, [this, parameter](const QString& text) { emit valueTyped(parameter, text); });
            connect(field, &ValueField::dragged, this, [this, parameter](double value, session::DragPhase phase) { emit valueDragged(parameter, value, phase); });
            auto* bin = new QToolButton(this);
            bin->setObjectName("removeParameter");
            bin->setIcon(icon(Icon::Delete, theme::quiet));
            bin->setToolTip("Remove this parameter. Formulas that use it show a problem until they are changed.");
            bin->setAutoRaise(true);
            connect(bin, &QToolButton::clicked, this, [this, parameter] { remove(parameter); });
            auto* problem = new QLabel(this);
            problem->setWordWrap(true);
            problem->setStyleSheet(theme::textColour(theme::error));
            problem->hide();
            grid_->addWidget(name, row, 0);
            grid_->addWidget(field, row, 1);
            grid_->addWidget(bin, row, 2);
            grid_->addWidget(problem, row + 1, 0, 1, 3);
            rows_.push_back({parameter, name, field, problem});
            row += 2;
        }
    }
    for (const Row& row : rows_) {
        const QString name = QString::fromStdString(doc.get(row.parameter).name);
        row.name->showName(name);
        row.name->setToolTip(name + "\nThe name formulas use: letters, digits and underscores, starting with a letter.");
        row.field->show(doc.get(row.parameter).value, doc, shapes);
        QString words;
        for (const Error& error : shapes.errors)
            if (const Param* where = std::get_if<Param>(&error.where); where && *where == row.parameter) words = QString::fromStdString(error.message);
        row.problem->setText(words);
        row.problem->setVisible(!words.isEmpty());
    }
}

ValueField* ParametersPanel::field(Param parameter) const {
    const Row* row = findBy(rows_, parameter, &Row::parameter);
    return row ? row->field : nullptr;
}

QLineEdit* ParametersPanel::nameField(Param parameter) const {
    const Row* row = findBy(rows_, parameter, &Row::parameter);
    return row ? row->name : nullptr;
}

QString ParametersPanel::problemShown(Param parameter) const {
    const Row* row = findBy(rows_, parameter, &Row::parameter);
    return row ? row->problem->text() : QString();
}

void ParametersPanel::remove(Param parameter) { emit removeRequested(parameter); }

} // namespace twintailor::ui
