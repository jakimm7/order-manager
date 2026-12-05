#include "reporte_pedidos.h"

#include <algorithm>

#include <QCoreApplication>
#include <QDate>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPageLayout>
#include <QPageSize>
#include <QPdfWriter>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QShortcut>
#include <QSplitter>
#include <QStandardPaths>
#include <QTextDocument>
#include <QUrl>
#include <QVBoxLayout>

#include "../app_src/conexion.h"
#include "../app_src/visual.h"
#include "../common_src/mensajes.h"
#include "../common_src/texto.h"

using visual::qs;

namespace {

// Resolución con que se convierten las hojas (puntos por pulgada): nítido al ancho de la
// ventana sin pesar demasiado.
constexpr int RESOLUCION = 130;
constexpr double ZOOM_MINIMO = 0.5;
constexpr double ZOOM_MAXIMO = 3.0;
constexpr double PASO_ZOOM = 1.25;

QString rutaPdftoppm() {
#ifdef Q_OS_WIN
    QString junto = QDir(QCoreApplication::applicationDirPath()).filePath("pdftoppm.exe");
#else
    QString junto = QDir(QCoreApplication::applicationDirPath()).filePath("pdftoppm");
#endif
    return QFileInfo::exists(junto) ? junto : QString("pdftoppm");
}

QString html(const std::string& texto) {
    return qs(texto).toHtmlEscaped().replace("\n", "<br>");
}

}  // namespace

// ================================================================ VisorPdf

VisorPdf::VisorPdf(QWidget* parent): QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    auto* barra = new QHBoxLayout();
    auto* menos = new QPushButton("−");
    auto* mas = new QPushButton("+");
    auto* ajustar = new QPushButton("Al ancho");
    for (QPushButton* b: {menos, mas}) {
        b->setFixedWidth(36);
    }
    for (QPushButton* b: {menos, mas, ajustar}) {
        b->setAutoDefault(false);  // que Enter en el formulario no cambie el zoom
        b->setFocusPolicy(Qt::NoFocus);
    }
    menos->setToolTip("Achicar (Ctrl + rueda del mouse también)");
    mas->setToolTip("Agrandar");
    etiquetaZoom = new QLabel();
    barra->addWidget(new QLabel("<b>Nota de pedido</b>"));
    barra->addStretch(1);
    barra->addWidget(menos);
    barra->addWidget(etiquetaZoom);
    barra->addWidget(mas);
    barra->addWidget(ajustar);
    layout->addLayout(barra);

    desplazamiento = new QScrollArea();
    desplazamiento->setWidgetResizable(true);
    desplazamiento->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    contenido = new QWidget();
    columna = new QVBoxLayout(contenido);
    columna->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    columna->setSpacing(10);
    mensaje = new QLabel();
    mensaje->setAlignment(Qt::AlignCenter);
    mensaje->setWordWrap(true);
    mensaje->setStyleSheet("color: #7b8794; font-size: 15px; padding: 40px;");
    columna->addWidget(mensaje);
    desplazamiento->setWidget(contenido);
    layout->addWidget(desplazamiento, 1);

    connect(menos, &QPushButton::clicked, this, [this] {
        zoom = std::max(ZOOM_MINIMO, zoom / PASO_ZOOM);
        dibujar();
    });
    connect(mas, &QPushButton::clicked, this, [this] {
        zoom = std::min(ZOOM_MAXIMO, zoom * PASO_ZOOM);
        dibujar();
    });
    connect(ajustar, &QPushButton::clicked, this, [this] {
        zoom = 1.0;
        dibujar();
    });
    mostrarMensaje("Elegí un pedido.");
}

VisorPdf::~VisorPdf() = default;

void VisorPdf::mostrarMensaje(const QString& texto) {
    hayActual = false;
    actual = 0;  // (los ids empiezan en 1) que no aparezca uno que termina de convertirse
    mensaje->setText(texto);
    dibujar();
}

bool VisorPdf::tiene(quint32 clave) const { return hojas.count(clave) > 0; }

