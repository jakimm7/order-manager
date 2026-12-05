#include "ventana_carga.h"

#include <set>
#include <utility>

#include <QAction>
#include <QElapsedTimer>
#include <QLocale>
#include <QCheckBox>
#include <QDate>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHostAddress>
#include <QButtonGroup>
#include <QCompleter>
#include <QDialog>
#include <QDialogButtonBox>
#include <QRadioButton>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QCoreApplication>
#include <QProcess>
#include <QMessageBox>
#include <QTimer>
#include <QMimeData>
#include <QNetworkInterface>
#include <QPainter>
#include <QPushButton>
#include <QShortcut>
#include <QSpinBox>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStyledItemDelegate>
#include <QTabWidget>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>

#include "../app_src/reinicio.h"
#include "../app_src/dialogos.h"
#include "../app_src/nota_pedido.h"
#include "../app_src/tema.h"
#include "../common_src/importes.h"
#include "../app_src/visual.h"
#include "../common_src/configuracion.h"
#include "../common_src/fecha.h"
#include "../common_src/vendedores.h"

#include "dialogo_pedido.h"
#include "dialogo_login.h"
#include "compras.h"
#include "reporte_pedidos.h"
#include "facturas.h"
#include "pestania_usuarios.h"
#include "configuracion_sistema.h"
#include "estadisticas.h"

using visual::qs;

#define INTERVALO_MS 1000  // cada cuánto se fija si hay cambios (es una consulta mínima)
#define DURACION_MENSAJE_MS 8000
#define INTERVALO_CATALOGO_MS 60000  // cada cuánto se vuelve a pedir el catálogo
#define PESTANIA_PANTALLA 0
#define PESTANIA_HISTORIAL 1

namespace {

enum Columna {
    Fecha,
    RazonSocial,
    ColumnaVendedor,
    Referencia,
    Envio,
    Facturado,
    Completo,
    ArmadoPor,
    Bultos,
    Mercaderia,
    Bordado,
    Entrega,
    FechaEntrega,  // sólo en el historial
    MontoNeto,
    Columnas
};

// Datos guardados en las celdas.
const int ROL_ID = Qt::UserRole;          // columna Fecha: id del pedido
const int ROL_ORDEN = Qt::UserRole + 1;   // clave para ordenar
const int ROL_TONO = Qt::UserRole + 2;    // columnas de estado: visual::Tono

// Celda que ordena por ROL_ORDEN (fechas dd/mm/aaaa y estados no ordenan bien como texto).
class CeldaOrdenable: public QTableWidgetItem {
public:
    CeldaOrdenable(const QString& texto, const QString& clave): QTableWidgetItem(texto) {
        setData(ROL_ORDEN, clave);
        setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    }

    bool operator<(const QTableWidgetItem& otra) const override {
        return data(ROL_ORDEN).toString() < otra.data(ROL_ORDEN).toString();
    }
};

QTableWidgetItem* celdaEstado(const QString& texto, visual::Tono tono) {
    auto* celda = new CeldaOrdenable(texto, QString::number(static_cast<int>(tono)) + texto);
    celda->setData(ROL_TONO, static_cast<int>(tono));
    return celda;
}

// Dibuja las columnas de estado como etiquetas de color.
class DelegadoEstado: public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter* pintor, const QStyleOptionViewItem& opcion,
               const QModelIndex& indice) const override {
        QStyleOptionViewItem fondo(opcion);
        initStyleOption(&fondo, indice);
        fondo.text.clear();
        const QWidget* widget = opcion.widget;
        QStyle* estilo = widget != nullptr ? widget->style() : nullptr;
        if (estilo != nullptr) {
            estilo->drawControl(QStyle::CE_ItemViewItem, &fondo, pintor, widget);
        }
        QRectF celda = QRectF(opcion.rect).adjusted(6, 0, -6, 0);
        qreal letra = QFontInfo(opcion.font).pixelSize() * 0.82;
        visual::dibujarPastilla(*pintor, celda, indice.data(Qt::DisplayRole).toString(),
                                static_cast<visual::Tono>(indice.data(ROL_TONO).toInt()), letra,
                                opcion.rect.height() * 0.7);
    }

    QSize sizeHint(const QStyleOptionViewItem& opcion,
                   const QModelIndex& indice) const override {
        QSize tamanio = QStyledItemDelegate::sizeHint(opcion, indice);
        tamanio.rwidth() += 34;
        return tamanio;
    }
};

// 10.x.x.x, 172.16-31.x.x o 192.168.x.x: direcciones de una red local.
bool esRedLocal(const QHostAddress& ip) {
    quint32 v4 = ip.toIPv4Address();
    return (v4 >> 24) == 10 || (v4 >> 20) == ((172u << 4) | 1u) || (v4 >> 16) == ((192u << 8) | 168u);
}

bool esLocal(const QString& host) {
    QString h = host.trimmed().toLower();
    return h == "localhost" || h == "127.0.0.1" || h == "::1";
}

}  // namespace

VentanaCarga::VentanaCarga(const QString& host, const QString& puerto, ModoCarga modo,
                           const QString& usuario, const QString& contrasenia, QWidget* parent):
        QMainWindow(parent), cliente(host, puerto, INTERVALO_MS, nullptr, usuario, contrasenia),
        modo(modo),
        soloDeposito(modo == ModoCarga::Deposito), soloFacturacion(modo == ModoCarga::Facturacion),
        restringido(modo == ModoCarga::Deposito || modo == ModoCarga::Facturacion) {
    setWindowTitle((soloDeposito                         ? QString("Depósito — pedidos")
                    : soloFacturacion                    ? QString("Facturación — pedidos")
                    : modo == ModoCarga::Administrador   ? QString("Pedidos — administración")
                                                         : QString("Carga de pedidos")) +
                   " — " + usuario);
    resize(modo == ModoCarga::Administrador ? 1400 : 1100, 680);
    setAcceptDrops(!restringido);
    construir();

    // Si la PC principal publica una versión nueva, se cierra y se vuelve a abrir actualizado
    // (no en medio de un formulario ni con un cambio sin confirmar).
    new ReinicioAutomatico(cliente, [this] { return !pendientes.empty(); }, this);

    // Vendedores y empresas: si el administrador los cambia en otra PC, acá se ven en el
    // próximo refresco (las pestañas de empresas, al volver a abrir el programa).
    auto* refrescoCatalogo = new QTimer(this);
    refrescoCatalogo->setInterval(INTERVALO_CATALOGO_MS);
    connect(refrescoCatalogo, &QTimer::timeout, this,
            [this] { pedidoCatalogo = cliente.pedirCatalogo(); });
    refrescoCatalogo->start();
    connect(&cliente, &ClienteServidor::respuestaRecibida, this,
            [this](quint64 id, bool exito, const QString& mensaje, quint32) {
                if (id != pedidoCatalogo || !exito) {
                    return;
                }
                try {
                    catalogo::establecer(catalogo::desdeTexto(mensaje.toStdString()));
                } catch (const std::exception&) {
                    // Catálogo inválido: se sigue con el que había.
                }
            });
    connect(&cliente, &ClienteServidor::pedidosRecibidos, this,
            [this](const std::vector<Pedido>& recibidos) {
                pedidosServidor = recibidos;
                std::vector<Pedido> anteriores = std::move(pedidos);
                juntarPedidos();
                mostrarPedidos(&anteriores);
            });
    connect(&cliente, &ClienteServidor::archivadosRecibidos, this,
            [this](quint64 id, const QString& corte, const std::vector<Pedido>& recibidos) {
                if (id != pedidoDeArchivados) {
                    return;
                }
                archivados = recibidos;
                etiquetaArchivados->setText(
                        QString("%1 (entregados y facturados, cargados antes del %2).")
                                .arg(recibidos.size() == 1
                                             ? QString("1 pedido archivado")
                                             : QString("%1 pedidos archivados")
                                                       .arg(recibidos.size()))
                                .arg(corte));
                juntarPedidos();
                mostrarPedidos();
            });
    connect(&cliente, &ClienteServidor::estadoCambiado, this, &VentanaCarga::alCambiarEstado);
    connect(&cliente, &ClienteServidor::tiempos, this,
            [this](quint64 id, qint64 cola, qint64 conexion, qint64 idaYVuelta) {
                auto it = pendientes.find(id);
                if (it != pendientes.end()) {
                    it->second.cola = cola;
                    it->second.conexion = conexion;
                    it->second.idaYVuelta = idaYVuelta;
                }
            });
    connect(&cliente, &ClienteServidor::respuestaRecibida, this,
            &VentanaCarga::alRecibirRespuesta);
    connect(&cliente, &ClienteServidor::notaRecibida, this, &VentanaCarga::alRecibirNota);
    connect(&cliente, &ClienteServidor::sesionRechazada, this, [this](const QString& motivo) {
        if (sesionRechazadaMostrada) {
            return;
        }
        sesionRechazadaMostrada = true;
        QMessageBox::warning(this, windowTitle(),
                             "La PC principal ya no acepta tu usuario y contraseña (" + motivo +
                                     ").\n\nPuede que te la hayan reseteado: volvé a entrar.");
        cerrarSesion();
    });
    connect(&cliente, &ClienteServidor::servidorIncompatible, this, [this] {
        if (avisoIncompatibleMostrado) {
            return;
        }
        avisoIncompatibleMostrado = true;
        QMessageBox::warning(
                this, windowTitle(),
                QString("Este programa y la PC principal (%1) tienen versiones distintas.\n\n"
                        "Cerrá este programa y volvé a abrirlo desde su acceso directo: se "
                        "actualiza solo al abrirse.\n\n"
                        "Si sigue igual, puede que en la PC principal haya quedado abierto un "
                        "servidor de una versión anterior: avisá al responsable.")
                        .arg(cliente.host()));
    });

    alCambiarEstado(false, "Conectando con " + host + ":" + puerto + "…");
}

