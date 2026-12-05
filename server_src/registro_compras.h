#ifndef REGISTRO_COMPRAS_H
#define REGISTRO_COMPRAS_H

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "../common_src/compra.h"
#include "../common_src/mensajes.h"

#include "archivo_notas.h"

class BaseDatos;
class RespaldoDiario;

/*
 * Órdenes de compra (pestaña Compras): "compras.db" (base SQLite, una por fila; ver
 * base_datos.h) junto a pedidos.db, con su PDF en "pdf_compras/<id>.pdf" y respaldo diario en
 * "respaldos" (como los pedidos).
 *
 * Cada fila: <id> <fecha> <proveedor> <número de OC> <archivo> <cargada por> <fecha de carga>
 * (texto separado por tabulaciones).
 *
 * Thread-safe.
 * */
class RegistroCompras {
private:
    mutable std::mutex mutex;
    std::string ruta;
    std::vector<Compra> compras;
    uint32_t proximoId = 1;
    uint32_t version = 1;
    ArchivoNotas pdfs;
    std::unique_ptr<BaseDatos> base;
    std::unique_ptr<RespaldoDiario> respaldo;

    static std::string lineaDe(const Compra& compra);
    static Compra deLinea(const std::string& linea);
    Compra normalizar(const Compra& recibida) const;
    void verificarUnica(const Compra& compra) const;
    size_t buscar(uint32_t id) const;
    void guardar(const std::vector<Compra>& anteriores, const std::vector<uint32_t>& cambiadas,
                 const std::vector<uint32_t>& eliminadas);

public:
    // `carpeta`: la de pedidos.db.
    explicit RegistroCompras(const std::string& carpeta);
    ~RegistroCompras();

    ListadoCompras listar(uint32_t versionConocida) const;

    // Lanzan std::invalid_argument si falta algo, la OC ya está cargada o no existe.
    Compra crear(const Compra& compra, const std::vector<uint8_t>& pdf, const std::string& usuario);
    Compra actualizar(const Compra& compra);
    Compra eliminar(uint32_t id);
    std::vector<uint8_t> leerPdf(uint32_t id, Compra& compra) const;
};

#endif
