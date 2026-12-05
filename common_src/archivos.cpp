#include "archivos.h"

#include <chrono>
#include <thread>

#include "texto.h"

namespace archivos {

std::filesystem::path ruta(const std::string& rutaUtf8) {
    // u8path está deprecado en C++20 pero es la forma portable de hacerlo en C++17.
    return std::filesystem::u8path(rutaUtf8);
}

bool tieneExtension(const std::string& rutaUtf8, const std::string& extension) {
    return rutaUtf8.size() >= extension.size() &&
           texto::mayusculas(rutaUtf8.substr(rutaUtf8.size() - extension.size())) ==
                   texto::mayusculas(extension);
}

std::error_code reemplazar(const std::filesystem::path& temporal,
                           const std::filesystem::path& destino) {
    constexpr int INTENTOS = 30;
    constexpr auto ESPERA = std::chrono::milliseconds(100);
    std::error_code error;
    for (int i = 0; i < INTENTOS; ++i) {
        std::filesystem::rename(temporal, destino, error);
        if (!error) {
            return error;
        }
        std::this_thread::sleep_for(ESPERA);
    }
    // No se pudo renombrar: escribir encima (alcanza con que el archivo se pueda escribir).
    std::error_code copia;
    std::filesystem::copy_file(temporal, destino,
                               std::filesystem::copy_options::overwrite_existing, copia);
    if (!copia) {
        std::error_code ignorado;
        std::filesystem::remove(temporal, ignorado);
        return copia;
    }
    return error;
}

}  // namespace archivos
