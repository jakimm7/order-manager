#ifndef DIALOGOS_H
#define DIALOGOS_H

#include <QMessageBox>
#include <QPushButton>
#include <QString>

namespace dialogos {

// Pregunta sí/no con botones en castellano (QMessageBox::question los muestra en inglés si
// no están instaladas las traducciones de Qt). Con `advertencia`, el botón por defecto es "No".
inline bool confirmar(QWidget* padre, const QString& titulo, const QString& texto,
                      bool advertencia) {
    QMessageBox caja(advertencia ? QMessageBox::Warning : QMessageBox::Question, titulo, texto,
                     QMessageBox::NoButton, padre);
    QPushButton* si = caja.addButton("Sí", QMessageBox::YesRole);
    QPushButton* no = caja.addButton("No", QMessageBox::NoRole);
    caja.setDefaultButton(advertencia ? no : si);
    caja.exec();
    return caja.clickedButton() == si;
}

}  // namespace dialogos

#endif
