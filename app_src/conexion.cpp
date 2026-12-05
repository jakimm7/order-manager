#include "conexion.h"

#include <QElapsedTimer>

#include <exception>
#include <utility>

#include <QCoreApplication>
#include <QTimer>

#include <chrono>
#include <filesystem>

#include "../common_src/actualizacion.h"
#include "../common_src/socket.h"

#define ESPERA_CIERRE_MS 2000

// Si el servidor no contesta en este tiempo, se considera perdida la conexión (en vez de
// quedarse esperando para siempre).
#define TIEMPO_DE_ESPERA_MS 10000

// ---------------------------------------------------------------- Conexion

Conexion::Conexion(const QString& host, const QString& puerto, int intervaloMs,
                   const QString& usuario, const QString& contrasenia):
        host(host.toStdString()),
        puerto(puerto.toStdString()),
        usuario(usuario.toStdString()),
        contrasenia(contrasenia.toStdString()),
        intervaloMs(intervaloMs) {}

Conexion::~Conexion() = default;

QString Conexion::servidor() const {
    return QString::fromStdString(host) + ":" + QString::fromStdString(puerto);
}

void Conexion::iniciar() {
    temporizador = new QTimer(this);
    connect(temporizador, &QTimer::timeout, this, &Conexion::refrescar);
    temporizador->start(intervaloMs);
    refrescar();
}

void Conexion::cambiarServidor(const QString& nuevoHost, const QString& nuevoPuerto) {
    host = nuevoHost.toStdString();
    puerto = nuevoPuerto.toStdString();
    protocolo.reset();
    conectado = false;
    ultimoDetalle.clear();
    refrescar();
}

void Conexion::avisarEstado(bool conectadoAhora, const QString& detalle) {
    if (conectadoAhora == conectado && detalle == ultimoDetalle) {
        return;
    }
    conectado = conectadoAhora;
    ultimoDetalle = detalle;
    emit estadoCambiado(conectado, detalle);
}

bool Conexion::conectar() {
    if (protocolo) {
        return true;
    }
    std::unique_ptr<ProtocoloClient> nuevo;
    try {
        nuevo = std::make_unique<ProtocoloClient>(Socket(host.c_str(), puerto.c_str()));
        nuevo->establecerTiempoDeEspera(TIEMPO_DE_ESPERA_MS);
    } catch (const std::exception& e) {
        avisarEstado(false, QString::fromUtf8(e.what()));
        return false;
    }
    try {
        try {
            nuevo->saludar();
        } catch (const ProtocoloIncompatibleError&) {
            throw;
        } catch (const std::exception&) {
            // Aceptó la conexión pero no contestó el saludo: no es el servidor del tablero.
            throw ProtocoloIncompatibleError("no respondió el saludo");
        }
        if (!usuario.empty()) {
            // En cada conexión nueva (también al reconectarse) se vuelve a iniciar sesión.
            ResultadoSesion sesion = nuevo->iniciarSesion(usuario, contrasenia);
            if (!sesion.exito || sesion.debeCambiar) {
                QString motivo = sesion.debeCambiar
                                         ? QString("hay que elegir una contraseña nueva")
                                         : QString::fromStdString(sesion.mensaje);
                avisarEstado(false, "No se pudo entrar como " + QString::fromStdString(usuario) +
                                            ": " + motivo);
                emit sesionRechazada(motivo);
                return false;
            }
        }
        protocolo = std::move(nuevo);
        // Conexión nueva (quizás con un servidor reiniciado): pedir todo de nuevo.
        version = 0;
        versionFacturas = 0;
        versionCompras = 0;
        avisarEstado(true, "Conectado a " + servidor());
        return true;
    } catch (const ProtocoloIncompatibleError&) {
        avisarEstado(false, "Versión distinta a la de " + servidor() +
                                    ": cerrá y volvé a abrir el programa para actualizarlo");
        emit servidorIncompatible();
        return false;
    } catch (const std::exception& e) {
        avisarEstado(false, QString::fromUtf8(e.what()));
        return false;
    }
}

void Conexion::desconectar(const QString& motivo) {
    protocolo.reset();
    avisarEstado(false, "Se perdió la conexión con " + servidor() + ": " + motivo);
}

