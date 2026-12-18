#pragma once
// Private to the library: the box a parameter, a measurement or a layer is named in.
//
//   auto* name = new NameField(this);
//   name->showName(QString::fromStdString(doc.get(parameter).name));
//   connect(name, &QLineEdit::editingFinished, ...);  // typed, if isModified()

#include <QFocusEvent>
#include <QKeyEvent>
#include <QLineEdit>
#include <QString>

namespace twintailor::ui {

// A name in a dock: one too long for the box shows its start, not its end.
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

} // namespace twintailor::ui
