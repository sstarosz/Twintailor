#pragma once
// The unit is how the file is read; a scale or a height typed makes the body larger or smaller and leaves the
// unit. Not modal, so that the 3D view can still be turned.

#include <QDialog>

#include "twintailor/core/Avatar.h"
#include "twintailor/core/Math.h"

class QComboBox;

namespace twintailor::ui {

class ValueField;

class AvatarDialog : public QDialog {
    Q_OBJECT
public:
    // `fileSize` is the size of the file's box in its own units (sim::sizeOf).
    AvatarDialog(Vec3 fileSize, const AvatarImport& guess, QWidget* parent = nullptr);

    // The unit, scale, up and facing as chosen; where it stands is not chosen here.
    AvatarImport choice() const { return choice_; }

    // OK: takes what is being typed first, and stays open if that cannot be used.
    void accept() override;

signals:
    // Something else is chosen now.
    void changed(const twintailor::AvatarImport& choice);

private:
    double fileHeight() const;  // in the file's units, with the chosen axis up
    // What was typed into the scale's or the height's field, and a number of
    // that field (a fraction, or cm). One that cannot be used marks the field.
    void take(ValueField* field, const QString& text);
    void use(ValueField* field, double value);
    void chosen();      // shows the choice and says that it changed
    void showChoice();
    void listFacings();

    Vec3 fileSize_;
    AvatarImport choice_;
    QComboBox* unit_;
    ValueField* scale_;
    ValueField* height_;
    QComboBox* up_;
    QComboBox* facing_;
};

} // namespace twintailor::ui