void Conexion::refrescar() {
    if (!conectar()) {
        return;
    }
    try {
        // Sólo lo que cambió desde la última vez (la primera vez, todo).
        CambiosPedidos cambios = protocolo->listarCambios(version);
        if (cambios.modo != CambiosPedidos::Modo::SinCambios) {
            if (cambios.modo == CambiosPedidos::Modo::Todo) {
                pedidosConocidos.clear();
            }
            for (Pedido& pedido: cambios.pedidos) {
                pedidosConocidos[pedido.id] = std::move(pedido);
            }
            for (uint32_t id: cambios.eliminados) {
                pedidosConocidos.erase(id);
            }
            version = cambios.version;
            std::vector<Pedido> todos;
            todos.reserve(pedidosConocidos.size());
            for (const auto& [id, pedido]: pedidosConocidos) {
                todos.push_back(pedido);
            }
            emit pedidosRecibidos(todos);
        }
        if (conFacturas) {
            ListadoFacturas facturas = protocolo->listarFacturas(versionFacturas);
            if (facturas.hayCambios) {
                versionFacturas = facturas.version;
                emit facturasRecibidas(facturas.facturas);
            }
        }
        if (conCompras) {
            ListadoCompras compras = protocolo->listarCompras(versionCompras);
            if (compras.hayCambios) {
                versionCompras = compras.version;
                emit comprasRecibidas(compras.compras);
            }
        }
    } catch (const std::exception& e) {
        desconectar(QString::fromUtf8(e.what()));
    }
}

void Conexion::ejecutar(quint64 idSolicitud, Operacion operacion, const Pedido& pedido,
                        qint64 encolado) {
    QElapsedTimer reloj;
    reloj.start();
    const qint64 cola = encolado > 0 ? reloj.msecsSinceReference() - encolado : 0;
    const bool yaConectado = static_cast<bool>(protocolo);
    if (!conectar()) {
        emit respuestaRecibida(idSolicitud, false,
                               "No hay conexión con el servidor (" + servidor() +
                                       "). Revisá que esté abierto y volvé a intentar.",
                               0);
        return;
    }

    const qint64 conexionMs = yaConectado ? 0 : reloj.elapsed();
    QElapsedTimer idaYVuelta;
    idaYVuelta.start();
    Respuesta respuesta;
    try {
        switch (operacion) {
            case Operacion::Crear:
                respuesta = protocolo->crear(pedido);
                break;
            case Operacion::Actualizar:
                respuesta = protocolo->actualizar(pedido);
                break;
            case Operacion::Eliminar:
                respuesta = protocolo->eliminar(pedido.id);
                break;
            case Operacion::Listar:
            case Operacion::SubirNota:
            case Operacion::PedirNota:
            case Operacion::EsperarCambios:
            case Operacion::ListarFacturas:
            case Operacion::CrearFactura:
            case Operacion::ActualizarFactura:
            case Operacion::EliminarFactura:
            case Operacion::SubirPdfFactura:
            case Operacion::PedirPdfFactura:
            case Operacion::IniciarSesion:
            case Operacion::CambiarContrasenia:
            case Operacion::ResetearContrasenia:
            case Operacion::ListarUsuarios:
            case Operacion::RegistrarObservador:
            case Operacion::ConsultarArchivos:
            case Operacion::EntregarArchivo:
            case Operacion::PedirImpagasAnteriores:
            case Operacion::GuardarImpagasAnteriores:
            case Operacion::EstadoObservadores:
            case Operacion::AgregarArchivosVistos:
            case Operacion::ListarCambios:
            case Operacion::ListarArchivados:
            case Operacion::ListarCompras:
            case Operacion::CrearCompra:
            case Operacion::ActualizarCompra:
            case Operacion::EliminarCompra:
            case Operacion::PedirPdfCompra:
            case Operacion::PedirDatosReporte:
            case Operacion::GuardarDatosReporte:
            case Operacion::PedirCatalogo:
            case Operacion::ConfiguracionInicial:
            case Operacion::GuardarCatalogo:
            case Operacion::CrearUsuario:
            case Operacion::EliminarUsuario:
            case Operacion::CambiarRolUsuario:
            case Operacion::ResetearConTemporal:
                // Listar se hace solo (y EsperarCambios lo hace el Vigilante); las notas van
                // por subirNota / pedirNota.
                refrescar();
                return;
        }
    } catch (const std::exception& e) {
        desconectar(QString::fromUtf8(e.what()));
        emit respuestaRecibida(idSolicitud, false,
                               "Se perdió la conexión con el servidor antes de confirmar el "
                               "cambio. Revisá la lista y volvé a intentar.",
                               0);
        return;
    }

    emit tiempos(idSolicitud, cola, conexionMs, idaYVuelta.elapsed());
    emit respuestaRecibida(idSolicitud, respuesta.exito, QString::fromStdString(respuesta.mensaje),
                           respuesta.idPedido);
    if (respuesta.exito) {
        refrescar();
    }
}

