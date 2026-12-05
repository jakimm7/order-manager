#include "pestania_usuarios.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

#include "../app_src/conexion.h"

namespace {

constexpr int LARGO_MINIMO = 4;

const Rol ROLES[] = {Rol::Carga, Rol::Deposito, Rol::Facturacion, Rol::Administrador};

QString descripcion(Rol rol) {
    switch (rol) {
        case Rol::Administrador:
            return "Todo (administrador)";
        case Rol::Deposito:
            return "Depósito: Pedido, Mercadería y Bordado";
        case Rol::Facturacion:
            return "Facturación: Facturado y facturas";
        case Rol::Carga:
            break;
    }
    return "Carga de pedidos";
}

QComboBox* selectorRol(Rol actual) {
    auto* combo = new QComboBox();
    for (Rol r: ROLES) {
        combo->addItem(descripcion(r), static_cast<int>(r));
    }
    combo->setCurrentIndex(combo->findData(static_cast<int>(actual)));
    return combo;
}

QString textoRol(Rol rol) { return QString::number(static_cast<int>(rol)); }

// Pide una contraseña temporal (dos veces). Vacía si se canceló.
QString pedirTemporal(QWidget* parent, const QString& titulo, const QString& explicacion) {
    QDialog dialogo(parent);
    dialogo.setWindowTitle(titulo);
    auto* layout = new QVBoxLayout(&dialogo);
    auto* texto = new QLabel(explicacion);
    texto->setWordWrap(true);
    layout->addWidget(texto);
    auto* formulario = new QFormLayout();
    auto* clave = new QLineEdit();
    auto* repetida = new QLineEdit();
    clave->setEchoMode(QLineEdit::Password);
    repetida->setEchoMode(QLineEdit::Password);
    formulario->addRow("Contraseña temporal:", clave);
    formulario->addRow("Repetila:", repetida);
    layout->addLayout(formulario);
    auto* error = new QLabel();
    error->setStyleSheet("color: #d7443e;");
    layout->addWidget(error);
    auto* botones = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QObject::connect(botones, &QDialogButtonBox::rejected, &dialogo, &QDialog::reject);
    QObject::connect(botones, &QDialogButtonBox::accepted, &dialogo, [&] {
        if (clave->text().size() < LARGO_MINIMO) {
            error->setText(QString("Tiene que tener al menos %1 caracteres.").arg(LARGO_MINIMO));
        } else if (clave->text() != repetida->text()) {
            error->setText("Las dos no son iguales.");
        } else {
            dialogo.accept();
        }
    });
    layout->addWidget(botones);
    return dialogo.exec() == QDialog::Accepted ? clave->text() : QString();
}

}  // namespace

PestaniaUsuarios::PestaniaUsuarios(ClienteServidor& cliente, QWidget* parent):
        QWidget(parent), cliente(cliente) {
    auto* layout = new QVBoxLayout(this);
    auto* explicacion = new QLabel(
            "Usuarios del sistema. A los usuarios nuevos, y a los que se olvidaron la contraseña "
            "(<b>Resetear contraseña</b>), se les da una contraseña temporal: al entrar, el "
            "programa les pide elegir una propia.");
    explicacion->setWordWrap(true);
    layout->addWidget(explicacion);

    tabla = new QTableWidget(0, 3);
    tabla->setHorizontalHeaderLabels({"Usuario", "Puede", "Contraseña"});
    tabla->setSelectionBehavior(QAbstractItemView::SelectRows);
    tabla->setSelectionMode(QAbstractItemView::SingleSelection);
    tabla->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tabla->verticalHeader()->setVisible(false);
    tabla->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    tabla->horizontalHeader()->setStretchLastSection(true);
    layout->addWidget(tabla, 1);

    auto* fila = new QHBoxLayout();
    auto* botonAgregar = new QPushButton("Agregar usuario…");
    auto* botonRol = new QPushButton("Cambiar rol…");
    auto* botonResetear = new QPushButton("Resetear contraseña…");
    auto* botonQuitar = new QPushButton("Quitar usuario");
    auto* botonActualizar = new QPushButton("Actualizar");
    for (QPushButton* b: {botonAgregar, botonRol, botonResetear, botonQuitar, botonActualizar}) {
        fila->addWidget(b);
    }
    fila->addStretch(1);
    layout->addLayout(fila);
    aviso = new QLabel();
    aviso->setWordWrap(true);
    layout->addWidget(aviso);

    connect(botonAgregar, &QPushButton::clicked, this, &PestaniaUsuarios::agregar);
    connect(botonRol, &QPushButton::clicked, this, &PestaniaUsuarios::cambiarRol);
    connect(botonResetear, &QPushButton::clicked, this, &PestaniaUsuarios::resetear);
    connect(botonQuitar, &QPushButton::clicked, this, &PestaniaUsuarios::quitar);
    connect(botonActualizar, &QPushButton::clicked, this, &PestaniaUsuarios::pedir);
    connect(&cliente, &ClienteServidor::usuariosRecibidos, this,
            [this](quint64 id, const std::vector<InfoUsuario>& lista) {
                if (id == pedidoLista) {
                    mostrar(lista);
                }
            });
    connect(&cliente, &ClienteServidor::respuestaRecibida, this,
            [this](quint64 id, bool exito, const QString& mensaje, quint32) {
                if (operaciones.erase(id) == 0) {
                    return;
                }
                if (exito) {
                    aviso->setText(mensaje);
                } else {
                    QMessageBox::warning(this, "Usuarios", mensaje);
                }
                pedir();
            });
}

