#pragma once

#include <QWidget>

class QPushButton;

namespace twintailor::ui {

class Section : public QWidget {
    Q_OBJECT
public:
    explicit Section(const QString& title,
                     QWidget* parent = nullptr);
    QWidget* content() const { return m_content; }
    void setOpen(bool open);
    bool isOpen() const;

private:
    QString m_title;
    QPushButton* m_header;
    QWidget* m_content;
};

}  // namespace twintailor::ui