void Conexion::activarFacturas() {
    conFacturas = true;
    refrescar();
}

void Conexion::activarCompras() {
    conCompras = true;
    refrescar();
}

void Conexion::ejecutarCompra(quint64 idSolicitud, Operacion operacion, const Compra& compra,
                              const QByteArray& pdf) {
    if (!conectar()) {
        emit respuestaRecibida(idSolicitud, false,
                               "No hay conexión con el servidor (" + servidor() +
                                       "). Revisá que esté abierto y volvé a intentar.",
                               0);
        return;
    }
    Respuesta respuesta;
    try {
        if (operacion == Operacion::CrearCompra) {
            std::vector<uint8_t> datos(pdf.begin(), pdf.end());
            respuesta = protocolo->crearCompra(compra, datos);
        } else if (operacion == Operacion::ActualizarCompra) {
            respuesta = protocolo->actualizarCompra(compra);
        } else if (operacion == Operacion::EliminarCompra) {
            respuesta = protocolo->eliminarCompra(compra.id);
        } else {
            return;
        }
    } catch (const std::exception& e) {
        desconectar(QString::fromUtf8(e.what()));
        emit respuestaRecibida(idSolicitud, false,
                               "Se perdió la conexión con el servidor antes de confirmar el "
                               "cambio. Revisá la lista y volvé a intentar.",
                               0);
        return;
    }
    emit respuestaRecibida(idSolicitud, respuesta.exito, QString::fromStdString(respuesta.mensaje),
                           respuesta.idPedido);
    if (respuesta.exito) {
        refrescar();
    }
}

void Conexion::ejecutarFactura(quint64 idSolicitud, Operacion operacion, const Factura& factura) {
    if (!conectar()) {
        emit respuestaRecibida(idSolicitud, false,
                               "No hay conexión con el servidor (" + servidor() +
                                       "). Revisá que esté abierto y volvé a intentar.",
                               0);
        return;
    }
    Respuesta respuesta;
    try {
        if (operacion == Operacion::CrearFactura) {
            respuesta = protocolo->crearFactura(factura);
        } else if (operacion == Operacion::ActualizarFactura) {
            respuesta = protocolo->actualizarFactura(factura);
        } else if (operacion == Operacion::EliminarFactura) {
            respuesta = protocolo->eliminarFactura(factura.id);
        } else {
            return;
        }
    } catch (const std::exception& e) {
        desconectar(QString::fromUtf8(e.what()));
        emit respuestaRecibida(idSolicitud, false,
                               "Se perdió la conexión con el servidor antes de confirmar el "
                               "cambio. Revisá la lista y volvé a intentar.",
                               0);
        return;
    }
    emit respuestaRecibida(idSolicitud, respuesta.exito, QString::fromStdString(respuesta.mensaje),
                           respuesta.idPedido);
    if (respuesta.exito) {
        refrescar();
    }
}

