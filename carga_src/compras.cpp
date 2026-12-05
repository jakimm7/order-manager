#include "compras.h"

#include <algorithm>
#include <set>

#include <QComboBox>
#include <QCompleter>
#include <QDate>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>

#include "../app_src/conexion.h"
#include "../common_src/fecha.h"

namespace {

enum Columna { ColFecha, ColOC, ColProveedor, ColCargada, ColArchivo, Columnas };

constexpr int ROL_ID = Qt::UserRole;
constexpr int ROL_ORDEN = Qt::UserRole + 1;
constexpr qint64 TAMANIO_MAXIMO_PDF = 25 * 1024 * 1024;

QString qs(const std::string& s) { return QString::fromStdString(s); }

const char* const NOMBRES_MES[] = {"Enero", "Febrero", "Marzo", "Abril", "Mayo", "Junio",
                                   "Julio", "Agosto", "Septiembre", "Octubre", "Noviembre",
                                   "Diciembre"};

// aaaamm de una fecha dd/mm/aaaa (0 si no es válida).
int mesDe(const std::string& dia) {
    QDate d = QDate::fromString(qs(dia), "dd/MM/yyyy");
    return d.isValid() ? d.year() * 100 + d.month() : 0;
}

// Celda que ordena por `orden` (fechas y números) en vez de por el texto.
class Celda: public QTableWidgetItem {
public:
    explicit Celda(const QString& texto): QTableWidgetItem(texto) {}
    bool operator<(const QTableWidgetItem& otra) const override {
        QVariant a = data(ROL_ORDEN), b = otra.data(ROL_ORDEN);
        if (a.isValid() && b.isValid()) {
            return a.toLongLong() < b.toLongLong();
        }
        return text().compare(otra.text(), Qt::CaseInsensitive) < 0;
    }
};

qlonglong numeroDe(const std::string& oc) {
    bool ok = false;
    qlonglong n = qs(oc).toLongLong(&ok);
    return ok ? n : 0;
}

}  // namespace

// ================================================================ DialogoCompra

DialogoCompra::DialogoCompra(const LecturaOrdenCompra& lectura, const QString& rutaPdf,
                             int posicion, int total, const QStringList& proveedores,
                             QWidget* parent):
        QDialog(parent), original(lectura.compra) {
    QString explicacion = QString("<b>%1</b>").arg(QFileInfo(rutaPdf).fileName().toHtmlEscaped());
    if (!lectura.faltantes.empty()) {
        QStringList faltan;
        for (const std::string& f: lectura.faltantes) {
            faltan << qs(f);
        }
        explicacion += "<br><span style='color:#b7791f'>No se pudo leer: " +
                       faltan.join(", ") + ". Completalo a mano.</span>";
    } else {
        explicacion += "<br><span style='color:gray'>Revisá que lo leído esté bien.</span>";
    }
    construir(total > 1 ? QString("Orden de compra %1 de %2").arg(posicion).arg(total)
                        : QString("Orden de compra"),
              explicacion, proveedores);

    auto* botones = new QDialogButtonBox();
    botonAceptar = botones->addButton("Cargar", QDialogButtonBox::AcceptRole);
    auto* saltear = botones->addButton(total > 1 ? "Saltear ésta" : "Cancelar",
                                       QDialogButtonBox::RejectRole);
    QPushButton* cancelarTodo = total > 1 ? botones->addButton("Cancelar todo",
                                                               QDialogButtonBox::DestructiveRole)
                                          : nullptr;
    auto* ver = botones->addButton("Ver PDF", QDialogButtonBox::HelpRole);
    connect(botonAceptar, &QPushButton::clicked, this, [this] {
        eleccion = Decision::Cargar;
        accept();
    });
    connect(saltear, &QPushButton::clicked, this, [this, total] {
        eleccion = total > 1 ? Decision::Saltear : Decision::Cancelar;
        reject();
    });
    if (cancelarTodo != nullptr) {
        connect(cancelarTodo, &QPushButton::clicked, this, [this] {
            eleccion = Decision::Cancelar;
            reject();
        });
    }
    connect(ver, &QPushButton::clicked, this,
            [rutaPdf] { QDesktopServices::openUrl(QUrl::fromLocalFile(rutaPdf)); });
    layout()->addWidget(botones);
    validar();
}