bool VisorPdf::mostrarGuardado(quint32 clave) {
    actual = clave;
    hayActual = tiene(clave);
    if (hayActual) {
        desplazamiento->verticalScrollBar()->setValue(0);
        dibujar();
    }
    return hayActual;
}

void VisorPdf::mostrarPdf(quint32 clave, const QByteArray& datos) {
    actual = clave;
    if (mostrarGuardado(clave)) {
        return;
    }
    hayActual = false;
    mensaje->setText("Abriendo la nota de pedido…");
    dibujar();
    convertir(clave, datos);
}

void VisorPdf::preparar(quint32 clave, const QByteArray& datos) {
    if (!tiene(clave)) {
        convertir(clave, datos);
    }
}

void VisorPdf::convertir(quint32 clave, const QByteArray& datos) {
    if (convirtiendo.count(clave) > 0 || !carpeta.isValid()) {
        if (!carpeta.isValid() && clave == actual) {
            mensaje->setText("No se pudo crear una carpeta temporal para mostrar el PDF.");
        }
        return;
    }
    QString base = carpeta.filePath(QString("nota%1").arg(clave));
    QFile archivo(base + ".pdf");
    if (!archivo.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
        archivo.write(datos) != datos.size()) {
        if (clave == actual) {
            mensaje->setText("No se pudo guardar el PDF en la carpeta temporal.");
        }
        return;
    }
    archivo.close();
    convirtiendo.insert(clave);

    auto* proceso = new QProcess(this);
#ifdef Q_OS_WIN
    // Sin ventana negra de consola.
    proceso->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* argumentos) {
        argumentos->flags |= 0x08000000;  // CREATE_NO_WINDOW
    });
#endif
    connect(proceso, &QProcess::finished, this,
            [this, proceso, clave, base](int codigo, QProcess::ExitStatus salida) {
                proceso->deleteLater();
                convirtiendo.erase(clave);
                std::vector<QImage> paginas;
                if (salida == QProcess::NormalExit && codigo == 0) {
                    // "nota12-1.png", "nota12-01.png"... (pdftoppm rellena con ceros).
                    QDir dir(carpeta.path());
                    QString prefijo = QFileInfo(base).fileName() + "-";
                    QStringList nombres = dir.entryList({prefijo + "*.png"}, QDir::Files);
                    std::sort(nombres.begin(), nombres.end(), [&prefijo](const QString& a,
                                                                         const QString& b) {
                        return a.mid(prefijo.size()).section('.', 0, 0).toInt() <
                               b.mid(prefijo.size()).section('.', 0, 0).toInt();
                    });
                    for (const QString& nombre: nombres) {
                        QImage imagen(dir.filePath(nombre));
                        if (!imagen.isNull()) {
                            paginas.push_back(imagen);
                        }
                    }
                }
                if (paginas.empty()) {
                    if (clave == actual) {
                        mensaje->setText(
                                "No se pudo mostrar la nota de pedido (¿falta pdftoppm junto al "
                                "programa?). Se puede abrir con \"Ver nota (PDF)\" en la "
                                "ventana principal.");
                        hayActual = false;
                        dibujar();
                    }
                    return;
                }
                hojas[clave] = std::move(paginas);
                if (clave == actual) {
                    mostrarGuardado(clave);
                }
            });
    connect(proceso, &QProcess::errorOccurred, this, [this, proceso, clave](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) {
            return;
        }
        proceso->deleteLater();
        convirtiendo.erase(clave);
        if (clave == actual) {
            mensaje->setText("No se encontró pdftoppm para mostrar el PDF. Se puede abrir con "
                             "\"Ver nota (PDF)\" en la ventana principal.");
            hayActual = false;
            dibujar();
        }
    });
    proceso->start(rutaPdftoppm(),
                   {"-png", "-r", QString::number(RESOLUCION), base + ".pdf", base});
}

void VisorPdf::resizeEvent(QResizeEvent* evento) {
    QWidget::resizeEvent(evento);
    if (hayActual) {
        dibujar();
    }
}

