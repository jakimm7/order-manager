#include "tablero.h"

#include <algorithm>
#include <array>

#include <QDate>
#include <QFont>
#include <QFontMetricsF>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLocale>
#include <QPainter>
#include <QSettings>
#include <QStringList>

#include "../app_src/visual.h"
#include "../common_src/configuracion.h"

using visual::qs;

#define ROTACION_MS 12000
#define AYUDA_MS 15000
#define OCULTAR_CURSOR_MS 3000
#define ZOOM_MINIMO 0.6
#define ZOOM_MAXIMO 2.0

namespace {

enum Columna {
    Fecha,
    RazonSocial,
    Vendedor,
    Referencia,
    Facturado,
    Completo,
    Mercaderia,
    Bordado,
    Entrega
};

// Proporción del ancho de cada columna.
const std::array<qreal, 9> ANCHOS = {0.105, 0.215, 0.045, 0.12, 0.10,
                                     0.09,  0.075, 0.115, 0.135};

const std::array<const char*, 9> TITULOS = {
        "DÍAS DE DEMORA", "RAZÓN SOCIAL", "VEND.",               "ORDEN / NP", "FACTURADO",
        "COMPLETO",       "MERCADERÍA",   "BORDADO / ESTAMPADO", "ENTREGA"};

// "Hoy", "1 día", "12 días". Con una fecha futura o inválida, "—".
QString diasDeDemora(const std::string& fechaNota, const QDate& hoy) {
    QDate fecha = QDate::fromString(QString::fromStdString(fechaNota), "dd/MM/yyyy");
    if (!fecha.isValid()) {
        return "—";
    }
    qint64 dias = fecha.daysTo(hoy);
    if (dias < 0) {
        return "—";
    }
    if (dias == 0) {
        return "Hoy";
    }
    return QString::number(dias) + (dias == 1 ? " día" : " días");
}

QFont fuente(const QFont& baseFuente, qreal pixeles, QFont::Weight peso = QFont::Normal) {
    QFont f = baseFuente;
    f.setPixelSize(std::max(8, static_cast<int>(pixeles)));
    f.setWeight(peso);
    return f;
}

// Rectángulo de la columna `columna` dentro de `fila`.
QRectF celda(const QRectF& fila, int columna) {
    qreal x = fila.left();
    for (int i = 0; i < columna; ++i) {
        x += fila.width() * ANCHOS[static_cast<size_t>(i)];
    }
    return QRectF(x, fila.top(), fila.width() * ANCHOS[static_cast<size_t>(columna)],
                  fila.height());
}

QString plural(int cantidad, const QString& singular, const QString& pluralTexto) {
    return QString::number(cantidad) + " " + (cantidad == 1 ? singular : pluralTexto);
}

}  // namespace

Tablero::Tablero(ClienteServidor& cliente, QWidget* parent): QWidget(parent), cliente(cliente) {
    setWindowTitle("Pantalla de pedidos");
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(640, 360);

    QSettings ajustes;
    oscuro = ajustes.value("pantalla/oscuro", true).toBool();
    zoom = std::clamp(ajustes.value("pantalla/zoom", 1.0).toDouble(), ZOOM_MINIMO, ZOOM_MAXIMO);

    connect(&cliente, &ClienteServidor::pedidosRecibidos, this, &Tablero::recibirPedidos);
    connect(&cliente, &ClienteServidor::estadoCambiado, this,
            [this](bool conectadoAhora, const QString& detalle) {
                conectado = conectadoAhora;
                detalleConexion = detalle;
                update();
            });

    rotacion.setInterval(ROTACION_MS);
    connect(&rotacion, &QTimer::timeout, this, [this] { cambiarPagina(1); });
    rotacion.start();

    reloj.setInterval(1000);
    connect(&reloj, &QTimer::timeout, this, qOverload<>(&QWidget::update));
    reloj.start();

    ocultarCursor.setSingleShot(true);
    ocultarCursor.setInterval(OCULTAR_CURSOR_MS);
    connect(&ocultarCursor, &QTimer::timeout, this, [this] {
        if (isFullScreen()) {
            setCursor(Qt::BlankCursor);
        }
    });

    detalleConexion = "Conectando con " + cliente.host() + ":" + cliente.puerto() + "…";
    mostrarAyuda();
}

// ---------------------------------------------------------------- datos