void VentanaCarga::construir() {
    auto* central = new QWidget();
    auto* layout = new QVBoxLayout(central);

    auto* acciones = new QHBoxLayout();
    botonCargar = new QPushButton("Cargar nota de pedido (PDF)…");
    botonCargar->setToolTip("También podés arrastrar uno o varios PDF a la ventana (Ctrl+O)");
    botonNuevo = new QPushButton("Pedido sin PDF…");
    botonNuevo->setToolTip("Cargar un pedido a mano (Ctrl+N)");
    botonEditar = new QPushButton("Editar…");
    botonEditar->setToolTip("Cambiar datos o estados (doble clic en la fila, o clic derecho "
                            "para cambios rápidos)");
    botonEliminar = new QPushButton("Eliminar");
    botonVerNota = new QPushButton("Ver nota (PDF)");
    botonVerNota->setToolTip("Abre el PDF de la nota de pedido del pedido elegido");
    connect(botonVerNota, &QPushButton::clicked, this, &VentanaCarga::verNota);
    buscador = new QLineEdit();
    buscador->setPlaceholderText(modo == ModoCarga::Facturacion || modo == ModoCarga::Administrador
                                         ? "Buscar razón social, vendedor, OC, NP o factura…"
                                         : "Buscar razón social, vendedor, OC o NP…");
    buscador->setClearButtonEnabled(true);
    buscador->setMinimumWidth(260);
    if (restringido) {
        // Sin botones de carga: sólo se marcan estados con clic derecho.
        auto* ayuda = new QLabel(soloFacturacion
                                         ? "Clic derecho sobre un pedido para marcarlo "
                                           "<b>Facturado</b> o <b>No facturado</b>."
                                         : "Clic derecho sobre un pedido para marcar "
                                           "<b>Pedido</b>, <b>Mercadería</b> o "
                                           "<b>Bordado / estampado</b>.");
        acciones->addWidget(ayuda);
        acciones->addSpacing(12);
        acciones->addWidget(botonVerNota);
        for (QPushButton* boton: {botonCargar, botonNuevo, botonEditar, botonEliminar}) {
            boton->hide();
        }
    } else {
        acciones->addWidget(botonCargar);
        acciones->addWidget(botonNuevo);
        acciones->addSpacing(12);
        acciones->addWidget(botonEditar);
        acciones->addWidget(botonEliminar);
        acciones->addSpacing(12);
        acciones->addWidget(botonVerNota);
        if (modo == ModoCarga::Administrador) {
            botonReporte = new QPushButton("Reporte de pedidos…");
            botonReporte->setToolTip("Pendientes y fecha estimada de entrega de los pedidos en "
                                     "pantalla, mirando la nota de pedido; se pasa a PDF");
            connect(botonReporte, &QPushButton::clicked, this, &VentanaCarga::abrirReporte);
            acciones->addSpacing(12);
            acciones->addWidget(botonReporte);
        }
    }
    acciones->addStretch();
    // Tema claro / oscuro: cada PC recuerda el último que eligió.
    auto* botonTema = new QPushButton();
    auto rotularTema = [botonTema] {
        botonTema->setText(tema::esOscuro() ? "Modo claro" : "Modo oscuro");
        botonTema->setToolTip("Cambia entre el tema claro y el oscuro");
    };
    rotularTema();
    connect(botonTema, &QPushButton::clicked, this, [rotularTema] {
        tema::aplicar(!tema::esOscuro());
        rotularTema();
    });
    acciones->addWidget(botonTema);
    // Usuario: cambiar la contraseña o salir (para que entre otro en esta PC).
    auto* botonUsuario = new QPushButton(cliente.usuario());
    botonUsuario->setToolTip("Cambiar tu contraseña o cerrar la sesión");
    auto* menuUsuario = new QMenu(botonUsuario);
    menuUsuario->addAction("Cambiar contraseña…", this, &VentanaCarga::cambiarContrasenia);
    menuUsuario->addAction("Cerrar sesión", this, &VentanaCarga::cerrarSesion);
    botonUsuario->setMenu(menuUsuario);
    acciones->addWidget(botonUsuario);
    acciones->addSpacing(8);
    acciones->addWidget(buscador);
    layout->addLayout(acciones);

    connect(botonCargar, &QPushButton::clicked, this, &VentanaCarga::elegirPdfs);
    connect(botonNuevo, &QPushButton::clicked, this, &VentanaCarga::nuevoManual);
    connect(botonEditar, &QPushButton::clicked, this, &VentanaCarga::editar);
    connect(botonEliminar, &QPushButton::clicked, this, &VentanaCarga::eliminar);
    connect(buscador, &QLineEdit::textChanged, this, &VentanaCarga::aplicarFiltro);
    connect(new QShortcut(QKeySequence::Find, this), &QShortcut::activated, buscador,
            [this] { buscador->setFocus(); });
    if (!restringido) {
        connect(new QShortcut(QKeySequence::Open, this), &QShortcut::activated, this,
                &VentanaCarga::elegirPdfs);
        connect(new QShortcut(QKeySequence::New, this), &QShortcut::activated, this,
                &VentanaCarga::nuevoManual);
        connect(new QShortcut(QKeySequence::Delete, this), &QShortcut::activated, this,
                &VentanaCarga::eliminar);
    }

    tablaPantalla = crearTabla();
    tablaHistorial = crearTabla();
    // La fecha de entrega, sólo en el historial (en pantalla todavía no se entregaron del todo).
    tablaPantalla->setColumnHidden(FechaEntrega, true);
    pestanias = new QTabWidget();
    pestanias->addTab(tablaPantalla, "En pantalla");
    {
        // El historial, con la opción de ver también lo archivado (los pedidos viejos no se
        // traen siempre: ver RegistroPedidos::archivarViejos).
        auto* contenedor = new QWidget();
        auto* columna = new QVBoxLayout(contenedor);
        columna->setContentsMargins(0, 4, 0, 0);
        auto* fila = new QHBoxLayout();
        casillaArchivados = new QCheckBox("Incluir lo archivado (pedidos viejos)");
        casillaArchivados->setToolTip("Los pedidos entregados y facturados de antes del 1 de "
                                      "enero del año pasado no se traen siempre. Tildalo para "
                                      "verlos acá y en las estadísticas.");
        etiquetaArchivados = new QLabel();
        etiquetaArchivados->setStyleSheet("color: gray;");
        fila->addWidget(casillaArchivados);
        fila->addWidget(etiquetaArchivados, 1);
        columna->addLayout(fila);
        columna->addWidget(tablaHistorial, 1);
        pestanias->addTab(contenedor, "Historial (entregados y facturados)");
        connect(casillaArchivados, &QCheckBox::toggled, this, [this](bool tildado) {
            conArchivados = tildado;
            if (tildado) {
                etiquetaArchivados->setText("Trayendo lo archivado…");
                pedidoDeArchivados = cliente.pedirArchivados();
            } else {
                archivados.clear();
                etiquetaArchivados->clear();
                juntarPedidos();
                mostrarPedidos();
            }
        });
    }
    const bool administrador = modo == ModoCarga::Administrador;
    // Compras: la ven todos menos facturación.
    if (modo != ModoCarga::Facturacion) {
        compras = new PestaniaCompras(cliente);
        pestanias->addTab(compras, "Compras");
        connect(compras, &PestaniaCompras::cantidadCambiada, this, [this](int cantidad) {
            int indice = pestanias->indexOf(compras);
            if (indice >= 0) {
                pestanias->setTabText(indice, QString("Compras (%1)").arg(cantidad));
            }
        });
    }
    // Todas las estadísticas juntas, en una pestaña con sus subpestañas.
    if (modo == ModoCarga::Completo || administrador) {
        ranking = new PestaniaRanking();
        armadores = new PestaniaPersonas(TipoRanking::Armadores);
        repartidores = new PestaniaPersonas(TipoRanking::Repartidores);
        ventas = new PestaniaVentas();
        tiempos = new PestaniaTiempos();
        estadisticas = new QTabWidget();
        estadisticas->setDocumentMode(true);
        estadisticas->addTab(ventas, "Ventas");
        estadisticas->addTab(ranking, "Ranking de vendedores");
        estadisticas->addTab(armadores, "Ranking de armadores");
        estadisticas->addTab(repartidores, "Ranking de repartidores");
        estadisticas->addTab(tiempos, "Tiempo de entrega");
        connect(ventas, &PestaniaVentas::completarMontos, this,
                &VentanaCarga::completarMontosDesdePdf);
    } else if (modo == ModoCarga::Deposito) {
        armadores = new PestaniaPersonas(TipoRanking::Armadores);
        estadisticas = new QTabWidget();
        estadisticas->setDocumentMode(true);
        estadisticas->addTab(armadores, "Ranking de armadores");
    }
    if (estadisticas != nullptr) {
        pestanias->addTab(estadisticas, "Estadísticas");
        connect(estadisticas, &QTabWidget::currentChanged, this,
                [this] { actualizarEstadisticas(estadisticaVisible()); });
    }
    if (modo == ModoCarga::Facturacion || administrador) {
        // Una pestaña de facturas por empresa del catálogo, cada una con su carpeta.
        for (const Empresa& e: catalogo::actual().empresas) {
            auto* pestania = new PestaniaFacturas(cliente, qs(catalogo::claveEmpresa(e)),
                                                  qs(e.nombre));
            // El administrador ve en azul las pagadas que todavía no vio.
            if (administrador) {
                pestania->resaltarPagadasNuevas(cliente.usuario());
            }
            facturas.push_back(pestania);
            QString titulo = "Facturas " + qs(e.titulo);
            pestanias->addTab(pestania, titulo);
            connect(pestania, &PestaniaFacturas::nuevasCambiaron, this,
                    [this, pestania, titulo](int nuevas) {
                        // Por la pestaña misma (los índices cambian si se agregan o quitan).
                        int indice = pestanias->indexOf(pestania);
                        if (indice < 0) {
                            return;
                        }
                        pestanias->setTabText(indice, nuevas == 0
                                                              ? titulo
                                                              : QString("%1 (%2 nueva%3)")
                                                                        .arg(titulo)
                                                                        .arg(nuevas)
                                                                        .arg(nuevas == 1 ? "" : "s"));
                    });
        }
    }
    if (administrador) {
        pestanias->addTab(new PestaniaUsuarios(cliente), "Usuarios");
        pestanias->addTab(new PestaniaConfiguracion(cliente), "Configuración");
    }
    connect(pestanias, &QTabWidget::currentChanged, this, &VentanaCarga::actualizarAcciones);
    connect(pestanias, &QTabWidget::currentChanged, this,
            [this] { actualizarEstadisticas(estadisticaVisible()); });
    layout->addWidget(pestanias, 1);

    setCentralWidget(central);

    etiquetaConexion = new QLabel();
    etiquetaPantalla = new QLabel();
    etiquetaPantalla->setTextInteractionFlags(Qt::TextSelectableByMouse);
    statusBar()->addWidget(etiquetaConexion, 1);
    statusBar()->addPermanentWidget(etiquetaPantalla);
}

