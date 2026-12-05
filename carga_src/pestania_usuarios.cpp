#include "pestania_usuarios.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

#include "../app_src/conexion.h"

PestaniaUsuarios::PestaniaUsuarios(ClienteServidor& cliente, QWidget* parent):
        QWidget(parent), cliente(cliente) {
    auto* layout = new QVBoxLayout(this);
    auto* explicacion = new QLabel(
            "Usuarios del sistema. Si alguien se olvidó su contraseña, elegilo y tocá "
            "<b>Resetear contraseña</b>: vuelve a la inicial y, al entrar, le pide elegir una "
            "nueva.");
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
    botonResetear = new QPushButton("Resetear contraseña…");
    auto* botonActualizar = new QPushButton("Actualizar");
    fila->addWidget(botonResetear);
    fila->addWidget(botonActualizar);
    fila->addStretch(1);
    layout->addLayout(fila);
    aviso = new QLabel();
    aviso->setWordWrap(true);
    layout->addWidget(aviso);

    connect(botonResetear, &QPushButton::clicked, this, &PestaniaUsuarios::resetear);
    connect(botonActualizar, &QPushButton::clicked, this, &PestaniaUsuarios::pedir);
    connect(&cliente, &ClienteServidor::usuariosRecibidos, this,
            [this](quint64 id, const std::vector<InfoUsuario>& usuarios) {
                if (id == pedidoLista) {
                    mostrar(usuarios);
                }
            });
    connect(&cliente, &ClienteServidor::respuestaRecibida, this,
            [this](quint64 id, bool exito, const QString& mensaje, quint32) {
                if (reseteos.erase(id) == 0) {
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

void PestaniaUsuarios::mostrar(const std::vector<InfoUsuario>& usuarios) {
    QString elegido;
    if (auto* celda = tabla->item(tabla->currentRow(), 0)) {
        elegido = celda->text();
    }
    tabla->setRowCount(0);
    for (const InfoUsuario& u: usuarios) {
        int fila = tabla->rowCount();
        tabla->insertRow(fila);
        tabla->setItem(fila, 0, new QTableWidgetItem(QString::fromStdString(u.usuario)));
        QString puede;
        switch (u.rol) {
            case Rol::Administrador:
                puede = "Todo (administrador)";
                break;
            case Rol::Deposito:
                puede = "Depósito: Pedido, Mercadería y Bordado";
                break;
            case Rol::Facturacion:
                puede = "Facturación: Facturado y facturas";
                break;
            case Rol::Carga:
                puede = "Carga de pedidos";
                break;
        }
        tabla->setItem(fila, 1, new QTableWidgetItem(puede));
        auto* estado = new QTableWidgetItem(u.debeCambiar
                                                    ? "Inicial: la cambia la próxima vez que entre"
                                                    : "Propia");
        if (u.debeCambiar) {
            estado->setForeground(QColor("#b7791f"));
        }
        tabla->setItem(fila, 2, estado);
        if (QString::fromStdString(u.usuario) == elegido) {
            tabla->selectRow(fila);
        }
    }
}

void PestaniaUsuarios::resetear() {
    auto* celda = tabla->item(tabla->currentRow(), 0);
    if (celda == nullptr) {
        QMessageBox::information(this, "Usuarios", "Elegí un usuario de la lista.");
        return;
    }
    QString usuario = celda->text();
    if (usuario.compare(cliente.usuario(), Qt::CaseInsensitive) == 0) {
        QMessageBox::information(this, "Usuarios",
                                 "Para cambiar tu propia contraseña usá \"Cambiar contraseña\", "
                                 "arriba.");
        return;
    }
    if (QMessageBox::question(this, "Resetear contraseña",
                              "¿Volver la contraseña de " + usuario +
                                      " a la inicial?\n\nLa próxima vez que entre le va a pedir "
                                      "elegir una nueva. Si ahora tiene el programa abierto, "
                                      "sigue adentro hasta que lo cierre.") != QMessageBox::Yes) {
        return;
    }
    reseteos.insert(cliente.resetearContrasenia(usuario));
}
