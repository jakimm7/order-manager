#ifndef CONEXION_H
#define CONEXION_H

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <QByteArray>
#include <QMetaType>
#include <QObject>
#include <QString>
#include <QThread>

#include "../common_src/mensajes.h"
#include "../common_src/pedido.h"
#include "../common_src/protocolo.h"

class QTimer;

Q_DECLARE_METATYPE(std::vector<Pedido>)
Q_DECLARE_METATYPE(std::vector<Factura>)
Q_DECLARE_METATYPE(Factura)
Q_DECLARE_METATYPE(std::vector<Compra>)
Q_DECLARE_METATYPE(Compra)
Q_DECLARE_METATYPE(std::vector<InfoUsuario>)

/*
 * Habla con el servidor desde un hilo propio, para que la ventana nunca se congele (conectarse
 * a una PC apagada puede tardar ~20 segundos en fallar).
 *
 * Cada `intervaloMs` pide los pedidos (el servidor sólo los manda si cambiaron). Si se pierde
 * la conexión, reintenta solo en el próximo intervalo.
 *
 * No se usa directamente: la crea y la maneja ClienteServidor.
 * */
class Conexion: public QObject {
    Q_OBJECT

public:
    // Con `usuario`, al conectarse (y al reconectarse) inicia sesión; sin usuario (la pantalla)
    // sólo puede mirar.
    Conexion(const QString& host, const QString& puerto, int intervaloMs,
             const QString& usuario = QString(), const QString& contrasenia = QString());
    ~Conexion() override;

public slots:
    // Arranca el sondeo periódico. Se llama una vez, ya en el hilo de la conexión.
    void iniciar();

    void cambiarServidor(const QString& host, const QString& puerto);

    // Pide los pedidos ahora, sin esperar al próximo intervalo.
    void refrescar();

    // Crear, Actualizar o Eliminar (`pedido.id`). Responde con `respuestaRecibida`.
    // `encolado`: cuándo se pidió (reloj de QElapsedTimer::msecsSinceReference), para medir
    // cuánto esperó antes de mandarse.
    void ejecutar(quint64 idSolicitud, Operacion operacion, const Pedido& pedido,
                  qint64 encolado = 0);

    // Guarda el PDF de la nota del pedido. Responde con `respuestaRecibida`.
    void subirNota(quint64 idSolicitud, quint32 idPedido, const QByteArray& datos,
                   Operacion operacion = Operacion::SubirNota);

    // Trae el PDF de la nota del pedido. Responde con `notaRecibida`.
    void pedirNota(quint64 idSolicitud, quint32 idPedido,
                   Operacion operacion = Operacion::PedirNota);

    // Desde ahora, en cada refresco también trae las facturas (sólo la PC de facturación).
    void activarFacturas();
    // Desde que se llama, en cada refresco también se piden las compras.
    void activarCompras();
    void ejecutarCompra(quint64 idSolicitud, Operacion operacion, const Compra& compra,
                        const QByteArray& pdf);

    // CrearFactura, ActualizarFactura o EliminarFactura. Responde con `respuestaRecibida`.
    void ejecutarFactura(quint64 idSolicitud, Operacion operacion, const Factura& factura);

    // Observador de facturas: RegistrarObservador (texto = nombre de la PC), impagas
    // anteriores, estado y archivos vistos. Responde con respuestaRecibida (el mensaje trae
    // lo pedido: la clave, la lista, el estado).
    void ejecutarObservador(quint64 idSolicitud, Operacion operacion, const QString& empresa,
                            const QString& texto);
    // CambiarContrasenia (la propia). Responde con `respuestaRecibida`.
    void ejecutarUsuario(quint64 idSolicitud, Operacion operacion, const QString& usuario,
                         const QString& actual, const QString& nueva);

    // PedirCatalogo, o una de ProtocoloClient::administrar. Responde con `respuestaRecibida`
    // (PedirCatalogo: el mensaje trae el catálogo).
    void ejecutarAdministracion(quint64 idSolicitud, Operacion operacion, const QString& usuario,
                                const QString& contrasenia, const QString& texto);

    // Lista de usuarios (sólo el administrador). Responde con `usuariosRecibidos`.
    void listarUsuarios(quint64 idSolicitud);