void Conexion::ejecutarUsuario(quint64 idSolicitud, Operacion operacion, const QString& /*usuario*/,
                               const QString& actual, const QString& nueva) {
    if (!conectar()) {
        emit respuestaRecibida(idSolicitud, false,
                               "No hay conexión con el servidor (" + servidor() + ").", 0);
        return;
    }
    Respuesta respuesta;
    try {
        if (operacion == Operacion::CambiarContrasenia) {
            respuesta = protocolo->cambiarContrasenia(usuario, actual.toStdString(),
                                                      nueva.toStdString());
            if (respuesta.exito) {
                contrasenia = nueva.toStdString();  // para las próximas reconexiones
            }
        } else {
            return;
        }
    } catch (const std::exception& e) {
        desconectar(QString::fromUtf8(e.what()));
        emit respuestaRecibida(idSolicitud, false, "Se perdió la conexión con el servidor.", 0);
        return;
    }
    emit respuestaRecibida(idSolicitud, respuesta.exito, QString::fromStdString(respuesta.mensaje),
                           0);
}

void Conexion::ejecutarAdministracion(quint64 idSolicitud, Operacion operacion,
                                      const QString& otro, const QString& clave,
                                      const QString& texto) {
    if (!conectar()) {
        emit respuestaRecibida(idSolicitud, false,
                               "No hay conexión con el servidor (" + servidor() + ").", 0);
        return;
    }
    Respuesta respuesta;
    try {
        respuesta = operacion == Operacion::PedirCatalogo
                            ? protocolo->pedirCatalogo()
                            : protocolo->administrar(operacion, otro.toStdString(),
                                                     clave.toStdString(), texto.toStdString());
    } catch (const std::invalid_argument& e) {
        emit respuestaRecibida(idSolicitud, false, QString::fromUtf8(e.what()), 0);
        return;
    } catch (const std::exception& e) {
        desconectar(QString::fromUtf8(e.what()));
        emit respuestaRecibida(idSolicitud, false, "Se perdió la conexión con el servidor.", 0);
        return;
    }
    emit respuestaRecibida(idSolicitud, respuesta.exito, QString::fromStdString(respuesta.mensaje),
                           respuesta.idPedido);
}

void Conexion::ejecutarObservador(quint64 idSolicitud, Operacion operacion,
                                  const QString& empresa, const QString& texto) {
    if (!conectar()) {
        emit respuestaRecibida(idSolicitud, false,
                               "No hay conexión con el servidor (" + servidor() + ").", 0);
        return;
    }
    Respuesta respuesta;
    try {
        if (operacion == Operacion::RegistrarObservador) {
            respuesta = protocolo->registrarObservador(texto.toStdString());
        } else {
            respuesta = protocolo->operacionConTexto(operacion, empresa.toStdString(),
                                                     texto.toStdString());
        }
    } catch (const std::exception& e) {
        desconectar(QString::fromUtf8(e.what()));
        emit respuestaRecibida(idSolicitud, false, "Se perdió la conexión con el servidor.", 0);
        return;
    }
    emit respuestaRecibida(idSolicitud, respuesta.exito, QString::fromStdString(respuesta.mensaje),
                           respuesta.idPedido);
}

void Conexion::listarArchivados(quint64 idSolicitud) {
    if (!conectar()) {
        return;
    }
    try {
        Archivados archivados = protocolo->listarArchivados();
        emit archivadosRecibidos(idSolicitud, QString::fromStdString(archivados.fechaCorte),
                                 archivados.pedidos);
    } catch (const std::exception& e) {
        desconectar(QString::fromUtf8(e.what()));
    }
}

void Conexion::listarUsuarios(quint64 idSolicitud) {
    if (!conectar()) {
        return;
    }
    try {
        emit usuariosRecibidos(idSolicitud, protocolo->listarUsuarios());
    } catch (const std::exception& e) {
        desconectar(QString::fromUtf8(e.what()));
    }
}

void Conexion::subirNota(quint64 idSolicitud, quint32 idPedido, const QByteArray& datos,
                         Operacion operacion) {
    if (!conectar()) {
        emit respuestaRecibida(idSolicitud, false,
                               "No hay conexión con el servidor (" + servidor() +
                                       "): no se pudo guardar el PDF de la nota.",
                               idPedido);
        return;
    }
    Respuesta respuesta;
    try {
        std::vector<uint8_t> bytes(datos.begin(), datos.end());
        respuesta = protocolo->subirNota(idPedido, bytes, operacion);
    } catch (const std::exception& e) {
        desconectar(QString::fromUtf8(e.what()));
        emit respuestaRecibida(idSolicitud, false,
                               "Se perdió la conexión con el servidor mientras se guardaba el "
                               "PDF de la nota.",
                               idPedido);
        return;
    }
    emit respuestaRecibida(idSolicitud, respuesta.exito, QString::fromStdString(respuesta.mensaje),
                           idPedido);
    if (respuesta.exito) {
        refrescar();
    }
}

