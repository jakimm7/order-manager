#ifndef VENTANA_CARGA_H
#define VENTANA_CARGA_H

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <vector>

#include <QElapsedTimer>
#include <QMainWindow>
#include <QString>
#include <QStringList>

#include "../app_src/conexion.h"
#include "../common_src/pedido.h"

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTabWidget;
class PestaniaPersonas;
class PestaniaRanking;
class PestaniaVentas;
class PestaniaTiempos;
class PestaniaCompras;
class PestaniaFacturas;
class QTableWidget;

/*
 * Programa de carga: cargar notas de pedido (PDF) o pedidos a mano, cambiar sus estados y
 * ver el historial. Los datos viven en el servidor; esta ventana se actualiza sola.
 *
 * Modos restringidos (no se cargan, editan ni eliminan pedidos):
 *  - Depósito: sólo se marca Pedido (completo, quién lo armó), Mercadería y Bordado.
 *  - Facturación: sólo se marca Facturado / No facturado.
 * En los dos se puede ver el PDF de la nota.
 * */
// Qué muestra y deja hacer la ventana, según el usuario que entró:
//  - Completo: la carga de pedidos con sus estadísticas (usuarios de carga).
//  - Deposito / Facturacion: sólo lo suyo.
//  - Administrador: todo (carga, estadísticas, facturas y usuarios).
enum class ModoCarga { Completo, Deposito, Facturacion, Administrador };

class VentanaCarga: public QMainWindow {
    Q_OBJECT

public:
    VentanaCarga(const QString& host, const QString& puerto, ModoCarga modo,
                 const QString& usuario, const QString& contrasenia, QWidget* parent = nullptr);

protected:
    // Se pueden soltar uno o varios PDF sobre la ventana.
    void dragEnterEvent(QDragEnterEvent* evento) override;
    void dropEvent(QDropEvent* evento) override;

private:
    void cambiarContrasenia();
    void cerrarSesion();
    quint64 cambioContrasenia = 0;
    bool sesionRechazadaMostrada = false;


    // Cambio enviado al servidor que espera respuesta: si falla, se reabre el formulario.
    struct Pendiente {
        Operacion operacion;
        Pedido pedido;
        // PDF de la nota a guardar en el servidor cuando se cree el pedido (si se cargó de un PDF).
        QString rutaNota;
        // Cambios en lote (montos leídos de los PDF): sin mensajes ni saltar al pedido.
        bool silencioso = false;
        // Cambio rápido que ya se muestra: cómo estaba, para volver atrás si falla.
        std::optional<Pedido> anterior;
        QElapsedTimer enviado;  // para avisar si la respuesta tarda
        // Lo que midió la conexión (ms): esperando en esta PC, reconectándose, ida y vuelta.
        qint64 cola = -1, conexion = 0, idaYVuelta = 0;
    };

    ClienteServidor cliente;
    const ModoCarga modo;
    const bool soloDeposito;     // modo == Deposito
    const bool soloFacturacion;  // modo == Facturacion
    const bool restringido;      // depósito o facturación: no carga, edita ni elimina
    // Lo que se muestra: los del servidor y, con "Incluir lo archivado", también los viejos.
    std::vector<Pedido> pedidos;
    std::vector<Pedido> pedidosServidor;
    std::vector<Pedido> archivados;
    bool conArchivados = false;
    quint64 pedidoDeArchivados = 0;
    // Pedido del catálogo de empresas y vendedores (se refresca cada tanto, por si el
    // administrador lo cambió desde otra PC).
    quint64 pedidoCatalogo = 0;
    QCheckBox* casillaArchivados = nullptr;
    QLabel* etiquetaArchivados = nullptr;
    void juntarPedidos();
    std::map<quint64, Pendiente> pendientes;

    // Notas pedidas al servidor para abrirlas: id de solicitud -> pedido.
    std::map<quint64, Pedido> notasPedidas;

    // Notas pedidas sólo para leer su monto neto: id de solicitud -> id del pedido.
    std::map<quint64, quint32> notasParaMonto;
    int montosLeidos = 0, montosSinSubtotal = 0;
    bool conectado = false;
    bool avisoIncompatibleMostrado = false;

    // Pedido a seleccionar cuando aparezca en la lista (recién cargado o editado).
    quint32 seleccionarAlLlegar = 0;