    // Los pedidos archivados. Responde con `archivadosRecibidos`.
    void listarArchivados(quint64 idSolicitud);

signals:
    void estadoCambiado(bool conectado, const QString& detalle);
    void pedidosRecibidos(const std::vector<Pedido>& pedidos);
    void facturasRecibidas(const std::vector<Factura>& facturas);
    void comprasRecibidas(const std::vector<Compra>& compras);
    // Antes de respuestaRecibida: en qué se fue el tiempo (ms) de una solicitud. `cola`:
    // esperando a que terminara lo anterior; `conexion`: reconectarse (e iniciar sesión);
    // `idaYVuelta`: desde que se mandó hasta que contestó la PC principal (red + PC principal).
    void tiempos(quint64 idSolicitud, qint64 cola, qint64 conexion, qint64 idaYVuelta);
    void respuestaRecibida(quint64 idSolicitud, bool exito, const QString& mensaje,
                           quint32 idPedido);
    void notaRecibida(quint64 idSolicitud, bool exito, const QString& mensaje,
                      const QByteArray& datos);

    // En la dirección configurada responde un programa que no es el servidor del tablero.
    void servidorIncompatible();

    void usuariosRecibidos(quint64 idSolicitud, const std::vector<InfoUsuario>& usuarios);
    void archivadosRecibidos(quint64 idSolicitud, const QString& fechaCorte,
                             const std::vector<Pedido>& pedidos);

    // El servidor no aceptó el usuario y contraseña (por ejemplo, se la resetearon).
    void sesionRechazada(const QString& mensaje);

private:
    std::string host, puerto;
    std::string usuario, contrasenia;
    int intervaloMs;
    QTimer* temporizador = nullptr;
    std::unique_ptr<ProtocoloClient> protocolo;
    uint32_t version = 0;
    std::map<uint32_t, Pedido> pedidosConocidos;  // para juntar lo que cambió con lo que había
    bool conFacturas = false;
    uint32_t versionFacturas = 0;
    bool conCompras = false;
    uint32_t versionCompras = 0;

    bool conectado = false;
    QString ultimoDetalle;

    // Conecta si hace falta. Devuelve si quedó conectado.
    bool conectar();

    // Descarta la conexión rota.
    void desconectar(const QString& motivo);

    void avisarEstado(bool conectadoAhora, const QString& detalle);

    QString servidor() const;
};

/*
 * Aviso de cambios: con una segunda conexión le pide al servidor que avise apenas cambie algo
 * (EsperarCambios), y entonces llama a `alCambiar`. Así un pedido cargado en una PC aparece
 * en las demás al instante, en vez de al próximo sondeo. Corre en un hilo propio.
 *
 * Si el servidor es de una versión que no conoce el aviso, o se corta la conexión, reintenta
 * cada tanto; mientras tanto sigue andando el sondeo periódico de la Conexion.
 * */
class Vigilante {
public:
    // `alCambiar`: cambiaron los pedidos. `alPublicarse`: la PC principal reparte una
    // versión del programa distinta de `versionLocal` (si `versionLocal` está vacía, no se
    // revisa). Se llaman desde el hilo del vigilante.
    Vigilante(std::function<void()> alCambiar,
              std::function<void(const std::string&)> alPublicarse, std::string versionLocal);
    ~Vigilante();

    Vigilante(const Vigilante&) = delete;
    Vigilante& operator=(const Vigilante&) = delete;

    // Empieza (o vuelve a empezar) a vigilar ese servidor.
    void vigilar(const std::string& host, const std::string& puerto);

private:
    // Lo comparte con su hilo, que puede seguir vivo un rato (trabado conectándose a una PC
    // que no responde) después de que se lo detiene.
    struct Estado {
        std::function<void()> alCambiar;
        std::function<void(const std::string&)> alPublicarse;
        std::string versionLocal;
        std::mutex mutex;
        std::condition_variable despertar;
        bool detenido = false;
        ProtocoloClient* actual = nullptr;  // para cortar la espera al detener
    };

    std::function<void()> alCambiar;
    std::function<void(const std::string&)> alPublicarse;
    std::string versionLocal;
    std::shared_ptr<Estado> estado;

    void parar();
    static void correr(std::shared_ptr<Estado> estado, std::string host, std::string puerto);

    // Versión del programa que reparte la PC principal ("" si no reparte o no responde).
    static std::string versionPublicada(const std::string& host, const std::string& puerto);
};

/*
 * Lo que usan las ventanas: crea la Conexion en un hilo aparte y reenvía sus señales al hilo
 * de la ventana.
 * */