QTableWidget* VentanaCarga::crearTabla() {
    auto* tabla = new QTableWidget(0, Columnas);
    tabla->setHorizontalHeaderLabels(
            {"Fecha de carga", "Razón social", "Vendedor", "Orden / NP", "Envío", "Facturado",
             "Completo", "Armado por", "Bultos", "Mercadería", "Bordado / Estampado", "Entrega",
             "Entregado el", "Monto neto"});
    tabla->verticalHeader()->setVisible(false);
    tabla->verticalHeader()->setDefaultSectionSize(restringido ? 40 : 32);
    tabla->setSelectionBehavior(QAbstractItemView::SelectRows);
    tabla->setSelectionMode(QAbstractItemView::SingleSelection);
    tabla->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tabla->setAlternatingRowColors(true);
    tabla->setWordWrap(false);
    tabla->setShowGrid(false);
    tabla->setContextMenuPolicy(Qt::CustomContextMenu);

    auto* delegado = new DelegadoEstado(tabla);
    for (int columna: {Facturado, Completo, Mercaderia, Bordado, Entrega}) {
        tabla->setItemDelegateForColumn(columna, delegado);
    }

    // El depósito no ve la facturación. La entrega la ve, pero no la puede cambiar.
    // Facturación ve todo, pero sólo cambia la facturación.
    if (soloDeposito) {
        tabla->setColumnHidden(Facturado, true);
        tabla->setColumnHidden(MontoNeto, true);
    }

    QHeaderView* encabezado = tabla->horizontalHeader();
    encabezado->setSectionResizeMode(QHeaderView::ResizeToContents);
    encabezado->setSectionResizeMode(RazonSocial, QHeaderView::Stretch);
    encabezado->setSortIndicator(Fecha, Qt::AscendingOrder);
    tabla->setSortingEnabled(true);

    connect(tabla, &QTableWidget::itemSelectionChanged, this, &VentanaCarga::actualizarAcciones);
    connect(tabla, &QTableWidget::cellDoubleClicked, this, [this, tabla](int fila, int columna) {
        if (restringido) {
            // En el depósito y en facturación el doble clic abre el mismo menú que el clic
            // derecho.
            QRect zona = tabla->visualItemRect(tabla->item(fila, columna));
            menuContextual(tabla, zona.center());
        } else {
            editar();
        }
    });
    connect(tabla, &QTableWidget::customContextMenuRequested, this,
            [this, tabla](const QPoint& posicion) { menuContextual(tabla, posicion); });
    return tabla;
}

// ---------------------------------------------------------------- mostrar

void VentanaCarga::mostrarPedidos(const std::vector<Pedido>* anteriores) {
    const Pedido* elegido = seleccionado();
    quint32 idElegido = seleccionarAlLlegar != 0 ? seleccionarAlLlegar
                                                 : (elegido != nullptr ? elegido->id : 0);

    // Si cambiaron pocos pedidos, sólo sus filas; si no, las tablas enteras.
    if (anteriores == nullptr || seleccionarAlLlegar != 0 || !actualizarFilas(*anteriores)) {
        llenarTabla(tablaPantalla, false, idElegido);
        llenarTabla(tablaHistorial, true, idElegido);
    }
    // Las estadísticas sólo se recalculan si están a la vista (las demás, al abrirlas).
    for (QWidget* pestania: std::initializer_list<QWidget*>{ranking, armadores, repartidores,
                                                             ventas, tiempos}) {
        if (pestania != nullptr) {
            estadisticasDesactualizadas.insert(pestania);
        }
    }
    actualizarEstadisticas(estadisticaVisible());
    for (PestaniaFacturas* pestania: facturas) {
        pestania->actualizarPedidos(pedidos);
    }

    int enPantalla = 0;
    for (const Pedido& pedido: pedidos) {
        enPantalla += pedido.cerrado() ? 0 : 1;
    }
    pestanias->setTabText(PESTANIA_PANTALLA, QString("En pantalla (%1)").arg(enPantalla));
    pestanias->setTabText(PESTANIA_HISTORIAL,
                          QString("Historial: entregados y facturados (%1)")
                                  .arg(static_cast<int>(pedidos.size()) - enPantalla));

    // Si el pedido recién cargado o editado llegó, mostrar la pestaña donde quedó.
    if (seleccionarAlLlegar != 0) {
        const Pedido* llegado = buscarPorId(seleccionarAlLlegar);
        if (llegado != nullptr) {
            pestanias->setCurrentIndex(llegado->cerrado() ? PESTANIA_HISTORIAL : PESTANIA_PANTALLA);
            seleccionarAlLlegar = 0;
        }
    }
    aplicarFiltro();
    actualizarAcciones();
}

void VentanaCarga::juntarPedidos() {
    pedidos = pedidosServidor;
    if (!conArchivados) {
        return;
    }
    std::set<uint32_t> ids;
    for (const Pedido& p: pedidosServidor) {
        ids.insert(p.id);
    }
    for (const Pedido& p: archivados) {
        if (ids.count(p.id) == 0) {  // si se editó, volvió a los de siempre
            pedidos.push_back(p);
        }
    }
}

QWidget* VentanaCarga::estadisticaVisible() const {
    if (estadisticas == nullptr || pestanias->currentWidget() != estadisticas) {
        return nullptr;
    }
    return estadisticas->currentWidget();
}

void VentanaCarga::actualizarEstadisticas(QWidget* pestania) {
    if (pestania == nullptr || estadisticasDesactualizadas.erase(pestania) == 0) {
        return;
    }
    if (pestania == ranking) {
        ranking->actualizar(pedidos);
    } else if (pestania == armadores) {
        armadores->actualizar(pedidos);
    } else if (pestania == repartidores) {
        repartidores->actualizar(pedidos);
    } else if (pestania == ventas) {
        ventas->actualizar(pedidos);
    } else if (pestania == tiempos) {
        tiempos->actualizar(pedidos);
    }
}