void PestaniaUsuarios::showEvent(QShowEvent* evento) {
    QWidget::showEvent(evento);
    pedir();
}

void PestaniaUsuarios::pedir() { pedidoLista = cliente.pedirUsuarios(); }

void PestaniaUsuarios::mostrar(const std::vector<InfoUsuario>& lista) {
    usuarios = lista;
    QString anterior;
    if (auto* celda = tabla->item(tabla->currentRow(), 0)) {
        anterior = celda->text();
    }
    tabla->setRowCount(0);
    for (const InfoUsuario& u: lista) {
        int fila = tabla->rowCount();
        tabla->insertRow(fila);
        tabla->setItem(fila, 0, new QTableWidgetItem(QString::fromStdString(u.usuario)));
        tabla->setItem(fila, 1, new QTableWidgetItem(descripcion(u.rol)));
        auto* estado = new QTableWidgetItem(
                u.debeCambiar ? "Temporal: la cambia la próxima vez que entre" : "Propia");
        if (u.debeCambiar) {
            estado->setForeground(QColor("#b7791f"));
        }
        tabla->setItem(fila, 2, estado);
        if (QString::fromStdString(u.usuario) == anterior) {
            tabla->selectRow(fila);
        }
    }
}

QString PestaniaUsuarios::elegido(bool propioPermitido) {
    auto* celda = tabla->item(tabla->currentRow(), 0);
    if (celda == nullptr) {
        QMessageBox::information(this, "Usuarios", "Elegí un usuario de la lista.");
        return QString();
    }
    if (!propioPermitido && celda->text().compare(cliente.usuario(), Qt::CaseInsensitive) == 0) {
        QMessageBox::information(this, "Usuarios",
                                 "Eso no se puede hacer con tu propio usuario. Para cambiar tu "
                                 "contraseña usá \"Cambiar contraseña\", arriba.");
        return QString();
    }
    return celda->text();
}

void PestaniaUsuarios::agregar() {
    QDialog dialogo(this);
    dialogo.setWindowTitle("Agregar usuario");
    auto* layout = new QVBoxLayout(&dialogo);
    auto* formulario = new QFormLayout();
    auto* nombre = new QLineEdit();
    nombre->setMaxLength(40);
    QComboBox* rol = selectorRol(Rol::Carga);
    formulario->addRow("Usuario:", nombre);
    formulario->addRow("Puede:", rol);
    layout->addLayout(formulario);
    auto* botones = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(botones, &QDialogButtonBox::accepted, &dialogo, [&] {
        if (!nombre->text().trimmed().isEmpty()) {
            dialogo.accept();
        }
    });
    connect(botones, &QDialogButtonBox::rejected, &dialogo, &QDialog::reject);
    layout->addWidget(botones);
    if (dialogo.exec() != QDialog::Accepted) {
        return;
    }
    QString usuario = nombre->text().trimmed();
    QString temporal = pedirTemporal(this, "Agregar usuario",
                                     "Contraseña temporal para " + usuario +
                                             ". Decísela; al entrar por primera vez le va a "
                                             "pedir elegir una propia.");
    if (temporal.isEmpty()) {
        return;
    }
    operaciones.insert(cliente.administrar(Operacion::CrearUsuario, usuario, temporal,
                                           textoRol(static_cast<Rol>(rol->currentData().toInt()))));
}

void PestaniaUsuarios::quitar() {
    QString usuario = elegido();
    if (usuario.isEmpty()) {
        return;
    }
    if (QMessageBox::question(this, "Quitar usuario",
                              "¿Quitar el usuario " + usuario +
                                      "?\n\nYa no va a poder entrar. Lo que cargó queda "
                                      "igual.") != QMessageBox::Yes) {
        return;
    }
    operaciones.insert(cliente.administrar(Operacion::EliminarUsuario, usuario));
}

void PestaniaUsuarios::cambiarRol() {
    QString usuario = elegido();
    if (usuario.isEmpty()) {
        return;
    }
    Rol actual = Rol::Carga;
    for (const InfoUsuario& u: usuarios) {
        if (QString::fromStdString(u.usuario) == usuario) {
            actual = u.rol;
        }
    }
    QDialog dialogo(this);
    dialogo.setWindowTitle("Cambiar rol de " + usuario);
    auto* layout = new QFormLayout(&dialogo);
    QComboBox* rol = selectorRol(actual);
    layout->addRow("Puede:", rol);
    auto* botones = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(botones, &QDialogButtonBox::accepted, &dialogo, &QDialog::accept);
    connect(botones, &QDialogButtonBox::rejected, &dialogo, &QDialog::reject);
    layout->addRow(botones);
    if (dialogo.exec() != QDialog::Accepted) {
        return;
    }
    Rol nuevo = static_cast<Rol>(rol->currentData().toInt());
    if (nuevo == actual) {
        return;
    }
    operaciones.insert(
            cliente.administrar(Operacion::CambiarRolUsuario, usuario, QString(), textoRol(nuevo)));
}

void PestaniaUsuarios::resetear() {
    QString usuario = elegido();
    if (usuario.isEmpty()) {
        return;
    }
    QString temporal = pedirTemporal(
            this, "Resetear contraseña",
            "Nueva contraseña temporal para " + usuario +
                    ". Decísela; al entrar le va a pedir elegir una propia. Si ahora tiene el "
                    "programa abierto, sigue adentro hasta que lo cierre.");
    if (temporal.isEmpty()) {
        return;
    }
    operaciones.insert(cliente.administrar(Operacion::ResetearConTemporal, usuario, temporal));
}
