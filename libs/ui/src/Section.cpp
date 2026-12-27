#include "Section.h"

#include <QPushButton>
#include <QVBoxLayout>

namespace twintailor::ui {

Section::Section(const QString& title,
                 QWidget* parent)
    : QWidget(parent),
      m_title(title) {
    m_header = new QPushButton(title, this);
    m_header->setObjectName("sectionHeader");
    m_header->setCheckable(true);
    m_header->setChecked(true);
    m_header->setFlat(true);
    m_content = new QWidget(this);
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    column->addWidget(m_header);
    column->addWidget(m_content);
    connect(m_header, &QPushButton::toggled, this, &Section::setOpen);
    setOpen(true);
}

void Section::setOpen(bool open) {
    m_header->setChecked(open);
    m_content->setVisible(open);
    // Closed, it takes no more than its header, however much room it was given.
    setSizePolicy(QSizePolicy::Preferred, open ? QSizePolicy::Preferred : QSizePolicy::Maximum);
    m_header->setText(QString(open ? QChar(0x25BE) : QChar(0x25B8)) + "  " + m_title);  // the arrow says which way it folds
}

bool Section::isOpen() const { return m_content->isVisible(); }

}  // namespace twintailor::ui