void VentanaCarga::llenarTabla(QTableWidget* tabla, bool historial, quint32 idElegido) {
    int columnaOrden = tabla->horizontalHeader()->sortIndicatorSection();
    Qt::SortOrder orden = tabla->horizontalHeader()->sortIndicatorOrder();

    tabla->blockSignals(true);
    tabla->setSortingEnabled(false);
    tabla->clearContents();
    int cantidad = 0;
    for (const Pedido& pedido: pedidos) {
        cantidad += pedido.cerrado() == historial ? 1 : 0;
    }
    tabla->setRowCount(cantidad);  // de una vez (agregar de a una fila es lento)

    int fila = 0;
    for (const Pedido& pedido: pedidos) {
        if (pedido.cerrado() != historial) {
            continue;
        }
        llenarFila(tabla, fila, pedido);
        ++fila;
    }

    tabla->setSortingEnabled(true);
    tabla->sortItems(columnaOrden, orden);

    for (int r = 0; r < tabla->rowCount(); ++r) {
        if (tabla->item(r, Fecha)->data(ROL_ID).toUInt() == idElegido) {
            tabla->selectRow(r);
            tabla->scrollToItem(tabla->item(r, Fecha));
            break;
        }
    }
    tabla->blockSignals(false);
}

namespace {

bool mismosDatos(const Pedido& a, const Pedido& b) {
    auto repartosIguales = [](const std::vector<Reparto>& x, const std::vector<Reparto>& y) {
        if (x.size() != y.size()) {
            return false;
        }
        for (size_t i = 0; i < x.size(); ++i) {
            if (x[i].fecha != y[i].fecha || x[i].repartidor != y[i].repartidor ||
                x[i].total != y[i].total) {
                return false;
            }
        }
        return true;
    };
    return a.id == b.id && a.fechaCarga == b.fechaCarga && a.razonSocial == b.razonSocial &&
           a.vendedor == b.vendedor && a.numeroNP == b.numeroNP &&
           a.ordenCompra == b.ordenCompra && a.facturado == b.facturado &&
           a.completo == b.completo && a.enStock == b.enStock && a.entrega == b.entrega &&
           a.bordado == b.bordado && a.armadoPor == b.armadoPor && a.bultos == b.bultos &&
           a.fechaArmado == b.fechaArmado && a.esperaPago == b.esperaPago &&
           a.envio == b.envio && a.montoNeto == b.montoNeto && a.tieneNota == b.tieneNota &&
           repartosIguales(a.repartos, b.repartos);
}

}  // namespace

bool VentanaCarga::actualizarFilas(const std::vector<Pedido>& anteriores) {
    // Sólo si están los mismos pedidos y ninguno cambió de tabla (pantalla <-> historial):
    // entonces alcanza con rehacer las filas que cambiaron, sin rearmar las tablas enteras.
    if (anteriores.size() != pedidos.size() || tablaPantalla->rowCount() +
                                                       tablaHistorial->rowCount() !=
                                               static_cast<int>(pedidos.size())) {
        return false;
    }
    std::map<uint32_t, const Pedido*> antes;
    for (const Pedido& p: anteriores) {
        antes[p.id] = &p;
    }
    std::vector<const Pedido*> cambiados;
    for (const Pedido& p: pedidos) {
        auto it = antes.find(p.id);
        if (it == antes.end() || it->second->cerrado() != p.cerrado()) {
            return false;
        }
        if (!mismosDatos(*it->second, p)) {
            cambiados.push_back(&p);
        }
    }
    if (cambiados.size() > 50) {
        return false;  // muchos: más simple rearmar
    }
    for (const Pedido* p: cambiados) {
        QTableWidget* tabla = p->cerrado() ? tablaHistorial : tablaPantalla;
        for (int r = 0; r < tabla->rowCount(); ++r) {
            if (tabla->item(r, Fecha)->data(ROL_ID).toUInt() == p->id) {
                bool elegida = tabla->item(r, Fecha)->isSelected();
                tabla->blockSignals(true);
                tabla->setSortingEnabled(false);
                llenarFila(tabla, r, *p);
                tabla->setSortingEnabled(true);
                if (elegida) {
                    tabla->selectRow(tabla->row(tabla->item(r, Fecha)));
                }
                tabla->blockSignals(false);
                break;
            }
        }
    }
    return true;
}

void VentanaCarga::llenarFila(QTableWidget* tabla, int fila, const Pedido& pedido) {
    QString clave = qs(fecha::clave(pedido.fechaCarga) + pedido.numeroNP);
    auto* celdaFecha = new CeldaOrdenable(qs(pedido.fechaCarga), clave);
    celdaFecha->setData(ROL_ID, pedido.id);
    tabla->setItem(fila, Fecha, celdaFecha);

    auto* razon = new CeldaOrdenable(qs(pedido.razonSocial), qs(pedido.razonSocial) + clave);
    tabla->setItem(fila, RazonSocial, razon);

    tabla->setItem(fila, ColumnaVendedor,
                   new CeldaOrdenable(qs(vendedores::descripcion(pedido.vendedor)),
                                      qs(pedido.vendedor) + clave));

    auto* referencia = new CeldaOrdenable(qs(pedido.referencia()), qs(pedido.referencia()));
    QStringList detalle;
    detalle << "NP: " + (pedido.numeroNP.empty() ? QString("—") : qs(pedido.numeroNP));
    detalle << "OC: " + (pedido.ordenCompra.empty() ? QString("—") : qs(pedido.ordenCompra));
    detalle << (pedido.tieneNota ? "PDF de la nota: guardado" : "PDF de la nota: no");
    referencia->setToolTip(detalle.join("\n"));
    if (pedido.tieneNota) {
        referencia->setIcon(style()->standardIcon(QStyle::SP_FileIcon));
    }
    // Envío: EXP / RET / ENT (vacío en pedidos cargados antes de que existiera el dato).
    auto* envio = new QTableWidgetItem(qs(estado::envio(pedido.envio)));
    envio->setTextAlignment(Qt::AlignCenter);
    envio->setToolTip(pedido.envio == TipoEnvio::SinDefinir
                              ? "Envío sin indicar"
                              : "Envío: " + qs(estado::envioCompleto(pedido.envio)));
    if (restringido) {
        // En el depósito se busca el pedido por su número y se mira cómo sale: los dos más
        // grandes y en negrita.
        QFont grande = tabla->font();
        grande.setPointSizeF(grande.pointSizeF() * 1.45);
        grande.setBold(true);
        referencia->setFont(grande);
        envio->setFont(grande);
    }
    tabla->setItem(fila, Referencia, referencia);
    tabla->setItem(fila, Envio, envio);

    tabla->setItem(fila, Facturado,
                   celdaEstado(qs(estado::facturado(pedido.facturado)),
                               visual::tonoFacturado(pedido.facturado)));
    tabla->setItem(fila, Completo,
                   celdaEstado(qs(estado::completo(pedido.completo)),
                               visual::tonoCompleto(pedido.completo)));
    auto* armado = new QTableWidgetItem(qs(pedido.armadoPor));
    armado->setToolTip(pedido.armadoPor.empty() ? QString()
                                                : "Armado por " + qs(pedido.armadoPor));
    tabla->setItem(fila, ArmadoPor, armado);
    {
        // Bultos: vacío si no se cargó (ordena como número).
        QString texto = pedido.bultos > 0 ? QString::number(pedido.bultos) : QString();
        auto* bultos = new CeldaOrdenable(texto, QString("%1").arg(pedido.bultos, 5, 10, QChar('0')));
        bultos->setTextAlignment(Qt::AlignCenter);
        if (pedido.bultos > 0) {
            bultos->setToolTip(QString("%1 bulto%2").arg(pedido.bultos).arg(pedido.bultos == 1 ? "" : "s"));
        }
        tabla->setItem(fila, Bultos, bultos);
    }
    {
        // Fecha de la entrega total (la última registrada). Se ve en el historial.
        std::string entregado;
        for (const Reparto& reparto: pedido.repartos) {
            if (reparto.total) {
                entregado = reparto.fecha;
            }
        }
        auto* celda = new CeldaOrdenable(entregado.empty() ? QString("—") : qs(entregado),
                                         qs(entregado.empty() ? std::string()
                                                              : fecha::clave(entregado)));
        celda->setTextAlignment(Qt::AlignCenter);
        if (entregado.empty()) {
            celda->setToolTip("Entregado antes de que se registrara la fecha de entrega");
        }
        tabla->setItem(fila, FechaEntrega, celda);
    }
    tabla->setItem(fila, Mercaderia,
                   celdaEstado(qs(estado::mercaderia(pedido.enStock)),
                               visual::tonoMercaderia(pedido.enStock)));
    tabla->setItem(fila, Bordado,
                   celdaEstado(qs(estado::bordado(pedido.bordado)),
                               visual::tonoBordado(pedido.bordado)));
    tabla->setItem(fila, Entrega,
                   celdaEstado(qs(estado::entrega(pedido.entrega)),
                               visual::tonoEntrega(pedido.entrega)));
    // Clave con ceros adelante para que ordene como número (sin monto, al principio).
    auto* monto = new CeldaOrdenable(
            qs(importes::formatear(pedido.montoNeto)),
            QString("%1").arg(static_cast<qlonglong>(pedido.montoNeto + 1), 16, 10, QChar('0')));
    monto->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    monto->setToolTip(pedido.montoNeto < 0 ? "Sin monto: se completa con doble clic, o en "
                                             "la pestaña Ventas desde los PDF guardados."
                                           : "Subtotal neto de la nota (sin IVA)");
    tabla->setItem(fila, MontoNeto, monto);
    // En rojo si no puede salir hasta que el cliente pague (esté completo o no); si no,
    // completo y sin entregar: listo en el depósito, en turquesa como en la pantalla.
    if (pedido.esperandoPago() || pedido.retenido()) {
        const bool rojo = pedido.esperandoPago();
        QColor tinte = rojo ? visual::rojoPago() : visual::turquesa();
        tinte.setAlpha(rojo ? 80 : 60);
        for (int columna = 0; columna < Columnas; ++columna) {
            tabla->item(fila, columna)->setBackground(tinte);
            if (rojo) {
                tabla->item(fila, columna)->setToolTip(
                        "NO puede salir hasta que el cliente pague.");
            }
        }
    }
}