class ClienteServidor: public QObject {
    Q_OBJECT

public:
    // Con `usuario` inicia sesión con el servidor (para poder cambiar cosas).
    ClienteServidor(const QString& host, const QString& puerto, int intervaloMs,
                    QObject* parent = nullptr, const QString& usuario = QString(),
                    const QString& contrasenia = QString());
    ~ClienteServidor() override;

    // Envía una operación. Devuelve el id de solicitud que llega en `respuestaRecibida`.
    quint64 enviar(Operacion operacion, const Pedido& pedido);

    // Guarda el PDF de la nota. El resultado llega en `respuestaRecibida`.
    quint64 subirNota(quint32 idPedido, const QByteArray& datos);

    // Pide el PDF de la nota. Llega en `notaRecibida`.
    quint64 pedirNota(quint32 idPedido);

    // PDF de una factura en el servidor: guardar (respuesta en `respuestaRecibida`) y pedir
    // (llega en `notaRecibida`).
    quint64 subirPdfFactura(quint32 idFactura, const QByteArray& datos);
    quint64 pedirPdfFactura(quint32 idFactura);

    void cambiarServidor(const QString& host, const QString& puerto);

    void refrescar();

    QString host() const;
    QString puerto() const;

    // Versión del programa instalado (version.txt junto al .exe), vacía si no hay.
    static std::string versionInstalada();

    // Facturas (sólo la PC de facturación): activarlas una vez; después llegan en
    // `facturasRecibidas` y las operaciones responden en `respuestaRecibida`.
    void activarFacturas();
    quint64 enviarFactura(Operacion operacion, const Factura& factura);

    // Compras: la lista llega en `comprasRecibidas`; `pdf` sólo al crear. El PDF de una se
    // pide con pedirPdfCompra (llega en `notaRecibida`).
    void activarCompras();
    quint64 enviarCompra(Operacion operacion, const Compra& compra,
                         const QByteArray& pdf = QByteArray());
    quint64 pedirPdfCompra(quint32 idCompra);

    // Usuarios: cambiar la propia contraseña y pedir la lista (administrador, llega en
    // `usuariosRecibidos`).
    quint64 cambiarContrasenia(const QString& actual, const QString& nueva);

    // Catálogo de empresas y vendedores (llega en `respuestaRecibida`, en el mensaje) y
    // operaciones del administrador (ver ProtocoloClient::administrar).
    quint64 pedirCatalogo();
    quint64 administrar(Operacion operacion, const QString& usuario,
                        const QString& contrasenia = QString(), const QString& texto = QString());
    // Ver Conexion::ejecutarObservador.
    // Los pedidos archivados (llegan en `archivadosRecibidos`).
    quint64 pedirArchivados();
    quint64 operacionObservador(Operacion operacion, const QString& empresa = QString(),
                                const QString& texto = QString());
    quint64 pedirUsuarios();

    QString usuario() const;
    QString contrasenia() const;  // para el reinicio automático (no se guarda en disco)

signals:
    void usuariosRecibidos(quint64 idSolicitud, const std::vector<InfoUsuario>& usuarios);
    void archivadosRecibidos(quint64 idSolicitud, const QString& fechaCorte,
                             const std::vector<Pedido>& pedidos);
    void sesionRechazada(const QString& mensaje);
    void estadoCambiado(bool conectado, const QString& detalle);
    void pedidosRecibidos(const std::vector<Pedido>& pedidos);
    void facturasRecibidas(const std::vector<Factura>& facturas);
    void comprasRecibidas(const std::vector<Compra>& compras);
    void tiempos(quint64 idSolicitud, qint64 cola, qint64 conexion, qint64 idaYVuelta);
    void respuestaRecibida(quint64 idSolicitud, bool exito, const QString& mensaje,
                           quint32 idPedido);
    void notaRecibida(quint64 idSolicitud, bool exito, const QString& mensaje,
                      const QByteArray& datos);
    void servidorIncompatible();

    // La PC principal reparte una versión del programa distinta de la instalada.
    void versionNueva(const QString& version);

private:
    QThread hilo;
    Conexion* conexion;
    quint64 proximaSolicitud = 1;
    QString usuarioActual, contraseniaActual;
    std::map<quint64, QString> pendienteContrasenia;
    QString hostActual, puertoActual;
    std::unique_ptr<Vigilante> vigilante;
};

#endif