void Tablero::recibirPedidos(const std::vector<Pedido>& todos) {
    pedidos = visual::enPantalla(todos);
    recibioDatos = true;
    ultimaActualizacion = QDateTime::currentDateTime();
    int paginas = cantidadPaginas(calcular());
    if (pagina >= paginas) {
        pagina = 0;
    }
    update();
}

int Tablero::cantidadPaginas(const Geometria& g) const {
    int cantidad = static_cast<int>(pedidos.size());
    return std::max(1, (cantidad + g.filasPorPagina - 1) / g.filasPorPagina);
}

void Tablero::cambiarPagina(int delta) {
    int paginas = cantidadPaginas(calcular());
    pagina = ((pagina + delta) % paginas + paginas) % paginas;
    update();
}

// ---------------------------------------------------------------- medidas

Tablero::Geometria Tablero::calcular() const {
    Geometria g;
    const qreal ancho = width(), alto = height();
    g.base = std::clamp(std::min(alto / 30.0, ancho / 48.0) * zoom, 11.0, 90.0);
    qreal margen = g.base * 0.9;
    QRectF area(margen, margen * 0.8, ancho - 2 * margen, alto - 1.6 * margen);

    g.encabezado = QRectF(area.left(), area.top(), area.width(), g.base * 3.2);
    g.cabeceraTabla = QRectF(area.left(), g.encabezado.bottom(), area.width(), g.base * 1.5);
    g.pie = QRectF(area.left(), area.bottom() - g.base * 1.4, area.width(), g.base * 1.4);
    g.filas = QRectF(area.left(), g.cabeceraTabla.bottom(), area.width(),
                     g.pie.top() - g.cabeceraTabla.bottom() - g.base * 0.3);
    g.altoFila = g.base * 2.0;
    g.filasPorPagina = std::max(1, static_cast<int>(g.filas.height() / g.altoFila));
    return g;
}

Tablero::Paleta Tablero::paleta() const {
    if (oscuro) {
        return {QColor("#0e1318"), QColor("#161e26"), QColor("#eef2f6"), QColor("#8b99a8"),
                QColor("#2a3540")};
    }
    return {QColor("#ffffff"), QColor("#f0f3f6"), QColor("#121a22"), QColor("#5b6b7b"),
            QColor("#d5dde4")};
}

// ---------------------------------------------------------------- dibujo

void Tablero::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    const Paleta c = paleta();
    p.fillRect(rect(), c.fondo);

    const Geometria g = calcular();
    dibujarEncabezado(p, g, c);
    dibujarCabeceraTabla(p, g, c);
    dibujarFilas(p, g, c);
    dibujarPie(p, g, c);
}

