#pragma once

#include <QWidget>

class QPushButton;

namespace twintailor::ui {

class Section : public QWidget {
    Q_OBJECT
public:
    explicit Section(const QString& title, QWidget* parent = nullptr);
    QWidget* content() const { return content_; }
    void setOpen(bool open);
    bool isOpen() const;

private:
    QString title_;
    QPushButton* header_;
    QWidget* content_;
};

} // namespace twintailor::ui
