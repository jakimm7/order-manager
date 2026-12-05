#ifndef ORDEN_COMPRA_PDF_H
#define ORDEN_COMPRA_PDF_H

#include <string>
#include <vector>

#include "../common_src/compra.h"

/*
 * Lectura de una orden de compra nuestra (PDF de la planilla "ORDENES DE COMPRA"): sólo la
 * fecha, el proveedor (razón social) y el número de OC. En el texto de `pdftotext -layout`:
 *
 *     Gestión   LUCAS        O. C.   2031           FECHA   1/12/2026
 *     PROVEEDOR        SEGUCENTRO                   CONDICIÓN DE PAGO   PAGO A 30 DIAS
 *
 * Lo que no esté en el texto se intenta sacar del nombre del archivo
 * ("ORDENES DE COMPRA 4 - SEGUCENTRO 2031.pdf"). Lo que falte queda vacío y se nombra en
 * `faltantes`, para completarlo a mano.
 * */
struct LecturaOrdenCompra {
    Compra compra;
    std::vector<std::string> faltantes;  // "fecha", "proveedor", "número de OC"
};

LecturaOrdenCompra interpretarOrdenCompra(const std::string& texto, const std::string& archivo);

// Lee el PDF (con pdftotext). Si no se puede leer, sólo lo que dice el nombre del archivo.
LecturaOrdenCompra leerOrdenCompraPdf(const std::string& ruta);

#endif
