#ifndef ACTUALIZACION_H
#define ACTUALIZACION_H

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "manifiesto.h"
#include "protocolo.h"

/*
 * Protocolo para repartir el programa: las PCs le piden al servidor (PC principal) la lista
 * de archivos del programa y bajan los que cambiaron.
 *
 * Es independiente del protocolo de pedidos y NO cambia entre versiones: así una PC con una
 * versión vieja siempre puede actualizarse.
 *
 *   Saludo: cliente "TACT" + u8 1; servidor responde lo mismo.
 *   0x01 manifiesto   -> string versión, u16 n, n × (string nombre, u32 tamaño, u64 hash)
 *   0x02 archivo nombre -> u8 status, string mensaje, u32 tamaño, bytes
 * */

namespace actualizacion {

// Hash FNV-1a de 64 bits del contenido del archivo. Lanza std::runtime_error si no se puede
// leer.
uint64_t hashArchivo(const std::filesystem::path& ruta);

// Contenido de version.txt en `carpeta` (sin espacios ni saltos de línea al final), o vacío.
std::string leerVersion(const std::filesystem::path& carpeta);

}  // namespace actualizacion

// Lado del cliente (actualizar.exe). El del servidor está en ProtocoloServer.
class ProtocoloActualizacion: public Protocolo {
public:
    using Protocolo::Protocolo;

    // Lanza ProtocoloIncompatibleError si del otro lado no hay un servidor que reparta el
    // programa (un servidor de una versión sin actualizaciones automáticas).
    void saludar();
    actualizacion::Manifiesto pedirManifiesto();
    // Lanza std::runtime_error con el mensaje del servidor si no lo pudo mandar.
    std::vector<uint8_t> pedirArchivo(const std::string& nombre);
};

#endif