void Tablero::dibujarEncabezado(QPainter& p, const Geometria& g, const Paleta& c) {
    const QRectF& r = g.encabezado;
    QRectF lineaTitulo(r.left(), r.top(), r.width(), g.base * 1.7);
    QRectF lineaResumen(r.left(), lineaTitulo.bottom(), r.width(), g.base * 1.0);

    p.setPen(c.texto);
    p.setFont(fuente(font(), g.base * 1.35, QFont::Bold));
    p.drawText(lineaTitulo, Qt::AlignLeft | Qt::AlignVCenter, "PEDIDOS EN CURSO");

    QDateTime ahora = QDateTime::currentDateTime();
    p.drawText(lineaTitulo, Qt::AlignRight | Qt::AlignVCenter, ahora.toString("HH:mm"));

    // Resumen: sólo las partes que no son cero.
    int sinEntregar = 0, parciales = 0, sinFacturar = 0, incompletos = 0, conFaltante = 0,
        enDeposito = 0, esperanPago = 0;
    for (const Pedido& pedido: pedidos) {
        sinEntregar += pedido.entrega == EstadoEntrega::NoEntregado ? 1 : 0;
        parciales += pedido.entrega == EstadoEntrega::Parcial ? 1 : 0;
        sinFacturar += pedido.facturado ? 0 : 1;
        incompletos += pedido.completo ? 0 : 1;
        conFaltante += pedido.enStock ? 0 : 1;
        enDeposito += pedido.retenido() ? 1 : 0;
        esperanPago += pedido.esperandoPago() ? 1 : 0;
    }
    QStringList partes;
    if (recibioDatos) {
        partes << plural(static_cast<int>(pedidos.size()), "pedido", "pedidos");
        if (enDeposito > 0) {
            partes << plural(enDeposito, "completo en depósito", "completos en depósito");
        }
        if (esperanPago > 0) {
            partes << QString::number(esperanPago) + " esperando el pago";
        }
        if (sinEntregar > 0) {
            partes << QString::number(sinEntregar) + " sin entregar";
        }
        if (parciales > 0) {
            partes << plural(parciales, "entregado parcial", "entregados parciales");
        }
        if (sinFacturar > 0) {
            partes << QString::number(sinFacturar) + " sin facturar";
        }
        if (incompletos > 0) {
            partes << plural(incompletos, "incompleto", "incompletos");
        }
        if (conFaltante > 0) {
            partes << QString::number(conFaltante) + " con faltante de mercadería";
        }
    }
    p.setPen(c.tenue);
    QFont letraResumen = fuente(font(), g.base * 0.62);
    p.setFont(letraResumen);
    QLocale castellano(QLocale::Spanish, QLocale::Argentina);
    QString dia = castellano.toString(ahora.date(), "dddd d 'de' MMMM yyyy");
    p.drawText(lineaResumen, Qt::AlignRight | Qt::AlignVCenter, dia);

    // El resumen no puede pisar la fecha: si no entra, se achica la letra y, al final, se corta.
    QFontMetricsF medidas(letraResumen);
    qreal disponible = lineaResumen.width() - medidas.horizontalAdvance(dia) - g.base * 1.5;
    QString resumen = partes.join("   ·   ");
    while (QFontMetricsF(letraResumen).horizontalAdvance(resumen) > disponible &&
           letraResumen.pixelSize() > std::max(8, static_cast<int>(g.base * 0.5))) {
        letraResumen.setPixelSize(letraResumen.pixelSize() - 1);
    }
    p.setFont(letraResumen);
    resumen = QFontMetricsF(letraResumen).elidedText(resumen, Qt::ElideRight, disponible);
    p.drawText(QRectF(lineaResumen.left(), lineaResumen.top(), disponible, lineaResumen.height()),
               Qt::AlignLeft | Qt::AlignVCenter, resumen);
}

void Tablero::dibujarCabeceraTabla(QPainter& p, const Geometria& g, const Paleta& c) {
    const QRectF& r = g.cabeceraTabla;
    QFont f = fuente(font(), g.base * 0.5, QFont::Bold);
    f.setLetterSpacing(QFont::AbsoluteSpacing, g.base * 0.04);
    p.setFont(f);
    p.setPen(c.tenue);
    qreal relleno = g.base * 0.45;
    for (int columna = Fecha; columna <= Entrega; ++columna) {
        QRectF zona = celda(r, columna).adjusted(relleno, 0, -relleno * 0.5, 0);
        QString titulo = TITULOS[static_cast<size_t>(columna)];
        // Si el título no entra en la columna, se achica la letra.
        QFont ajustada = f;
        while (QFontMetricsF(ajustada).horizontalAdvance(titulo) > zona.width() &&
               ajustada.pixelSize() > 8) {
            ajustada.setPixelSize(ajustada.pixelSize() - 1);
        }
        p.setFont(ajustada);
        p.drawText(zona, Qt::AlignLeft | Qt::AlignBottom, titulo);
    }
    p.setPen(QPen(c.linea, std::max(1.0, g.base * 0.05)));
    p.drawLine(QPointF(r.left(), r.bottom() - 1), QPointF(r.right(), r.bottom() - 1));
}

