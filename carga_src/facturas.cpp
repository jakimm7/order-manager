#include "facturas.h"

#include <algorithm>
#include <atomic>
#include <memory>
#include <thread>

#include <QApplication>
#include <QCoreApplication>
#include <QProcess>
#include <QSysInfo>
#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QFileDialog>
#include <QFileInfo>
#include <QFile>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QTableWidget>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include "../app_src/conexion.h"
#include "../app_src/nota_pedido.h"
#include "../app_src/visual.h"
#include "../common_src/archivos_factura.h"
#include "../common_src/importes.h"
#include "../common_src/texto.h"
#include "../common_src/vendedores.h"

#include "estadisticas.h"

using visual::qs;

namespace {

// Ajustes de cada pestaña (una por empresa): "facturas/<clave>/carpeta", etc. Son de la
// versión anterior, en la que cada PC revisaba la carpeta: se pasan al servidor y al
// observador una sola vez (ver migrar).
const char* const AJUSTE_CARPETA = "carpeta";
const char* const AJUSTE_IMPAGAS = "impagasAnteriores";
const char* const AJUSTE_DE_LISTA = "pendientesDeLista";
const char* const AJUSTE_MIGRADO = "pasadoAlObservador";
const char* const CLAVE_IGNORADAS = "facturas/ignoradas";      // "No cargar" y eliminadas
const char* const CLAVE_DESCARTADAS = "facturas/descartadas";  // descartadas solas
const char* const CLAVE_IMPAGAS_VIEJA = "facturas/impagasAnteriores";

// Desde qué día se levantan facturas (lo decide el servidor; acá sólo se muestra).
const QDate FECHA_INICIO = QDate::fromString(archivos_factura::FECHA_INICIO, "dd/MM/yyyy");

// Cada cuánto se pregunta cómo anda el observador (con la pestaña a la vista).
constexpr int ESTADO_MS = 10000;
// Sin señales del observador por más que esto, se avisa en rojo.
constexpr int SIN_SENAL_S = 120;

// Vendedores cuyas facturas van a la solapa "Ignorados" (no suman en los totales). Ninguno por
// ahora: Vanesa (VD), que antes estaba acá, tiene su propia solapa.
const std::set<std::string> VENDEDORES_IGNORADOS = {};
// Vendedores cuya solapa está siempre, aunque en el mes no tengan facturas.
const std::set<std::string> SOLAPA_SIEMPRE = {"VD"};
// Dato de la solapa "Ignorados" en la barra de vendedores.
const char* const SOLAPA_IGNORADOS = "#ignorados";

bool esIgnorado(const std::string& vendedor) { return VENDEDORES_IGNORADOS.count(vendedor) > 0; }

QStringList aQStringList(const std::vector<std::string>& lista) {
    QStringList resultado;
    for (const std::string& s: lista) {
        resultado << QString::fromStdString(s);
    }
    return resultado;
}

QStringList numerosDeLista(const QString& texto) {
    return aQStringList(archivos_factura::numerosDeLista(texto.toStdString()));
}

// ---------------------------------------------------------------- observador.txt

// Junto al programa: la lee observador.exe (ver observador_src/main.cpp).
QString rutaConfigObservador() {
    return QDir(QCoreApplication::applicationDirPath()).filePath("observador.txt");
}

QString rutaObservador() {
#ifdef Q_OS_WIN
    return QDir(QCoreApplication::applicationDirPath()).filePath("observador.exe");
#else
    return QDir(QCoreApplication::applicationDirPath()).filePath("observador");
#endif
}

struct ConfigObservador {
    QString servidor;
    QString puerto;
    QString clave;
    QList<QPair<QString, QString>> carpetas;  // empresa, carpeta

    static ConfigObservador leer() {
        ConfigObservador c;
        QFile archivo(rutaConfigObservador());
        if (!archivo.open(QIODevice::ReadOnly | QIODevice::Text)) {
            return c;
        }
        for (const QString& renglon: QString::fromUtf8(archivo.readAll()).split('\n')) {
            QString linea = renglon.trimmed();
            int igual = linea.indexOf('=');
            if (linea.startsWith('#') || igual < 0) {
                continue;
            }
            QString nombre = linea.left(igual).trimmed().toLower();
            QString valor = linea.mid(igual + 1).trimmed();
            if (nombre == "servidor") {
                c.servidor = valor;
            } else if (nombre == "puerto") {
                c.puerto = valor;
            } else if (nombre == "clave") {
                c.clave = valor;
            } else if (nombre == "carpeta" && valor.contains('|')) {
                c.carpetas.append({valor.section('|', 0, 0).trimmed(),
                                   valor.section('|', 1).trimmed()});
            }
        }
        return c;
    }

    QString carpetaDe(const QString& empresa) const {
        for (const auto& [e, carpeta]: carpetas) {
            if (texto::claveRazonSocial(e.toStdString()) ==
                texto::claveRazonSocial(empresa.toStdString())) {
                return carpeta;
            }
        }
        return QString();
    }

    void ponerCarpeta(const QString& empresa, const QString& carpeta) {
        for (int i = carpetas.size() - 1; i >= 0; --i) {
            if (texto::claveRazonSocial(carpetas[i].first.toStdString()) ==
                texto::claveRazonSocial(empresa.toStdString())) {
                carpetas.removeAt(i);
            }
        }
        carpetas.append({empresa, carpeta});
    }

    bool escribir() const {
        QString texto = "# Observador de facturas. Lo escribe el programa de facturación al "
                        "elegir la carpeta: no hace falta tocarlo.\n";
        texto += "servidor=" + servidor + "\npuerto=" + puerto + "\nclave=" + clave + "\n";
        for (const auto& [e, carpeta]: carpetas) {
            texto += "carpeta=" + e + "|" + QDir::toNativeSeparators(carpeta) + "\n";
        }
        QFile archivo(rutaConfigObservador());
        return archivo.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
               archivo.write(texto.toUtf8()) >= 0;
    }
};

// Si ya se pidió la clave del observador (las dos pestañas comparten el mismo observador).
bool pidiendoClave = false;

const char* const EMPRESAS[] = {"FERRECENTRO S.R.L.", "RODINIA S.A."};

const char* const MESES[] = {"Enero",      "Febrero", "Marzo",     "Abril",
                             "Mayo",       "Junio",   "Julio",     "Agosto",
                             "Septiembre", "Octubre", "Noviembre", "Diciembre"};

QString nombreMes(int mes) { return QString("%1 %2").arg(MESES[mes % 100 - 1]).arg(mes / 100); }

int mesDe(const Factura& factura) {
    QDate fecha = QDate::fromString(qs(factura.fecha), "dd/MM/yyyy");
    return fecha.isValid() ? fecha.year() * 100 + fecha.month() : 0;
}

QString claveFecha(const std::string& ddmmaaaa) {
    QDate fecha = QDate::fromString(qs(ddmmaaaa), "dd/MM/yyyy");
    return fecha.isValid() ? fecha.toString("yyyyMMdd") : QString();
}

// Orden de compra para comparar: sólo dígitos, sin ceros adelante. Además, si tiene guiones,
// el último tramo (así "0010-00005246" coincide con "5246").
std::set<QString> clavesOrdenCompra(const std::string& orden) {
    std::set<QString> claves;
    auto sinCeros = [](QString digitos) {
        while (digitos.startsWith('0')) {
            digitos.remove(0, 1);
        }
        return digitos;
    };
    QString texto = qs(orden);
    QString digitos;
    for (QChar c: texto) {
        if (c.isDigit()) {
            digitos += c;
        }
    }
    if (!sinCeros(digitos).isEmpty()) {
        claves.insert(sinCeros(digitos));
    }
    QStringList tramos = texto.split(QRegularExpression("[-/]"), Qt::SkipEmptyParts);
    if (tramos.size() > 1 && !sinCeros(tramos.last().trimmed()).isEmpty()) {
        claves.insert(sinCeros(tramos.last().trimmed()));
    }
    return claves;
}

// Cliente para comparar: sin mayúsculas, acentos, puntos ni espacios ("ISCOT SERVICES S.A."
// y "Iscot Services S A" son el mismo).
QString claveCliente(const std::string& razonSocial) {
    QString clave = claveDeNombre(qs(razonSocial));
    clave.remove(QRegularExpression("[^a-z0-9]"));
    return clave;
}

// Tamaño máximo del PDF que se guarda en la PC principal (como las notas de pedido).
constexpr qint64 TAMANIO_MAXIMO_PDF = 25LL * 1024 * 1024;

QString descripcionVendedor(const std::string& iniciales) {
    return qs(vendedores::descripcion(iniciales));
}

// Celda que ordena por una clave aparte (fechas, importes).
const int ROL_ID = Qt::UserRole;
const int ROL_ORDEN = Qt::UserRole + 1;
const int ROL_TONO = Qt::UserRole + 2;

class Celda: public QTableWidgetItem {
public:
    Celda(const QString& texto, const QString& clave): QTableWidgetItem(texto) {
        setData(ROL_ORDEN, clave);
        setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    }

