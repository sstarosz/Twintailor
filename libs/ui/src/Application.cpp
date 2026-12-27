#include "twintailor/ui/Application.h"

#include <exception>

namespace twintailor::ui {

bool Application::notify(QObject* receiver,
                         QEvent* event) {
    try {
        return QApplication::notify(receiver, event);
    } catch (const std::exception& problem) {
        if (!m_handler) {
            throw;
        }
        m_handler(QString::fromUtf8(problem.what()));
    } catch (...) {
        if (!m_handler) {
            throw;
        }
        m_handler("an error that says nothing of itself");
    }
    return true;  // the event is done with
}

}  // namespace twintailor::ui
