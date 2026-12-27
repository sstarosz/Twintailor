#pragma once

#include <QFrame>
#include <optional>
#include <vector>

#include "twintailor/core/Fields.h"
#include "twintailor/session/Drafting.h"

class QHBoxLayout;
class QLabel;
class QToolButton;
class QVBoxLayout;

namespace twintailor::ui {

class ValueField;

// A card on the table that asks for the numbers of one thing in the pattern, which changes as they are typed.
class Card : public QFrame {
    Q_OBJECT
public:
    virtual bool isOpen() const = 0;
    // Closes it without a word to anyone: the window did it.
    virtual void dismiss() = 0;
    // As Enter: closes it and says kept, unless a problem is showing.
    void keep();
    // A click elsewhere: closes it and says kept, whatever is typed. The pattern has what was last taken.
    virtual void leave();
    // As Escape: closes it and says cancelled.
    void cancel();
    // What is wrong with what was typed or chosen, under the fields; empty: nothing is.
    void showProblem(const QString& problem);
    QString problem() const;
    bool eventFilter(QObject* watched,
                     QEvent* event) override;

signals:
    void edited(twintailor::FieldId field,
                const QString& text);  // every change of a number's text
    void kept();
    void cancelled();
    void removed(twintailor::OpId layer);  // Delete: the card is closed, and the layer is to go

protected:
    // `name` is what the names of its parts start with: "dart" for "dartCard", "dartApply".
    Card(const QString& name,
         const QString& caption,
         QWidget* parent);
    // A row under the ones before it, with a word at its start if one is given.
    QHBoxLayout* addRow(const QString& word = {},
                        const QString& name = {},
                        const QString& tip = {});
    // The frame a number is typed in, with the word for it before it, as it is read: "wide 2 cm".
    QFrame* addFrame(QHBoxLayout* row,
                     const QString& word = {});
    ValueField* addField(QFrame* frame,
                         Unit unit,
                         const QString& name,
                         const QString& tip);
    ValueField* addNumber(QHBoxLayout* row,
                          Unit unit,
                          const QString& word,
                          const QString& name,
                          const QString& tip);
    QToolButton* addButton(QHBoxLayout* row,
                           const QString& name,
                           const QString& text,
                           const QString& tip);
    // One of the card's choices, of which one is checked.
    QToolButton* addChoice(QHBoxLayout* row,
                           const QString& name,
                           const QString& text,
                           const QString& tip);
    void addApplyAndCancel(QHBoxLayout* row,
                           const QString& cancelTip = "Take the changes back · Esc");
    // Which field of the layer a number sets, what it takes and its text, without saying that it was typed.
    void put(ValueField* field,
             FieldId id,
             const Limits& limits,
             const QString& text);
    // Shows the card, this number selected for typing.
    void openAt(ValueField& first);
    void remove(OpId layer);  // closes it and says removed
    // Where a number pulled to `value` stops.
    virtual double stopped(const ValueField& /*field*/,
                           double value) const {
        return value;
    }
    // The wheel stays on the card, as clicks do: the table zoomed under it would move what is being set.
    void wheelEvent(QWheelEvent* event) override;

    struct Entry {
        ValueField* field = nullptr;
        FieldId id{};
    };
    const std::vector<Entry>& entries() const { return m_entries; }
    void removeEntries();  // with their frames
    void setCaption(const QString& caption);
    void setCancelTip(const QString& tip);

private:
    void giveFocusBack();

    std::vector<Entry> m_entries;
    QLabel* m_caption;
    QToolButton* m_cancel = nullptr;

    QString m_name;
    QVBoxLayout* m_column;
    QToolButton* m_apply = nullptr;
    QLabel* m_problem;
};

// `What` is what is being set.
template <class What>
class CardFor : public Card {
public:
    // While the card is open.
    const std::optional<What>& what() const { return m_what; }
    bool isOpen() const override { return m_what.has_value(); }
    void dismiss() override {
        m_what.reset();
        hide();
    }

protected:
    using Card::Card;
    void setWhat(const What& what) { m_what = what; }
    void forgetWhat() { m_what.reset(); }

private:
    std::optional<What> m_what;
};

}  // namespace twintailor::ui
