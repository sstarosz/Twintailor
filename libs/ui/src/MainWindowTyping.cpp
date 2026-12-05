// What is typed: taken before anything else is done, read as a value, and shown
// as it is typed where it is a length typed on the table.

#include "twintailor/ui/MainWindow.h"

#include <QApplication>
#include <QLineEdit>

#include "twintailor/core/Text.h"
#include "twintailor/ui/TableView.h"
#include "twintailor/ui/ValueField.h"

namespace twintailor::ui {

// A button of a dock or of the toolbar takes no focus, so a click on it would leave the field
// typed in as it is, and change the pattern under it.
bool MainWindow::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::MouseButtonPress && !failed_ && !QApplication::activePopupWidget()) {  // a field's own menu leaves it
        const auto* typing = qobject_cast<QLineEdit*>(QApplication::focusWidget());
        const auto* pressed = qobject_cast<QWidget*>(watched);
        // The length bar and the pleats card are left as they are: leaving them is for them to decide.
        const bool onACard = typing && (typing == table_->lengthEditor() || table_->pleatsCard()->isAncestorOf(typing));
        if (typing && pressed && typing->window() == this && !onACard && pressed != typing && !typing->isAncestorOf(pressed))
            takeWhatIsTyped();
    }
    return QMainWindow::eventFilter(watched, event);
}

bool MainWindow::takeWhatIsTyped() {
    if (table_->lengthEditor() && !table_->lengthCard()->problem().isEmpty()) {
        say(QString("The length being typed cannot be used (%1). Correct it or press Esc, then try again.").arg(table_->lengthCard()->problem()), true);
        return false;
    }
    auto* typing = qobject_cast<QLineEdit*>(QApplication::focusWidget());
    // The length bar and the pleats card on the table show what is typed in them already.
    if (!typing || typing == table_->lengthEditor() || table_->pleatsCard()->isAncestorOf(typing)) return true;
    const std::uint64_t before = problemsSaid_;
    typing->clearFocus();
    return problemsSaid_ == before;
}

void MainWindow::typed(OpId layer, FieldId id, const QString& text, ValueField* field) {
    if (!session_.document().contains(layer)) return;
    if (const std::optional<Expr> value = read(text, unitOf(layer, id), field)) answer(session_.run(session::SetField{session::OperationField{layer, id}, *value}), field);
}

void MainWindow::typed(const session::PanelField& place, const QString& text, ValueField* field) {
    if (!session_.document().contains(place.panel)) return;
    ValueField* marked = selected() == place.panel ? field : nullptr;  // by now the field may show another panel
    if (const std::optional<Expr> value = read(text, field->unit(), marked)) answer(session_.run(session::SetField{place, *value}), marked);
}

std::optional<Expr> MainWindow::read(const QString& text, Unit unit, ValueField* field) {
    const std::variant<Expr, TextError> value = parseValue(text.toStdString(), unit, session_.document());
    if (const TextError* problem = std::get_if<TextError>(&value)) {
        const QString why = QString::fromStdString(problem->message);
        say(why, true);
        if (field) field->refuse(why);
        return std::nullopt;
    }
    return std::get<Expr>(value);
}

void MainWindow::previewLength(OpId layer, FieldId id, const QString& text) {
    if (!session_.document().contains(layer)) return;
    if (text == lengthText_) {  // back to what is applied: whatever was said against what was typed since is over
        table_->showLengthProblem({});
        return;
    }
    const std::variant<Expr, TextError> parsed = parseValue(text.toStdString(), unitOf(layer, id), session_.document());
    if (const TextError* problem = std::get_if<TextError>(&parsed)) {
        table_->showLengthProblem(QString::fromStdString(problem->message));
        return;
    }
    const Expr value = std::get<Expr>(parsed);
    // A length that is a parameter alone is typed as the parameter, so the edge keeps its name.
    session::SetField set{.field = session::OperationField{layer, id}, .value = value, .grows = session::Grows::InPlaceUnlessSewn};
    if (const auto& typing = table_->lengthBeingTyped(); typing && typing->parameter && session_.document().contains(*typing->parameter)) set.field = *typing->parameter;
    // A preview: what is typed so far takes the place of what was typed before.
    const auto done = session_.preview(drafting_.typingIn(session_), set);
    if (!done) {
        table_->showLengthProblem(QString::fromStdString(done.error()));  // the document is as it was
        return;
    }
    table_->showLengthProblem({});
    lengthText_ = text;
    if (pausedByChange()) say(helpLine());  // how to apply or cancel the length stays said
    refresh();
}