void VentanaCarga::aplicarFiltro() {
    QString filtro = buscador->text().trimmed();
    if (compras != nullptr) {
        compras->filtrar(filtro);
    }
    // Sin búsqueda (y sin filas ocultas de una búsqueda anterior) no hay nada que hacer.
    if (filtro.isEmpty() && !hayFilasOcultas) {
        for (PestaniaFacturas* pestania: facturas) {
            pestania->filtrar(filtro);
        }
        return;
    }
    hayFilasOcultas = !filtro.isEmpty();
    std::map<uint32_t, const Pedido*> porId;
    for (const Pedido& p: pedidos) {
        porId[p.id] = &p;
    }
    for (QTableWidget* tabla: {tablaPantalla, tablaHistorial}) {
        for (int r = 0; r < tabla->rowCount(); ++r) {
            auto encontrado = porId.find(tabla->item(r, Fecha)->data(ROL_ID).toUInt());
            const Pedido* pedido = encontrado == porId.end() ? nullptr : encontrado->second;
            bool visible = filtro.isEmpty();
            if (!visible && pedido != nullptr) {
                QString texto = qs(pedido->razonSocial + " " +
                                   vendedores::descripcion(pedido->vendedor) + " " +
                                   pedido->numeroNP + " " +
                                   pedido->ordenCompra + " " + pedido->fechaCarga + " " +
                                   pedido->armadoPor + " " + estado::envio(pedido->envio) + " " +
                                   estado::envioCompleto(pedido->envio));
                visible = texto.contains(filtro, Qt::CaseInsensitive);
            }
            tabla->setRowHidden(r, !visible);
        }
    }
    for (PestaniaFacturas* pestania: facturas) {
        pestania->filtrar(filtro);
    }
}

QTableWidget* VentanaCarga::tablaActual() const {
    return pestanias->currentIndex() == PESTANIA_HISTORIAL ? tablaHistorial : tablaPantalla;
}

const Pedido* VentanaCarga::seleccionado() const {
    if (pestanias->currentIndex() > PESTANIA_HISTORIAL) {
        return nullptr;  // en las pestañas de estadísticas no hay pedido elegido
    }
    QTableWidget* tabla = tablaActual();
    QList<QTableWidgetItem*> seleccion = tabla->selectedItems();
    if (seleccion.isEmpty()) {
        return nullptr;
    }
    QTableWidgetItem* celda = tabla->item(seleccion.first()->row(), Fecha);
    return celda != nullptr ? buscarPorId(celda->data(ROL_ID).toUInt()) : nullptr;
}

const Pedido* VentanaCarga::buscarPorId(quint32 id) const {
    for (const Pedido& pedido: pedidos) {
        if (pedido.id == id) {
            return &pedido;
        }
    }
    return nullptr;
}

const Pedido* VentanaCarga::buscarPorNP(const std::string& numeroNP) const {
    for (const Pedido& pedido: pedidos) {
        if (!numeroNP.empty() && pedido.numeroNP == numeroNP) {
            return &pedido;
        }
    }
    return nullptr;
}

void VentanaCarga::actualizarAcciones() {
    bool hayElegido = seleccionado() != nullptr;
    botonCargar->setEnabled(conectado);
    botonNuevo->setEnabled(conectado);
    botonEditar->setEnabled(conectado && hayElegido);
    botonEliminar->setEnabled(conectado && hayElegido);
    const Pedido* elegido = seleccionado();
    botonVerNota->setEnabled(conectado && elegido != nullptr && elegido->tieneNota);
    botonVerNota->setToolTip(elegido != nullptr && !elegido->tieneNota
                                     ? "Este pedido no tiene guardado el PDF de la nota"
                                     : "Abre el PDF de la nota de pedido del pedido elegido");
    if (botonReporte != nullptr) {
        botonReporte->setEnabled(conectado);
    }
}

void VentanaCarga::abrirReporte() {
    // Los de la pantalla: los que no están entregados y facturados.
    DialogoReporte dialogo(cliente, visual::enPantalla(pedidos), this);
    dialogo.exec();
}

// ---------------------------------------------------------------- cargar y editar

void VentanaCarga::elegirPdfs() {
    if (!conectado || restringido) {
        return;
    }
    QStringList rutas = QFileDialog::getOpenFileNames(
            this, "Elegí una o varias notas de pedido", QString(),
            "Notas de pedido (*.pdf *.PDF *.txt);;Todos los archivos (*)");
    cargarPdfs(rutas);
}

void VentanaCarga::cargarPdfs(const QStringList& rutas) {
    if (restringido) {
        return;
    }
    for (const QString& ruta: rutas) {
        QString nombre = QFileInfo(ruta).fileName();
        NotaPedido nota;
        try {
            nota = leerNotaPedido(ruta.toStdString());
        } catch (const ErrorNotaPedido& e) {
            QMessageBox::warning(this, windowTitle(), QString::fromUtf8(e.what()));
            continue;
        }

        const Pedido* existente = buscarPorNP(nota.numeroNP);
        if (existente != nullptr) {
            bool abrir = dialogos::confirmar(
                    this, windowTitle(),
                    QString("La NP %1 (%2) ya está cargada%3.\n\n¿Querés abrirla para cambiar "
                            "sus estados?")
                            .arg(qs(nota.numeroNP), qs(existente->razonSocial),
                                 existente->cerrado() ? ", en el historial" : ""),
                    false);
            // Si ese pedido no tenía el PDF guardado (se cargó antes de esta versión o a mano),
            // se guarda este.
            Pedido copia = *existente;
            if (!copia.tieneNota) {
                subirNota(copia.id, ruta);
            }
            // Si no tenía el monto neto (cargado antes de que se guardara), se toma de la nota.
            if (copia.montoNeto < 0 && nota.montoNeto >= 0) {
                copia.montoNeto = nota.montoNeto;
                enviar(Operacion::Actualizar, copia);
            }
            if (abrir) {
                abrirFormulario(copia, true, "Editar pedido");
            }
            continue;
        }

        Pedido pedido;
        std::optional<std::string> fechaNota = fecha::normalizar(nota.fecha);
        pedido.fechaCarga = fechaNota ? *fechaNota : fecha::hoy();
        pedido.razonSocial = nota.razonSocial;
        pedido.vendedor = nota.vendedor;
        pedido.numeroNP = nota.numeroNP;
        pedido.ordenCompra = nota.ordenCompra;
        pedido.montoNeto = nota.montoNeto;
        abrirFormulario(pedido, false, "Cargar pedido — " + nombre, ruta);
    }
}

void VentanaCarga::nuevoManual() {
    if (!conectado || restringido) {
        return;
    }
    Pedido pedido;
    pedido.fechaCarga = fecha::hoy();
    abrirFormulario(pedido, false, "Pedido sin PDF");
}

void VentanaCarga::editar() {
    const Pedido* pedido = seleccionado();
    if (pedido != nullptr && conectado && !restringido) {
        abrirFormulario(*pedido, true, "Editar pedido");
    }
}

void VentanaCarga::abrirFormulario(const Pedido& pedido, bool completoDefinido,
                                   const QString& titulo, const QString& rutaNota) {
    Pedido copia = pedido;  // `pedido` puede apuntar a `pedidos`, que se reemplaza al refrescar
    DialogoPedido dialogo(copia, completoDefinido, pedidos, titulo, this);
    if (dialogo.exec() != QDialog::Accepted) {
        return;
    }
    Pedido nuevo = dialogo.pedido();
    // Si queda entregado (parcial o total) y antes no lo estaba así, se pide quién repartió.
    if (nuevo.entrega != EstadoEntrega::NoEntregado &&
        (copia.id == 0 || nuevo.entrega != copia.entrega)) {
        QString repartidor;
        if (!pedirRepartidor(nuevo, nuevo.entrega, repartidor)) {
            // Sin repartidor no se guarda; se vuelve al formulario con lo que se había escrito.
            abrirFormulario(nuevo, true, titulo, rutaNota);
            return;
        }
        nuevo.repartidorNuevo = repartidor.toStdString();
    }
    enviar(copia.id == 0 ? Operacion::Crear : Operacion::Actualizar, nuevo,
           copia.id == 0 ? rutaNota : QString());
}

