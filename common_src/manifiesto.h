#ifndef MANIFIESTO_H
#define MANIFIESTO_H

#include <cstdint>
#include <string>
#include <vector>

/*
 * Lista de archivos del programa que reparte el servidor (ver actualizacion.h).
 * */

namespace actualizacion {

constexpr uint8_t OP_MANIFIESTO = 0x01;
constexpr uint8_t OP_ARCHIVO = 0x02;

// Tamaño máximo de un archivo del programa.
constexpr uint32_t TAMANIO_MAXIMO = 300u * 1024u * 1024u;

struct ArchivoPrograma {
    std::string nombre;  // ruta relativa con '/', p. ej. "platforms/qwindows.dll"
    uint32_t tamanio = 0;
    uint64_t hash = 0;
};

struct Manifiesto {
    std::string version;  // contenido de version.txt; vacío si el servidor no tiene versión
    std::vector<ArchivoPrograma> archivos;
};

}  // namespace actualizacion

// Qué pidió el cliente al conectarse.
enum class TipoConexion { Pedidos, Actualizacion };

#endif
