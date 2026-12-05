#include "reinicio.h"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>
#include <QStringList>
#include <QWidget>

#include "conexion.h"

// Si está ocupado, cada cuánto se vuelve a intentar.
#define REINTENTO_MS 5000

namespace {

QString rutaActualizador() {
    QDir carpeta(QCoreApplication::applicationDirPath());
#ifdef Q_OS_WIN
    return carpeta.filePath("actualizar.exe");
#else
    return carpeta.filePath("actualizar");
#endif
}

}  // namespace

ReinicioAutomatico::ReinicioAutomatico(ClienteServidor& cliente, std::function<bool()> ocupado,
                                       QObject* parent):
        QObject(parent), cliente(cliente), ocupado(std::move(ocupado)) {
    reintento.setInterval(REINTENTO_MS);
    connect(&reintento, &QTimer::timeout, this, &ReinicioAutomatico::intentar);
    connect(&cliente, &ClienteServidor::versionNueva, this,
            &ReinicioAutomatico::alHaberVersionNueva);
}

QString ReinicioAutomatico::claveAjustes() const {
    // Por programa: carga, deposito, facturacion y pantalla se reinician cada uno.
    return "actualizacion/reiniciado-" +
           QFileInfo(QCoreApplication::applicationFilePath()).baseName();
}

void ReinicioAutomatico::alHaberVersionNueva(const QString& version) {
    if (!QFileInfo::exists(rutaActualizador())) {
        return;
    }
    QSettings ajustes;
    if (ajustes.value(claveAjustes()).toString() == version) {
        return;  // ya se reinició por esta versión y no se pudo actualizar: no insistir
    }
    versionPendiente = version;
    intentar();
}

void ReinicioAutomatico::intentar() {
    if (versionPendiente.isEmpty()) {
        reintento.stop();
        return;
    }
    if (QApplication::activeModalWidget() || QApplication::activePopupWidget() ||
        (ocupado && ocupado())) {
        reintento.start();
        return;
    }
    reintento.stop();

    QStringList argumentos{cliente.host(), cliente.puerto(), "--esperar",
                           QString::number(QCoreApplication::applicationPid()), "--abrir",
                           QDir::toNativeSeparators(QCoreApplication::applicationFilePath())};
    argumentos += QCoreApplication::arguments().mid(1);
    // La sesión pasa al programa que se vuelve a abrir (sólo por el entorno, no queda escrita en
    // ningún lado), así no pide la contraseña de nuevo.
    if (!cliente.usuario().isEmpty()) {
        qputenv("GESTOR_PEDIDOS_SESION",
                (cliente.usuario().toUtf8() + '\n' + cliente.contrasenia().toUtf8()).toBase64());
    }
    if (!QProcess::startDetached(rutaActualizador(), argumentos,
                                 QCoreApplication::applicationDirPath())) {
        versionPendiente.clear();
        return;  // sigue abierto; se actualizará la próxima vez que se abra desde el .bat
    }
    {
        QSettings ajustes;
        ajustes.setValue(claveAjustes(), versionPendiente);
    }
    versionPendiente.clear();
    QCoreApplication::exit(0);
}