void Conexion::pedirNota(quint64 idSolicitud, quint32 idPedido, Operacion operacion) {
    if (!conectar()) {
        emit notaRecibida(idSolicitud, false,
                          "No hay conexión con el servidor (" + servidor() + ").", QByteArray());
        return;
    }
    Nota nota;
    try {
        nota = protocolo->pedirNota(idPedido, operacion);
    } catch (const std::exception& e) {
        desconectar(QString::fromUtf8(e.what()));
        emit notaRecibida(idSolicitud, false,
                          "Se perdió la conexión con el servidor mientras se traía el PDF.",
                          QByteArray());
        return;
    }
    QByteArray datos(reinterpret_cast<const char*>(nota.datos.data()),
                     static_cast<qsizetype>(nota.datos.size()));
    emit notaRecibida(idSolicitud, nota.exito, QString::fromStdString(nota.mensaje), datos);
}

// ---------------------------------------------------------------- Vigilante

// El servidor responde a los ~20 s aunque no cambie nada; más que eso es conexión perdida.
#define ESPERA_AVISO_MS 30000
// Si no se pudo vigilar (servidor apagado o de una versión anterior), cuándo reintentar.
#define REINTENTO_AVISO_MS 5000

// Cada cuánto se pregunta si la PC principal publicó una versión nueva del programa.
#define REVISION_VERSION_MS 30000

Vigilante::Vigilante(std::function<void()> alCambiar,
                     std::function<void(const std::string&)> alPublicarse,
                     std::string versionLocal):
        alCambiar(std::move(alCambiar)),
        alPublicarse(std::move(alPublicarse)),
        versionLocal(std::move(versionLocal)) {}

std::string Vigilante::versionPublicada(const std::string& host, const std::string& puerto) {
    try {
        ProtocoloActualizacion protocolo(Socket(host.c_str(), puerto.c_str()));
        protocolo.establecerTiempoDeEspera(TIEMPO_DE_ESPERA_MS);
        protocolo.saludar();
        return protocolo.pedirManifiesto().version;
    } catch (const std::exception&) {
        return "";
    }
}

Vigilante::~Vigilante() { parar(); }

void Vigilante::vigilar(const std::string& host, const std::string& puerto) {
    parar();
    estado = std::make_shared<Estado>();
    estado->alCambiar = alCambiar;
    estado->alPublicarse = alPublicarse;
    estado->versionLocal = versionLocal;
    // Suelto: termina solo cuando se lo detiene (sin esperarlo, por si está trabado).
    std::thread(&Vigilante::correr, estado, host, puerto).detach();
}

void Vigilante::parar() {
    if (!estado) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(estado->mutex);
        estado->detenido = true;
        if (estado->actual) {
            estado->actual->interrumpir();
        }
    }
    estado->despertar.notify_all();
    estado.reset();
}

