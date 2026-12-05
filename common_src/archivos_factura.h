#ifndef ARCHIVOS_FACTURA_H
#define ARCHIVOS_FACTURA_H

#include <string>
#include <vector>

#include "factura.h"

/*
 * Lo que dice el nombre de un PDF de la carpeta de facturas, y la lista de impagas anteriores.
 * Lo usan el servidor (al recibir archivos del observador) y la pestaña de facturas.
 * */
namespace archivos_factura {

// Desde qué día se levantan facturas (dd/mm/aaaa): las anteriores no se cargan, salvo las de
// la lista de impagas anteriores. Se mira la fecha del archivo y la de la factura.
extern const char* const FECHA_INICIO;

// "FC", "FP", "NC" o "ND" según el nombre ("FC-001000002494A_...", "fp-x_108_..."); vacío si
// el nombre no dice nada.
std::string sigla(const std::string& archivo);

// Número de factura (sin punto de venta ni ceros adelante) según el nombre:
// "FC-001000002494A_COMA..." -> "2494", "fp-x_108_perez..." -> "108". Vacío si no se sabe.
std::string numero(const std::string& archivo);

// Números de factura de un texto pegado (de cualquier listado): "0010-00002494", "FC A 2494"
// o un número solo en su renglón. Sin ceros adelante y sin repetir.
std::vector<std::string> numerosDeLista(const std::string& texto);

// "00002494" -> "2494".
std::string sinCerosAdelante(std::string numero);

// Se levantan facturas, proformas y notas de crédito (no notas de débito ni otros PDF). Si el
// nombre dice FC/FP/NC alcanza (aunque el PDF no se haya podido leer); si no, lo tiene que
// decir el texto (`reconocido`).
bool seCarga(const std::string& archivo, TipoComprobante tipo, bool reconocido);

}  // namespace archivos_factura

#endif