    bool operator<(const QTableWidgetItem& otra) const override {
        return data(ROL_ORDEN).toString() < otra.data(ROL_ORDEN).toString();
    }
};

// La columna Pago como etiqueta de color.
class DelegadoPago: public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter* pintor, const QStyleOptionViewItem& opcion,
               const QModelIndex& indice) const override {
        QStyleOptionViewItem fondo(opcion);
        initStyleOption(&fondo, indice);
        fondo.text.clear();
        const QWidget* widget = opcion.widget;
        if (QStyle* estilo = widget != nullptr ? widget->style() : nullptr) {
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

enum Columna {
    ColFecha = 0,
    ColComprobante,
    ColEmpresa,
    ColRazonSocial,
    ColVendedor,
    ColMonto,
    ColTotal,
    ColACobrar,
    ColPago,
    Columnas
};

}  // namespace

// Lo que falta cobrar de la factura (centavos), sobre su TOTAL (neto + IVA) ya descontadas
// las notas de crédito que se le aplican (`total`): todo si está impaga, 0 si está pagada, el
// total menos lo cobrado con pago parcial. -1 si no se puede saber (sin total, o parcial sin
// anotar cuánto se cobró).
int64_t aCobrar(const Factura& f, int64_t total) {
    if (f.pago == EstadoPago::Pagada) {
        return 0;
    }
    if (f.montoTotal < 0) {
        return -1;
    }
    if (f.pago == EstadoPago::Parcial) {
        return f.montoCobrado < 0 ? -1 : std::max<int64_t>(total - f.montoCobrado, 0);
    }
    return total;
}

namespace {

// Importe con signo: "- $ 28.666,11" para las notas de crédito (importes::formatear sólo
// escribe los positivos).
QString pesos(int64_t centavos) {
    return centavos < 0 ? "- " + qs(importes::formatear(-centavos))
                        : qs(importes::formatear(centavos));
}

// Lo que las notas de crédito le descuentan a una factura.
struct Descuento {
    int64_t neto = 0;
    int64_t total = 0;
    QStringList notas;  // "NC A 196 $ 28.666,11"
};

// Notas de crédito aplicadas a una factura cargada: id de la nota -> la factura; y lo que cada
// factura tiene descontado. La factura es la de ese número (y letra, si las dos la tienen) de
// la misma empresa.
struct Aplicaciones {
    std::map<quint32, const Factura*> notas;
    std::map<quint32, Descuento> facturas;
};

Aplicaciones calcularAplicaciones(const std::vector<Factura>& todas) {
    Aplicaciones resultado;
    for (const Factura& nota: todas) {
        if (nota.tipo != TipoComprobante::NotaCredito || nota.aplicaA.empty()) {
            continue;
        }
        const Factura* elegida = nullptr;
        for (const Factura& f: todas) {
            if (f.tipo == TipoComprobante::NotaCredito || f.tipo == TipoComprobante::Proforma ||
                f.numero != nota.aplicaA) {
                continue;
            }
            if (!f.empresa.empty() && !nota.empresa.empty() &&
                texto::normalizar(f.empresa) != texto::normalizar(nota.empresa)) {
                continue;
            }
            if (!f.letra.empty() && !nota.letra.empty() && f.letra != nota.letra) {
                continue;
            }
            elegida = &f;
            break;
        }
        if (elegida == nullptr) {
            continue;
        }
        resultado.notas[nota.id] = elegida;
        Descuento& d = resultado.facturas[elegida->id];
        d.neto += std::max<int64_t>(nota.montoNeto, 0);
        d.total += std::max<int64_t>(nota.montoTotal, 0);
        d.notas << qs(nota.descripcion()) + " " +
                           (nota.montoTotal >= 0 ? qs(importes::formatear(nota.montoTotal))
                                                 : QString("(sin total)"));
    }
    return resultado;
}

// Una de las cajas de abajo (Total, Impago, Pagado).
QLabel* crearCaja(const QString& fondo, const QString& letra) {
    auto* caja = new QLabel();
    caja->setAlignment(Qt::AlignCenter);
    caja->setMinimumWidth(190);
    caja->setTextInteractionFlags(Qt::TextSelectableByMouse);
    caja->setStyleSheet(QString("QLabel { background: %1; color: %2; border: 1px solid #9aa5b1;"
                                " border-radius: 8px; padding: 8px 18px; }")
                                .arg(fondo, letra));
    return caja;
}

void llenarCaja(QLabel* caja, const QString& titulo, int64_t centavos) {
    caja->setText(QString("<div style='font-size:small; font-weight:bold;'>%1</div>"
                          "<div style='font-size:x-large; font-weight:bold;'>%2</div>")
                          .arg(titulo, pesos(centavos)));
}

}  // namespace

QString claveImporte(int64_t centavos) {
    return QString("%1").arg(centavos + 1000000000000LL, 15, 10, QChar('0'));
}

// ================================================================ DialogoFactura

DialogoFactura::DialogoFactura(const LecturaFactura& lectura, const QString& vendedorSugerido,
                               const QString& motivoSugerencia, std::function<void()> verPdf,
                               int posicion, int total, QWidget* parent):
        QDialog(parent), original(lectura.factura) {
    setWindowTitle(total > 1 ? QString("Factura nueva (%1 de %2)").arg(posicion).arg(total)
                             : QString("Factura nueva"));
    auto* layout = new QVBoxLayout(this);

    auto* titulo = new QLabel(QString("<b style='font-size:15pt'>¿De qué vendedor es esta %1?</b>")
                                      .arg(qs(comprobante::nombre(lectura.factura.tipo)).toLower()));
    layout->addWidget(titulo);
    auto* archivo = new QLabel(
            (total > 1 ? QString("<b>%1 de %2</b> · ").arg(posicion).arg(total) : QString()) +
            QString("Archivo: %1").arg(qs(lectura.factura.archivo).toHtmlEscaped()));
    archivo->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(archivo);
    if (!lectura.faltantes.empty()) {
        QStringList faltan;
        for (const std::string& f: lectura.faltantes) {
            faltan << qs(f);
        }
        auto* aviso = new QLabel("No se pudo leer: <b>" + faltan.join(", ") +
                                 "</b>. Completalo mirando el PDF.");
        aviso->setStyleSheet("color: #d7443e;");
        aviso->setWordWrap(true);
        layout->addWidget(aviso);
    }

    construir(lectura.factura, true);

    if (!vendedorSugerido.isEmpty()) {
        int indice = vendedor->findData(vendedorSugerido);
        if (indice < 0) {
            vendedor->addItem(vendedorSugerido, vendedorSugerido);
            indice = vendedor->count() - 1;
        }
        vendedor->setCurrentIndex(indice);
        auto* sugerencia = new QLabel("Sugerido: " + motivoSugerencia.toHtmlEscaped() +
                                      ". Revisalo antes de cargar.");
        sugerencia->setWordWrap(true);
        sugerencia->setStyleSheet("color: gray;");
        layout->insertWidget(layout->count() - 1, sugerencia);
    }

    auto* botones = new QDialogButtonBox();
    botonAceptar = botones->addButton("Cargar", QDialogButtonBox::AcceptRole);
    auto* masTarde = botones->addButton("Más tarde", QDialogButtonBox::RejectRole);
    masTarde->setToolTip("Se vuelve a preguntar la próxima vez que abras la pestaña");
    auto* noCargar = botones->addButton("No cargar", QDialogButtonBox::DestructiveRole);
    noCargar->setToolTip("No es una factura para cargar: se borra y no se vuelve a levantar");
    QPushButton* ver = verPdf ? botones->addButton("Ver PDF", QDialogButtonBox::HelpRole) : nullptr;
    connect(botonAceptar, &QPushButton::clicked, this, &DialogoFactura::aceptar);
    connect(masTarde, &QPushButton::clicked, this, [this] {
        eleccion = Decision::MasTarde;
        reject();
    });
    connect(noCargar, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, windowTitle(),
                                  "¿No cargar este archivo? No se vuelve a preguntar por él.") ==
            QMessageBox::Yes) {
            eleccion = Decision::Ignorar;
            reject();
        }
    });
    if (ver != nullptr) {
        connect(ver, &QPushButton::clicked, this, verPdf);
    }
    layout->addWidget(botones);
    validar();
    vendedor->setFocus();
}

DialogoFactura::DialogoFactura(const Factura& factura, std::function<void()> verPdf,
                               QWidget* parent):
        QDialog(parent), original(factura) {
    setWindowTitle("Editar " + qs(comprobante::nombre(factura.tipo)).toLower() + " " +
                   qs(factura.descripcion()));
    auto* layout = new QVBoxLayout(this);
    construir(factura, false);
    int indice = vendedor->findData(qs(factura.vendedor));
    if (indice < 0) {
        vendedor->addItem(qs(factura.vendedor), qs(factura.vendedor));
        indice = vendedor->count() - 1;
    }
    vendedor->setCurrentIndex(indice);

    auto* botones = new QDialogButtonBox();
    botonAceptar = botones->addButton("Guardar", QDialogButtonBox::AcceptRole);
    botones->addButton("Cancelar", QDialogButtonBox::RejectRole);
    connect(botonAceptar, &QPushButton::clicked, this, &DialogoFactura::aceptar);
    connect(botones, &QDialogButtonBox::rejected, this, &QDialog::reject);
    if (verPdf) {
        auto* ver = botones->addButton("Ver PDF", QDialogButtonBox::HelpRole);
        connect(ver, &QPushButton::clicked, this, verPdf);
    }
    layout->addWidget(botones);
    validar();
}