void Tablero::dibujarFilas(QPainter& p, const Geometria& g, const Paleta& c) {
    if (!recibioDatos || pedidos.empty()) {
        QString mensaje = !recibioDatos ? (conectado ? "Cargando…" : "Conectando con el servidor…")
                                        : "No hay pedidos pendientes";
        p.setPen(c.tenue);
        p.setFont(fuente(font(), g.base * 1.0));
        p.drawText(g.filas, Qt::AlignCenter, mensaje);
        return;
    }

    const qreal relleno = g.base * 0.45;
    const QDate hoy = QDate::currentDate();
    const QFont textoNormal = fuente(font(), g.base * 0.78);
    const QFont textoDestacado = fuente(font(), g.base * 0.78, QFont::DemiBold);

    size_t primero = static_cast<size_t>(pagina) * static_cast<size_t>(g.filasPorPagina);
    for (int i = 0; i < g.filasPorPagina; ++i) {
        size_t indice = primero + static_cast<size_t>(i);
        if (indice >= pedidos.size()) {
            break;
        }
        const Pedido& pedido = pedidos[indice];
        QRectF fila(g.filas.left(), g.filas.top() + i * g.altoFila, g.filas.width(), g.altoFila);
        if (i % 2 == 1) {
            p.fillRect(fila, c.banda);
        }
        // En rojo si no puede salir hasta que el cliente pague (esté completo o no); si no,
        // completo y sin entregar: listo en el depósito, resaltado en turquesa.
        if (pedido.esperandoPago() || pedido.retenido()) {
            const bool rojo = pedido.esperandoPago();
            QColor color = rojo ? visual::rojoPago() : visual::turquesa();
            QColor tinte = color;
            // El rojo necesita más fuerza para no confundirse con el fondo.
            tinte.setAlpha(rojo ? (oscuro ? 110 : 70) : (oscuro ? 70 : 55));
            p.fillRect(fila, tinte);
            p.fillRect(QRectF(fila.left(), fila.top(), g.base * 0.18, fila.height()), color);
        }

        auto texto = [&](int columna, const QString& contenido, const QFont& f) {
            QRectF zona = celda(fila, columna).adjusted(relleno, 0, -relleno, 0);
            p.setFont(f);
            p.setPen(c.texto);
            QString recortado =
                    QFontMetricsF(f).elidedText(contenido, Qt::ElideRight, zona.width());
            p.drawText(zona, Qt::AlignLeft | Qt::AlignVCenter, recortado);
        };
        // Días desde la fecha de la nota de pedido hasta hoy.
        texto(Fecha, diasDeDemora(pedido.fechaCarga, hoy), textoDestacado);
        texto(RazonSocial, qs(pedido.razonSocial), textoDestacado);
        texto(Vendedor, pedido.vendedor.empty() ? QString("—") : qs(pedido.vendedor), textoNormal);
        texto(Referencia, qs(pedido.referencia()), textoNormal);

        auto pastilla = [&](int columna, const std::string& contenido, visual::Tono tono) {
            QRectF zona = celda(fila, columna).adjusted(relleno, 0, -relleno * 0.5, 0);
            visual::dibujarPastilla(p, zona, qs(contenido), tono, g.base * 0.5,
                                    g.altoFila * 0.58);
        };
        pastilla(Facturado, estado::facturado(pedido.facturado),
                 visual::tonoFacturado(pedido.facturado));
        pastilla(Completo, estado::completo(pedido.completo),
                 visual::tonoCompleto(pedido.completo));
        pastilla(Mercaderia, estado::mercaderia(pedido.enStock),
                 visual::tonoMercaderia(pedido.enStock));
        pastilla(Bordado, estado::bordado(pedido.bordado), visual::tonoBordado(pedido.bordado));
        pastilla(Entrega, estado::entrega(pedido.entrega), visual::tonoEntrega(pedido.entrega));
    }
}

