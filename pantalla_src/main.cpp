#include <QApplication>
#include <QSettings>
#include <QStringList>

#ifdef _WIN32
#include <windows.h>
#endif

#include "../app_src/reinicio.h"
#include "../app_src/conexion.h"
#include "../common_src/configuracion.h"

#include "tablero.h"

#define INTERVALO_MS 1000  // cada cuánto se fija si hay cambios (es una consulta mínima)

/*
 * Uso: pantalla [host] [puerto] [--ventana]
 *
 * Sin host, usa el servidor de la última vez (o lo pregunta). Arranca en pantalla completa,
 * salvo con --ventana.
 * */
int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    QApplication::setOrganizationName("GestorPedidos");
    QApplication::setApplicationName("Pantalla de pedidos");

#ifdef _WIN32
    // Mientras está abierta, que Windows no apague el monitor ni suspenda la PC.
    SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED);
#endif

    QStringList argumentos = QApplication::arguments();
    bool enVentana = argumentos.removeAll("--ventana") > 0;

    QSettings ajustes;
    QString host = argumentos.size() > 1 ? argumentos[1] : ajustes.value("servidor/host").toString();
    QString puerto = argumentos.size() > 2
                             ? argumentos[2]
                             : ajustes.value(CLAVE_PUERTO, PUERTO_POR_DEFECTO).toString();
    if (host.isEmpty() && !pedirServidor(nullptr, host, puerto)) {
        return 0;
    }
    ajustes.setValue("servidor/host", host);
    ajustes.setValue(CLAVE_PUERTO, puerto);

    ClienteServidor cliente(host, puerto, INTERVALO_MS);
    Tablero tablero(cliente);
    ReinicioAutomatico reinicio(cliente, nullptr);
    if (enVentana || !ajustes.value("pantalla/completa", true).toBool()) {
        tablero.resize(1280, 720);
        tablero.show();
    } else {
        tablero.showFullScreen();
    }
    return QApplication::exec();
}