DialogoFactura::DialogoFactura(const QString& empresaFactura, QWidget* parent): QDialog(parent) {
    original.empresa = empresaFactura.toStdString();
    original.fecha = QDate::currentDate().toString("dd/MM/yyyy").toStdString();
    original.letra = "A";
    setWindowTitle("Agregar factura a mano");
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(new QLabel("<b style='font-size:15pt'>Agregar factura a mano</b>"));
    auto* filaPdf = new QHBoxLayout();
    etiquetaPdf = new QLabel("Sin PDF (opcional: si lo elegís, se completan los datos solos y "
                             "se puede ver desde cualquier PC).");
    etiquetaPdf->setWordWrap(true);
    auto* botonPdf = new QPushButton("Elegir PDF…");
    connect(botonPdf, &QPushButton::clicked, this, &DialogoFactura::elegirPdf);
    filaPdf->addWidget(etiquetaPdf, 1);
    filaPdf->addWidget(botonPdf);
    layout->addLayout(filaPdf);

    construir(original, false);  // con Pago, por si ya está cobrada

    auto* botones = new QDialogButtonBox();
    botonAceptar = botones->addButton("Cargar", QDialogButtonBox::AcceptRole);
    botones->addButton("Cancelar", QDialogButtonBox::RejectRole);
    connect(botonAceptar, &QPushButton::clicked, this, &DialogoFactura::aceptar);
    connect(botones, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(botones);
    validar();
    vendedor->setFocus();
}

QString DialogoFactura::pdfElegido() const { return rutaPdf; }

void DialogoFactura::elegirPdf() {
    QString ruta = QFileDialog::getOpenFileName(this, "PDF de la factura", QString(),
                                                "PDF (*.pdf *.PDF)");
    if (ruta.isEmpty()) {
        return;
    }
    rutaPdf = ruta;
    QString referencia = QFileInfo(ruta).lastModified().date().toString("dd/MM/yyyy");
    LecturaFactura lectura;
    try {
        lectura = leerFacturaPdf(ruta.toStdString(), referencia.toStdString());
    } catch (const std::exception&) {
        lectura = interpretarFactura("", ruta.toStdString(), referencia.toStdString());
    }
    Factura leida = lectura.factura;
    if (leida.empresa.empty()) {
        leida.empresa = original.empresa;
    }
    leida.vendedor = vendedor->currentData().toString().toStdString();
    rellenar(leida);
    QString texto = "PDF: " + QFileInfo(ruta).fileName().toHtmlEscaped();
    if (!lectura.faltantes.empty()) {
        QStringList faltan;
        for (const std::string& f: lectura.faltantes) {
            faltan << qs(f);
        }
        texto += "<br><span style='color:#d7443e'>No se pudo leer: " + faltan.join(", ") +
                 ". Completalo a mano.</span>";
    }
    etiquetaPdf->setText(texto);
    validar();
}

void DialogoFactura::rellenar(const Factura& f) {
    tipo->setCurrentIndex(tipo->findData(static_cast<int>(f.tipo)));
    letra->setText(qs(f.letra));
    numero->setText(qs(f.numero));
    fecha->setText(qs(f.fecha));
    empresa->setCurrentText(qs(f.empresa));
    razonSocial->setText(qs(f.razonSocial));
    monto->setText(f.montoNeto >= 0 ? qs(importes::formatear(f.montoNeto)) : QString());
    total->setText(f.montoTotal >= 0 ? qs(importes::formatear(f.montoTotal)) : QString());
    aplicaA->setText(qs(f.aplicaA));
    original.ordenCompra = f.ordenCompra;
}

void DialogoFactura::construir(const Factura& factura, bool nueva) {
    auto* formulario = new QFormLayout();

    vendedor = new QComboBox();
    vendedor->addItem("— Elegí el vendedor —", QString());
    for (const Vendedor& v: vendedores::todos()) {
        vendedor->addItem(qs(v.iniciales + " · " + v.nombre), qs(v.iniciales));
    }
    QFont grande = vendedor->font();
    grande.setPointSizeF(grande.pointSizeF() * 1.25);
    grande.setBold(true);
    vendedor->setFont(grande);
    formulario->addRow("Vendedor:", vendedor);

    tipo = new QComboBox();
    for (TipoComprobante t: {TipoComprobante::Factura, TipoComprobante::Proforma,
                             TipoComprobante::NotaCredito, TipoComprobante::NotaDebito}) {
        tipo->addItem(qs(comprobante::nombre(t)), static_cast<int>(t));
    }
    tipo->setCurrentIndex(tipo->findData(static_cast<int>(factura.tipo)));
    letra = new QLineEdit(qs(factura.letra));
    letra->setMaxLength(1);
    letra->setFixedWidth(40);
    numero = new QLineEdit(qs(factura.numero));
    numero->setPlaceholderText("0010-00001234");
    auto* filaTipo = new QHBoxLayout();
    filaTipo->addWidget(tipo);
    filaTipo->addWidget(new QLabel("Letra"));
    filaTipo->addWidget(letra);
    filaTipo->addWidget(new QLabel("Nº"));
    filaTipo->addWidget(numero, 1);
    formulario->addRow("Comprobante:", filaTipo);

    fecha = new QLineEdit(qs(factura.fecha));
    fecha->setPlaceholderText("dd/mm/aaaa");
    formulario->addRow("Fecha:", fecha);

    empresa = new QComboBox();
    empresa->setEditable(true);
    empresa->addItem("");
    for (const char* e: EMPRESAS) {
        empresa->addItem(e);
    }
    empresa->setCurrentText(qs(factura.empresa));
    formulario->addRow("Empresa:", empresa);

    razonSocial = new QLineEdit(qs(factura.razonSocial));
    formulario->addRow("Razón social:", razonSocial);

    monto = new QLineEdit(factura.montoNeto >= 0 ? qs(importes::formatear(factura.montoNeto))
                                                 : QString());
    monto->setPlaceholderText("$ 0,00");
    formulario->addRow("Monto neto:", monto);
    total = new QLineEdit(factura.montoTotal >= 0 ? qs(importes::formatear(factura.montoTotal))
                                                  : QString());
    total->setPlaceholderText("$ 0,00 (neto + IVA)");
    formulario->addRow("Total (con IVA):", total);

    aplicaA = new QLineEdit(qs(factura.aplicaA));
    aplicaA->setPlaceholderText("0010-00002724 (su monto se descuenta de esa factura)");
    formulario->addRow("Aplica a la factura Nº:", aplicaA);
    auto habilitarAplica = [this] {
        aplicaA->setEnabled(tipo->currentData().toInt() ==
                            static_cast<int>(TipoComprobante::NotaCredito));
    };
    connect(tipo, &QComboBox::currentIndexChanged, this, habilitarAplica);
    habilitarAplica();

    if (!nueva) {
        pago = new QComboBox();
        pago->addItem("Impaga", static_cast<int>(EstadoPago::Impaga));
        pago->addItem("Pago parcial", static_cast<int>(EstadoPago::Parcial));
        pago->addItem("Pagada", static_cast<int>(EstadoPago::Pagada));
        pago->setCurrentIndex(pago->findData(static_cast<int>(factura.pago)));
        formulario->addRow("Pago:", pago);
        cobrado = new QLineEdit(factura.montoCobrado >= 0
                                        ? qs(importes::formatear(factura.montoCobrado))
                                        : QString());
        cobrado->setPlaceholderText("opcional");
        formulario->addRow("Cobrado hasta ahora:", cobrado);
        auto habilitar = [this] {
            cobrado->setEnabled(pago->currentData().toInt() ==
                                static_cast<int>(EstadoPago::Parcial));
        };
        connect(pago, &QComboBox::currentIndexChanged, this, habilitar);
        habilitar();
    }

    error = new QLabel();
    error->setStyleSheet("color: #d7443e;");
    error->setWordWrap(true);

    auto* layout = qobject_cast<QVBoxLayout*>(this->layout());
    layout->addLayout(formulario);
    layout->addWidget(error);

    for (QLineEdit* campo: {letra, numero, fecha, razonSocial, monto, total, aplicaA}) {
        connect(campo, &QLineEdit::textChanged, this, &DialogoFactura::validar);
    }
    if (cobrado != nullptr) {
        connect(cobrado, &QLineEdit::textChanged, this, &DialogoFactura::validar);
        connect(pago, &QComboBox::currentIndexChanged, this, &DialogoFactura::validar);
    }
    connect(vendedor, &QComboBox::currentIndexChanged, this, &DialogoFactura::validar);
    connect(tipo, &QComboBox::currentIndexChanged, this, &DialogoFactura::validar);
}

void DialogoFactura::validar() {
    if (botonAceptar == nullptr) {
        return;  // todavía armándose
    }
    QString problema;
    if (vendedor->currentData().toString().isEmpty()) {
        problema = "Elegí el vendedor.";
    } else if (!QDate::fromString(fecha->text().trimmed(), "dd/MM/yyyy").isValid() &&
               !QDate::fromString(fecha->text().trimmed(), "d/M/yyyy").isValid()) {
        problema = "La fecha tiene que ser dd/mm/aaaa.";
    } else if (razonSocial->text().trimmed().isEmpty()) {
        problema = "Falta la razón social.";
    } else if (!monto->text().trimmed().isEmpty() &&
               !importes::parsear(monto->text().trimmed().toStdString())) {
        problema = "El monto no se entiende (ej: 53.616,00).";
    } else if (!total->text().trimmed().isEmpty() &&
               !importes::parsear(total->text().trimmed().toStdString())) {
        problema = "El total no se entiende (ej: 64.875,36).";
    } else if (aplicaA->isEnabled() && !aplicaA->text().trimmed().isEmpty() &&
               comprobante::normalizarNumero(aplicaA->text().trimmed().toStdString()).empty()) {
        problema = "El número de la factura a la que se aplica tiene que ser como 0010-00002724.";
    } else if (cobrado != nullptr && cobrado->isEnabled() &&
               !cobrado->text().trimmed().isEmpty() &&
               !importes::parsear(cobrado->text().trimmed().toStdString())) {
        problema = "Lo cobrado no se entiende (ej: 20.000,00).";
    }
    error->setText(problema);
    botonAceptar->setEnabled(problema.isEmpty());
}

void DialogoFactura::aceptar() {
    validar();
    if (!botonAceptar->isEnabled()) {
        return;
    }
    eleccion = Decision::Cargar;
    accept();
}

Factura DialogoFactura::resultado() const {
    Factura f = original;
    f.tipo = static_cast<TipoComprobante>(tipo->currentData().toInt());
    f.letra = letra->text().trimmed().toUpper().toStdString();
    f.numero = numero->text().trimmed().toStdString();
    QDate dia = QDate::fromString(fecha->text().trimmed(), "dd/MM/yyyy");
    if (!dia.isValid()) {
        dia = QDate::fromString(fecha->text().trimmed(), "d/M/yyyy");
    }
    f.fecha = dia.toString("dd/MM/yyyy").toStdString();
    f.empresa = empresa->currentText().trimmed().toStdString();
    f.razonSocial = razonSocial->text().trimmed().toStdString();
    f.vendedor = vendedor->currentData().toString().toStdString();
    auto valor = importes::parsear(monto->text().trimmed().toStdString());
    f.montoNeto = valor ? std::max<int64_t>(*valor, 0) : -1;
    auto valorTotal = importes::parsear(total->text().trimmed().toStdString());
    f.montoTotal = valorTotal ? std::max<int64_t>(*valorTotal, 0) : -1;
    f.aplicaA = f.tipo == TipoComprobante::NotaCredito
                        ? comprobante::normalizarNumero(aplicaA->text().trimmed().toStdString())
                        : std::string();
    if (pago != nullptr) {
        f.pago = static_cast<EstadoPago>(pago->currentData().toInt());
        auto valorCobrado = importes::parsear(cobrado->text().trimmed().toStdString());
        f.montoCobrado = f.pago == EstadoPago::Parcial && valorCobrado
                                 ? std::max<int64_t>(*valorCobrado, 0)
                                 : -1;
    }
    return f;
}

DialogoFactura::Decision DialogoFactura::decision() const { return eleccion; }

// ================================================================ PestaniaFacturas

PestaniaFacturas::PestaniaFacturas(ClienteServidor& cliente, const QString& clave,
                                   const QString& empresa, QWidget* parent):
        QWidget(parent), cliente(cliente), clave(clave), empresa(empresa) {
    construir();

    temporizadorEstado = new QTimer(this);
    temporizadorEstado->setInterval(ESTADO_MS);
    connect(temporizadorEstado, &QTimer::timeout, this, &PestaniaFacturas::pedirEstado);

    connect(&cliente, &ClienteServidor::facturasRecibidas, this,
            &PestaniaFacturas::alRecibirFacturas);
    connect(&cliente, &ClienteServidor::notaRecibida, this, &PestaniaFacturas::alRecibirPdf);
    connect(&cliente, &ClienteServidor::respuestaRecibida, this,
            [this](quint64 id, bool exito, const QString& mensaje, quint32 idFactura) {
                alRecibirRespuesta(id, exito, mensaje, idFactura);
            });
    cliente.activarFacturas();

    migrar();
    // Si esta PC tiene el observador configurado, que esté andando (por ejemplo, si alguien
    // lo cerró o si todavía no arrancó con Windows).
    if (!carpetaLocal().isEmpty()) {
        iniciarObservador();
    }
    pedirEstado();
}

void PestaniaFacturas::construir() {
    auto* layout = new QVBoxLayout(this);

    auto* filaCarpeta = new QHBoxLayout();
    etiquetaObservador = new QLabel();
    etiquetaObservador->setTextInteractionFlags(Qt::TextSelectableByMouse);
    etiquetaObservador->setWordWrap(true);
    auto* botonCarpeta = new QPushButton("Elegir carpeta (en esta PC)…");
    botonCarpeta->setToolTip("Hacelo en la PC donde el sistema de facturación guarda los PDF: "
                             "esa PC queda mirando la carpeta y le manda cada factura nueva a "
                             "la PC principal, aunque el programa esté cerrado.");
    connect(botonCarpeta, &QPushButton::clicked, this, &PestaniaFacturas::elegirCarpeta);
    auto* botonImpagas = new QPushButton("Impagas anteriores…");
    botonImpagas->setToolTip("Pegar la lista de facturas de antes del " +
                             FECHA_INICIO.toString("dd/MM/yyyy") +
                             " que siguen impagas: ésas también se cargan");
    connect(botonImpagas, &QPushButton::clicked, this, [this] {
        solicitudes[this->cliente.operacionObservador(Operacion::PedirImpagasAnteriores,
                                                      this->empresa)] = {Solicitud::Impagas, 0};
    });
    filaCarpeta->addWidget(etiquetaObservador, 1);
    filaCarpeta->addWidget(botonImpagas);
    filaCarpeta->addWidget(botonCarpeta);
    layout->addLayout(filaCarpeta);

    auto* filaAviso = new QHBoxLayout();
    aviso = new QLabel();
    aviso->setStyleSheet("font-weight: bold; color: #b7791f;");
    botonAsignar = new QPushButton("Asignar vendedor…");
    connect(botonAsignar, &QPushButton::clicked, this, &PestaniaFacturas::preguntarNuevas);
    filaAviso->addWidget(aviso, 1);
    filaAviso->addWidget(botonAsignar);
    layout->addLayout(filaAviso);
    auto* filaMes = new QHBoxLayout();
    filaMes->addWidget(new QLabel("Mes:"));
    selectorMes = new QComboBox();
    selectorMes->setMinimumWidth(170);
    filaMes->addWidget(selectorMes);
    avisoPagadas = new QLabel();
    avisoPagadas->setStyleSheet("color: #2f80ed; font-weight: bold;");
    avisoPagadas->setVisible(false);
    filaMes->addSpacing(12);
    filaMes->addWidget(avisoPagadas);
    filaMes->addStretch(1);
    auto* botonAgregar = new QPushButton("+ Agregar factura a mano…");
    botonAgregar->setToolTip("Cargar una factura que no está en la carpeta (con o sin PDF)");
    connect(botonAgregar, &QPushButton::clicked, this, &PestaniaFacturas::agregarAMano);
    filaMes->addWidget(botonAgregar);
    layout->addLayout(filaMes);
    connect(selectorMes, &QComboBox::currentIndexChanged, this, [this] {
        llenarVendedores();
        llenarTabla();
    });

    vendedores = new QTabBar();
    vendedores->setExpanding(false);
    vendedores->setDocumentMode(true);
    layout->addWidget(vendedores);
    connect(vendedores, &QTabBar::currentChanged, this, &PestaniaFacturas::llenarTabla);

    tabla = new QTableWidget(0, Columnas);
    tabla->setHorizontalHeaderLabels(
            {"Fecha", "Comprobante", "Empresa", "Razón social", "Vendedor", "Neto",
             "Total (con IVA)", "A cobrar", "Pago"});
    tabla->setSelectionBehavior(QAbstractItemView::SelectRows);
    tabla->setSelectionMode(QAbstractItemView::SingleSelection);
    tabla->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tabla->setContextMenuPolicy(Qt::CustomContextMenu);
    tabla->verticalHeader()->setVisible(false);
    tabla->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    tabla->horizontalHeader()->setSectionResizeMode(ColRazonSocial, QHeaderView::Stretch);
    tabla->setItemDelegateForColumn(ColPago, new DelegadoPago(tabla));
    tabla->setColumnHidden(ColEmpresa, true);  // cada pestaña es de una sola empresa
    tabla->setSortingEnabled(true);
    tabla->setToolTip("Doble clic en Pago para marcarla pagada / impaga; clic derecho para pago "
                      "parcial y más");
    connect(tabla, &QTableWidget::customContextMenuRequested, this,
            &PestaniaFacturas::menuContextual);
    connect(tabla, &QTableWidget::cellDoubleClicked, this, [this](int, int columna) {
        const Factura* f = seleccionada();
        if (f == nullptr) {
            return;
        }
        if (columna == ColPago) {
            // Doble clic: impaga o parcial -> pagada; pagada -> impaga.
            cambiarPago(*f, f->pago == EstadoPago::Pagada ? EstadoPago::Impaga
                                                          : EstadoPago::Pagada);
        } else {
            editar(*f);
        }
    });
    layout->addWidget(tabla, 1);

    resumen = new QLabel();
    resumen->setWordWrap(true);
    resumen->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(resumen);
    // Abajo, sólo los tres montos: total (blanco, letra negra), impago (rojo, letra blanca) y
    // pagado (verde, letra negra).
    cajas = new QWidget();
    auto* filaCajas = new QHBoxLayout(cajas);
    filaCajas->setContentsMargins(0, 4, 0, 0);
    filaCajas->setSpacing(12);
    cajaTotal = crearCaja("#ffffff", "#000000");
    cajaImpago = crearCaja("#c92a2a", "#ffffff");
    cajaPagado = crearCaja("#37b24d", "#000000");
    filaCajas->addWidget(cajaTotal);
    filaCajas->addWidget(cajaImpago);
    filaCajas->addWidget(cajaPagado);
    filaCajas->addStretch(1);
    layout->addWidget(cajas);
    cajas->setVisible(false);

    etiquetaObservador->setText("Preguntando por el observador de facturas…");
    actualizarAviso();
}

// ---------------------------------------------------------------- observador

QString PestaniaFacturas::ajuste(const char* nombre) const {
    return "facturas/" + clave + "/" + nombre;
}

bool PestaniaFacturas::esDeEstaEmpresa(const Factura& factura) const {
    return texto::claveRazonSocial(factura.empresa) ==
           texto::claveRazonSocial(empresa.toStdString());
}

bool PestaniaFacturas::esperaVendedor(const Factura& factura) { return factura.vendedor.empty(); }

QString PestaniaFacturas::carpetaLocal() const {
    return ConfigObservador::leer().carpetaDe(empresa);
}

void PestaniaFacturas::elegirCarpeta() {
    QString actual = carpetaLocal();
    QString elegida = QFileDialog::getExistingDirectory(
            this, "Carpeta donde el sistema de facturación guarda las facturas de " + empresa,
            actual);
    if (elegida.isEmpty()) {
        return;
    }
    configurarObservador(elegida);
    QMessageBox::information(
            this, "Observador de facturas",
            "Listo: esta PC queda mirando\n" + QDir::toNativeSeparators(elegida) +
                    "\n\nCada factura nueva que aparezca ahí se manda sola a la PC principal, "
                    "aunque este programa esté cerrado (el observador arranca con Windows y no se "
                    "ve). Si el cliente ya es de un vendedor se carga sola; si no, se pregunta "
                    "al abrir esta pestaña.");
}

void PestaniaFacturas::configurarObservador(const QString& carpeta) {
    ConfigObservador config = ConfigObservador::leer();
    bool otroServidor = config.servidor != cliente.host() || config.puerto != cliente.puerto();
    config.servidor = cliente.host();
    config.puerto = cliente.puerto();
    config.ponerCarpeta(empresa, carpeta);
    if (otroServidor) {
        config.clave.clear();  // la clave es de cada servidor
    }
    if (!config.escribir()) {
        QMessageBox::warning(this, "Observador de facturas",
                             "No se pudo escribir " +
                                     QDir::toNativeSeparators(rutaConfigObservador()) + ".");
        return;
    }
    if (!config.clave.isEmpty()) {
        iniciarObservador();
        return;
    }
    if (!pidiendoClave) {
        pidiendoClave = true;
        solicitudes[cliente.operacionObservador(Operacion::RegistrarObservador, QString(),
                                                QSysInfo::machineHostName())] = {Solicitud::Clave,
                                                                                 0};
    }
}

void PestaniaFacturas::iniciarObservador() {
    QString programa = rutaObservador();
    if (!QFileInfo::exists(programa) || ConfigObservador::leer().clave.isEmpty()) {
        return;
    }
#ifdef Q_OS_WIN
    // Que arranque con Windows (para este usuario).
    QSettings inicio("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                     QSettings::NativeFormat);
    inicio.setValue("TableroPedidos - Observador de facturas",
                    "\"" + QDir::toNativeSeparators(programa) + "\"");
#endif
    // Si ya está andando, el nuevo se cierra solo (y el que anda relee observador.txt).
    QProcess::startDetached(programa, {}, QCoreApplication::applicationDirPath());
}

void PestaniaFacturas::pedirEstado() {
    solicitudes[cliente.operacionObservador(Operacion::EstadoObservadores)] = {Solicitud::Estado,
                                                                               0};
}

void PestaniaFacturas::mostrarEstado(const QString& estado) {
    // Un renglón por observador y carpeta: PC, empresa, carpeta, segundos, último.
    QStringList textos;
    bool algunoAnda = false;
    const QString estaPc = QSysInfo::machineHostName();
    for (const QString& renglon: estado.split('\n', Qt::SkipEmptyParts)) {
        QStringList c = renglon.split('\t');
        if (c.size() < 5 || texto::claveRazonSocial(c[1].toStdString()) !=
                                    texto::claveRazonSocial(empresa.toStdString())) {
            continue;
        }
        qint64 segundos = c[3].toLongLong();
        QString pc = c[0].toHtmlEscaped() +
                     (c[0].compare(estaPc, Qt::CaseInsensitive) == 0 ? " (esta PC)" : "");
        QString cuando = segundos < 90 ? QString("hace %1 s").arg(segundos)
                         : segundos < 5400
                                 ? QString("hace %1 min").arg(segundos / 60)
                                 : QString("hace %1 h").arg(segundos / 3600);
        QString linea;
        if (segundos <= SIN_SENAL_S) {
            algunoAnda = true;
            linea = QString("<span style='color:#2f9e44'>●</span> Observador de <b>%1</b> mirando "
                            "<i>%2</i> (señal %3)")
                            .arg(pc, QDir::toNativeSeparators(c[2]).toHtmlEscaped(), cuando);
        } else {
            linea = QString("<span style='color:#d7443e'>● El observador de <b>%1</b> no da "
                            "señales desde %2</span>: ¿la PC está apagada o sin red?")
                            .arg(pc, cuando);
        }
        if (!c[4].trimmed().isEmpty()) {
            linea += "<br><span style='color:gray'>Último: " + c[4].toHtmlEscaped() + "</span>";
        }
        textos << linea;
    }
    if (textos.isEmpty()) {
        QString local = carpetaLocal();
        etiquetaObservador->setText(
                local.isEmpty()
                        ? "<span style='color:#d7443e'><b>Ninguna PC está mirando la carpeta de "
                          "facturas de " + empresa.toHtmlEscaped() +
                                  (empresa.endsWith('.') ? "" : ".") +
                                  "</b></span> En la PC donde se guardan las facturas, tocá "
                                  "<i>Elegir carpeta</i>."
                        : "Esta PC mira <i>" + QDir::toNativeSeparators(local).toHtmlEscaped() +
                                  "</i>, pero su observador todavía no dio señales (puede "
                                  "tardar unos segundos).");
        return;
    }
    Q_UNUSED(algunoAnda);
    etiquetaObservador->setText(textos.join("<br>"));
}

void PestaniaFacturas::migrar() {
    QSettings ajustes;
    if (ajustes.value(ajuste(AJUSTE_MIGRADO)).toBool()) {
        return;
    }
    QString carpeta = ajustes.value(ajuste(AJUSTE_CARPETA)).toString();
    QStringList impagas = ajustes.value(ajuste(AJUSTE_IMPAGAS)).toStringList();
    impagas += ajustes.value(CLAVE_IMPAGAS_VIEJA).toStringList();
    // Las de la lista que ya se habían encontrado pero no se cargaron ("Más tarde"): su número
    // vuelve a la lista.
    for (const QString& archivo: ajustes.value(ajuste(AJUSTE_DE_LISTA)).toStringList()) {
        std::string numero = archivos_factura::numero(archivo.toStdString());
        if (!numero.empty()) {
            impagas << QString::fromStdString(numero);
        }
    }
    impagas.removeDuplicates();
    QStringList vistas = ajustes.value(CLAVE_IGNORADAS).toStringList() +
                         ajustes.value(CLAVE_DESCARTADAS).toStringList();
    if (carpeta.isEmpty() && impagas.isEmpty() && vistas.isEmpty()) {
        ajustes.setValue(ajuste(AJUSTE_MIGRADO), true);  // nada que pasar
        return;
    }
    // Primero lo que el servidor tiene que saber (los archivos que ya se descartaron), en
    // tandas (cada mensaje tiene un límite), y después el observador: así no los vuelve a
    // mandar.
    QString tanda;
    auto mandar = [&] {
        if (!tanda.isEmpty()) {
            ++migracionesPendientes;
            solicitudes[cliente.operacionObservador(Operacion::AgregarArchivosVistos, empresa,
                                                    tanda)] = {Solicitud::Migracion, 0};
            tanda.clear();
        }
    };
    for (const QString& archivo: vistas) {
        if (tanda.toUtf8().size() + archivo.toUtf8().size() > 50000) {
            mandar();
        }
        tanda += archivo + "\n";
    }
    mandar();
    if (!impagas.isEmpty()) {
        // Se juntan con las que ya tenga el servidor (al llegar su lista).
        ++migracionesPendientes;
        solicitudes[cliente.operacionObservador(Operacion::PedirImpagasAnteriores, empresa)] = {
                Solicitud::MigracionImpagas, 0};
        ajustes.setValue(ajuste("impagasAPasar"), impagas);
    }
    if (!carpeta.isEmpty() && carpetaLocal().isEmpty()) {
        configurarObservador(carpeta);
    }
    if (migracionesPendientes == 0) {
        ajustes.setValue(ajuste(AJUSTE_MIGRADO), true);
    }
}

void PestaniaFacturas::editarImpagasAnteriores(const QString& actuales) {
    QDialog dialogo(this);
    dialogo.setWindowTitle("Facturas impagas anteriores de " + empresa);
    dialogo.resize(560, 520);
    auto* layout = new QVBoxLayout(&dialogo);
    auto* explicacion = new QLabel(
            QString("Las facturas de antes del <b>%1</b> no se cargan, salvo las de esta lista "
                    "(las que siguen impagas). Cada número sale de la lista apenas se carga su "
                    "factura.<br>Pegá acá la lista copiada de donde sea: se toman los números de "
                    "factura (<i>0010-00002494</i>, <i>FC A 2494</i> o <i>2494</i> solo en su "
                    "renglón).")
                    .arg(FECHA_INICIO.toString("dd/MM/yyyy")));
    explicacion->setWordWrap(true);
    layout->addWidget(explicacion);
    auto* texto = new QPlainTextEdit();
    texto->setPlainText(actuales.trimmed());
    layout->addWidget(texto, 1);
    auto* reconocidos = new QLabel();
    reconocidos->setWordWrap(true);
    layout->addWidget(reconocidos);
    auto actualizar = [texto, reconocidos] {
        QStringList numeros = numerosDeLista(texto->toPlainText());
        reconocidos->setText(numeros.isEmpty()
                                     ? QString("No se reconoce ningún número de factura.")
                                     : QString("Se reconocen <b>%1</b> facturas: %2")
                                               .arg(numeros.size())
                                               .arg(numeros.mid(0, 40).join(", ") +
                                                    (numeros.size() > 40 ? "…" : "")));
    };
    connect(texto, &QPlainTextEdit::textChanged, &dialogo, actualizar);
    actualizar();
    auto* botones = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    botones->button(QDialogButtonBox::Save)->setText("Guardar");
    botones->button(QDialogButtonBox::Cancel)->setText("Cancelar");
    connect(botones, &QDialogButtonBox::accepted, &dialogo, &QDialog::accept);
    connect(botones, &QDialogButtonBox::rejected, &dialogo, &QDialog::reject);
    layout->addWidget(botones);
    if (dialogo.exec() != QDialog::Accepted) {
        return;
    }
    QStringList numeros = numerosDeLista(texto->toPlainText());
    solicitudes[cliente.operacionObservador(Operacion::GuardarImpagasAnteriores, empresa,
                                            numeros.join('\n'))] = {Solicitud::GuardarImpagas,
                                                                    0};
}

QString PestaniaFacturas::vendedorDelCliente(const Factura& factura) const {
    QString cliente = claveCliente(factura.razonSocial);
    if (cliente.isEmpty()) {
        return QString();
    }
    std::set<std::string> encontrados;
    for (const Pedido& pedido: pedidos) {
        if (!pedido.vendedor.empty() && claveCliente(pedido.razonSocial) == cliente) {
            encontrados.insert(pedido.vendedor);
        }
    }
    for (const Factura& otra: facturas) {
        if (!otra.vendedor.empty() && claveCliente(otra.razonSocial) == cliente) {
            encontrados.insert(otra.vendedor);
        }
    }
    // Sólo si el cliente es de un único vendedor; si tiene varios, se pregunta.
    return encontrados.size() == 1 ? qs(*encontrados.begin()) : QString();
}

void PestaniaFacturas::cargarAutomaticas() {
    if (preguntando || !facturasRecibidas) {
        return;
    }
    for (quint32 id: pendientes()) {
        const Factura* f = porId(id);
        if (f == nullptr || noAutomaticas.count(id) > 0) {
            continue;
        }
        // Se carga sola si se leyó todo y la razón social ya es de un vendedor.
        QString vendedor = vendedorDelCliente(*f);
        if (vendedor.isEmpty() || f->fecha.empty() || f->razonSocial.empty() ||
            f->numero.empty() || f->montoNeto < 0) {
            continue;
        }
        Factura asignada = *f;
        asignada.vendedor = vendedor.toStdString();
        enviadas.insert(id);
        solicitudes[cliente.enviarFactura(Operacion::ActualizarFactura, asignada)] = {
                Solicitud::Automatica, id};
        ultimaAutomatica = QString("%1 de %2 → %3")
                                   .arg(qs(asignada.descripcion()), qs(asignada.razonSocial),
                                        descripcionVendedor(asignada.vendedor));
    }
}

void PestaniaFacturas::actualizarAviso() {
    int cantidad = cantidadNuevas();
    if (cantidad == 0) {
        // Se deja el renglón (vacío de avisos) para que la tabla no salte de lugar.
        aviso->setStyleSheet("color: gray;");
        aviso->setText(ultimaAutomatica.isEmpty()
                               ? QString("No hay facturas esperando vendedor.")
                               : "No hay facturas esperando vendedor. Última asignada sola "
                                 "(cliente conocido): " + ultimaAutomatica);
        botonAsignar->setEnabled(false);
    } else {
        aviso->setStyleSheet("font-weight: bold; color: #b7791f;");
        botonAsignar->setEnabled(true);
        aviso->setText(cantidad == 1 ? QString("Hay 1 factura nueva esperando que le asignes "
                                               "el vendedor.")
                                     : QString("Hay %1 facturas nuevas esperando que les "
                                               "asignes el vendedor.")
                                               .arg(cantidad));
    }
    emit nuevasCambiaron(cantidad);
}

std::vector<quint32> PestaniaFacturas::pendientes() const {
    std::vector<quint32> ids;
    for (const Factura& f: facturas) {
        if (esperaVendedor(f) && esDeEstaEmpresa(f) && enviadas.count(f.id) == 0) {
            ids.push_back(f.id);
        }
    }
    std::sort(ids.begin(), ids.end());  // en el orden en que llegaron
    return ids;
}

int PestaniaFacturas::cantidadNuevas() const { return static_cast<int>(pendientes().size()); }

const Factura* PestaniaFacturas::porId(quint32 id) const {
    for (const Factura& f: facturas) {
        if (f.id == id) {
            return &f;
        }
    }
    return nullptr;
}

// ---------------------------------------------------------------- preguntar el vendedor

void PestaniaFacturas::showEvent(QShowEvent* evento) {
    QWidget::showEvent(evento);
    pedirEstado();
    temporizadorEstado->start();
    QTimer::singleShot(0, this, [this] { buscarPagadasNuevas(); });
    // El cartel aparece sólo al abrir esta pestaña (y después de que se vea).
    QTimer::singleShot(0, this, [this] {
        if (facturasRecibidas) {
            preguntarNuevas();
        } else {
            preguntarAlRecibir = true;
        }
    });
}

void PestaniaFacturas::hideEvent(QHideEvent* evento) {
    QWidget::hideEvent(evento);
    temporizadorEstado->stop();
    // Al irse de la pestaña (no al minimizar la ventana), las pagadas nuevas dejan de estar en
    // azul: ya se vieron.
    if (!evento->spontaneous() && !pagadasResaltadas.empty()) {
        pagadasResaltadas.clear();
        mostrarAvisoPagadas();
        llenarTabla();
    }
}

void PestaniaFacturas::resaltarPagadasNuevas(const QString& usuario) { usuarioPagadas = usuario; }

void PestaniaFacturas::buscarPagadasNuevas() {
    if (usuarioPagadas.isEmpty() || !facturasRecibidas || !isVisible()) {
        return;
    }
    // Las ya vistas se anotan en los ajustes de esta PC, por usuario (las de las dos empresas
    // juntas: los id no se repiten).
    QSettings ajustes;
    const QString claveAjuste = "facturas/pagadasVistas/" + usuarioPagadas.toLower();
    QStringList vistas = ajustes.value(claveAjuste).toStringList();
    std::set<quint32> yaVistas;
    for (const QString& id: vistas) {
        yaVistas.insert(id.toUInt());
    }
    bool nuevas = false;
    for (const Factura& f: facturas) {
        if (f.pago == EstadoPago::Pagada && esDeEstaEmpresa(f) && !esperaVendedor(f) &&
            yaVistas.count(f.id) == 0) {
            pagadasResaltadas.insert(f.id);
            vistas << QString::number(f.id);
            nuevas = true;
        }
    }
    if (nuevas) {
        ajustes.setValue(claveAjuste, vistas);
        llenarTabla();
    }
    mostrarAvisoPagadas();
}

void PestaniaFacturas::mostrarAvisoPagadas() {
    // Cuántas hay y en qué meses (pueden estar en otro mes que el que se está mirando).
    std::map<int, int> porMes;
    for (const Factura& f: facturas) {
        if (pagadasResaltadas.count(f.id) > 0) {
            ++porMes[mesDe(f)];
        }
    }
    int cantidad = 0;
    QStringList meses;
    for (auto it = porMes.rbegin(); it != porMes.rend(); ++it) {
        cantidad += it->second;
        meses << QString("%1 (%2)").arg(nombreMes(it->first)).arg(it->second);
    }
    avisoPagadas->setVisible(cantidad > 0);
    avisoPagadas->setText(cantidad == 1 ? "1 pagada nueva, en azul: " + meses.join(", ")
                                        : QString("%1 pagadas nuevas, en azul: ").arg(cantidad) +
                                                  meses.join(", "));
}

QString PestaniaFacturas::sugerirVendedor(const Factura& factura, QString& motivo) const {
    // 1) Un pedido con la misma orden de compra.
    std::set<QString> claves = clavesOrdenCompra(factura.ordenCompra);
    if (!claves.empty()) {
        const Pedido* mejor = nullptr;
        for (const Pedido& pedido: pedidos) {
            std::set<QString> delPedido = clavesOrdenCompra(pedido.ordenCompra);
            bool coincide = std::any_of(delPedido.begin(), delPedido.end(),
                                        [&](const QString& c) { return claves.count(c) > 0; });
            if (coincide && !pedido.vendedor.empty() && (mejor == nullptr || pedido.id > mejor->id)) {
                mejor = &pedido;
            }
        }
        if (mejor != nullptr) {
            motivo = QString("el pedido %1 de %2 tiene la misma orden de compra")
                             .arg(qs(mejor->referencia()), qs(mejor->razonSocial));
            return qs(mejor->vendedor);
        }
    }
    // 2) El último pedido del mismo cliente.
    QString cliente = claveCliente(factura.razonSocial);
    if (!cliente.isEmpty()) {
        const Pedido* mejor = nullptr;
        for (const Pedido& pedido: pedidos) {
            if (!pedido.vendedor.empty() && claveCliente(pedido.razonSocial) == cliente &&
                (mejor == nullptr || pedido.id > mejor->id)) {
                mejor = &pedido;
            }
        }
        if (mejor != nullptr) {
            motivo = QString("el último pedido de %1 (%2) es de ese vendedor")
                             .arg(qs(mejor->razonSocial), qs(mejor->referencia()));
            return qs(mejor->vendedor);
        }
        // 3) La última factura del mismo cliente.
        const Factura* anterior = nullptr;
        for (const Factura& otra: facturas) {
            if (claveCliente(otra.razonSocial) == cliente &&
                (anterior == nullptr || otra.id > anterior->id)) {
                anterior = &otra;
            }
        }
        if (anterior != nullptr) {
            motivo = QString("la última factura de %1 (%2) es de ese vendedor")
                             .arg(qs(anterior->razonSocial), qs(anterior->descripcion()));
            return qs(anterior->vendedor);
        }
    }
    return QString();
}

void PestaniaFacturas::preguntarNuevas() {
    if (preguntando || !isVisible()) {
        return;
    }
    cargarAutomaticas();
    std::vector<quint32> lista = pendientes();
    if (lista.empty()) {
        return;
    }
    preguntando = true;
    const int total = static_cast<int>(lista.size());
    int posicion = 0;
    for (quint32 id: lista) {
        ++posicion;
        // La lista puede haber cambiado mientras se preguntaba (otra PC la resolvió).
        const Factura* actual = porId(id);
        if (actual == nullptr || !esperaVendedor(*actual) || enviadas.count(id) > 0) {
            continue;
        }
        LecturaFactura lectura;
        lectura.factura = *actual;
        lectura.reconocido = true;
        if (actual->fecha.empty()) {
            lectura.faltantes.push_back("fecha");
        }
        if (actual->razonSocial.empty()) {
            lectura.faltantes.push_back("razón social");
        }
        if (actual->numero.empty()) {
            lectura.faltantes.push_back("número");
        }
        if (actual->montoNeto < 0) {
            lectura.faltantes.push_back("monto neto");
        }
        QString motivo;
        QString sugerido = sugerirVendedor(*actual, motivo);
        DialogoFactura dialogo(lectura, sugerido, motivo, [this, id] { verPdf(id); }, posicion,
                               total, this);
        dialogo.exec();
        DialogoFactura::Decision decision = dialogo.decision();
        if (decision == DialogoFactura::Decision::MasTarde) {
            break;
        }
        if (porId(id) == nullptr) {
            continue;  // la borraron desde otra PC mientras se miraba
        }
        enviadas.insert(id);
        if (decision == DialogoFactura::Decision::Ignorar) {
            Factura borrar;
            borrar.id = id;
            solicitudes[cliente.enviarFactura(Operacion::EliminarFactura, borrar)] = {
                    Solicitud::NoCargar, id};
        } else {
            Factura factura = dialogo.resultado();
            factura.id = id;
            factura.pago = EstadoPago::Impaga;  // se cargan impagas
            solicitudes[cliente.enviarFactura(Operacion::ActualizarFactura, factura)] = {
                    Solicitud::Asignar, id};
        }
        actualizarAviso();
    }
    preguntando = false;
    actualizarAviso();
}

void PestaniaFacturas::alRecibirRespuesta(quint64 idSolicitud, bool exito,
                                          const QString& mensaje, quint32 idFactura) {
    auto it = solicitudes.find(idSolicitud);
    if (it == solicitudes.end()) {
        return;
    }
    auto [tipo, id] = it->second;
    solicitudes.erase(it);
    switch (tipo) {
        case Solicitud::Estado:
            if (exito) {
                mostrarEstado(mensaje);
            }
            return;
        case Solicitud::Clave: {
            pidiendoClave = false;
            if (!exito) {
                QMessageBox::warning(this, "Observador de facturas",
                                     "La PC principal no autorizó al observador: " + mensaje);
                return;
            }
            ConfigObservador config = ConfigObservador::leer();
            config.clave = mensaje;
            config.servidor = cliente.host();
            config.puerto = cliente.puerto();
            if (!config.escribir()) {
                QMessageBox::warning(this, "Observador de facturas",
                                     "No se pudo escribir " +
                                             QDir::toNativeSeparators(rutaConfigObservador()) +
                                             ".");
                return;
            }
            iniciarObservador();
            pedirEstado();
            return;
        }
        case Solicitud::Impagas:
            if (exito) {
                editarImpagasAnteriores(mensaje);
            } else {
                QMessageBox::warning(this, "Facturas", mensaje);
            }
            return;
        case Solicitud::GuardarImpagas:
            if (exito) {
                QMessageBox::information(
                        this, "Facturas impagas anteriores",
                        QString("Lista guardada: %1 facturas.\n\nEl observador las busca en la "
                                "carpeta y las manda en unos segundos.")
                                .arg(idFactura));
            } else {
                QMessageBox::warning(this, "Facturas", mensaje);
            }
            return;
        case Solicitud::MigracionImpagas: {
            QSettings ajustes;
            if (!exito) {
                --migracionesPendientes;  // se vuelve a intentar la próxima vez que se abra
                return;
            }
            QStringList juntas = mensaje.split('\n', Qt::SkipEmptyParts);
            juntas += ajustes.value(ajuste("impagasAPasar")).toStringList();
            juntas.removeDuplicates();
            solicitudes[cliente.operacionObservador(Operacion::GuardarImpagasAnteriores, empresa,
                                                    juntas.join('\n'))] = {Solicitud::Migracion,
                                                                          0};
            return;  // sigue pendiente hasta que se guarde
        }
        case Solicitud::Migracion:
            if (exito && --migracionesPendientes == 0) {
                QSettings().setValue(ajuste(AJUSTE_MIGRADO), true);
            }
            return;
        case Solicitud::PdfSubido:
            if (!exito) {
                QMessageBox::warning(this, "Facturas", mensaje);
            }
            return;
        case Solicitud::AltaAMano: {
            auto pdf = pdfsAMano.find(idSolicitud);
            if (pdf != pdfsAMano.end()) {
                QString ruta = pdf->second;
                pdfsAMano.erase(pdf);
                if (exito && idFactura != 0) {
                    subirPdfDesde(idFactura, ruta);
                }
            }
            break;
        }
        case Solicitud::Automatica:
            enviadas.erase(id);
            if (!exito) {
                // No se pudo asignar sola: se pregunta al abrir la pestaña, como las demás.
                noAutomaticas.insert(id);
                actualizarAviso();
            }
            return;
        case Solicitud::Asignar:
        case Solicitud::NoCargar:
            enviadas.erase(id);
            actualizarAviso();
            break;
        case Solicitud::Comun:
            break;
    }
    if (!exito) {
        QMessageBox::warning(this, "Facturas", mensaje);
    }
}

// ---------------------------------------------------------------- mostrar

void PestaniaFacturas::actualizarPedidos(const std::vector<Pedido>& todos) {
    pedidos = todos;
    cargarAutomaticas();
    actualizarAviso();
}

void PestaniaFacturas::alRecibirFacturas(const std::vector<Factura>& recibidas) {
    facturas = recibidas;
    facturasRecibidas = true;
    llenarMeses();
    llenarVendedores();
    llenarTabla();
    cargarAutomaticas();
    actualizarAviso();
    buscarPagadasNuevas();  // si se está mirando y alguien marca una pagada, también en azul
    if (preguntarAlRecibir && isVisible()) {
        preguntarAlRecibir = false;
        preguntarNuevas();
    }
}

void PestaniaFacturas::filtrar(const QString& texto) {
    QString nuevo = texto.trimmed();
    if (nuevo == filtro) {
        return;
    }
    filtro = nuevo;
    selectorMes->setEnabled(filtro.isEmpty());
    selectorMes->setToolTip(filtro.isEmpty() ? QString()
                                             : QString("Mientras haya una búsqueda escrita se "
                                                       "busca en todos los meses"));
    llenarVendedores();
    llenarTabla();
}

bool PestaniaFacturas::coincide(const Factura& f) const {
    if (filtro.isEmpty()) {
        return true;
    }
    QString pedido;
    if (f.idPedido != 0) {
        auto it = std::find_if(pedidos.begin(), pedidos.end(),
                               [&](const Pedido& p) { return p.id == f.idPedido; });
        if (it != pedidos.end()) {
            pedido = qs(it->referencia() + " " + it->numeroNP + " " + it->ordenCompra);
        }
    }
    QString texto = qs(f.razonSocial + " " + vendedores::descripcion(f.vendedor) + " " +
                       f.descripcion() + " " + comprobante::nombre(f.tipo) + " " + f.numero +
                       " " + f.ordenCompra + " " + f.fecha + " " + f.empresa + " " +
                       (f.montoNeto >= 0 ? importes::formatear(f.montoNeto) : std::string()) +
                       " " + comprobante::pago(f.pago) + " " +
                       (f.pago == EstadoPago::Parcial ? "parcial" : "")) +
                    " " + pedido;
    // También sin puntos ni comas ("coma sa" encuentra "COMA S.A.").
    if (texto.contains(filtro, Qt::CaseInsensitive)) {
        return true;
    }
    QString clave = claveCliente(filtro.toStdString());
    return !clave.isEmpty() && claveCliente(f.razonSocial).contains(clave);
}

void PestaniaFacturas::llenarMeses() {
    int elegido = selectorMes->currentData().toInt();
    std::set<int> meses;
    meses.insert(QDate::currentDate().year() * 100 + QDate::currentDate().month());
    for (const Factura& f: facturas) {
        if (!esDeEstaEmpresa(f) || esperaVendedor(f)) {
            continue;
        }
        if (int mes = mesDe(f)) {
            meses.insert(mes);
        }
    }
    QSignalBlocker bloqueo(selectorMes);
    selectorMes->clear();
    for (auto it = meses.rbegin(); it != meses.rend(); ++it) {
        selectorMes->addItem(nombreMes(*it), *it);
    }
    if (mesPedido != 0) {
        elegido = mesPedido;  // recién se agregó una factura a mano: mostrar su mes
        mesPedido = 0;
    }
    int indice = selectorMes->findData(elegido);
    selectorMes->setCurrentIndex(indice >= 0 ? indice : 0);
}

void PestaniaFacturas::llenarVendedores() {
    int mes = selectorMes->currentData().toInt();
    QString elegido = vendedores->currentIndex() >= 0
                              ? vendedores->tabData(vendedores->currentIndex()).toString()
                              : QString();
    std::map<std::string, int> cantidades;
    int total = 0, ignoradasDelMes = 0;
    for (const Factura& f: facturas) {
        // Con una búsqueda escrita se busca en todos los meses.
        // Las que esperan vendedor no se muestran (se preguntan aparte).
        if ((filtro.isEmpty() ? mesDe(f) != mes : !coincide(f)) || !esDeEstaEmpresa(f) ||
            esperaVendedor(f)) {
            continue;
        }
        if (esIgnorado(f.vendedor)) {
            ++ignoradasDelMes;
        } else {
            ++cantidades[f.vendedor];
            ++total;
        }
    }
    QSignalBlocker bloqueo(vendedores);
    while (vendedores->count() > 0) {
        vendedores->removeTab(0);
    }
    vendedores->addTab(QString("Todos (%1)").arg(total));
    vendedores->setTabData(0, QString());
    // En el orden de la lista de vendedores; después los que no estén en la lista.
    std::vector<std::string> orden;
    for (const std::string& iniciales: SOLAPA_SIEMPRE) {
        cantidades[iniciales] += 0;  // que tenga solapa aunque sea con 0
    }
    for (const Vendedor& v: vendedores::todos()) {
        if (cantidades.count(v.iniciales) > 0) {
            orden.push_back(v.iniciales);
        }
    }
    for (const auto& [iniciales, cantidad]: cantidades) {
        if (std::find(orden.begin(), orden.end(), iniciales) == orden.end()) {
            orden.push_back(iniciales);
        }
    }
    for (const std::string& iniciales: orden) {
        const Vendedor* v = vendedores::porIniciales(iniciales);
        QString nombre = v != nullptr ? qs(v->nombre) : qs(iniciales);
        int indice = vendedores->addTab(QString("%1 (%2)").arg(nombre).arg(cantidades[iniciales]));
        vendedores->setTabData(indice, qs(iniciales));
        vendedores->setTabToolTip(indice, descripcionVendedor(iniciales));
    }
    if (ignoradasDelMes > 0) {
        QStringList nombres;
        for (const std::string& iniciales: VENDEDORES_IGNORADOS) {
            nombres << descripcionVendedor(iniciales);
        }
        int indice = vendedores->addTab(QString("Ignorados (%1)").arg(ignoradasDelMes));
        vendedores->setTabData(indice, QString(SOLAPA_IGNORADOS));
        vendedores->setTabToolTip(indice, "Facturas que no suman en los totales: " +
                                                  nombres.join(", "));
    }
    int seleccion = 0;
    for (int i = 0; i < vendedores->count(); ++i) {
        if (vendedores->tabData(i).toString() == elegido) {
            seleccion = i;
        }
    }
    // Buscando: si en la solapa elegida no hay nada pero en otra sí, ir a esa.
    auto cantidadDe = [this](int i) {
        static const QRegularExpression numero(R"(\((\d+)\)$)");
        QRegularExpressionMatch m = numero.match(vendedores->tabText(i));
        return m.hasMatch() ? m.captured(1).toInt() : 0;
    };
    if (!filtro.isEmpty() && cantidadDe(seleccion) == 0) {
        for (int i = 0; i < vendedores->count(); ++i) {
            if (cantidadDe(i) > 0) {
                seleccion = i;
                break;
            }
        }
    }
    vendedores->setCurrentIndex(seleccion);
    // Si se llenó estando oculta, que igual ocupe su lugar al mostrarse.
    vendedores->setMinimumHeight(vendedores->sizeHint().height());
}

void PestaniaFacturas::llenarTabla() {
    int mes = selectorMes->currentData().toInt();
    QString vendedor = vendedores->currentIndex() >= 0
                               ? vendedores->tabData(vendedores->currentIndex()).toString()
                               : QString();
    const bool soloIgnorados = vendedor == SOLAPA_IGNORADOS;
    quint32 elegida = 0;
    if (const Factura* f = seleccionada()) {
        elegida = f->id;
    }

    tabla->setSortingEnabled(false);
    tabla->setRowCount(0);
    const Aplicaciones aplicaciones = calcularAplicaciones(facturas);
    int64_t total = 0, pagado = 0, impago = 0;
    int sinTotal = 0, sinMonto = 0, notasAplicadas = 0;
    int cantidad = 0;
    for (const Factura& f: facturas) {
        // Con una búsqueda escrita se busca en todos los meses.
        // Las que esperan vendedor no se muestran (se preguntan aparte).
        if ((filtro.isEmpty() ? mesDe(f) != mes : !coincide(f)) || !esDeEstaEmpresa(f) ||
            esperaVendedor(f)) {
            continue;
        }
        if (soloIgnorados ? !esIgnorado(f.vendedor)
                          : (esIgnorado(f.vendedor) ||
                             (!vendedor.isEmpty() && qs(f.vendedor) != vendedor))) {
            continue;
        }
        // Nota de crédito ya descontada de su factura: se ve, pero no suma (ya restó en la
        // factura). Factura con notas de crédito: se ve y suma con el descuento.
        auto aplicada = aplicaciones.notas.find(f.id);
        const Factura* facturaDeLaNota =
                aplicada != aplicaciones.notas.end() ? aplicada->second : nullptr;
        auto conDescuento = aplicaciones.facturas.find(f.id);
        const Descuento* descuento =
                conDescuento != aplicaciones.facturas.end() ? &conDescuento->second : nullptr;
        const int64_t netoEfectivo =
                descuento != nullptr ? std::max<int64_t>(f.netoConSigno() - descuento->neto, 0)
                                     : f.netoConSigno();
        const int64_t totalEfectivo =
                descuento != nullptr ? std::max<int64_t>(f.totalConSigno() - descuento->total, 0)
                                     : f.totalConSigno();
        const QString textoDescuento =
                descuento != nullptr ? "Con nota de crédito: " + descuento->notas.join(", ")
                                     : QString();
        const QString textoAplicada =
                facturaDeLaNota != nullptr
                        ? "Ya descontada de la factura " + qs(facturaDeLaNota->descripcion()) +
                                  " (" + qs(facturaDeLaNota->razonSocial) + "): no suma aparte"
                        : QString();

        int fila = tabla->rowCount();
        tabla->insertRow(fila);
        auto* celdaFecha = new Celda(qs(f.fecha), claveFecha(f.fecha) + qs(f.numero));
        celdaFecha->setData(ROL_ID, f.id);
        tabla->setItem(fila, ColFecha, celdaFecha);
        auto* celdaComprobante = new Celda(qs(f.descripcion()), qs(f.tipoYLetra() + f.numero));
        QString ayudaComprobante =
                qs(comprobante::nombre(f.tipo) + " " + f.numero) +
                (f.ordenCompra.empty() ? QString() : "\nOrden de compra " + qs(f.ordenCompra));
        if (f.tipo == TipoComprobante::NotaCredito && !f.aplicaA.empty()) {
            ayudaComprobante += "\nSe aplica a la factura " + qs(f.aplicaA) +
                                (facturaDeLaNota != nullptr ? QString()
                                                            : QString(" (no está cargada: resta "
                                                                      "aparte)"));
        }
        if (!textoDescuento.isEmpty()) {
            ayudaComprobante += "\n" + textoDescuento;
        }
        celdaComprobante->setToolTip(ayudaComprobante);
        if (f.tipo == TipoComprobante::Proforma) {
            QFont cursiva = celdaComprobante->font();
            cursiva.setItalic(true);
            celdaComprobante->setFont(cursiva);
        }
        tabla->setItem(fila, ColComprobante, celdaComprobante);
        tabla->setItem(fila, ColEmpresa,
                       new Celda(f.empresa.empty() ? QString("—") : qs(f.empresa), qs(f.empresa)));
        tabla->setItem(fila, ColRazonSocial, new Celda(qs(f.razonSocial), qs(f.razonSocial)));
        auto* celdaVendedor = new Celda(qs(f.vendedor), qs(f.vendedor));
        celdaVendedor->setToolTip(descripcionVendedor(f.vendedor));
        tabla->setItem(fila, ColVendedor, celdaVendedor);

        // Gris y tachado: el monto de una nota de crédito que ya restó en su factura.
        auto marcarAplicada = [&](QTableWidgetItem* celda) {
            celda->setForeground(QColor("#7b8794"));
            QFont fuente = celda->font();
            fuente.setStrikeOut(true);
            celda->setFont(fuente);
            celda->setToolTip(textoAplicada);
        };
        // En negrita: el monto de una factura con nota de crédito (ya descontada).
        auto marcarDescuento = [&](QTableWidgetItem* celda, int64_t original, int64_t resta) {
            QFont fuente = celda->font();
            fuente.setBold(true);
            celda->setFont(fuente);
            celda->setToolTip(QString("%1 − %2 (%3) = %4")
                                      .arg(qs(importes::formatear(original)),
                                           qs(importes::formatear(resta)),
                                           descuento->notas.join(", "),
                                           qs(importes::formatear(
                                                   std::max<int64_t>(original - resta, 0)))));
        };

        QString textoMonto = f.montoNeto < 0 ? QString("sin monto")
                                             : pesos(netoEfectivo);
        auto* celdaMonto = new Celda(textoMonto, claveImporte(facturaDeLaNota != nullptr
                                                                      ? 0
                                                                      : netoEfectivo));
        celdaMonto->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        if (facturaDeLaNota != nullptr && f.montoNeto >= 0) {
            marcarAplicada(celdaMonto);
        } else if (descuento != nullptr && f.montoNeto >= 0) {
            marcarDescuento(celdaMonto, f.montoNeto, descuento->neto);
        }
        tabla->setItem(fila, ColMonto, celdaMonto);
        auto* celdaTotal = new Celda(f.montoTotal < 0 ? QString("sin total")
                                                      : pesos(totalEfectivo),
                                     claveImporte(facturaDeLaNota != nullptr ? 0 : totalEfectivo));
        celdaTotal->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        if (f.montoTotal < 0) {
            celdaTotal->setForeground(QColor("#7b8794"));
            celdaTotal->setToolTip("No se sabe el total: editala para completarlo");
        } else if (facturaDeLaNota != nullptr) {
            marcarAplicada(celdaTotal);
        } else if (descuento != nullptr) {
            marcarDescuento(celdaTotal, f.montoTotal, descuento->total);
        }
        tabla->setItem(fila, ColTotal, celdaTotal);
        // Lo que falta cobrar (sobre el total con las notas de crédito descontadas): todo si
        // está impaga, nada si está pagada; con pago parcial, el total menos lo cobrado (si se
        // anotó).
        int64_t falta = facturaDeLaNota != nullptr ? -1 : aCobrar(f, totalEfectivo);
        QString textoFalta = falta < 0 ? (f.pago == EstadoPago::Parcial && f.montoTotal >= 0 &&
                                                          facturaDeLaNota == nullptr
                                                  ? QString("sin anotar")
                                                  : QString("—"))
                                       : qs(importes::formatear(falta));
        auto* celdaFalta = new Celda(textoFalta, claveImporte(std::max<int64_t>(falta, 0)));
        celdaFalta->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        if (facturaDeLaNota != nullptr) {
            celdaFalta->setToolTip(textoAplicada);
        } else if (f.pago == EstadoPago::Parcial) {
            QFont negrita = celdaFalta->font();
            negrita.setBold(true);
            celdaFalta->setFont(negrita);
            celdaFalta->setForeground(QColor("#b7791f"));
            celdaFalta->setToolTip(f.montoCobrado >= 0
                                           ? "Cobrado hasta ahora: " +
                                                     qs(importes::formatear(f.montoCobrado))
                                           : QString("Pago parcial: no se anotó cuánto se cobró "
                                                     "(clic derecho → Pago parcial…)"));
        } else if (descuento != nullptr) {
            celdaFalta->setToolTip(textoDescuento);
        }
        tabla->setItem(fila, ColACobrar, celdaFalta);

        const bool canceladaConNota =
                descuento != nullptr && f.montoTotal >= 0 && totalEfectivo == 0;
        QString textoPago = facturaDeLaNota != nullptr ? QString("APLICADA")
                            : canceladaConNota         ? QString("CANCELADA CON NC")
                                                       : qs(comprobante::pago(f.pago));
        auto* celdaPago = new Celda(textoPago,
                                    QString::number(facturaDeLaNota != nullptr       ? 3
                                                    : canceladaConNota               ? 2
                                                    : f.pago == EstadoPago::Impaga  ? 0
                                                    : f.pago == EstadoPago::Parcial ? 1
                                                                                    : 2));
        celdaPago->setData(
                ROL_TONO,
                static_cast<int>(facturaDeLaNota != nullptr                ? visual::Tono::Neutro
                                 : canceladaConNota || f.pago == EstadoPago::Pagada
                                         ? visual::Tono::Bien
                                 : f.pago == EstadoPago::Parcial ? visual::Tono::Parcial
                                                                 : visual::Tono::Pendiente));
        if (facturaDeLaNota != nullptr) {
            celdaPago->setToolTip(textoAplicada);
        } else if (canceladaConNota) {
            celdaPago->setToolTip("No queda nada por cobrar: " + textoDescuento);
        } else if (f.pago == EstadoPago::Parcial) {
            celdaPago->setToolTip(
                    f.montoCobrado >= 0
                            ? QString("Cobrado: %1 · Falta: %2")
                                      .arg(qs(importes::formatear(f.montoCobrado)),
                                           f.montoTotal >= 0
                                                   ? qs(importes::formatear(std::max<int64_t>(
                                                             totalEfectivo - f.montoCobrado, 0)))
                                                   : QString("?"))
                            : QString("Pago parcial (sin anotar cuánto se cobró)"));
        }
        tabla->setItem(fila, ColPago, celdaPago);
        if (pagadasResaltadas.count(f.id) > 0) {
            // Pagada que todavía no se había visto: en azul hasta que se cambie de pestaña.
            QColor azul("#2f80ed");
            azul.setAlpha(70);
            for (int columna = 0; columna < tabla->columnCount(); ++columna) {
                if (QTableWidgetItem* celda = tabla->item(fila, columna)) {
                    celda->setBackground(azul);
                    celda->setToolTip(celda->toolTip().isEmpty()
                                              ? QString("Pagada: nueva desde la última vez")
                                              : celda->toolTip() +
                                                        "\nPagada: nueva desde la última vez");
                }
            }
        }

        ++cantidad;
        if (facturaDeLaNota != nullptr) {
            ++notasAplicadas;
            continue;  // ya restó en su factura
        }
        if (f.montoNeto < 0) {
            ++sinMonto;
        }
        if (f.montoTotal < 0) {
            ++sinTotal;
            continue;
        }
        // Total = impago + pagado, sobre el total con IVA y las notas de crédito descontadas.
        // Con pago parcial, lo cobrado es pagado y el resto impago.
        total += totalEfectivo;
        if (f.pago == EstadoPago::Pagada) {
            pagado += totalEfectivo;
        } else if (f.pago == EstadoPago::Parcial) {
            int64_t cobrado = std::min(std::max<int64_t>(f.montoCobrado, 0),
                                       std::max<int64_t>(totalEfectivo, 0));
            pagado += cobrado;
            impago += totalEfectivo - cobrado;
        } else {
            impago += totalEfectivo;
        }
    }
    tabla->setSortingEnabled(true);
    tabla->sortByColumn(ColFecha, Qt::AscendingOrder);
    tabla->setColumnHidden(ColVendedor, !vendedor.isEmpty() && !soloIgnorados);
    for (int fila = 0; fila < tabla->rowCount(); ++fila) {
        if (tabla->item(fila, ColFecha)->data(ROL_ID).toUInt() == elegida) {
            tabla->selectRow(fila);
        }
    }

    if (cantidad == 0) {
        cajas->setVisible(false);
        resumen->setVisible(true);
        if (!filtro.isEmpty()) {
            resumen->setText(QString("Ningún comprobante coincide con \"%1\".")
                                     .arg(filtro.toHtmlEscaped()));
            return;
        }
        resumen->setText(QString("No hay comprobantes de %1%2.")
                                 .arg(nombreMes(mes),
                                      vendedor.isEmpty() ? QString()
                                      : soloIgnorados    ? QString(" ignorados")
                                                         : " de " + descripcionVendedor(
                                                                            vendedor.toStdString())));
        return;
    }
    // Abajo sólo van los tres montos; lo demás, al pasar el mouse por el total.
    resumen->setVisible(false);
    resumen->clear();
    cajas->setVisible(true);
    llenarCaja(cajaTotal, "TOTAL", total);
    llenarCaja(cajaImpago, "IMPAGO", impago);
    llenarCaja(cajaPagado, "PAGADO", pagado);
    QStringList ayuda;
    ayuda << QString("%1 comprobante%2%3")
                     .arg(cantidad)
                     .arg(cantidad == 1 ? "" : "s")
                     .arg(filtro.isEmpty() ? QString()
                                           : QString(" (búsqueda \"%1\", todos los meses)")
                                                     .arg(filtro));
    ayuda << "Con IVA y con las notas de crédito ya descontadas de su factura.";
    if (notasAplicadas > 0) {
        ayuda << QString("%1 nota%2 de crédito ya descontada%2 de su factura (no suman aparte).")
                         .arg(notasAplicadas)
                         .arg(notasAplicadas == 1 ? "" : "s");
    }
    if (sinTotal > 0) {
        ayuda << QString("%1 sin total: no suman (editalas para completarlo).").arg(sinTotal);
    }
    if (sinMonto > 0) {
        ayuda << QString("%1 sin monto neto.").arg(sinMonto);
    }
    cajaTotal->setToolTip(ayuda.join("\n"));
    cajaImpago->setToolTip("Lo que falta cobrar (con pago parcial, lo que queda).");
    cajaPagado->setToolTip("Lo cobrado (con pago parcial, lo que ya se cobró).");
}

// ---------------------------------------------------------------- acciones

const Factura* PestaniaFacturas::seleccionada() const {
    QList<QTableWidgetItem*> seleccion = tabla->selectedItems();
    if (seleccion.isEmpty()) {
        return nullptr;
    }
    QTableWidgetItem* celda = tabla->item(seleccion.first()->row(), ColFecha);
    if (celda == nullptr) {
        return nullptr;
    }
    quint32 id = celda->data(ROL_ID).toUInt();
    for (const Factura& f: facturas) {
        if (f.id == id) {
            return &f;
        }
    }
    return nullptr;
}

void PestaniaFacturas::menuContextual(const QPoint& posicion) {
    QTableWidgetItem* celda = tabla->itemAt(posicion);
    if (celda == nullptr) {
        return;
    }
    tabla->selectRow(celda->row());
    const Factura* elegida = seleccionada();
    if (elegida == nullptr) {
        return;
    }
    Factura f = *elegida;
    QMenu menu(this);
    menu.addSection(qs(f.descripcion() + " · " + f.razonSocial));
    QAction* impaga = menu.addAction("Impaga");
    impaga->setCheckable(true);
    impaga->setChecked(f.pago == EstadoPago::Impaga);
    QAction* parcialAccion = menu.addAction("Pago parcial…");
    parcialAccion->setCheckable(true);
    parcialAccion->setChecked(f.pago == EstadoPago::Parcial);
    QAction* pagada = menu.addAction("Pagada");
    pagada->setCheckable(true);
    pagada->setChecked(f.pago == EstadoPago::Pagada);
    menu.addSeparator();
    QAction* ver = menu.addAction("Ver PDF");
    ver->setEnabled(f.tienePdf);
    QAction* editarAccion = menu.addAction("Editar (vendedor, monto…)");
    menu.addSeparator();
    QAction* eliminarAccion = menu.addAction("Eliminar");
    QAction* elegida2 = menu.exec(tabla->viewport()->mapToGlobal(posicion));
    if (elegida2 == pagada) {
        cambiarPago(f, EstadoPago::Pagada);
    } else if (elegida2 == impaga) {
        cambiarPago(f, EstadoPago::Impaga);
    } else if (elegida2 == parcialAccion) {
        marcarParcial(f);
    } else if (elegida2 == ver) {
        verPdf(f.id);
    } else if (elegida2 == editarAccion) {
        editar(f);
    } else if (elegida2 == eliminarAccion) {
        eliminar(f);
    }
}

void PestaniaFacturas::cambiarPago(const Factura& factura, EstadoPago pago, int64_t cobrado) {
    if (factura.pago == pago && factura.montoCobrado == cobrado) {
        return;
    }
    Factura cambiada = factura;
    cambiada.pago = pago;
    cambiada.montoCobrado = pago == EstadoPago::Parcial ? cobrado : -1;
    solicitudes[cliente.enviarFactura(Operacion::ActualizarFactura, cambiada)] = {
            Solicitud::Comun, 0};
}

void PestaniaFacturas::marcarParcial(const Factura& factura) {
    // Cuánto se cobró (opcional): sirve para ver lo que falta.
    QString actual = factura.montoCobrado >= 0 ? qs(importes::formatear(factura.montoCobrado))
                                               : QString();
    QString texto = QString("Pago parcial de %1 (%2).\n\n¿Cuánto se cobró hasta ahora? "
                            "(se puede dejar vacío)")
                            .arg(qs(factura.descripcion()),
                                 factura.montoTotal >= 0
                                         ? "total " + qs(importes::formatear(factura.montoTotal))
                                         : QString("sin total"));
    while (true) {
        QInputDialog pregunta(this);
        pregunta.setWindowTitle("Pago parcial");
        pregunta.setLabelText(texto);
        pregunta.setTextValue(actual);
        pregunta.setOkButtonText("Aceptar");
        pregunta.setCancelButtonText("Cancelar");
        if (pregunta.exec() != QDialog::Accepted) {
            return;
        }
        QString escrito = pregunta.textValue().trimmed();
        if (escrito.isEmpty()) {
            cambiarPago(factura, EstadoPago::Parcial, -1);
            return;
        }
        auto valor = importes::parsear(escrito.toStdString());
        if (valor && *valor >= 0) {
            cambiarPago(factura, EstadoPago::Parcial, *valor);
            return;
        }
        QMessageBox::warning(this, "Pago parcial", "No se entiende el monto (ej: 20.000,00).");
        actual = escrito;
    }
}

void PestaniaFacturas::agregarAMano() {
    DialogoFactura dialogo(empresa, this);
    if (dialogo.exec() != QDialog::Accepted) {
        return;
    }
    Factura factura = dialogo.resultado();
    QString pdf = dialogo.pdfElegido();
    // Si el PDF está en la carpeta que mira el observador de esta PC, se anota como ese archivo
    // (así no se vuelve a levantar); si no, queda sin archivo.
    factura.archivo.clear();
    QString carpeta = carpetaLocal();
    if (!pdf.isEmpty() && !carpeta.isEmpty()) {
        QString relativa = QDir(carpeta).relativeFilePath(pdf);
        if (!relativa.startsWith("..") && QFileInfo(relativa).isRelative()) {
            factura.archivo = relativa.toStdString();
        }
    }
    quint64 id = cliente.enviarFactura(Operacion::CrearFactura, factura);
    solicitudes[id] = {Solicitud::AltaAMano, 0};
    if (!pdf.isEmpty()) {
        pdfsAMano[id] = pdf;  // se sube al confirmarse el alta
    }
    // Que se vea: ir al mes de la factura.
    QDate dia = QDate::fromString(qs(factura.fecha), "dd/MM/yyyy");
    mesPedido = dia.isValid() ? dia.year() * 100 + dia.month() : 0;
}

void PestaniaFacturas::editar(const Factura& factura) {
    quint32 id = factura.id;
    DialogoFactura dialogo(factura,
                           factura.tienePdf ? std::function<void()>([this, id] { verPdf(id); })
                                            : std::function<void()>(),
                           this);
    if (dialogo.exec() != QDialog::Accepted) {
        return;
    }
    solicitudes[cliente.enviarFactura(Operacion::ActualizarFactura, dialogo.resultado())] = {
            Solicitud::Comun, 0};
}

void PestaniaFacturas::eliminar(const Factura& factura) {
    if (QMessageBox::question(this, "Eliminar factura",
                              QString("¿Eliminar %1 de %2?\n\nNo se vuelve a levantar de la "
                                      "carpeta.")
                                      .arg(qs(factura.descripcion()), qs(factura.razonSocial))) !=
        QMessageBox::Yes) {
        return;
    }
    solicitudes[cliente.enviarFactura(Operacion::EliminarFactura, factura)] = {Solicitud::Comun,
                                                                               0};
}

void PestaniaFacturas::verPdf(quint32 idFactura) {
    const Factura* factura = porId(idFactura);
    if (factura == nullptr || !factura->tienePdf) {
        QMessageBox::warning(this, "Facturas",
                             "El PDF de esta factura no está guardado en la PC principal.");
        return;
    }
    pdfsPedidos[cliente.pedirPdfFactura(idFactura)] = idFactura;
}

void PestaniaFacturas::alRecibirPdf(quint64 idSolicitud, bool exito, const QString& mensaje,
                                    const QByteArray& datos) {
    auto it = pdfsPedidos.find(idSolicitud);
    if (it == pdfsPedidos.end()) {
        return;
    }
    quint32 id = it->second;
    pdfsPedidos.erase(it);
    if (!exito) {
        QMessageBox::warning(this, "Facturas", mensaje);
        return;
    }
    QDir carpeta(QStandardPaths::writableLocation(QStandardPaths::TempLocation));
    QString ruta = carpeta.filePath(QString("factura-%1.pdf").arg(id));
    QFile archivo(ruta);
    if (!archivo.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
        archivo.write(datos) != datos.size()) {
        QMessageBox::warning(this, "Facturas", "No se pudo guardar el PDF en " +
                                                       QDir::toNativeSeparators(ruta));
        return;
    }
    archivo.close();
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(ruta))) {
        QMessageBox::warning(this, "Facturas",
                             "No se pudo abrir el PDF. Está en: " + QDir::toNativeSeparators(ruta));
    }
}

void PestaniaFacturas::subirPdfDesde(quint32 idFactura, const QString& ruta) {
    QFile pdf(ruta);
    if (ruta.isEmpty() || pdf.size() > TAMANIO_MAXIMO_PDF || !pdf.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, "Facturas", "No se pudo leer el PDF " +
                                                       QDir::toNativeSeparators(ruta) + ".");
        return;
    }
    solicitudes[cliente.subirPdfFactura(idFactura, pdf.readAll())] = {Solicitud::PdfSubido, 0};
}
