#pragma once

#include <QFrame>

class QLabel;
class QLineEdit;

namespace twintailor::ui {

class NameCard : public QFrame {
    Q_OBJECT
public:
    explicit NameCard(QWidget* parent = nullptr);

    // Shows the bar with `name` in it, selected for typing.
    void open(const QString& name);
    // Closes it without a word to anyone: the window did it.
    void dismiss();
    // As Escape: closes it and says kept. Nothing happens if it is not open.
    void keep();
    // Says what is wrong with the name typed, under the field; empty: nothing is.
    void showProblem(const QString& problem);
    QString problem() const;
    bool isOpen() const { return m_open; }
    QLineEdit* field() const { return m_field; }
    bool eventFilter(QObject* watched,
                     QEvent* event) override;

signals:
    void chosen(const QString& name);  // Enter, with a name that is not the one it has
    void kept();                       // Escape, Enter on the name it has, a click elsewhere

protected:
    // The wheel stays on the bar, as clicks do.
    void wheelEvent(QWheelEvent* event) override;

private:
    void accept();

    bool m_open = false;
    QString m_was;
    QLabel* m_caption = nullptr;
    QLineEdit* m_field = nullptr;
    QLabel* m_problem = nullptr;
};

}  // namespace twintailor::ui
