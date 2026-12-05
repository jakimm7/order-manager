#ifndef FACTURAS_H
#define FACTURAS_H

#include <functional>
#include <map>
#include <set>
#include <vector>

#include <QDateTime>
#include <QDialog>
#include <QString>
#include <QStringList>
#include <QWidget>

#include "../app_src/factura_pdf.h"
#include "../common_src/factura.h"
#include "../common_src/pedido.h"

class ClienteServidor;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTabBar;
class QTableWidget;
class QTimer;

/*
 * Pestañas "Facturas <empresa>", una por cada empresa del catálogo (PC de facturación y la
 * principal).
 *
 * Los PDF los levanta el OBSERVADOR (observador.exe), un programa oculto que corre siempre en
 * la PC donde se guardan las facturas y se los manda al servidor; el servidor los lee, descarta
 * los repetidos y los carga (solos si el cliente ya es de un vendedor). Esta pestaña sólo
 * muestra lo que hay en el servidor, pregunta el vendedor de las que lo esperan (al abrirla) y
 * permite marcar pagos. Al elegir la carpeta en una PC, esa PC pasa a tener el observador.
 * */

// Formulario de una factura: para elegir el vendedor de una nueva (y corregir lo que se
// haya leído mal), o para editar una ya cargada.
class DialogoFactura: public QDialog {
    Q_OBJECT

public:
    enum class Decision { Cargar, MasTarde, Ignorar };

    // Nueva (esperando vendedor): `lectura` es lo leído del PDF; `posicion` / `total` para
    // "1 de 3". `verPdf` abre su PDF.
    DialogoFactura(const LecturaFactura& lectura, const QString& vendedorSugerido,
                   const QString& motivoSugerencia, std::function<void()> verPdf, int posicion,
                   int total, QWidget* parent = nullptr);

    // Edición de una ya cargada (`verPdf` vacío si no tiene PDF).
    DialogoFactura(const Factura& factura, std::function<void()> verPdf,
                   QWidget* parent = nullptr);

    // Alta a mano (de la empresa `empresa`): todo vacío, con la opción de elegir el PDF para
    // completar los datos solos.
    DialogoFactura(const QString& empresa, QWidget* parent = nullptr);

    // El PDF elegido en el alta a mano (vacío si no se eligió).
    QString pdfElegido() const;

    Factura resultado() const;
    Decision decision() const;

private:
    Factura original;
    QString rutaPdf;
    Decision eleccion = Decision::MasTarde;

    QComboBox* tipo;
    QLineEdit* letra;
    QLineEdit* numero;
    QLineEdit* fecha;
    QComboBox* empresa;
    QLineEdit* razonSocial;
    QLineEdit* monto;
    QLineEdit* total;
    QLineEdit* aplicaA;  // nota de crédito: la factura a la que se aplica
    QComboBox* vendedor;
    QComboBox* pago = nullptr;       // sólo al editar
    QLineEdit* cobrado = nullptr;    // con pago parcial: cuánto se cobró
    QPushButton* botonAceptar = nullptr;
    QLabel* error = nullptr;

    void construir(const Factura& factura, bool nueva);
    void rellenar(const Factura& factura);  // pone los datos en el formulario
    void elegirPdf();
    QLabel* etiquetaPdf = nullptr;
    void validar();
    void aceptar();
};

class PestaniaFacturas: public QWidget {
    Q_OBJECT

public:
    // Una pestaña por empresa: `clave` para sus ajustes ("ejemplo"), `empresa` como figura en
    // las facturas ("EMPRESA EJEMPLO S.R.L."). Muestra sólo las facturas de esa empresa.
    PestaniaFacturas(ClienteServidor& cliente, const QString& clave, const QString& empresa,
                     QWidget* parent = nullptr);

    // Los pedidos sirven para sugerir el vendedor (por la orden de compra o el cliente).
    void actualizarPedidos(const std::vector<Pedido>& todos);

    // La búsqueda de arriba de la ventana: con texto, muestra los comprobantes que coinciden
    // de todos los meses.
    void filtrar(const QString& texto);

    // Cuántas facturas esperan que se les asigne vendedor.
    int cantidadNuevas() const;

    // Al abrir la pestaña, las facturas pagadas que `usuario` todavía no vio (en esta PC) se
    // ven en azul hasta que se cambia de pestaña.
    void resaltarPagadasNuevas(const QString& usuario);

signals:
    // Cambió la cantidad de nuevas (para el título de la pestaña).
    void nuevasCambiaron(int cantidad);

protected:
    void showEvent(QShowEvent* evento) override;
    void hideEvent(QHideEvent* evento) override;

private:
    // Para qué era cada solicitud al servidor.
    enum class Solicitud {
        Comun,          // cambios de facturas: si falla, se avisa
        Asignar,        // asignarle el vendedor a una que lo esperaba
        Automatica,     // lo mismo, sola (cliente conocido)
        NoCargar,       // "No cargar" de una que esperaba vendedor
        AltaAMano,
        Clave,          // RegistrarObservador
        Estado,         // EstadoObservadores
        Impagas,        // PedirImpagasAnteriores (para editarla)
        GuardarImpagas,
        Migracion,      // lo que esta PC tenía guardado de antes del observador
        MigracionImpagas,
        PdfSubido,
    };