void Vigilante::correr(std::shared_ptr<Estado> estado, std::string host, std::string puerto) {
    uint32_t version = 0;
    auto ultimaRevision = std::chrono::steady_clock::now() - std::chrono::hours(1);
    // Se revisa al conectarse (por ejemplo, cuando vuelve el servidor después de instalar una
    // versión nueva) y después cada REVISION_VERSION_MS.
    auto revisarVersion = [&] {
        if (estado->versionLocal.empty() ||
            std::chrono::steady_clock::now() - ultimaRevision <
                    std::chrono::milliseconds(REVISION_VERSION_MS)) {
            return;
        }
        ultimaRevision = std::chrono::steady_clock::now();
        std::string publicada = versionPublicada(host, puerto);
        std::lock_guard<std::mutex> lock(estado->mutex);
        if (!estado->detenido && !publicada.empty() && publicada != estado->versionLocal) {
            estado->alPublicarse(publicada);
        }
    };
    while (true) {
        try {
            ProtocoloClient protocolo(Socket(host.c_str(), puerto.c_str()));
            protocolo.establecerTiempoDeEspera(ESPERA_AVISO_MS);
            protocolo.saludar();
            {
                std::lock_guard<std::mutex> lock(estado->mutex);
                if (estado->detenido) {
                    return;
                }
                estado->actual = &protocolo;
            }
            ultimaRevision -= std::chrono::hours(1);  // recién conectado: revisar ya
            try {
                while (true) {
                    revisarVersion();
                    uint32_t nueva = protocolo.esperarCambios(version);
                    std::lock_guard<std::mutex> lock(estado->mutex);
                    if (estado->detenido) {
                        estado->actual = nullptr;
                        return;
                    }
                    // La primera respuesta sólo dice en qué versión está; al reconectarse,
                    // si cambió algo mientras tanto, también se avisa.
                    if (nueva != version && version != 0) {
                        estado->alCambiar();
                    }
                    version = nueva;
                }
            } catch (...) {
                std::lock_guard<std::mutex> lock(estado->mutex);
                estado->actual = nullptr;
                throw;
            }
        } catch (const std::exception&) {
            // Se cortó, el servidor no está o no conoce el aviso: se reintenta más tarde.
        }
        std::unique_lock<std::mutex> lock(estado->mutex);
        estado->despertar.wait_for(lock, std::chrono::milliseconds(REINTENTO_AVISO_MS),
                                   [&] { return estado->detenido; });
        if (estado->detenido) {
            return;
        }
    }
}

// ---------------------------------------------------------------- ClienteServidor

// version.txt junto al programa (la escribe empaquetar.sh y la actualiza actualizar.exe).
// Vacía si no hay (por ejemplo, al probar el programa recién compilado).
std::string ClienteServidor::versionInstalada() {
    return actualizacion::leerVersion(
            std::filesystem::path(QCoreApplication::applicationDirPath().toStdWString()));
}

ClienteServidor::ClienteServidor(const QString& host, const QString& puerto, int intervaloMs,
                                 QObject* parent, const QString& usuario,
                                 const QString& contrasenia):
        QObject(parent),
        usuarioActual(usuario),
        contraseniaActual(contrasenia),
        hostActual(host),
        puertoActual(puerto) {
    qRegisterMetaType<std::vector<InfoUsuario>>();
    qRegisterMetaType<std::vector<Pedido>>();
    qRegisterMetaType<Pedido>();
    qRegisterMetaType<Operacion>();
    qRegisterMetaType<std::vector<Factura>>();
    qRegisterMetaType<Factura>();
    qRegisterMetaType<std::vector<Compra>>();
    qRegisterMetaType<Compra>();

    conexion = new Conexion(host, puerto, intervaloMs, usuario, contrasenia);
    conexion->moveToThread(&hilo);
    connect(&hilo, &QThread::started, conexion, &Conexion::iniciar);
    connect(&hilo, &QThread::finished, conexion, &QObject::deleteLater);
    connect(conexion, &Conexion::estadoCambiado, this, &ClienteServidor::estadoCambiado);
    connect(conexion, &Conexion::pedidosRecibidos, this, &ClienteServidor::pedidosRecibidos);
    connect(conexion, &Conexion::facturasRecibidas, this, &ClienteServidor::facturasRecibidas);
    connect(conexion, &Conexion::comprasRecibidas, this, &ClienteServidor::comprasRecibidas);
    connect(conexion, &Conexion::tiempos, this, &ClienteServidor::tiempos);
    connect(conexion, &Conexion::respuestaRecibida, this, &ClienteServidor::respuestaRecibida);
    // Si cambió la propia contraseña, recordarla (para el reinicio automático).
    connect(conexion, &Conexion::respuestaRecibida, this,
            [this](quint64 id, bool exito, const QString&, quint32) {
                auto it = pendienteContrasenia.find(id);
                if (it != pendienteContrasenia.end()) {
                    if (exito) {
                        contraseniaActual = it->second;
                    }
                    pendienteContrasenia.erase(it);
                }
            });
    connect(conexion, &Conexion::notaRecibida, this, &ClienteServidor::notaRecibida);
    connect(conexion, &Conexion::usuariosRecibidos, this, &ClienteServidor::usuariosRecibidos);
    connect(conexion, &Conexion::archivadosRecibidos, this, &ClienteServidor::archivadosRecibidos);
    connect(conexion, &Conexion::sesionRechazada, this, &ClienteServidor::sesionRechazada);
    connect(conexion, &Conexion::servidorIncompatible, this,
            &ClienteServidor::servidorIncompatible);
    hilo.start();

    // Apenas el servidor avisa que hubo un cambio, pedir los pedidos.
    vigilante = std::make_unique<Vigilante>(
            [destino = conexion] {
                QMetaObject::invokeMethod(destino, &Conexion::refrescar, Qt::QueuedConnection);
            },
            [this](const std::string& version) {
                QString texto = QString::fromStdString(version);
                QMetaObject::invokeMethod(
                        this, [this, texto] { emit versionNueva(texto); }, Qt::QueuedConnection);
            },
            versionInstalada());
    vigilante->vigilar(host.toStdString(), puerto.toStdString());
}