void VisorPdf::dibujar() {
    // Saca las hojas de antes (el mensaje queda).
    while (columna->count() > 1) {
        QLayoutItem* item = columna->takeAt(1);
        delete item->widget();
        delete item;
    }
    etiquetaZoom->setText(QString("%1%").arg(qRound(zoom * 100)));
    auto encontrado = hojas.find(actual);
    if (!hayActual || encontrado == hojas.end()) {
        mensaje->show();
        return;
    }
    mensaje->hide();
    const int ancho = std::max(200, desplazamiento->viewport()->width() - 30);
    for (const QImage& hoja: encontrado->second) {
        int destino = qRound(ancho * zoom);
        auto* etiqueta = new QLabel();
        etiqueta->setPixmap(QPixmap::fromImage(
                hoja.scaledToWidth(destino, Qt::SmoothTransformation)));
        etiqueta->setStyleSheet("background: white; border: 1px solid #9aa5b1;");
        columna->addWidget(etiqueta, 0, Qt::AlignHCenter);
    }
}

// ================================================================ DialogoReporte

DialogoReporte::DialogoReporte(ClienteServidor& cliente, std::vector<Pedido> enPantalla,
                               QWidget* parent):
        QDialog(parent), cliente(cliente), pedidos(std::move(enPantalla)) {
    setWindowTitle("Reporte de pedidos");
    setWindowFlag(Qt::WindowMaximizeButtonHint, true);
    std::stable_sort(pedidos.begin(), pedidos.end(), [](const Pedido& a, const Pedido& b) {
        std::string ra = texto::normalizar(a.razonSocial);
        std::string rb = texto::normalizar(b.razonSocial);
        if (ra != rb) {
            return ra < rb;
        }
        return a.referencia() < b.referencia();
    });
    construir();

    connect(&cliente, &ClienteServidor::respuestaRecibida, this,
            [this](quint64 id, bool exito, const QString& mensaje, quint32) {
                alRecibirRespuesta(id, exito, mensaje);
            });
    connect(&cliente, &ClienteServidor::notaRecibida, this, &DialogoReporte::alRecibirNota);

    pedirDatos();
    if (!pedidos.empty()) {
        lista->setCurrentRow(0);
    }
    resize(1350, 860);
}

