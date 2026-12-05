#ifndef ARCHIVO_NOTAS_H
#define ARCHIVO_NOTAS_H

#include <cstdint>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

/*
 * PDFs de las notas de pedido, en la carpeta "notas" junto al archivo de pedidos: uno por
 * pedido, con el id del pedido como nombre ("notas/12.pdf").
 *
 * No es thread-safe: lo usa RegistroPedidos con su mutex tomado.
 * */
class ArchivoNotas {
private:
    std::filesystem::path carpeta;

    std::filesystem::path rutaDe(uint32_t id) const;

public:
    // `rutaPedidos`: el archivo de pedidos (UTF-8). La carpeta se crea al guardar la primera.
    // `subcarpeta`: "notas" para las notas de pedido, "pdf_facturas" para las facturas.
    explicit ArchivoNotas(const std::string& rutaPedidos, const std::string& subcarpeta = "notas");

    // Ids de los pedidos que tienen nota guardada.
    std::set<uint32_t> guardadas() const;

    bool existe(uint32_t id) const;

    // Guarda (o reemplaza) la nota. Lanza std::runtime_error si no puede escribirla.
    void guardar(uint32_t id, const std::vector<uint8_t>& datos) const;

    // Lanza std::runtime_error si no está o no se puede leer.
    std::vector<uint8_t> leer(uint32_t id) const;

    // Borra la nota si existe. No lanza.
    void eliminar(uint32_t id) const;

    // Carpeta, para los mensajes.
    std::string descripcion() const;
};

#endif