ClienteServidor::~ClienteServidor() {
    vigilante.reset();  // antes que la Conexion, a la que le avisa
    hilo.quit();
    // Si la conexión está trabada intentando conectarse a una PC que no responde, no se
    // espera a que falle: se corta el hilo para poder cerrar el programa.
    if (!hilo.wait(ESPERA_CIERRE_MS)) {
        hilo.terminate();
        hilo.wait();
    }
}

quint64 ClienteServidor::enviar(Operacion operacion, const Pedido& pedido) {
    quint64 id = proximaSolicitud++;
    Conexion* destino = conexion;
    QElapsedTimer ahora;
    ahora.start();
    const qint64 encolado = ahora.msecsSinceReference();
    QMetaObject::invokeMethod(
            conexion,
            [destino, id, operacion, pedido, encolado] {
                destino->ejecutar(id, operacion, pedido, encolado);
            },
            Qt::QueuedConnection);
    return id;
}

quint64 ClienteServidor::subirNota(quint32 idPedido, const QByteArray& datos) {
    quint64 id = proximaSolicitud++;
    Conexion* destino = conexion;
    QMetaObject::invokeMethod(
            conexion, [destino, id, idPedido, datos] { destino->subirNota(id, idPedido, datos); },
            Qt::QueuedConnection);
    return id;
}

quint64 ClienteServidor::pedirNota(quint32 idPedido) {
    quint64 id = proximaSolicitud++;
    Conexion* destino = conexion;
    QMetaObject::invokeMethod(
            conexion, [destino, id, idPedido] { destino->pedirNota(id, idPedido); },
            Qt::QueuedConnection);
    return id;
}

void ClienteServidor::cambiarServidor(const QString& host, const QString& puerto) {
    hostActual = host;
    puertoActual = puerto;
    vigilante->vigilar(host.toStdString(), puerto.toStdString());
    Conexion* destino = conexion;
    QMetaObject::invokeMethod(
            conexion, [destino, host, puerto] { destino->cambiarServidor(host, puerto); },
            Qt::QueuedConnection);
}

void ClienteServidor::refrescar() {
    QMetaObject::invokeMethod(conexion, &Conexion::refrescar, Qt::QueuedConnection);
}

QString ClienteServidor::host() const { return hostActual; }

QString ClienteServidor::puerto() const { return puertoActual; }

void ClienteServidor::activarFacturas() {
    QMetaObject::invokeMethod(conexion, &Conexion::activarFacturas, Qt::QueuedConnection);
}

void ClienteServidor::activarCompras() {
    QMetaObject::invokeMethod(conexion, &Conexion::activarCompras, Qt::QueuedConnection);
}

quint64 ClienteServidor::enviarCompra(Operacion operacion, const Compra& compra,
                                      const QByteArray& pdf) {
    quint64 id = proximaSolicitud++;
    Conexion* destino = conexion;
    QMetaObject::invokeMethod(
            conexion,
            [destino, id, operacion, compra, pdf] {
                destino->ejecutarCompra(id, operacion, compra, pdf);
            },
            Qt::QueuedConnection);
    return id;
}