void MainWindow::setPleats(FieldId id, const QString& text) {
    PleatsCard& card = *table_->pleatsCard();
    if (!card.what() || !session_.document().contains(card.what()->layer)) return;
    const OpId layer = card.what()->layer;
    const std::variant<Expr, TextError> parsed = parseValue(text.toStdString(), unitOf(layer, id), session_.document());
    if (const TextError* problem = std::get_if<TextError>(&parsed)) {
        card.showProblem(QString::fromStdString(problem->message));
        return;
    }
    const auto done = session_.run(drafting_.typingIn(session_), session::SetField{session::OperationField{layer, id}, std::get<Expr>(parsed)});
    card.showProblem(done ? QString() : QString::fromStdString(done.error()));  // refused: the pleats are as they were
    if (done) refresh();
}

void MainWindow::setPleatKind(Pleats::Kind kind) {
    PleatsCard& card = *table_->pleatsCard();
    if (!card.what() || !session_.document().contains(card.what()->layer)) return;
    const OpRef<Pleats> layer = card.what()->layer;
    const auto done = session_.run(drafting_.typingIn(session_), session::SetPleatKind{layer, kind});
    card.showProblem(done ? QString() : QString::fromStdString(done.error()));
    card.showKind(session_.document().get(layer).kind);  // a kind that was refused goes back to the one they have
    if (done) refresh();
}

void MainWindow::setSidesUnderFolds(bool underFolds) {
    PleatsCard& card = *table_->pleatsCard();
    if (!card.what() || !session_.document().contains(card.what()->layer)) return;
    const OpRef<Pleats> layer = card.what()->layer;
    const auto done = session_.run(drafting_.typingIn(session_), session::SetSidesUnderFolds{layer, underFolds});
    card.showProblem(done ? QString() : QString::fromStdString(done.error()));
    card.showSidesUnderFolds(session_.document().get(layer).sidesUnderFolds);  // refused, it goes back
    if (done) refresh();
}

void MainWindow::closeTypingIfOver() {
    if (const auto& pleats = table_->pleatsCard()->what(); pleats && (!session_.document().contains(pleats->layer) || drafting_.typingEnded(session_))) {
        table_->pleatsCard()->dismiss();
        drafting_.commitTyping(session_);
    }
    const auto& typing = table_->lengthBeingTyped();
    if (!typing || (session_.document().contains(typing->operation) && !drafting_.typingEnded(session_))) return;
    table_->closeLength();
    drafting_.commitTyping(session_);
}

void MainWindow::cancelLength() {
    // All of the edit goes, and is forgotten: it must not be left to redo.
    drafting_.cancelTyping(session_);
    // A length moves corners and makes none, so what is chosen stays chosen: the click that left the
    // bar may be the one that adds to the corners.
    const session::Drafting::Selection chosen = drafting_.selection;
    drafting_.forget(session_.document());
    drafting_.selection = chosen;
    table_->cancel();
    say({});
    refresh();
}

QString MainWindow::lengthStatus(const session::Outcome::LengthField& what) const {
    // A length that is a parameter alone changes the parameter, and with it everything that uses it.
    const QString named = what.parameter ? QString::fromStdString("Type " + what.parameterName + ": everything that uses " + what.parameterName + " follows. ") : QString();
    if (!what.keeping) return what.parameter ? named + "Enter applies, Esc cancels." : QString::fromStdString("Type the " + what.label + ". Enter applies, Esc cancels.");
    return named + endsSaid(*what.keeping) + ". Click another anchor to change it. Enter applies, Esc cancels.";
}

QString MainWindow::endsSaid(SetLength::Keeping keeping) const {
    if (keeping == SetLength::Keeping::Middle) return "Midpoint fixed · both ends move";
    return table_->anchorWord(keeping) + " end fixed · the other end moves";
}

Unit MainWindow::unitOf(OpId layer, FieldId id) const { return fields(session_.document().get(layer))[id.index].unit; }

} // namespace twintailor::ui
