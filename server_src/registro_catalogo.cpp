#include "registro_catalogo.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>

#include "../common_src/archivos.h"

#define NOMBRE_ARCHIVO "catalogo.db"
#define TAMANIO_MAXIMO 60000  // tiene que entrar en un string del protocolo

RegistroCatalogo::RegistroCatalogo(const std::string& carpeta):
        ruta((std::filesystem::u8path(carpeta) / NOMBRE_ARCHIVO).u8string()) {
    std::ifstream archivo(archivos::ruta(ruta), std::ios::binary);
    if (!archivo.is_open()) {
        catalogo::establecer(Catalogo{});
        return;
    }
    std::string contenido((std::istreambuf_iterator<char>(archivo)),
                          std::istreambuf_iterator<char>());
    try {
        catalogo::establecer(catalogo::desdeTexto(contenido));
    } catch (const std::invalid_argument& e) {
        throw std::runtime_error(ruta + ": " + e.what());
    }
}

std::string RegistroCatalogo::texto() const {
    std::lock_guard<std::mutex> lock(mutex);
    return catalogo::aTexto(catalogo::actual());
}

void RegistroCatalogo::guardar(const std::string& texto) {
    std::lock_guard<std::mutex> lock(mutex);
    Catalogo nuevo = catalogo::desdeTexto(texto);
    std::string contenido = catalogo::aTexto(nuevo);
    if (contenido.size() > TAMANIO_MAXIMO) {
        throw std::invalid_argument("El catálogo es demasiado grande.");
    }
    std::filesystem::path destino = archivos::ruta(ruta);
    std::filesystem::path temporal = destino;
    temporal += ".tmp";
    {
        std::ofstream archivo(temporal, std::ios::trunc | std::ios::binary);
        archivo << contenido;
        archivo.flush();
        if (!archivo.good()) {
            throw std::runtime_error("No se pudo escribir " + ruta + ".tmp");
        }
    }
    std::error_code error = archivos::reemplazar(temporal, destino);
    if (error) {
        throw std::runtime_error("No se pudo reemplazar " + ruta + ": " + error.message());
    }
    catalogo::establecer(nuevo);
}
