#include <QApplication>
#include <QByteArray>
#include <QStringList>

#include "../common_src/configuracion.h"

#include "../app_src/tema.h"

#include "configuracion_sistema.h"
#include "dialogo_login.h"
#include "ventana_carga.h"

#define HOST_POR_DEFECTO "localhost"

// Variable de entorno con la que el reinicio automático le pasa la sesión al programa que se
// vuelve a abrir (así no pide la contraseña de nuevo). Ver app_src/reinicio.cpp.
#define VARIABLE_SESION "GESTOR_PEDIDOS_SESION"

namespace {

ModoCarga modoDe(Rol rol) {
    switch (rol) {
        case Rol::Administrador:
            return ModoCarga::Administrador;
        case Rol::Deposito:
            return ModoCarga::Deposito;
        case Rol::Facturacion:
            return ModoCarga::Facturacion;
        case Rol::Carga:
            break;
    }
    return ModoCarga::Completo;
}

}  // namespace

// Uso: carga [host] [puerto]   (por defecto localhost y el puerto de configuracion.h)
// Primero pide usuario y contraseña; lo que se ve y se puede hacer depende del usuario.
// (deposito.exe y facturacion.exe son el mismo programa, para los accesos directos viejos.)
int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    QApplication::setOrganizationName("GestorPedidos");
    QApplication::setApplicationName("Carga de pedidos");

    tema::aplicar(tema::oscuroGuardado());

    QStringList argumentos = QApplication::arguments();
    argumentos.removeAll("--deposito");
    QString host = argumentos.size() > 1 ? argumentos[1] : HOST_POR_DEFECTO;
    QString puerto = argumentos.size() > 2 ? argumentos[2] : PUERTO_POR_DEFECTO;

    std::optional<Sesion> sesion;
    // Reinicio automático (actualización): entrar con la misma sesión, sin preguntar.
    QByteArray guardada = qgetenv(VARIABLE_SESION);
    qunsetenv(VARIABLE_SESION);
    if (!guardada.isEmpty()) {
        QList<QByteArray> partes = QByteArray::fromBase64(guardada).split('\n');
        if (partes.size() == 2) {
            sesion = DialogoLogin::entrarSinPreguntar(host, puerto, QString::fromUtf8(partes[0]),
                                                      QString::fromUtf8(partes[1]));
        }
    }
    // Configuración inicial: si el servidor todavía no tiene ningún usuario, en lugar de pedir
    // usuario y contraseña se crea el administrador y se cargan empresas y vendedores.
    std::optional<EstadoSistema> estado = consultarSistema(host, puerto);
    if (!sesion && estado && estado->sinConfigurar) {
        AsistenteInicial asistente(host, puerto);
        if (asistente.exec() != QDialog::Accepted) {
            return 0;
        }
        sesion = asistente.sesion();
        estado.reset();
    }
    if (!sesion) {
        DialogoLogin login(host, puerto);
        if (login.exec() != QDialog::Accepted) {
            return 0;
        }
        sesion = login.sesion();
    }

    // El catálogo de empresas y vendedores de esta instalación (si al principio el servidor no
    // respondía, ahora que se pudo entrar se vuelve a pedir).
    if (!estado) {
        estado = consultarSistema(host, puerto);
    }
    if (estado) {
        catalogo::establecer(estado->catalogo);
    }

    VentanaCarga ventana(host, puerto, modoDe(sesion->rol), sesion->usuario,
                         sesion->contrasenia);
    ventana.show();
    return QApplication::exec();
}
