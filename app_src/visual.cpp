#include "visual.h"

#include <algorithm>

#include <QFont>
#include <QFontMetricsF>
#include <QPainter>

#include "../common_src/fecha.h"

#define MINIMO_LETRA_PX 8

namespace visual {

Tono tonoFacturado(bool facturado) { return facturado ? Tono::Facturado : Tono::Pendiente; }

Tono tonoCompleto(bool completo) { return completo ? Tono::Listo : Tono::Pendiente; }

QColor turquesa() { return QColor("#11a9b4"); }

QColor rojoPago() { return QColor("#d7443e"); }

Tono tonoBordado(EstadoBordado bordado) {
    switch (bordado) {
        case EstadoBordado::Terminado:
            return Tono::Bien;
        case EstadoBordado::EnProceso:
            return Tono::Parcial;
        case EstadoBordado::NoLleva:
            return Tono::Neutro;
        case EstadoBordado::NoEntregado:
            break;
    }
    return Tono::Pendiente;
}

Tono tonoMercaderia(bool enStock) { return enStock ? Tono::Bien : Tono::Pendiente; }

Tono tonoEntrega(EstadoEntrega entrega) {
    switch (entrega) {
        case EstadoEntrega::Entregado:
            return Tono::Bien;
        case EstadoEntrega::Parcial:
            return Tono::Parcial;
        case EstadoEntrega::NoEntregado:
            break;
    }
    return Tono::Pendiente;
}

QColor fondo(Tono tono) {
    switch (tono) {
        case Tono::Bien:
            return QColor("#23955a");
        case Tono::Parcial:
            return QColor("#f2b01e");
        case Tono::Listo:
            return turquesa();
        case Tono::Neutro:
            return QColor("#7b8794");
        case Tono::Facturado:
            return QColor("#7e57c2");
        case Tono::Pendiente:
            break;
    }
    return QColor("#d7443e");
}

QColor texto(Tono tono) { return tono == Tono::Parcial ? QColor("#231a00") : QColor("#ffffff"); }

void dibujarPastilla(QPainter& pintor, const QRectF& celda, const QString& texto, Tono tono,
                     qreal altoLetra, qreal altoPastilla) {
    pintor.save();
    QFont fuente = pintor.font();
    fuente.setBold(true);
    int pixeles = std::max(MINIMO_LETRA_PX, static_cast<int>(altoLetra));
    fuente.setPixelSize(pixeles);

    qreal anchoMaximo = celda.width();
    qreal relleno = pixeles * 0.85;
    QFontMetricsF medidas(fuente);
    while (medidas.horizontalAdvance(texto) + 2 * relleno > anchoMaximo &&
           pixeles > MINIMO_LETRA_PX) {
        fuente.setPixelSize(--pixeles);
        medidas = QFontMetricsF(fuente);
        relleno = pixeles * 0.85;
    }

    qreal ancho = std::min(anchoMaximo, medidas.horizontalAdvance(texto) + 2 * relleno);
    qreal alto = std::min(altoPastilla, celda.height());
    QRectF pastilla(celda.left(), celda.center().y() - alto / 2, ancho, alto);

    pintor.setRenderHint(QPainter::Antialiasing);
    pintor.setPen(Qt::NoPen);
    pintor.setBrush(fondo(tono));
    pintor.drawRoundedRect(pastilla, alto / 2, alto / 2);
    pintor.setFont(fuente);
    pintor.setPen(visual::texto(tono));
    pintor.drawText(pastilla, Qt::AlignCenter, texto);
    pintor.restore();
}

QString qs(const std::string& texto) { return QString::fromStdString(texto); }

bool antes(const Pedido& a, const Pedido& b) {
    std::string claveA = fecha::clave(a.fechaCarga), claveB = fecha::clave(b.fechaCarga);
    if (claveA != claveB) {
        return claveA < claveB;
    }
    if (a.numeroNP != b.numeroNP) {
        return a.numeroNP < b.numeroNP;
    }
    return a.id < b.id;
}

std::vector<Pedido> enPantalla(const std::vector<Pedido>& todos) {
    std::vector<Pedido> resultado;
    for (const Pedido& pedido: todos) {
        if (!pedido.cerrado()) {
            resultado.push_back(pedido);
        }
    }
    std::sort(resultado.begin(), resultado.end(), antes);
    return resultado;
}

bool separarServidor(const QString& texto, QString& host, QString& puerto,
                     const QString& puertoPorDefecto) {
    QString limpio = texto.trimmed();
    int dosPuntos = limpio.lastIndexOf(':');
    if (dosPuntos > 0 && limpio.count(':') == 1) {
        host = limpio.left(dosPuntos).trimmed();
        puerto = limpio.mid(dosPuntos + 1).trimmed();
    } else {
        host = limpio;
        puerto = puertoPorDefecto;
    }
    if (puerto.isEmpty()) {
        puerto = puertoPorDefecto;
    }
    return !host.isEmpty();
}

}  // namespace visual