void DialogoReporte::construir() {
    auto* layout = new QVBoxLayout(this);
    auto* divisor = new QSplitter(Qt::Horizontal);

    // --- izquierda: los pedidos y lo que se escribe
    auto* izquierda = new QWidget();
    auto* columna = new QVBoxLayout(izquierda);
    columna->setContentsMargins(0, 0, 6, 0);

    columna->addWidget(new QLabel(QString("<b>%1 pedidos en pantalla</b>, por razón social. "
                                          "Los marcados con ✔ ya tienen algo escrito.")
                                          .arg(pedidos.size())));
    lista = new QListWidget();
    lista->setMinimumHeight(160);
    for (size_t i = 0; i < pedidos.size(); ++i) {
        lista->addItem(QString());
        rotular(static_cast<int>(i));
    }
    columna->addWidget(lista, 2);

    titulo = new QLabel();
    titulo->setWordWrap(true);
    titulo->setStyleSheet("font-size: 17px; font-weight: bold; margin-top: 8px;");
    subtitulo = new QLabel();
    subtitulo->setStyleSheet("color: #7b8794;");
    columna->addWidget(titulo);
    columna->addWidget(subtitulo);

    columna->addWidget(new QLabel("<b>PENDIENTES</b> (lo que falta entregar; puede ir en varios "
                                  "renglones):"));
    pendientes = new QPlainTextEdit();
    pendientes->setPlaceholderText("Ej: 10 camperas talle L (falta bordar)\n"
                                   "5 pares de botines 42");
    pendientes->setTabChangesFocus(true);
    columna->addWidget(pendientes, 3);

    columna->addWidget(new QLabel("<b>FECHA ESTIMADA DE ENTREGA</b>:"));
    fecha = new QLineEdit();
    fecha->setMaxLength(static_cast<int>(reporte::LARGO_MAXIMO_FECHA));
    fecha->setPlaceholderText("Ej: 15/12/2026, o \"semana del 14/12\"");
    columna->addWidget(fecha);

    auto* navegacion = new QHBoxLayout();
    anterior = new QPushButton("◀ Anterior");
    siguiente = new QPushButton("Siguiente ▶");
    anterior->setToolTip("Pedido anterior (Ctrl+Re Pág)");
    siguiente->setToolTip("Pedido siguiente (Ctrl+Av Pág; también Enter en la fecha)");
    navegacion->addWidget(anterior);
    navegacion->addStretch(1);
    navegacion->addWidget(siguiente);
    columna->addLayout(navegacion);

    estado = new QLabel();
    estado->setWordWrap(true);
    columna->addWidget(estado);

    divisor->addWidget(izquierda);

    // --- derecha: la nota de pedido
    visor = new VisorPdf();
    divisor->addWidget(visor);
    divisor->setStretchFactor(0, 0);
    divisor->setStretchFactor(1, 1);
    divisor->setSizes({440, 900});
    layout->addWidget(divisor, 1);

    // --- abajo
    auto* botones = new QHBoxLayout();
    generar = new QPushButton("Generar PDF del reporte…");
    generar->setDefault(false);
    generar->setAutoDefault(false);
    auto* cerrar = new QPushButton("Cerrar");
    cerrar->setAutoDefault(false);
    botones->addWidget(new QLabel("Lo escrito se guarda solo (en la PC principal) al pasar "
                                  "de pedido y al cerrar."));
    botones->addStretch(1);
    botones->addWidget(generar);
    botones->addWidget(cerrar);
    layout->addLayout(botones);
    for (QPushButton* b: {anterior, siguiente}) {
        b->setAutoDefault(false);
    }

    connect(lista, &QListWidget::currentRowChanged, this, &DialogoReporte::elegir);
    connect(anterior, &QPushButton::clicked, this, [this] {
        if (actual > 0) {
            lista->setCurrentRow(actual - 1);
        }
    });
    connect(siguiente, &QPushButton::clicked, this, [this] {
        if (actual + 1 < static_cast<int>(pedidos.size())) {
            lista->setCurrentRow(actual + 1);
        }
    });
    connect(fecha, &QLineEdit::returnPressed, siguiente, &QPushButton::click);
    auto* atajoSiguiente = new QShortcut(QKeySequence("Ctrl+PgDown"), this);
    connect(atajoSiguiente, &QShortcut::activated, siguiente, &QPushButton::click);
    auto* atajoAnterior = new QShortcut(QKeySequence("Ctrl+PgUp"), this);
    connect(atajoAnterior, &QShortcut::activated, anterior, &QPushButton::click);
    auto alEscribir = [this] {
        if (!llenando) {
            tomarLoEscrito();
            rotular(actual);
        }
    };
    connect(pendientes, &QPlainTextEdit::textChanged, this, alEscribir);
    connect(fecha, &QLineEdit::textChanged, this, alEscribir);
    connect(generar, &QPushButton::clicked, this, &DialogoReporte::generarPdf);
    connect(cerrar, &QPushButton::clicked, this, &QDialog::accept);

    if (pedidos.empty()) {
        titulo->setText("No hay pedidos en pantalla.");
        for (QWidget* w: std::initializer_list<QWidget*>{pendientes, fecha, anterior, siguiente}) {
            w->setEnabled(false);
        }
    }
}

void DialogoReporte::pedirDatos() {
    std::vector<uint32_t> ids;
    for (const Pedido& p: pedidos) {
        ids.push_back(p.id);
        if (ids.size() == reporte::PEDIDOS_POR_CONSULTA) {
            consultas.insert(cliente.operacionObservador(Operacion::PedirDatosReporte, QString(),
                                                         qs(reporte::listaIds(ids))));
            ids.clear();
        }
    }
    if (!ids.empty()) {
        consultas.insert(cliente.operacionObservador(Operacion::PedirDatosReporte, QString(),
                                                     qs(reporte::listaIds(ids))));
    }
    actualizarEstado();
}