DialogoCompra::DialogoCompra(const Compra& compra, const QStringList& proveedores,
                             QWidget* parent):
        QDialog(parent), original(compra) {
    construir("Editar orden de compra",
              QString("Cargada por %1 el %2.")
                      .arg(qs(compra.cargadaPor).toHtmlEscaped(), qs(compra.fechaCarga)),
              proveedores);
    auto* botones = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    botones->button(QDialogButtonBox::Save)->setText("Guardar");
    botones->button(QDialogButtonBox::Cancel)->setText("Cancelar");
    botonAceptar = botones->button(QDialogButtonBox::Save);
    connect(botones, &QDialogButtonBox::accepted, this, [this] {
        eleccion = Decision::Cargar;
        accept();
    });
    connect(botones, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout()->addWidget(botones);
    validar();
}

void DialogoCompra::construir(const QString& titulo, const QString& explicacion,
                              const QStringList& proveedores) {
    setWindowTitle(titulo);
    setMinimumWidth(460);
    auto* layout = new QVBoxLayout(this);
    auto* etiqueta = new QLabel(explicacion);
    etiqueta->setWordWrap(true);
    layout->addWidget(etiqueta);
    auto* formulario = new QFormLayout();
    fecha = new QLineEdit(qs(original.fecha));
    fecha->setPlaceholderText("dd/mm/aaaa");
    proveedor = new QLineEdit(qs(original.proveedor));
    auto* completer = new QCompleter(proveedores, this);
    completer->setCaseSensitivity(Qt::CaseInsensitive);
    completer->setFilterMode(Qt::MatchContains);
    proveedor->setCompleter(completer);
    numeroOC = new QLineEdit(qs(original.numeroOC));
    formulario->addRow("Fecha", fecha);
    formulario->addRow("Proveedor (razón social)", proveedor);
    formulario->addRow("Número de OC", numeroOC);
    layout->addLayout(formulario);
    error = new QLabel();
    error->setStyleSheet("color: #d7443e;");
    error->setWordWrap(true);
    layout->addWidget(error);
    for (QLineEdit* campo: {fecha, proveedor, numeroOC}) {
        connect(campo, &QLineEdit::textChanged, this, &DialogoCompra::validar);
    }
}

void DialogoCompra::validar() {
    QString problema;
    if (!fecha::normalizar(fecha->text().trimmed().toStdString())) {
        problema = "La fecha tiene que ser dd/mm/aaaa.";
    } else if (proveedor->text().trimmed().isEmpty()) {
        problema = "Falta el proveedor.";
    } else if (numeroOC->text().trimmed().isEmpty()) {
        problema = "Falta el número de OC.";
    }
    error->setText(problema);
    if (botonAceptar != nullptr) {
        botonAceptar->setEnabled(problema.isEmpty());
    }
}

Compra DialogoCompra::resultado() const {
    Compra c = original;
    std::optional<std::string> dia = fecha::normalizar(fecha->text().trimmed().toStdString());
    c.fecha = dia ? *dia : fecha->text().trimmed().toStdString();
    c.proveedor = proveedor->text().simplified().toStdString();
    c.numeroOC = numeroOC->text().trimmed().toStdString();
    return c;
}

// ================================================================ PestaniaCompras

PestaniaCompras::PestaniaCompras(ClienteServidor& cliente, QWidget* parent):
        QWidget(parent), cliente(cliente) {
    construir();
    setAcceptDrops(true);
    connect(&cliente, &ClienteServidor::comprasRecibidas, this,
            &PestaniaCompras::alRecibirCompras);
    connect(&cliente, &ClienteServidor::respuestaRecibida, this,
            [this](quint64 id, bool exito, const QString& mensaje, quint32) {
                alRecibirRespuesta(id, exito, mensaje);
            });
    connect(&cliente, &ClienteServidor::notaRecibida, this, &PestaniaCompras::alRecibirPdf);
    cliente.activarCompras();
}

void PestaniaCompras::construir() {
    auto* layout = new QVBoxLayout(this);
    auto* fila = new QHBoxLayout();
    auto* botonAdjuntar = new QPushButton("Adjuntar órdenes de compra (PDF)…");
    botonAdjuntar->setToolTip("También se pueden arrastrar los PDF a esta pestaña.");
    connect(botonAdjuntar, &QPushButton::clicked, this, &PestaniaCompras::elegirArchivos);
    selectorMes = new QComboBox();
    selectorMes->setMinimumWidth(170);
    connect(selectorMes, &QComboBox::currentIndexChanged, this, [this] { llenarTabla(); });
    fila->addWidget(botonAdjuntar);
    fila->addSpacing(16);
    fila->addWidget(new QLabel("Mes:"));
    fila->addWidget(selectorMes);
    fila->addStretch(1);
    layout->addLayout(fila);

    tabla = new QTableWidget(0, Columnas);
    tabla->setHorizontalHeaderLabels({"Fecha", "OC", "Proveedor", "Cargada por", "Archivo"});
    tabla->setSelectionBehavior(QAbstractItemView::SelectRows);
    tabla->setSelectionMode(QAbstractItemView::SingleSelection);
    tabla->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tabla->verticalHeader()->setVisible(false);
    tabla->setAlternatingRowColors(true);
    tabla->setSortingEnabled(true);
    tabla->horizontalHeader()->setSortIndicator(ColFecha, Qt::DescendingOrder);  // más nuevas arriba
    tabla->setContextMenuPolicy(Qt::CustomContextMenu);
    QHeaderView* encabezado = tabla->horizontalHeader();
    encabezado->setSectionResizeMode(QHeaderView::ResizeToContents);
    encabezado->setSectionResizeMode(ColProveedor, QHeaderView::Stretch);
    connect(tabla, &QTableWidget::customContextMenuRequested, this,
            &PestaniaCompras::menuContextual);
    connect(tabla, &QTableWidget::cellDoubleClicked, this, [this](int fila, int) {
        verPdf(tabla->item(fila, ColFecha)->data(ROL_ID).toUInt());
    });
    layout->addWidget(tabla, 1);

    resumen = new QLabel();
    layout->addWidget(resumen);
    llenarMeses();
}

QStringList PestaniaCompras::proveedores() const {
    QStringList lista;
    for (const Compra& c: compras) {
        lista << qs(c.proveedor);
    }
    lista.removeDuplicates();
    lista.sort(Qt::CaseInsensitive);
    return lista;
}

void PestaniaCompras::elegirArchivos() {
    QSettings ajustes;
    QStringList rutas = QFileDialog::getOpenFileNames(
            this, "Órdenes de compra (PDF)", ajustes.value("compras/carpeta").toString(),
            "PDF (*.pdf *.PDF)");
    if (rutas.isEmpty()) {
        return;
    }
    ajustes.setValue("compras/carpeta", QFileInfo(rutas.first()).absolutePath());
    adjuntar(rutas);
}

void PestaniaCompras::dragEnterEvent(QDragEnterEvent* evento) {
    for (const QUrl& url: evento->mimeData()->urls()) {
        if (url.isLocalFile() && url.toLocalFile().endsWith(".pdf", Qt::CaseInsensitive)) {
            evento->acceptProposedAction();
            return;
        }
    }
}

void PestaniaCompras::dropEvent(QDropEvent* evento) {
    QStringList rutas;
    for (const QUrl& url: evento->mimeData()->urls()) {
        if (url.isLocalFile() && url.toLocalFile().endsWith(".pdf", Qt::CaseInsensitive)) {
            rutas << url.toLocalFile();
        }
    }
    evento->acceptProposedAction();
    adjuntar(rutas);
}

void PestaniaCompras::adjuntar(const QStringList& rutas) {
    const int total = static_cast<int>(rutas.size());
    for (int i = 0; i < total; ++i) {
        const QString& ruta = rutas[i];
        QFile archivo(ruta);
        if (archivo.size() > TAMANIO_MAXIMO_PDF || !archivo.open(QIODevice::ReadOnly)) {
            QMessageBox::warning(this, "Compras",
                                 "No se pudo leer " + QDir::toNativeSeparators(ruta) +
                                         " (¿pesa más de 25 MB?).");
            continue;
        }
        QByteArray datos = archivo.readAll();
        LecturaOrdenCompra lectura = leerOrdenCompraPdf(ruta.toStdString());
        lectura.compra.archivo = QFileInfo(ruta).fileName().toStdString();
        DialogoCompra dialogo(lectura, ruta, i + 1, total, proveedores(), this);
        dialogo.exec();
        if (dialogo.decision() == DialogoCompra::Decision::Cancelar) {
            break;
        }
        if (dialogo.decision() == DialogoCompra::Decision::Saltear) {
            continue;
        }
        Compra compra = dialogo.resultado();
        solicitudes[cliente.enviarCompra(Operacion::CrearCompra, compra, datos)] =
                qs(compra.descripcion());
    }
}

void PestaniaCompras::filtrar(const QString& texto) {
    if (texto.trimmed() == filtro) {
        return;
    }
    filtro = texto.trimmed();
    llenarTabla();
}

bool PestaniaCompras::coincide(const Compra& c) const {
    if (filtro.isEmpty()) {
        return true;
    }
    for (const std::string& campo: {c.fecha, c.proveedor, c.numeroOC, c.cargadaPor, c.archivo}) {
        if (qs(campo).contains(filtro, Qt::CaseInsensitive)) {
            return true;
        }
    }
    return false;
}

void PestaniaCompras::llenarMeses() {
    int elegido = selectorMes->currentData().toInt();
    std::set<int> meses;
    for (const Compra& c: compras) {
        if (int m = mesDe(c.fecha)) {
            meses.insert(m);
        }
    }
    QSignalBlocker bloqueo(selectorMes);
    selectorMes->clear();
    selectorMes->addItem("Todos los meses", 0);
    for (auto it = meses.rbegin(); it != meses.rend(); ++it) {
        selectorMes->addItem(QString("%1 %2").arg(NOMBRES_MES[*it % 100 - 1]).arg(*it / 100), *it);
    }
    int indice = selectorMes->findData(elegido);
    selectorMes->setCurrentIndex(indice >= 0 ? indice : 0);
}

void PestaniaCompras::llenarTabla() {
    quint32 idElegido = 0;
    if (const Compra* c = seleccionada()) {
        idElegido = c->id;
    }
    int mes = selectorMes->currentData().toInt();
    tabla->setSortingEnabled(false);
    tabla->clearContents();
    std::vector<const Compra*> visibles;
    for (const Compra& c: compras) {
        // Con una búsqueda escrita, en todos los meses.
        if (coincide(c) && (!filtro.isEmpty() || mes == 0 || mesDe(c.fecha) == mes)) {
            visibles.push_back(&c);
        }
    }
    tabla->setRowCount(static_cast<int>(visibles.size()));
    for (int fila = 0; fila < static_cast<int>(visibles.size()); ++fila) {
        const Compra& c = *visibles[fila];
        auto* fecha = new Celda(qs(c.fecha));
        QDate dia = QDate::fromString(qs(c.fecha), "dd/MM/yyyy");
        fecha->setData(ROL_ORDEN, dia.isValid() ? dia.toJulianDay() : 0);
        fecha->setData(ROL_ID, c.id);
        auto* oc = new Celda(qs(c.numeroOC));
        oc->setData(ROL_ORDEN, numeroDe(c.numeroOC));
        oc->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        auto* archivo = new Celda(c.tienePdf ? qs(c.archivo) : QString("(sin PDF)"));
        archivo->setToolTip("Doble clic para ver el PDF");
        tabla->setItem(fila, ColFecha, fecha);
        tabla->setItem(fila, ColOC, oc);
        tabla->setItem(fila, ColProveedor, new Celda(qs(c.proveedor)));
        tabla->setItem(fila, ColCargada,
                       new Celda(qs(c.cargadaPor) +
                                 (c.fechaCarga.empty() ? QString() : " (" + qs(c.fechaCarga) + ")")));
        tabla->setItem(fila, ColArchivo, archivo);
    }
    tabla->setSortingEnabled(true);
    for (int r = 0; r < tabla->rowCount(); ++r) {
        if (tabla->item(r, ColFecha)->data(ROL_ID).toUInt() == idElegido) {
            tabla->selectRow(r);
            break;
        }
    }
    QString texto = visibles.size() == 1 ? QString("1 orden de compra")
                                         : QString("%1 órdenes de compra").arg(visibles.size());
    if (visibles.size() != compras.size()) {
        texto += QString(" (de %1)").arg(compras.size());
    }
    resumen->setText(texto + ". Doble clic para ver el PDF; clic derecho para editar o eliminar.");
}

const Compra* PestaniaCompras::seleccionada() const {
    QList<QTableWidgetItem*> elegidas = tabla->selectedItems();
    if (elegidas.isEmpty()) {
        return nullptr;
    }
    quint32 id = tabla->item(elegidas.first()->row(), ColFecha)->data(ROL_ID).toUInt();
    for (const Compra& c: compras) {
        if (c.id == id) {
            return &c;
        }
    }
    return nullptr;
}

void PestaniaCompras::menuContextual(const QPoint& posicion) {
    QTableWidgetItem* item = tabla->itemAt(posicion);
    if (item == nullptr) {
        return;
    }
    tabla->selectRow(item->row());
    const Compra* c = seleccionada();
    if (c == nullptr) {
        return;
    }
    Compra compra = *c;
    QMenu menu(this);
    QAction* ver = menu.addAction("Ver PDF");
    ver->setEnabled(compra.tienePdf);
    connect(ver, &QAction::triggered, this, [this, compra] { verPdf(compra.id); });
    connect(menu.addAction("Editar…"), &QAction::triggered, this,
            [this, compra] { editar(compra); });
    menu.addSeparator();
    connect(menu.addAction("Eliminar…"), &QAction::triggered, this,
            [this, compra] { eliminar(compra); });
    menu.exec(tabla->viewport()->mapToGlobal(posicion));
}

void PestaniaCompras::editar(const Compra& compra) {
    DialogoCompra dialogo(compra, proveedores(), this);
    if (dialogo.exec() != QDialog::Accepted) {
        return;
    }
    Compra cambiada = dialogo.resultado();
    solicitudes[cliente.enviarCompra(Operacion::ActualizarCompra, cambiada)] =
            qs(cambiada.descripcion());
}

void PestaniaCompras::eliminar(const Compra& compra) {
    if (QMessageBox::question(this, "Eliminar orden de compra",
                              QString("¿Eliminar la %1 (%2) y su PDF?")
                                      .arg(qs(compra.descripcion()), qs(compra.fecha))) !=
        QMessageBox::Yes) {
        return;
    }
    solicitudes[cliente.enviarCompra(Operacion::EliminarCompra, compra)] =
            qs(compra.descripcion());
}

void PestaniaCompras::verPdf(quint32 id) {
    for (const Compra& c: compras) {
        if (c.id == id && !c.tienePdf) {
            QMessageBox::information(this, "Compras", "Esta orden de compra no tiene PDF.");
            return;
        }
    }
    pdfsPedidos[cliente.pedirPdfCompra(id)] = id;
}

void PestaniaCompras::alRecibirCompras(const std::vector<Compra>& recibidas) {
    compras = recibidas;
    llenarMeses();
    llenarTabla();
    emit cantidadCambiada(static_cast<int>(compras.size()));
}

void PestaniaCompras::alRecibirRespuesta(quint64 idSolicitud, bool exito,
                                         const QString& mensaje) {
    auto it = solicitudes.find(idSolicitud);
    if (it == solicitudes.end()) {
        return;
    }
    solicitudes.erase(it);
    if (!exito) {
        QMessageBox::warning(this, "Compras", mensaje);
    }
}

void PestaniaCompras::alRecibirPdf(quint64 idSolicitud, bool exito, const QString& mensaje,
                                   const QByteArray& datos) {
    auto it = pdfsPedidos.find(idSolicitud);
    if (it == pdfsPedidos.end()) {
        return;
    }
    quint32 id = it->second;
    pdfsPedidos.erase(it);
    if (!exito) {
        QMessageBox::warning(this, "Compras", mensaje);
        return;
    }
    QDir carpeta(QStandardPaths::writableLocation(QStandardPaths::TempLocation));
    QString ruta = carpeta.filePath(QString("orden-de-compra-%1.pdf").arg(id));
    QFile archivo(ruta);
    if (!archivo.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
        archivo.write(datos) != datos.size()) {
        QMessageBox::warning(this, "Compras",
                             "No se pudo guardar el PDF en " + QDir::toNativeSeparators(ruta));
        return;
    }
    archivo.close();
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(ruta))) {
        QMessageBox::warning(this, "Compras",
                             "No se pudo abrir el PDF. Está en: " + QDir::toNativeSeparators(ruta));
    }
}