quint64 ClienteServidor::pedirPdfCompra(quint32 idCompra) {
    quint64 id = proximaSolicitud++;
    Conexion* destino = conexion;
    QMetaObject::invokeMethod(
            conexion,
            [destino, id, idCompra] { destino->pedirNota(id, idCompra, Operacion::PedirPdfCompra); },
            Qt::QueuedConnection);
    return id;
}

quint64 ClienteServidor::enviarFactura(Operacion operacion, const Factura& factura) {
    quint64 id = proximaSolicitud++;
    Conexion* destino = conexion;
    QMetaObject::invokeMethod(
            conexion,
            [destino, id, operacion, factura] { destino->ejecutarFactura(id, operacion, factura); },
            Qt::QueuedConnection);
    return id;
}

quint64 ClienteServidor::subirPdfFactura(quint32 idFactura, const QByteArray& datos) {
    quint64 id = proximaSolicitud++;
    Conexion* destino = conexion;
    QMetaObject::invokeMethod(
            conexion,
            [destino, id, idFactura, datos] {
                destino->subirNota(id, idFactura, datos, Operacion::SubirPdfFactura);
            },
            Qt::QueuedConnection);
    return id;
}

quint64 ClienteServidor::pedirPdfFactura(quint32 idFactura) {
    quint64 id = proximaSolicitud++;
    Conexion* destino = conexion;
    QMetaObject::invokeMethod(
            conexion,
            [destino, id, idFactura] { destino->pedirNota(id, idFactura, Operacion::PedirPdfFactura); },
            Qt::QueuedConnection);
    return id;
}

quint64 ClienteServidor::cambiarContrasenia(const QString& actual, const QString& nueva) {
    quint64 id = proximaSolicitud++;
    Conexion* destino = conexion;
    // Se guarda ya: si el cambio falla, la conexión sigue con la de antes (está en la Conexion).
    QMetaObject::invokeMethod(
            conexion,
            [destino, id, actual, nueva] {
                destino->ejecutarUsuario(id, Operacion::CambiarContrasenia, QString(), actual,
                                         nueva);
            },
            Qt::QueuedConnection);
    pendienteContrasenia[id] = nueva;
    return id;
}

quint64 ClienteServidor::pedirArchivados() {
    quint64 id = proximaSolicitud++;
    Conexion* destino = conexion;
    QMetaObject::invokeMethod(
            conexion, [destino, id] { destino->listarArchivados(id); }, Qt::QueuedConnection);
    return id;
}

quint64 ClienteServidor::operacionObservador(Operacion operacion, const QString& empresa,
                                             const QString& texto) {
    quint64 id = proximaSolicitud++;
    Conexion* destino = conexion;
    QMetaObject::invokeMethod(
            conexion,
            [destino, id, operacion, empresa, texto] {
                destino->ejecutarObservador(id, operacion, empresa, texto);
            },
            Qt::QueuedConnection);
    return id;
}

quint64 ClienteServidor::pedirCatalogo() { return administrar(Operacion::PedirCatalogo, QString()); }

quint64 ClienteServidor::administrar(Operacion operacion, const QString& usuario,
                                     const QString& contrasenia, const QString& texto) {
    quint64 id = proximaSolicitud++;
    Conexion* destino = conexion;
    QMetaObject::invokeMethod(
            conexion,
            [destino, id, operacion, usuario, contrasenia, texto] {
                destino->ejecutarAdministracion(id, operacion, usuario, contrasenia, texto);
            },
            Qt::QueuedConnection);
    return id;
}

quint64 ClienteServidor::pedirUsuarios() {
    quint64 id = proximaSolicitud++;
    Conexion* destino = conexion;
    QMetaObject::invokeMethod(
            conexion, [destino, id] { destino->listarUsuarios(id); }, Qt::QueuedConnection);
    return id;
}

QString ClienteServidor::usuario() const { return usuarioActual; }

QString ClienteServidor::contrasenia() const { return contraseniaActual; }
