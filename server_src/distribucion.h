#ifndef DISTRIBUCION_H
#define DISTRIBUCION_H

#include <cstdint>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "../common_src/manifiesto.h"

/*
 * Archivos del programa que el servidor reparte a las demás PCs: los de su propia carpeta
 * (donde está pedidos.db), salvo los datos (pedidos, notas, respaldos, IP guardada) y los
 * .bat. La versión es el contenido de version.txt, que escribe empaquetar.sh.
 *
 * Thread-safe: la usan varios ManejadorCliente a la vez.
 * */
class Distribucion {
private:
    struct EnCache {
        uintmax_t tamanio = 0;
        std::filesystem::file_time_type modificado;
        uint64_t hash = 0;
    };

    const std::filesystem::path carpeta;
    mutable std::mutex mutex;
    // Hash de cada archivo, para no recalcularlo si no cambió.
    mutable std::map<std::string, EnCache> cache;

public:
    explicit Distribucion(std::filesystem::path carpeta);

    // Si `nombre` (relativo, con '/') es parte del programa y no un dato.
    static bool seReparte(const std::string& nombre);

    actualizacion::Manifiesto manifiesto() const;

    // Contenido de un archivo del manifiesto. Lanza std::invalid_argument si no es parte del
    // programa y std::runtime_error si no se puede leer.
    std::vector<uint8_t> leer(const std::string& nombre) const;
};

#endif