bool VentanaCarga::pedirRepartidor(const Pedido& pedido, EstadoEntrega entrega, QString& nombre) {
    QDialog dialogo(this);
    dialogo.setWindowTitle(entrega == EstadoEntrega::Entregado ? "Pedido entregado"
                                                               : "Entrega parcial");
    auto* layout = new QVBoxLayout(&dialogo);
    layout->addWidget(new QLabel("<b>" + qs(pedido.referencia()).toHtmlEscaped() + " — " +
                                 qs(pedido.razonSocial).toHtmlEscaped() + "</b>"));
    layout->addWidget(new QLabel(entrega == EstadoEntrega::Entregado
                                         ? "¿Quién repartió el pedido?"
                                         : "¿Quién repartió esta entrega parcial?"));
    auto* campo = new QLineEdit();
    campo->setMaxLength(60);
    campo->setPlaceholderText("Nombre del repartidor");

    // Sugerencias: los repartidores que ya se usaron (así se escriben siempre igual).
    std::map<QString, std::pair<int, QString>> usados;  // clave -> (veces, forma más usada)
    std::map<QString, int> formas;
    for (const Pedido& otro: pedidos) {
        for (const Reparto& reparto: otro.repartos) {
            ++formas[qs(reparto.repartidor).simplified()];
        }
    }
    for (const auto& [forma, veces]: formas) {
        auto& [total, preferida] = usados[claveDeNombre(forma)];
        if (veces > total) {
            preferida = forma;
        }
        total = std::max(total, veces);
    }
    QStringList sugerencias;
    for (const auto& [clave, datos]: usados) {
        sugerencias << nombreProlijo(datos.second);
    }
    auto* completador = new QCompleter(sugerencias, campo);
    completador->setCaseSensitivity(Qt::CaseInsensitive);
    completador->setFilterMode(Qt::MatchContains);
    campo->setCompleter(completador);
    layout->addWidget(campo);

    auto* botones = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    botones->button(QDialogButtonBox::Ok)->setText(entrega == EstadoEntrega::Entregado
                                                           ? "Marcar entregado"
                                                           : "Marcar entrega parcial");
    botones->button(QDialogButtonBox::Cancel)->setText("Cancelar");
    layout->addWidget(botones);
    QObject::connect(botones, &QDialogButtonBox::rejected, &dialogo, &QDialog::reject);
    QObject::connect(botones, &QDialogButtonBox::accepted, &dialogo, [&] {
        if (campo->text().simplified().isEmpty()) {
            QMessageBox::information(&dialogo, windowTitle(),
                                     "Escribí el nombre de quien repartió el pedido.");
            campo->setFocus();
            return;
        }
        dialogo.accept();
    });
    campo->setFocus();
    if (dialogo.exec() != QDialog::Accepted) {
        return false;
    }
    nombre = campo->text().simplified();
    return true;
}

void VentanaCarga::marcarEntregado(EstadoEntrega entrega) {
    const Pedido* pedido = seleccionado();
    if (pedido == nullptr || !conectado) {
        return;
    }
    QString repartidor;
    if (!pedirRepartidor(*pedido, entrega, repartidor)) {
        return;  // cancelado: el pedido queda como estaba
    }
    std::string nombre = repartidor.toStdString();
    cambioRapido([entrega, nombre](Pedido& p) {
        p.entrega = entrega;
        p.repartidorNuevo = nombre;
    });
}

void VentanaCarga::eliminar() {
    const Pedido* pedido = seleccionado();
    if (pedido == nullptr || !conectado || restringido) {
        return;
    }
    Pedido copia = *pedido;
    bool confirmar = dialogos::confirmar(
            this, windowTitle(),
            QString("¿Eliminar el pedido de %1 (%2)?\n\nSe borra de la pantalla y del historial.")
                    .arg(qs(copia.razonSocial), qs(copia.referencia())),
            true);
    if (confirmar) {
        enviar(Operacion::Eliminar, copia);
    }
}

void VentanaCarga::cambioRapido(const std::function<void(Pedido&)>& cambio) {
    const Pedido* pedido = seleccionado();
    if (pedido == nullptr || !conectado) {
        return;
    }
    Pedido copia = *pedido;
    cambio(copia);
    // Las mismas reglas que aplica el servidor, para que la respuesta no sorprenda.
    if (copia.entrega == EstadoEntrega::Entregado) {
        copia.completo = true;
    }
    if (copia.completo) {
        copia.enStock = true;
    } else {
        copia.armadoPor.clear();
        copia.bultos = 0;
    }
    Pedido anterior = *pedido;
    quint64 id = enviar(Operacion::Actualizar, copia);
    // Se ve el cambio al instante, sin esperar a la PC principal; si lo rechaza, se vuelve
    // atrás (y de todos modos lo que mande la PC principal es lo que queda).
    pendientes[id].anterior = anterior;
    mostrarLocal(copia);
}

void VentanaCarga::mostrarLocal(const Pedido& pedido) {
    std::vector<Pedido> anteriores = pedidos;
    for (std::vector<Pedido>* lista: {&pedidosServidor, &archivados}) {
        for (Pedido& p: *lista) {
            if (p.id == pedido.id) {
                p = pedido;
            }
        }
    }
    juntarPedidos();
    mostrarPedidos(&anteriores);
}

void VentanaCarga::marcarCompleto() {
    const Pedido* pedido = seleccionado();
    if (pedido == nullptr || !conectado) {
        return;
    }
    // Ventanita: quién lo armó. (El pago se elige aparte, al cargar el pedido.)
    QDialog dialogo(this);
    dialogo.setWindowTitle("Pedido completo");
    auto* layout = new QVBoxLayout(&dialogo);
    layout->addWidget(new QLabel("<b>" + qs(pedido->referencia()).toHtmlEscaped() + " — " +
                                 qs(pedido->razonSocial).toHtmlEscaped() + "</b>"));
    layout->addWidget(new QLabel("¿Quién armó el pedido?"));
    auto* campoNombre = new QLineEdit(qs(pedido->armadoPor));
    campoNombre->setMaxLength(60);
    layout->addWidget(campoNombre);
    layout->addWidget(new QLabel("¿En cuántos bultos quedó?"));
    auto* campoBultos = new QSpinBox();
    campoBultos->setRange(0, 999);
    campoBultos->setSpecialValueText(" ");  // 0: todavía sin completar
    campoBultos->setValue(pedido->bultos);
    campoBultos->setMaximumWidth(100);
    layout->addWidget(campoBultos);

    auto* botones = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    botones->button(QDialogButtonBox::Ok)->setText("Marcar completo");
    botones->button(QDialogButtonBox::Cancel)->setText("Cancelar");
    layout->addWidget(botones);
    QObject::connect(botones, &QDialogButtonBox::rejected, &dialogo, &QDialog::reject);
    QObject::connect(botones, &QDialogButtonBox::accepted, &dialogo, [&] {
        if (campoNombre->text().simplified().isEmpty()) {
            QMessageBox::information(&dialogo, windowTitle(),
                                     "Escribí el nombre de quien armó el pedido.");
            campoNombre->setFocus();
            return;
        }
        if (campoBultos->value() == 0) {
            QMessageBox::information(&dialogo, windowTitle(),
                                     "Escribí en cuántos bultos quedó armado el pedido.");
            campoBultos->setFocus();
            campoBultos->selectAll();
            return;
        }
        dialogo.accept();
    });
    campoNombre->setFocus();
    if (dialogo.exec() != QDialog::Accepted) {
        return;  // cancelado: el pedido queda como estaba
    }

    std::string armadoPor = campoNombre->text().simplified().toStdString();
    auto bultos = static_cast<uint16_t>(campoBultos->value());
    cambioRapido([armadoPor, bultos](Pedido& p) {
        p.completo = true;
        p.armadoPor = armadoPor;
        p.bultos = bultos;
    });
}