void DialogoReporte::rotular(int indice) {
    if (indice < 0 || indice >= static_cast<int>(pedidos.size())) {
        return;
    }
    const Pedido& p = pedidos[indice];
    auto dato = datos.find(p.id);
    bool escrito = dato != datos.end() && !reporte::limpiar(dato->second).vacio();
    lista->item(indice)->setText((escrito ? "✔  " : "      ") + qs(p.razonSocial) + "  ·  " +
                                 qs(p.referencia()));
}

void DialogoReporte::tomarLoEscrito() {
    if (actual < 0 || actual >= static_cast<int>(pedidos.size())) {
        return;
    }
    DatoReporte dato;
    dato.pendientes = pendientes->toPlainText().toStdString();
    dato.fechaEstimada = fecha->text().toStdString();
    datos[pedidos[actual].id] = dato;
}

void DialogoReporte::elegir(int indice) {
    if (indice < 0 || indice >= static_cast<int>(pedidos.size())) {
        return;
    }
    tomarLoEscrito();
    guardarCambios();
    actual = indice;
    const Pedido& p = pedidos[indice];
    titulo->setText(qs(p.razonSocial));
    subtitulo->setText(QString("%1  ·  cargado el %2  ·  %3 de %4")
                               .arg(qs(p.referencia()), qs(p.fechaCarga))
                               .arg(indice + 1)
                               .arg(pedidos.size()));
    llenando = true;
    auto dato = datos.find(p.id);
    pendientes->setPlainText(dato != datos.end() ? qs(dato->second.pendientes) : QString());
    fecha->setText(dato != datos.end() ? qs(dato->second.fechaEstimada) : QString());
    llenando = false;
    anterior->setEnabled(indice > 0);
    siguiente->setEnabled(indice + 1 < static_cast<int>(pedidos.size()));
    pendientes->setFocus();
    pendientes->moveCursor(QTextCursor::End);

    pedirPdf(indice, true);
    pedirPdf(indice + 1, false);  // el siguiente, de antemano
    actualizarEstado();
}

void DialogoReporte::pedirPdf(int indice, bool mostrar) {
    if (indice < 0 || indice >= static_cast<int>(pedidos.size())) {
        return;
    }
    const Pedido& p = pedidos[indice];
    if (mostrar) {
        if (!p.tieneNota || sinPdf.count(p.id) > 0) {
            visor->mostrarMensaje("Este pedido no tiene guardado el PDF de la nota de pedido.");
            return;
        }
        if (visor->mostrarGuardado(p.id)) {
            return;
        }
        visor->mostrarMensaje("Trayendo la nota de pedido de la PC principal…");
        visor->mostrarGuardado(p.id);  // para que al llegar se muestre ésta
    }
    if (!p.tieneNota || visor->tiene(p.id) || pdfsEnCamino.count(p.id) > 0 ||
        sinPdf.count(p.id) > 0) {
        return;
    }
    pdfsEnCamino.insert(p.id);
    pdfsPedidos[cliente.pedirNota(p.id)] = p.id;
}

void DialogoReporte::alRecibirNota(quint64 id, bool exito, const QString& mensaje,
                                   const QByteArray& datosPdf) {
    auto it = pdfsPedidos.find(id);
    if (it == pdfsPedidos.end()) {
        return;
    }
    quint32 idPedido = it->second;
    pdfsPedidos.erase(it);
    pdfsEnCamino.erase(idPedido);
    bool esActual = actual >= 0 && pedidos[actual].id == idPedido;
    if (!exito) {
        sinPdf.insert(idPedido);
        if (esActual) {
            visor->mostrarMensaje("No se pudo traer la nota de pedido: " + mensaje);
        }
        return;
    }
    if (esActual) {
        visor->mostrarPdf(idPedido, datosPdf);
    } else {
        visor->preparar(idPedido, datosPdf);
    }
}

