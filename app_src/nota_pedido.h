#ifndef NOTA_PEDIDO_H
#define NOTA_PEDIDO_H

#include <cstdint>
#include <stdexcept>
#include <string>

// Error al leer una nota de pedido (archivo inexistente, pdftotext ausente, formato desconocido).
class ErrorNotaPedido: public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Lo que se toma de una nota de pedido. Los datos que no se encontraron quedan vacíos.
struct NotaPedido {
    std::string numeroNP;
    std::string fecha;
    std::string razonSocial;
    std::string vendedor;
    std::string ordenCompra;
    // SUBTOTAL de la nota (neto, sin IVA), en centavos; importes::SIN_MONTO si no se encontró.
    int64_t montoNeto = -1;
};

/*
 * Lee una nota de pedido con el formato del sistema de gestión (PDF, o .txt ya extraído con
 * `pdftotext -layout`). Sólo toma número de NP, fecha, razón social, vendedor, orden de
 * compra y el SUBTOTAL (monto neto).
 *
 * Los PDF se convierten con pdftotext (poppler). En Windows se busca pdftotext.exe junto al
 * programa y después en el PATH.
 *
 * Lanza ErrorNotaPedido si no se puede leer o no tiene ni número de NP ni razón social.
 * */
NotaPedido leerNotaPedido(const std::string& ruta);

// Texto de un PDF (con pdftotext -layout) o de un .txt. Lanza ErrorNotaPedido si no se puede.
std::string textoDePdf(const std::string& ruta);

#endif
