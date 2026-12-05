#include "actualizacion.h"

#include <fstream>
#include <stdexcept>
#include <utility>

#include "texto.h"

#define STATUS_EXITO 0

namespace actualizacion {

uint64_t hashArchivo(const std::filesystem::path& ruta) {
    std::ifstream archivo(ruta, std::ios::binary);
    if (!archivo.is_open()) {
        throw std::runtime_error("No se pudo leer " + ruta.u8string());
    }
    uint64_t hash = 14695981039346656037ull;
    std::vector<char> bloque(1 << 16);
    while (archivo) {
        archivo.read(bloque.data(), static_cast<std::streamsize>(bloque.size()));
        std::streamsize leidos = archivo.gcount();
        for (std::streamsize i = 0; i < leidos; ++i) {
            hash ^= static_cast<uint8_t>(bloque[static_cast<size_t>(i)]);
            hash *= 1099511628211ull;
        }
    }
    return hash;
}

std::string leerVersion(const std::filesystem::path& carpeta) {
    std::ifstream archivo(carpeta / "version.txt", std::ios::binary);
    std::string version;
    if (archivo.is_open()) {
        std::getline(archivo, version);
    }
    return texto::recortar(version);
}

}  // namespace actualizacion

void ProtocoloActualizacion::saludar() {
    enviarExacto(MARCA_ACTUALIZACION, LARGO_MARCA_ACTUALIZACION);
    enviarCadena1Byte(VERSION_ACTUALIZACION);
    char marca[LARGO_MARCA_ACTUALIZACION];
    uint8_t version = 0;
    try {
        recibirExacto(marca, LARGO_MARCA_ACTUALIZACION);
        version = leerCadena1Byte();
    } catch (const ConexionCerradaError&) {
        throw ProtocoloIncompatibleError("el servidor no reparte actualizaciones (versión anterior)");
    }
    if (std::string(marca, LARGO_MARCA_ACTUALIZACION) != MARCA_ACTUALIZACION ||
        version != VERSION_ACTUALIZACION) {
        throw ProtocoloIncompatibleError("el servidor no reparte actualizaciones");
    }
}

actualizacion::Manifiesto ProtocoloActualizacion::pedirManifiesto() {
    enviarCadena1Byte(actualizacion::OP_MANIFIESTO);
    actualizacion::Manifiesto manifiesto;
    manifiesto.version = leerString();
    uint16_t cantidad = leerCadena2Bytes();
    manifiesto.archivos.reserve(cantidad);
    for (uint16_t i = 0; i < cantidad; ++i) {
        actualizacion::ArchivoPrograma archivo;
        archivo.nombre = leerString();
        archivo.tamanio = leerCadena4Bytes();
        archivo.hash = leerCadena8Bytes();
        manifiesto.archivos.push_back(std::move(archivo));
    }
    return manifiesto;
}

std::vector<uint8_t> ProtocoloActualizacion::pedirArchivo(const std::string& nombre) {
    enviarCadena1Byte(actualizacion::OP_ARCHIVO);
    enviarString(nombre);
    bool exito = leerCadena1Byte() == STATUS_EXITO;
    std::string mensaje = leerString();
    uint32_t tamanio = leerCadena4Bytes();
    if (tamanio > actualizacion::TAMANIO_MAXIMO) {
        throw std::runtime_error("Archivo demasiado grande: " + nombre);
    }
    std::vector<uint8_t> datos(tamanio);
    if (tamanio > 0) {
        recibirExacto(datos.data(), tamanio);
    }
    if (!exito) {
        throw std::runtime_error(mensaje);
    }
    return datos;
}