void DialogoReporte::guardarCambios() {
    std::map<uint32_t, DatoReporte> cambios;
    for (const auto& [id, dato]: datos) {
        DatoReporte limpio = reporte::limpiar(dato);
        auto guardado = guardados.find(id);
        DatoReporte anterior = guardado != guardados.end() ? guardado->second : DatoReporte();
        if (limpio != anterior) {
            cambios[id] = limpio;
        }
    }
    // Mientras se traen los datos guardados no se manda nada (no pisar lo que había).
    if (cambios.empty() || !consultas.empty()) {
        return;
    }
    // De a pocos por mensaje (cada uno puede tener hasta 1000 caracteres).
    std::map<uint32_t, DatoReporte> tanda;
    auto mandar = [this, &tanda] {
        quint64 id = cliente.operacionObservador(Operacion::GuardarDatosReporte, QString(),
                                                 qs(reporte::serializar(tanda)));
        guardando[id] = tanda;
        for (const auto& [idPedido, dato]: tanda) {
            guardados[idPedido] = dato;  // si falla, se vuelve a marcar como no guardado
        }
        tanda.clear();
    };
    for (const auto& [id, dato]: cambios) {
        tanda[id] = dato;
        if (tanda.size() == reporte::PEDIDOS_POR_CONSULTA) {
            mandar();
        }
    }
    if (!tanda.empty()) {
        mandar();
    }
    actualizarEstado();
}

void DialogoReporte::alRecibirRespuesta(quint64 id, bool exito, const QString& mensaje) {
    if (consultas.erase(id) > 0) {
        if (exito) {
            std::map<uint32_t, DatoReporte> recibidos = reporte::parsear(mensaje.toStdString());
            for (const auto& [idPedido, dato]: recibidos) {
                guardados[idPedido] = dato;
                // Si ya se escribió algo en este pedido mientras se traían, gana lo escrito.
                if (datos.count(idPedido) == 0 || datos[idPedido].vacio()) {
                    datos[idPedido] = dato;
                }
            }
            for (size_t i = 0; i < pedidos.size(); ++i) {
                rotular(static_cast<int>(i));
            }
            if (actual >= 0 && recibidos.count(pedidos[actual].id) > 0) {
                llenando = true;
                const DatoReporte& dato = datos[pedidos[actual].id];
                pendientes->setPlainText(qs(dato.pendientes));
                fecha->setText(qs(dato.fechaEstimada));
                llenando = false;
            }
        } else {
            consultaFallida = true;
        }
        if (consultas.empty()) {
            guardarCambios();  // lo escrito mientras tanto
        }
        actualizarEstado();
        return;
    }
    auto enviado = guardando.find(id);
    if (enviado == guardando.end()) {
        return;
    }
    if (!exito) {
        for (const auto& [idPedido, dato]: enviado->second) {
            guardados.erase(idPedido);  // queda para el próximo intento
        }
        estado->setText("<span style='color:#d7443e'>No se pudo guardar en la PC principal: " +
                        mensaje.toHtmlEscaped() + "</span>");
        guardando.erase(enviado);
        return;
    }
    guardando.erase(enviado);
    actualizarEstado();
}

void DialogoReporte::actualizarEstado() {
    if (!consultas.empty()) {
        estado->setText("Trayendo lo escrito la última vez…");
        return;
    }
    int escritos = 0;
    for (const Pedido& p: pedidos) {
        auto it = datos.find(p.id);
        if (it != datos.end() && !reporte::limpiar(it->second).vacio()) {
            ++escritos;
        }
    }
    QString texto = QString("%1 de %2 pedidos con algo escrito.").arg(escritos).arg(pedidos.size());
    if (consultaFallida) {
        texto += " <span style='color:#d7443e'>No se pudo traer lo escrito la última vez.</span>";
    } else if (!guardando.empty()) {
        texto += " Guardando…";
    }
    estado->setText(texto);
}