void VentanaCarga::menuContextual(QTableWidget* tabla, const QPoint& posicion) {
    QTableWidgetItem* celda = tabla->itemAt(posicion);
    if (celda == nullptr || !conectado) {
        return;
    }
    tabla->selectRow(celda->row());
    const Pedido* pedido = seleccionado();
    if (pedido == nullptr) {
        return;
    }

    QMenu menu(this);
    auto opcion = [&menu](const QString& texto, bool actual, std::function<void()> accion) {
        QAction* a = menu.addAction(texto);
        a->setCheckable(true);
        a->setChecked(actual);
        QObject::connect(a, &QAction::triggered, accion);
        return a;
    };
    QAction* ver = menu.addAction("Ver nota de pedido (PDF)");
    ver->setEnabled(pedido->tieneNota);
    if (!pedido->tieneNota) {
        ver->setToolTip("Este pedido no tiene guardado el PDF de la nota");
    }
    QObject::connect(ver, &QAction::triggered, this, &VentanaCarga::verNota);
    if (!restringido) {
        QAction* adjuntar = menu.addAction(pedido->tieneNota ? "Reemplazar PDF de la nota…"
                                                             : "Adjuntar PDF de la nota…");
        QObject::connect(adjuntar, &QAction::triggered, this, &VentanaCarga::adjuntarNota);
    }

    // Entregado del todo implica completo y en stock: esas dos opciones no se pueden cambiar.
    const bool entregado = pedido->entrega == EstadoEntrega::Entregado;
    const QString motivo = "El pedido está entregado: se cambia desde la PC de carga.";

    if (!soloDeposito) {
        menu.addSection("Facturación");
        opcion("No facturado", !pedido->facturado,
               [this] { cambioRapido([](Pedido& p) { p.facturado = false; }); });
        opcion("Facturado", pedido->facturado,
               [this] { cambioRapido([](Pedido& p) { p.facturado = true; }); });
    }
    if (soloFacturacion) {
        // Facturación: sólo eso (y ver la nota).
        menu.setToolTipsVisible(true);
        menu.exec(tabla->viewport()->mapToGlobal(posicion));
        return;
    }
    menu.addSection("Pedido");
    QAction* incompleto = opcion("Incompleto", !pedido->completo,
           [this] { cambioRapido([](Pedido& p) { p.completo = false; }); });
    opcion(pedido->completo ? "Completo (armado por " +
                                      (pedido->armadoPor.empty() ? QString("—")
                                                                 : qs(pedido->armadoPor)) +
                                      ")…"
                            : "Completo…",
           pedido->completo, [this] { marcarCompleto(); });
    if (!soloDeposito) {
        // Sólo la PC de carga decide si puede salir sin pago (esté completo o no).
        menu.addSection("Pago");
        opcion("Puede salir sin pago", !pedido->esperaPago,
               [this] { cambioRapido([](Pedido& p) { p.esperaPago = false; }); });
        opcion("Esperar a que abonen (rojo)", pedido->esperaPago,
               [this] { cambioRapido([](Pedido& p) { p.esperaPago = true; }); });
    }
    if (!restringido) {
        menu.addSection("Envío");
        for (TipoEnvio tipo: {TipoEnvio::Expreso, TipoEnvio::Retiro, TipoEnvio::Entrega}) {
            opcion(qs(estado::envioCompleto(tipo) + " (" + estado::envio(tipo) + ")"),
                   pedido->envio == tipo,
                   [this, tipo] { cambioRapido([tipo](Pedido& p) { p.envio = tipo; }); });
        }
    }
    menu.addSection("Mercadería");
    QAction* falta = opcion("Falta", !pedido->enStock,
           [this] { cambioRapido([](Pedido& p) { p.enStock = false; }); });
    incompleto->setEnabled(!entregado);
    incompleto->setToolTip(entregado ? motivo : QString());
    // Completo implica la mercadería en stock.
    falta->setEnabled(!pedido->completo);
    falta->setToolTip(pedido->completo ? "El pedido está completo: la mercadería está en stock."
                                       : QString());
    menu.setToolTipsVisible(true);
    opcion("En stock", pedido->enStock,
           [this] { cambioRapido([](Pedido& p) { p.enStock = true; }); });
    menu.addSection("Bordado / estampado");
    opcion("No entregado", pedido->bordado == EstadoBordado::NoEntregado,
           [this] { cambioRapido([](Pedido& p) { p.bordado = EstadoBordado::NoEntregado; }); });
    opcion("En proceso", pedido->bordado == EstadoBordado::EnProceso,
           [this] { cambioRapido([](Pedido& p) { p.bordado = EstadoBordado::EnProceso; }); });
    opcion("Terminado", pedido->bordado == EstadoBordado::Terminado,
           [this] { cambioRapido([](Pedido& p) { p.bordado = EstadoBordado::Terminado; }); });
    opcion("No lleva", pedido->bordado == EstadoBordado::NoLleva,
           [this] { cambioRapido([](Pedido& p) { p.bordado = EstadoBordado::NoLleva; }); });
    if (soloDeposito) {
        menu.exec(tabla->viewport()->mapToGlobal(posicion));
        return;
    }
    menu.addSection("Entrega");
    opcion("No entregado", pedido->entrega == EstadoEntrega::NoEntregado,
           [this] { cambioRapido([](Pedido& p) { p.entrega = EstadoEntrega::NoEntregado; }); });
    // Cada entrega (parcial o total) pide quién la repartió.
    opcion("Entregado parcial…", pedido->entrega == EstadoEntrega::Parcial,
           [this] { marcarEntregado(EstadoEntrega::Parcial); });
    opcion("Entregado…", pedido->entrega == EstadoEntrega::Entregado,
           [this] { marcarEntregado(EstadoEntrega::Entregado); });
    menu.addSeparator();
    connect(menu.addAction("Editar…"), &QAction::triggered, this, &VentanaCarga::editar);
    connect(menu.addAction("Eliminar"), &QAction::triggered, this, &VentanaCarga::eliminar);
    menu.exec(tabla->viewport()->mapToGlobal(posicion));
}

// ---------------------------------------------------------------- servidor

quint64 VentanaCarga::enviar(Operacion operacion, const Pedido& pedido, const QString& rutaNota) {
    quint64 id = cliente.enviar(operacion, pedido);
    pendientes[id] = {operacion, pedido, rutaNota, false, {}, {}};
    pendientes[id].enviado.start();
    statusBar()->showMessage("Guardando…");
    return id;
}

void VentanaCarga::alRecibirRespuesta(quint64 idSolicitud, bool exito,
                                      const QString& mensajeServidor, quint32 idPedido) {
    QString mensaje = mensajeServidor;
    {
        auto demora = pendientes.find(idSolicitud);
        if (demora != pendientes.end() && demora->second.enviado.isValid()) {
            const Pendiente& p = demora->second;
            qint64 ms = p.enviado.elapsed();
            if (ms > 1000) {
                // En qué se fue el tiempo: así se sabe si es la PC principal y la red, o ésta.
                QLocale local(QLocale::Spanish, QLocale::Argentina);
                auto seg = [&local](qint64 x) {
                    return local.toString(x / 1000.0, 'f', 1) + " s";
                };
                QStringList partes;
                if (p.cola >= 0) {
                    partes << "PC principal y red " + seg(p.idaYVuelta);
                    if (p.conexion > 0) {
                        partes << "reconectarse " + seg(p.conexion);
                    }
                    partes << "esta PC " +
                                      seg(std::max<qint64>(ms - p.idaYVuelta - p.conexion, 0));
                }
                mensaje += " (tardó " + seg(ms) +
                           (partes.isEmpty() ? QString() : ": " + partes.join(" · ")) + ")";
            }
            if (!exito && demora->second.anterior) {
                mostrarLocal(*demora->second.anterior);  // se vuelve atrás lo que se mostró
            }
        }
    }
    if (idSolicitud == cambioContrasenia && cambioContrasenia != 0) {
        cambioContrasenia = 0;
        if (exito) {
            QMessageBox::information(this, windowTitle(), "Listo: tu contraseña quedó cambiada.");
        } else {
            QMessageBox::warning(this, windowTitle(), mensaje);
        }
        return;
    }
    auto it = pendientes.find(idSolicitud);
    if (it == pendientes.end()) {
        return;
    }
    Pendiente pendiente = it->second;
    pendientes.erase(it);
    statusBar()->clearMessage();

    if (pendiente.operacion == Operacion::SubirNota) {
        if (exito) {
            statusBar()->showMessage(mensaje, DURACION_MENSAJE_MS);
        } else {
            QMessageBox::warning(this, windowTitle(),
                                 mensaje + "\n\nEl pedido quedó cargado igual. Podés volver a "
                                           "intentarlo con clic derecho → Adjuntar PDF de la "
                                           "nota.");
        }
        return;
    }

    if (pendiente.silencioso) {
        if (!exito) {
            statusBar()->showMessage(mensaje, DURACION_MENSAJE_MS);
        }
        return;
    }

    if (exito) {
        statusBar()->showMessage(mensaje, DURACION_MENSAJE_MS);
        if (pendiente.operacion == Operacion::Crear && !pendiente.rutaNota.isEmpty()) {
            subirNota(idPedido, pendiente.rutaNota);
        }
        if (pendiente.operacion != Operacion::Eliminar) {
            seleccionarAlLlegar = idPedido;
            const Pedido* yaEsta = buscarPorId(idPedido);
            if (yaEsta != nullptr && pendiente.operacion == Operacion::Actualizar) {
                mostrarPedidos();
            }
        }
        return;
    }

    QMessageBox::warning(this, windowTitle(), mensaje);
    if (restringido) {
        return;
    }
    // Para no perder lo cargado, se vuelve a abrir el formulario con esos datos.
    if (pendiente.operacion == Operacion::Crear) {
        abrirFormulario(pendiente.pedido, true, "Cargar pedido", pendiente.rutaNota);
    } else if (pendiente.operacion == Operacion::Actualizar && buscarPorId(pendiente.pedido.id)) {
        abrirFormulario(pendiente.pedido, true, "Editar pedido");
    }
}

void VentanaCarga::alCambiarEstado(bool conectadoAhora, const QString& detalle) {
    conectado = conectadoAhora;
    QString color = conectado ? "#23955a" : "#d7443e";
    etiquetaConexion->setText(
            QString("<span style='color:%1'>●</span> %2").arg(color, detalle.toHtmlEscaped()));
    QString direccion = restringido ? QString() : direccionParaPantalla();
    etiquetaPantalla->setText(
            direccion.isEmpty()
                    ? QString()
                    : QString("Pantalla: conectar a <b>%1</b>").arg(direccion.toHtmlEscaped()));
    actualizarAcciones();
}

