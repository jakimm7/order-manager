#include "archivo_notas.h"

#include <fstream>
#include <iterator>
#include <stdexcept>
#include <system_error>

#include "../common_src/archivos.h"
#include "../common_src/texto.h"

#define EXTENSION ".pdf"

namespace fs = std::filesystem;

ArchivoNotas::ArchivoNotas(const std::string& rutaPedidos, const std::string& subcarpeta):
        carpeta(archivos::ruta(rutaPedidos).parent_path() / fs::u8path(subcarpeta)) {}

fs::path ArchivoNotas::rutaDe(uint32_t id) const {
    return carpeta / (std::to_string(id) + EXTENSION);
}

std::set<uint32_t> ArchivoNotas::guardadas() const {
    std::set<uint32_t> ids;
    std::error_code error;
    for (const fs::directory_entry& entrada: fs::directory_iterator(carpeta, error)) {
        std::string base = entrada.path().stem().u8string();
        if (entrada.path().extension() == EXTENSION && texto::esNumero(base) &&
            base.size() <= 9) {
            ids.insert(static_cast<uint32_t>(std::stoul(base)));
        }
    }
    return ids;
}

bool ArchivoNotas::existe(uint32_t id) const {
    std::error_code error;
    return fs::exists(rutaDe(id), error);
}

void ArchivoNotas::guardar(uint32_t id, const std::vector<uint8_t>& datos) const {
    std::error_code error;
    fs::create_directories(carpeta, error);
    fs::path destino = rutaDe(id);
    fs::path temporal = destino;
    temporal += ".tmp";
    {
        std::ofstream archivo(temporal, std::ios::binary | std::ios::trunc);
        if (!archivo.is_open()) {
            throw std::runtime_error("No se pudo guardar la nota en " + descripcion() + ".");
        }
        archivo.write(reinterpret_cast<const char*>(datos.data()),
                      static_cast<std::streamsize>(datos.size()));
        archivo.flush();
        if (!archivo.good()) {
            throw std::runtime_error("Error al escribir la nota en " + descripcion() + ".");
        }
    }
    error = archivos::reemplazar(temporal, destino);
    if (error) {
        fs::remove(temporal, error);
        throw std::runtime_error("No se pudo guardar la nota en " + descripcion() + ".");
    }
}

std::vector<uint8_t> ArchivoNotas::leer(uint32_t id) const {
    std::ifstream archivo(rutaDe(id), std::ios::binary);
    if (!archivo.is_open()) {
        throw std::runtime_error("No se encontró el PDF de la nota en " + descripcion() + ".");
    }
    std::vector<uint8_t> datos((std::istreambuf_iterator<char>(archivo)),
                               std::istreambuf_iterator<char>());
    return datos;
}

void ArchivoNotas::eliminar(uint32_t id) const {
    std::error_code error;
    fs::remove(rutaDe(id), error);
}

std::string ArchivoNotas::descripcion() const { return carpeta.u8string(); }
