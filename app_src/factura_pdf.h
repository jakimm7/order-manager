#ifndef FACTURA_PDF_H
#define FACTURA_PDF_H

#include <string>
#include <vector>

#include "../common_src/factura.h"

// Lo que se pudo leer de un comprobante, y lo que no (para avisar al confirmarlo).
struct LecturaFactura {
    Factura factura;
    std::vector<std::string> faltantes;  // "fecha", "razón social", "monto neto"...

    // Si el texto dice qué comprobante es (FACTURA, PROFORMA, NOTA DE CRÉDITO/DÉBITO). false si
    // el PDF no se pudo leer o es otra cosa (un presupuesto, un remito...).
    bool reconocido = false;
};

/*
 * Lee una factura, nota de crédito/débito o proforma de FERRECENTRO / RODINIA (PDF con texto,
 * como los que guarda el sistema de facturación). Toma tipo, letra, número, fecha, empresa,
 * razón social del cliente, orden de compra y neto:
 *  - Facturas: el SUBTOTAL (sin IVA). La fecha viene como dd/mm/aaaa.
 *  - Proformas (X): no llevan IVA, el neto es el total. La fecha viene como mm/dd/aaaa; si
 *    es ambigua (los dos números hasta 12) se toma la que quede más cerca de
 *    `fechaReferencia` (la fecha del archivo, dd/mm/aaaa).
 * Lo que no esté en el texto se intenta sacar del nombre del archivo
 * ("FC-001000003669A_ISCOT_SERVICES_S_A_-_CARGADO.PDF", "fp-x_108_baeza_luis_-_CARGADO.pdf").
 *
 * `factura.archivo` queda con el nombre del archivo (sin carpeta).
 * Lanza ErrorNotaPedido si el PDF no se puede leer.
 * */
LecturaFactura leerFacturaPdf(const std::string& ruta, const std::string& fechaReferencia);

// Lo mismo a partir del texto ya extraído (para probar el lector).
LecturaFactura interpretarFactura(const std::string& texto, const std::string& nombreArchivo,
                                  const std::string& fechaReferencia);

#endif