    QPushButton* botonCargar;
    QPushButton* botonNuevo;
    QPushButton* botonEditar;
    QPushButton* botonEliminar;
    QPushButton* botonVerNota;
    QPushButton* botonReporte = nullptr;  // sólo el administrador
    void abrirReporte();
    QLineEdit* buscador;
    QTabWidget* pestanias;
    // Rankings y ventas: en la carga completa (el de armadores, también en el depósito).
    PestaniaRanking* ranking = nullptr;
    PestaniaPersonas* armadores = nullptr;     // también en el depósito
    PestaniaPersonas* repartidores = nullptr;
    PestaniaVentas* ventas = nullptr;
    PestaniaTiempos* tiempos = nullptr;
    std::vector<PestaniaFacturas*> facturas;  // sólo en facturación: una por empresa
    // Las estadísticas se recalculan sólo si están a la vista; las demás quedan pendientes
    // hasta que se abren.
    std::set<QWidget*> estadisticasDesactualizadas;
    void actualizarEstadisticas(QWidget* pestania);
    // La pestaña "Estadísticas" (con una subpestaña por estadística) y la que se ve ahora
    // (nullptr si no se está mirando Estadísticas).
    QTabWidget* estadisticas = nullptr;
    QWidget* estadisticaVisible() const;
    PestaniaCompras* compras = nullptr;  // todos menos facturación
    QTableWidget* tablaPantalla;
    QTableWidget* tablaHistorial;
    QLabel* etiquetaConexion;
    QLabel* etiquetaPantalla;

    void construir();
    QTableWidget* crearTabla();

    // Redibuja las dos tablas con `pedidos`, manteniendo la selección.
    // `anteriores`: lo que se mostraba (para actualizar sólo las filas que cambiaron).
    void mostrarPedidos(const std::vector<Pedido>* anteriores = nullptr);
    void llenarTabla(QTableWidget* tabla, bool historial, quint32 idElegido);
    void llenarFila(QTableWidget* tabla, int fila, const Pedido& pedido);
    bool actualizarFilas(const std::vector<Pedido>& anteriores);
    // Muestra un cambio antes de que lo confirme la PC principal.
    void mostrarLocal(const Pedido& pedido);
    bool hayFilasOcultas = false;
    void aplicarFiltro();

    QTableWidget* tablaActual() const;
    const Pedido* seleccionado() const;
    const Pedido* buscarPorId(quint32 id) const;
    const Pedido* buscarPorNP(const std::string& numeroNP) const;

    void elegirPdfs();
    void cargarPdfs(const QStringList& rutas);
    void nuevoManual();
    void editar();
    void eliminar();

    // Abre el formulario y, si se guarda, envía el pedido. `rutaNota`: el PDF del que salió,
    // que se guarda en el servidor una vez creado el pedido.
    void abrirFormulario(const Pedido& pedido, bool completoDefinido, const QString& titulo,
                         const QString& rutaNota = QString());

    // PDF de la nota de pedido: guardarlo en el servidor, elegir uno para un pedido que no lo
    // tiene, y abrirlo (lo trae del servidor y lo abre con el visor de PDF de la PC).
    void subirNota(quint32 idPedido, const QString& ruta);
    void adjuntarNota();
    void verNota();

    // Lee el SUBTOTAL de los PDF guardados de los pedidos sin monto y lo guarda.
    void completarMontosDesdePdf();
    void alRecibirNotaParaMonto(quint32 idPedido, bool exito, const QByteArray& datos);
    void alRecibirNota(quint64 idSolicitud, bool exito, const QString& mensaje,
                       const QByteArray& datos);

    // Cambia un estado del pedido seleccionado sin abrir el formulario (menú contextual).
    void cambioRapido(const std::function<void(Pedido&)>& cambio);

    // "Completo" desde el menú: pide quién armó el pedido.
    void marcarCompleto();

    // "Entregado parcial" o "Entregado": pide quién repartió (obligatorio). Devuelve false si
    // se canceló.
    bool pedirRepartidor(const Pedido& pedido, EstadoEntrega entrega, QString& nombre);
    void marcarEntregado(EstadoEntrega entrega);
    void menuContextual(QTableWidget* tabla, const QPoint& posicion);

    quint64 enviar(Operacion operacion, const Pedido& pedido, const QString& rutaNota = QString());
    void alRecibirRespuesta(quint64 idSolicitud, bool exito, const QString& mensaje,
                            quint32 idPedido);
    void alCambiarEstado(bool conectadoAhora, const QString& detalle);

    void actualizarAcciones();

    // IP a la que se tiene que conectar la pantalla.
    QString direccionParaPantalla() const;
};

#endif
