#include "Section.h"

#include <QPushButton>
#include <QVBoxLayout>

namespace twintailor::ui {

Section::Section(const QString& title, QWidget* parent) : QWidget(parent), title_(title) {
    header_ = new QPushButton(title, this);
    header_->setObjectName("sectionHeader");
    header_->setCheckable(true);
    header_->setChecked(true);
    header_->setFlat(true);
    content_ = new QWidget(this);
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    column->addWidget(header_);
    column->addWidget(content_);
    connect(header_, &QPushButton::toggled, this, &Section::setOpen);
    setOpen(true);
}

void Section::setOpen(bool open) {
    header_->setChecked(open);
    content_->setVisible(open);
    // Closed, it takes no more than its header, however much room it was given.
    setSizePolicy(QSizePolicy::Preferred, open ? QSizePolicy::Preferred : QSizePolicy::Maximum);
    header_->setText(QString(open ? QChar(0x25BE) : QChar(0x25B8)) + "  " + title_);  // the arrow says which way it folds
}

bool Section::isOpen() const { return content_->isVisible(); }

} // namespace twintailor::ui
