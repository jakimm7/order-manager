#include "tema.h"

#include <QApplication>
#include <QColor>
#include <QPalette>
#include <QSettings>
#include <QStyleFactory>

#define CLAVE "apariencia/oscuro"

namespace tema {

namespace {

bool actual = false;

QPalette paletaOscura() {
    QPalette p;
    // Los campos (y los círculos de las opciones) más claros que la ventana, para que se vean.
    const QColor fondo("#1b1e23"), base("#2a2f37"), alterna("#30363f"), texto("#e8eaed"),
            tenue("#8a9099"), boton("#343a43"), resaltado("#2f6fd0");
    p.setColor(QPalette::Window, fondo);
    p.setColor(QPalette::WindowText, texto);
    p.setColor(QPalette::Base, base);
    p.setColor(QPalette::AlternateBase, alterna);
    p.setColor(QPalette::ToolTipBase, boton);
    p.setColor(QPalette::ToolTipText, texto);
    p.setColor(QPalette::PlaceholderText, tenue);
    p.setColor(QPalette::Text, texto);
    p.setColor(QPalette::Button, boton);
    p.setColor(QPalette::ButtonText, texto);
    p.setColor(QPalette::BrightText, QColor("#ff6b6b"));
    p.setColor(QPalette::Link, QColor("#6ea8ff"));
    p.setColor(QPalette::Highlight, resaltado);
    p.setColor(QPalette::HighlightedText, QColor("#ffffff"));
    p.setColor(QPalette::Light, QColor("#4a515b"));
    p.setColor(QPalette::Midlight, QColor("#323840"));
    p.setColor(QPalette::Mid, QColor("#5a626d"));
    p.setColor(QPalette::Dark, QColor("#0e1013"));
    p.setColor(QPalette::Shadow, QColor("#000000"));
    for (QPalette::ColorRole rol: {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) {
        p.setColor(QPalette::Disabled, rol, QColor("#666c75"));
    }
    p.setColor(QPalette::Disabled, QPalette::Base, fondo);
    return p;
}

QPalette paletaClara() {
    QPalette p;
    const QColor fondo("#eff0f2"), base("#ffffff"), alterna("#f6f7f9"), texto("#1d1f23"),
            boton("#f7f8fa"), resaltado("#2f6fd0");
    p.setColor(QPalette::Window, fondo);
    p.setColor(QPalette::WindowText, texto);
    p.setColor(QPalette::Base, base);
    p.setColor(QPalette::AlternateBase, alterna);
    p.setColor(QPalette::ToolTipBase, QColor("#ffffe8"));
    p.setColor(QPalette::ToolTipText, texto);
    p.setColor(QPalette::PlaceholderText, QColor("#8a9099"));
    p.setColor(QPalette::Text, texto);
    p.setColor(QPalette::Button, boton);
    p.setColor(QPalette::ButtonText, texto);
    p.setColor(QPalette::BrightText, QColor("#d7443e"));
    p.setColor(QPalette::Link, QColor("#1a5fc2"));
    p.setColor(QPalette::Highlight, resaltado);
    p.setColor(QPalette::HighlightedText, QColor("#ffffff"));
    p.setColor(QPalette::Light, QColor("#ffffff"));
    p.setColor(QPalette::Midlight, QColor("#e3e5e8"));
    p.setColor(QPalette::Mid, QColor("#c4c8ce"));
    p.setColor(QPalette::Dark, QColor("#9aa0a8"));
    p.setColor(QPalette::Shadow, QColor("#5a5f66"));
    for (QPalette::ColorRole rol: {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) {
        p.setColor(QPalette::Disabled, rol, QColor("#a0a5ac"));
    }
    return p;
}

}  // namespace

bool oscuroGuardado() { return QSettings().value(CLAVE, false).toBool(); }

void aplicar(bool oscuro) {
    actual = oscuro;
    QApplication::setStyle(QStyleFactory::create("Fusion"));
    QApplication::setPalette(oscuro ? paletaOscura() : paletaClara());
    QSettings().setValue(CLAVE, oscuro);
}

bool esOscuro() { return actual; }

}  // namespace tema
