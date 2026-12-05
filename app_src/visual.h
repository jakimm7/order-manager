#ifndef VISUAL_H
#define VISUAL_H

#include <string>
#include <vector>

#include <QColor>
#include <QRectF>
#include <QString>

#include "../common_src/pedido.h"

class QPainter;

// Presentación compartida por la carga y la pantalla: colores de estados, orden, textos.
namespace visual {

// Bien: verde. Parcial: ámbar. Pendiente: rojo. Listo: turquesa (COMPLETO). Neutro: gris (no
// corresponde, ej. NO LLEVA bordado). Facturado: violeta.
enum class Tono { Bien = 0, Parcial = 1, Pendiente = 2, Listo = 3, Neutro = 4, Facturado = 5 };

// Turquesa de los pedidos completos que siguen en el depósito.
QColor turquesa();

// Rojo de los pedidos completos que esperan el pago para salir.
QColor rojoPago();

Tono tonoFacturado(bool facturado);
Tono tonoCompleto(bool completo);
Tono tonoMercaderia(bool enStock);
Tono tonoEntrega(EstadoEntrega entrega);
Tono tonoBordado(EstadoBordado bordado);

QColor fondo(Tono tono);
QColor texto(Tono tono);

// Dibuja una etiqueta redondeada de color (alineada a la izquierda de `celda`), achicando la
// letra si el texto no entra.
void dibujarPastilla(QPainter& pintor, const QRectF& celda, const QString& texto, Tono tono,
                     qreal altoLetra, qreal altoPastilla);

QString qs(const std::string& texto);

// Orden de los pedidos: por fecha de carga (más viejos primero) y después por número.
bool antes(const Pedido& a, const Pedido& b);

// Los que se proyectan (no entregados y facturados), ya ordenados.
std::vector<Pedido> enPantalla(const std::vector<Pedido>& todos);

// Separa "host:puerto" (el puerto es opcional). Devuelve false si queda vacío.
bool separarServidor(const QString& texto, QString& host, QString& puerto,
                     const QString& puertoPorDefecto);

}  // namespace visual

#endif