void DialogoReporte::done(int resultado) {
    tomarLoEscrito();
    guardarCambios();
    QDialog::done(resultado);
}

void DialogoReporte::generarPdf() {
    tomarLoEscrito();
    guardarCambios();
    if (pedidos.empty()) {
        return;
    }
    QSettings ajustes;
    QString carpeta = ajustes.value("reporte/carpeta").toString();
    if (carpeta.isEmpty() || !QDir(carpeta).exists()) {
        carpeta = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    }
    const QDate hoy = QDate::currentDate();
    QString sugerido = QDir(carpeta).filePath(
            "Reporte de pedidos " + hoy.toString("dd-MM-yyyy") + ".pdf");
    QString ruta = QFileDialog::getSaveFileName(this, "Guardar el reporte", sugerido,
                                                "PDF (*.pdf)");
    if (ruta.isEmpty()) {
        return;
    }
    if (!ruta.endsWith(".pdf", Qt::CaseInsensitive)) {
        ruta += ".pdf";
    }
    ajustes.setValue("reporte/carpeta", QFileInfo(ruta).absolutePath());

    QString filas;
    for (const Pedido& p: pedidos) {
        auto it = datos.find(p.id);
        DatoReporte dato = it != datos.end() ? reporte::limpiar(it->second) : DatoReporte();
        filas += "<tr><td>" + html(p.razonSocial) + "</td><td>" + html(p.referencia()) +
                 "</td><td>" + (dato.pendientes.empty() ? QString("—") : html(dato.pendientes)) +
                 "</td><td>" +
                 (dato.fechaEstimada.empty() ? QString("—") : html(dato.fechaEstimada)) +
                 "</td></tr>";
    }
    const QString documento =
            "<html><body style='font-family: Arial, Helvetica, sans-serif; font-size: 10pt;'>"
            "<h2 style='margin-bottom: 2px;'>Reporte de pedidos</h2>"
            "<p style='color: #555555; margin-top: 0;'>" +
            hoy.toString("dd/MM/yyyy") + " · " +
            QString("%1 pedido%2").arg(pedidos.size()).arg(pedidos.size() == 1 ? "" : "s") +
            "</p>"
            "<table width='100%' border='1' cellspacing='0' cellpadding='5' "
            "style='border-collapse: collapse; border-color: #777777;'>"
            "<thead><tr style='background-color: #e3e7ec;'>"
            "<th width='28%' align='left'>RAZÓN SOCIAL</th>"
            "<th width='14%' align='left'>NÚMERO DE OC O NP</th>"
            "<th width='40%' align='left'>PENDIENTES</th>"
            "<th width='18%' align='left'>FECHA ESTIMADA DE ENTREGA</th>"
            "</tr></thead><tbody>" +
            filas + "</tbody></table></body></html>";

    QPdfWriter escritor(ruta);
    escritor.setTitle("Reporte de pedidos " + hoy.toString("dd/MM/yyyy"));
    escritor.setCreator("Tablero de pedidos");
    escritor.setPageLayout(QPageLayout(QPageSize(QPageSize::A4), QPageLayout::Landscape,
                                       QMarginsF(12, 12, 12, 12), QPageLayout::Millimeter));
    QTextDocument doc;
    doc.setHtml(documento);
    doc.print(&escritor);
    if (!QFileInfo::exists(ruta)) {
        QMessageBox::warning(this, windowTitle(),
                             "No se pudo guardar el PDF en " + QDir::toNativeSeparators(ruta) +
                                     ". ¿Está abierto en otro programa?");
        return;
    }
    QMessageBox pregunta(QMessageBox::Information, windowTitle(),
                         "Listo: el reporte quedó guardado en\n" +
                                 QDir::toNativeSeparators(ruta),
                         QMessageBox::NoButton, this);
    QPushButton* abrir = pregunta.addButton("Abrir", QMessageBox::AcceptRole);
    pregunta.addButton("Cerrar", QMessageBox::RejectRole);
    pregunta.exec();
    if (pregunta.clickedButton() == abrir) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(ruta));
    }
}