    ClienteServidor& cliente;
    const QString clave;
    const QString empresa;
    std::vector<Factura> facturas;  // las de todas las empresas
    std::vector<Pedido> pedidos;
    bool facturasRecibidas = false;
    bool preguntando = false;
    bool preguntarAlRecibir = false;  // la pestaña se abrió antes de que llegara la lista

    std::map<quint64, std::pair<Solicitud, quint32>> solicitudes;  // id -> qué y factura
    std::set<quint32> enviadas;         // esperando vendedor, con la respuesta ya mandada
    std::set<quint32> noAutomaticas;    // no se pudieron cargar solas: se pregunta
    std::map<quint64, QString> pdfsAMano;  // alta a mano -> PDF elegido (se sube al confirmarse)
    std::map<quint64, quint32> pdfsPedidos;  // solicitud de PDF -> factura
    QString ultimaAutomatica;
    int mesPedido = 0;                     // mes a mostrar cuando llegue la lista
    int migracionesPendientes = 0;

    QTimer* temporizadorEstado;
    QLabel* etiquetaObservador;
    QLabel* aviso;
    QPushButton* botonAsignar;
    QComboBox* selectorMes;
    QTabBar* vendedores;
    QTableWidget* tabla;
    QLabel* resumen;      // sin comprobantes: lo dice; si hay, no se ve
    QWidget* cajas;       // abajo: Total (blanco), Impago (rojo), Pagado (verde)
    QLabel* cajaTotal;
    QLabel* cajaImpago;
    QLabel* cajaPagado;

    void construir();
    QString ajuste(const char* nombre) const;
    bool esDeEstaEmpresa(const Factura& factura) const;
    static bool esperaVendedor(const Factura& factura);

    // --- observador
    // La carpeta de facturas de esta empresa en ESTA PC (la que mira su observador), o vacío.
    QString carpetaLocal() const;
    void elegirCarpeta();
    // Anota la carpeta en observador.txt, pide la clave si hace falta y lo deja andando (y que
    // arranque con Windows).
    void configurarObservador(const QString& carpeta);
    void iniciarObservador();
    void pedirEstado();
    void mostrarEstado(const QString& estado);
    // Lo que esta PC tenía guardado de cuando ella misma revisaba la carpeta (versión anterior):
    // la carpeta, la lista de impagas anteriores y los archivos descartados.
    void migrar();

    void actualizarAviso();
    std::vector<quint32> pendientes() const;
    void preguntarNuevas();
    QString sugerirVendedor(const Factura& factura, QString& motivo) const;
    // El vendedor del cliente (por la razón social), si en los pedidos y facturas el cliente
    // es de uno solo; vacío si no se conoce o tiene varios.
    QString vendedorDelCliente(const Factura& factura) const;
    // Asigna sin preguntar el vendedor de las que esperan, si el cliente ya es de uno.
    void cargarAutomaticas();

    // Para pegar los números de las facturas anteriores a la fecha de inicio que siguen
    // impagas (ésas también se levantan). La lista la guarda el servidor.
    void editarImpagasAnteriores(const QString& actuales);

    void alRecibirFacturas(const std::vector<Factura>& recibidas);
    void alRecibirRespuesta(quint64 idSolicitud, bool exito, const QString& mensaje,
                            quint32 idFactura);
    void alRecibirPdf(quint64 idSolicitud, bool exito, const QString& mensaje,
                      const QByteArray& datos);
    void subirPdfDesde(quint32 idFactura, const QString& ruta);
    void agregarAMano();

    QString filtro;
    bool coincide(const Factura& factura) const;

    // Pagadas nuevas (ver resaltarPagadasNuevas).
    QString usuarioPagadas;               // vacío: no se resaltan
    std::set<quint32> pagadasResaltadas;  // las que se ven en azul mientras está abierta
    QLabel* avisoPagadas = nullptr;
    void buscarPagadasNuevas();
    void mostrarAvisoPagadas();

    void llenarMeses();
    void llenarVendedores();
    void llenarTabla();

    const Factura* seleccionada() const;
    const Factura* porId(quint32 id) const;
    void menuContextual(const QPoint& posicion);
    void cambiarPago(const Factura& factura, EstadoPago pago, int64_t cobrado = -1);
    void marcarParcial(const Factura& factura);
    void editar(const Factura& factura);
    void eliminar(const Factura& factura);
    void verPdf(quint32 idFactura);
};

#endif
