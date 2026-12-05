#ifndef REINICIO_H
#define REINICIO_H

#include <functional>

#include <QObject>
#include <QString>
#include <QTimer>

class ClienteServidor;

/*
 * Reinicio automático: cuando la PC principal publica una versión nueva del programa (ver
 * empaquetar.sh), el programa abierto se cierra solo y corre
 *
 *     actualizar.exe <host> <puerto> --esperar <su pid> --abrir <él mismo> <sus argumentos>
 *
 * que espera a que se cierre, baja lo que cambió y lo vuelve a abrir.
 *
 * No se cierra en medio de algo: si hay una ventana de diálogo o un menú abierto, o
 * `ocupado()` dice que sí (por ejemplo, un cambio que todavía no confirmó el servidor), lo
 * vuelve a intentar a los pocos segundos.
 *
 * Para no quedar reiniciándose en falta (si la actualización no se pudo hacer), por cada
 * versión publicada se reinicia una sola vez.
 * */
class ReinicioAutomatico: public QObject {
    Q_OBJECT

public:
    ReinicioAutomatico(ClienteServidor& cliente, std::function<bool()> ocupado,
                       QObject* parent = nullptr);

private:
    ClienteServidor& cliente;
    std::function<bool()> ocupado;
    QString versionPendiente;
    QTimer reintento;

    void alHaberVersionNueva(const QString& version);
    void intentar();
    QString claveAjustes() const;
};

#endif
