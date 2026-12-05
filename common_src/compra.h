#ifndef COMPRA_H
#define COMPRA_H

#include <cstdint>
#include <string>

/*
 * Una orden de compra emitida por nosotros (pestaña Compras). La guarda el servidor
 * (compras.db, junto a pedidos.db) con su PDF (carpeta pdf_compras).
 * */
struct Compra {
    uint32_t id = 0;
    std::string fecha;       // dd/mm/aaaa (la de la orden)
    std::string proveedor;   // razón social del proveedor
    std::string numeroOC;    // "2031"
    std::string archivo;     // nombre del PDF que se adjuntó
    std::string cargadaPor;  // usuario que la adjuntó (lo pone el servidor)
    std::string fechaCarga;  // dd/mm/aaaa (lo pone el servidor)
    bool tienePdf = false;   // lo informa el servidor

    std::string descripcion() const { return "OC " + numeroOC + " de " + proveedor; }
};

#endif