QString VentanaCarga::direccionParaPantalla() const {
    QString puerto = cliente.puerto() == PUERTO_POR_DEFECTO ? QString() : ":" + cliente.puerto();
    if (!esLocal(cliente.host())) {
        return cliente.host() + puerto;
    }

    QStringList privadas, otras;
    for (const QNetworkInterface& interfaz: QNetworkInterface::allInterfaces()) {
        auto banderas = interfaz.flags();
        if (!(banderas & QNetworkInterface::IsUp) || !(banderas & QNetworkInterface::IsRunning) ||
            (banderas & QNetworkInterface::IsLoopBack)) {
            continue;
        }
        for (const QNetworkAddressEntry& entrada: interfaz.addressEntries()) {
            QHostAddress ip = entrada.ip();
            if (ip.protocol() != QAbstractSocket::IPv4Protocol || ip.isLoopback() ||
                ip.isLinkLocal()) {
                continue;
            }
            (esRedLocal(ip) ? privadas : otras) << ip.toString() + puerto;
        }
    }
    return (privadas.isEmpty() ? otras : privadas).join(" o ");
}

// ---------------------------------------------------------------- PDF de la nota

void VentanaCarga::subirNota(quint32 idPedido, const QString& ruta) {
    QFile archivo(ruta);
    if (archivo.size() > static_cast<qint64>(TAMANIO_MAXIMO_NOTA)) {
        QMessageBox::warning(this, windowTitle(),
                             "El PDF pesa más de 25 MB: no se guarda en el servidor.");
        return;
    }
    if (!archivo.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, windowTitle(),
                             "No se pudo leer " + QFileInfo(ruta).fileName() +
                                     " para guardarlo en el servidor.");
        return;
    }
    Pedido pedido;
    pedido.id = idPedido;
    quint64 id = cliente.subirNota(idPedido, archivo.readAll());
    pendientes[id] = {Operacion::SubirNota, pedido, ruta, false, {}, {}};
    statusBar()->showMessage("Guardando el PDF de la nota…");
}

void VentanaCarga::adjuntarNota() {
    const Pedido* pedido = seleccionado();
    if (pedido == nullptr || !conectado || restringido) {
        return;
    }
    quint32 idPedido = pedido->id;
    if (pedido->tieneNota &&
        !dialogos::confirmar(this, windowTitle(),
                             "Este pedido ya tiene un PDF guardado. ¿Reemplazarlo por otro?",
                             false)) {
        return;
    }
    QString ruta = QFileDialog::getOpenFileName(this, "Elegí el PDF de la nota de pedido",
                                                QString(), "Notas de pedido (*.pdf *.PDF)");
    if (!ruta.isEmpty()) {
        subirNota(idPedido, ruta);
    }
}

void VentanaCarga::verNota() {
    const Pedido* pedido = seleccionado();
    if (pedido == nullptr || !conectado) {
        return;
    }
    if (!pedido->tieneNota) {
        QMessageBox::information(this, windowTitle(),
                                 "Este pedido no tiene guardado el PDF de la nota de pedido.");
        return;
    }
    quint64 id = cliente.pedirNota(pedido->id);
    notasPedidas[id] = *pedido;
    statusBar()->showMessage("Abriendo la nota de pedido…");
}

void VentanaCarga::completarMontosDesdePdf() {
    if (!conectado || !notasParaMonto.empty()) {
        return;
    }
    montosLeidos = montosSinSubtotal = 0;
    for (const Pedido& pedido: pedidos) {
        if (pedido.montoNeto < 0 && pedido.tieneNota) {
            notasParaMonto[cliente.pedirNota(pedido.id)] = pedido.id;
        }
    }
    if (!notasParaMonto.empty()) {
        statusBar()->showMessage(
                QString("Leyendo el monto de %1 notas de pedido…").arg(notasParaMonto.size()));
    }
}

void VentanaCarga::alRecibirNotaParaMonto(quint32 idPedido, bool exito, const QByteArray& datos) {
    const Pedido* pedido = buscarPorId(idPedido);
    if (exito && pedido != nullptr && pedido->montoNeto < 0) {
        // pdftotext lee de un archivo: se guarda la nota en la carpeta temporal y se borra.
        QDir carpeta(QStandardPaths::writableLocation(QStandardPaths::TempLocation));
        QString ruta = carpeta.filePath(QString("tablero-monto-%1.pdf").arg(idPedido));
        QFile archivo(ruta);
        int64_t monto = -1;
        if (archivo.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
            archivo.write(datos) == datos.size()) {
            archivo.close();
            try {
                monto = leerNotaPedido(ruta.toStdString()).montoNeto;
            } catch (const ErrorNotaPedido&) {
                monto = -1;
            }
        }
        QFile::remove(ruta);
        if (monto >= 0) {
            Pedido copia = *pedido;
            copia.montoNeto = monto;
            pendientes[enviar(Operacion::Actualizar, copia)].silencioso = true;
            ++montosLeidos;
        } else {
            ++montosSinSubtotal;
        }
    } else {
        ++montosSinSubtotal;
    }
    if (notasParaMonto.empty()) {
        QString texto = QString("Se completó el monto de %1 pedido(s).").arg(montosLeidos);
        if (montosSinSubtotal > 0) {
            texto += QString(" En %1 no se encontró el SUBTOTAL: cargalo a mano con doble clic.")
                             .arg(montosSinSubtotal);
        }
        statusBar()->clearMessage();
        QMessageBox::information(this, windowTitle(), texto);
    }
}

void VentanaCarga::alRecibirNota(quint64 idSolicitud, bool exito, const QString& mensaje,
                                 const QByteArray& datos) {
    auto paraMonto = notasParaMonto.find(idSolicitud);
    if (paraMonto != notasParaMonto.end()) {
        quint32 idPedido = paraMonto->second;
        notasParaMonto.erase(paraMonto);
        alRecibirNotaParaMonto(idPedido, exito, datos);
        return;
    }
    auto it = notasPedidas.find(idSolicitud);
    if (it == notasPedidas.end()) {
        return;
    }
    Pedido pedido = it->second;
    notasPedidas.erase(it);
    statusBar()->clearMessage();
    if (!exito) {
        QMessageBox::warning(this, windowTitle(), mensaje);
        return;
    }

    // Se guarda en la carpeta temporal con un nombre legible ("NP 3268 - LITORAL CITRUS S A.pdf")
    // y se abre con el visor de PDF de la PC.
    QDir carpeta(QStandardPaths::writableLocation(QStandardPaths::TempLocation));
    carpeta.mkpath("Notas de pedido");
    carpeta.cd("Notas de pedido");
    QString nombre = qs(pedido.referencia() + " - " + pedido.razonSocial);
    static const QString PROHIBIDOS = "\\/:*?\"<>|";
    for (QChar& c: nombre) {
        if (PROHIBIDOS.contains(c) || c.unicode() < 32) {
            c = '-';
        }
    }
    QString ruta = carpeta.filePath(nombre.left(120).trimmed() + ".pdf");
    QFile archivo(ruta);
    if (!archivo.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
        archivo.write(datos) != datos.size()) {
        QMessageBox::warning(this, windowTitle(),
                             "No se pudo guardar la nota en " + QDir::toNativeSeparators(ruta) +
                                     ". ¿Quedó abierta en el visor de PDF? Cerrala y probá de "
                                     "nuevo.");
        return;
    }
    archivo.close();
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(ruta))) {
        QMessageBox::warning(this, windowTitle(),
                             "No se pudo abrir el PDF. Quedó guardado en " +
                                     QDir::toNativeSeparators(ruta) + ".");
    }
}

// ---------------------------------------------------------------- arrastrar PDFs

void VentanaCarga::dragEnterEvent(QDragEnterEvent* evento) {
    if (conectado && !restringido && evento->mimeData()->hasUrls()) {
        evento->acceptProposedAction();
    }
}

void VentanaCarga::dropEvent(QDropEvent* evento) {
    QStringList rutas;
    for (const QUrl& url: evento->mimeData()->urls()) {
        if (url.isLocalFile()) {
            rutas << url.toLocalFile();
        }
    }
    evento->acceptProposedAction();
    cargarPdfs(rutas);
}

void VentanaCarga::cambiarContrasenia() {
    auto pedido = pedirCambioContrasenia(this);
    if (!pedido) {
        return;
    }
    cambioContrasenia = cliente.cambiarContrasenia(pedido->first, pedido->second);
}

void VentanaCarga::cerrarSesion() {
    // Se vuelve a abrir el programa (pide usuario y contraseña) y se cierra éste.
    QStringList argumentos = QCoreApplication::arguments().mid(1);
    QProcess::startDetached(QCoreApplication::applicationFilePath(), argumentos,
                            QCoreApplication::applicationDirPath());
    QCoreApplication::exit(0);
}