void Tablero::dibujarPie(QPainter& p, const Geometria& g, const Paleta& c) {
    const QRectF& r = g.pie;
    p.setFont(fuente(font(), g.base * 0.5));

    // Izquierda: estado de la conexión.
    QString estadoTexto;
    QColor punto;
    if (conectado) {
        punto = visual::fondo(visual::Tono::Bien);
        // Conectado = en vivo. La hora es la del último cambio recibido, no la de la consulta.
        estadoTexto = ultimaActualizacion.isValid()
                              ? "En vivo · último cambio " + ultimaActualizacion.toString("HH:mm")
                              : detalleConexion;
    } else {
        punto = visual::fondo(visual::Tono::Pendiente);
        estadoTexto = detalleConexion + " — reintentando";
        if (ultimaActualizacion.isValid()) {
            estadoTexto += " (datos de las " + ultimaActualizacion.toString("HH:mm") + ")";
        }
    }
    qreal radio = g.base * 0.18;
    p.setPen(Qt::NoPen);
    p.setBrush(punto);
    p.drawEllipse(QPointF(r.left() + radio, r.center().y()), radio, radio);
    p.setPen(conectado ? c.tenue : punto);
    p.drawText(r.adjusted(radio * 3, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, estadoTexto);

    // Derecha: página.
    int paginas = cantidadPaginas(g);
    if (paginas > 1) {
        p.setPen(c.tenue);
        p.drawText(r, Qt::AlignRight | Qt::AlignVCenter,
                   QString("Página %1 de %2").arg(pagina + 1).arg(paginas));
    }

    // Centro: ayuda de teclas, sólo un rato después de abrir o de tocar algo.
    if (QDateTime::currentDateTime() < mostrarAyudaHasta) {
        p.setPen(c.tenue);
        p.drawText(r, Qt::AlignHCenter | Qt::AlignVCenter,
                   "F11 pantalla completa   ·   T tema   ·   C servidor   ·   ← → página   ·   + − "
                   "letra");
    }
}

// ---------------------------------------------------------------- interacción

void Tablero::keyPressEvent(QKeyEvent* evento) {
    switch (evento->key()) {
        case Qt::Key_F11:
        case Qt::Key_F:
            alternarPantallaCompleta();
            break;
        case Qt::Key_Escape:
            if (isFullScreen()) {
                alternarPantallaCompleta();
            }
            break;
        case Qt::Key_T:
            oscuro = !oscuro;
            guardarPreferencias();
            break;
        case Qt::Key_C:
            cambiarServidor();
            break;
        case Qt::Key_Right:
        case Qt::Key_PageDown:
        case Qt::Key_Space:
            cambiarPagina(1);
            rotacion.start();
            break;
        case Qt::Key_Left:
        case Qt::Key_PageUp:
            cambiarPagina(-1);
            rotacion.start();
            break;
        case Qt::Key_Plus:
        case Qt::Key_Equal:
            zoom = std::min(ZOOM_MAXIMO, zoom * 1.1);
            guardarPreferencias();
            break;
        case Qt::Key_Minus:
            zoom = std::max(ZOOM_MINIMO, zoom / 1.1);
            guardarPreferencias();
            break;
        case Qt::Key_0:
            zoom = 1.0;
            guardarPreferencias();
            break;
        case Qt::Key_F5:
            cliente.refrescar();
            break;
        default:
            QWidget::keyPressEvent(evento);
            break;
    }
    if (pagina >= cantidadPaginas(calcular())) {
        pagina = 0;
    }
    mostrarAyuda();
}

void Tablero::mouseMoveEvent(QMouseEvent* evento) {
    unsetCursor();
    ocultarCursor.start();
    QWidget::mouseMoveEvent(evento);
}

void Tablero::mouseDoubleClickEvent(QMouseEvent*) { alternarPantallaCompleta(); }

void Tablero::resizeEvent(QResizeEvent* evento) {
    if (pagina >= cantidadPaginas(calcular())) {
        pagina = 0;
    }
    QWidget::resizeEvent(evento);
}

void Tablero::alternarPantallaCompleta() {
    if (isFullScreen()) {
        showNormal();
        unsetCursor();
    } else {
        showFullScreen();
        ocultarCursor.start();
    }
    QSettings().setValue("pantalla/completa", isFullScreen());
}

void Tablero::cambiarServidor() {
    QString host = cliente.host(), puerto = cliente.puerto();
    unsetCursor();
    if (!pedirServidor(this, host, puerto)) {
        return;
    }
    QSettings ajustes;
    ajustes.setValue("servidor/host", host);
    ajustes.setValue(CLAVE_PUERTO, puerto);
    pedidos.clear();
    recibioDatos = false;
    ultimaActualizacion = QDateTime();
    conectado = false;
    detalleConexion = "Conectando con " + host + ":" + puerto + "…";
    cliente.cambiarServidor(host, puerto);
    update();
}

void Tablero::mostrarAyuda() {
    mostrarAyudaHasta = QDateTime::currentDateTime().addMSecs(AYUDA_MS);
    update();
}

void Tablero::guardarPreferencias() const {
    QSettings ajustes;
    ajustes.setValue("pantalla/oscuro", oscuro);
    ajustes.setValue("pantalla/zoom", zoom);
}

bool pedirServidor(QWidget* padre, QString& host, QString& puerto) {
    QString actual = host.isEmpty() ? QString()
                                    : (puerto == PUERTO_POR_DEFECTO ? host : host + ":" + puerto);
    while (true) {
        bool aceptado = false;
        QString texto = QInputDialog::getText(
                padre, "Servidor de pedidos",
                "Dirección de la PC donde corre el servidor de pedidos.\n"
                "Aparece abajo a la derecha en el programa de carga (ej. 192.168.0.15).",
                QLineEdit::Normal, actual, &aceptado);
        if (!aceptado) {
            return false;
        }
        if (visual::separarServidor(texto, host, puerto, PUERTO_POR_DEFECTO)) {
            return true;
        }
        actual = texto;
    }
}
