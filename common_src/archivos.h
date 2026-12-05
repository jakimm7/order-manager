#ifndef ARCHIVOS_H
#define ARCHIVOS_H

#include <filesystem>
#include <string>

namespace archivos {

// Convierte una ruta UTF-8 a std::filesystem::path. En Windows, abrir un archivo con un
// std::string usa la página de códigos local y falla con tildes o eñes en la ruta; con un
// path construido desde UTF-8 funciona en ambos sistemas.
std::filesystem::path ruta(const std::string& rutaUtf8);

// Indica si la ruta termina con la extensión dada (sin distinguir mayúsculas, ej: ".pdf").
bool tieneExtension(const std::string& rutaUtf8, const std::string& extension);

// Pone `temporal` en lugar de `destino` (renombrándolo). En carpetas de OneDrive / Dropbox o con
// el antivirus revisando el archivo, Windows a veces lo tiene tomado un momento ("Permission
// denied"): se reintenta durante unos segundos y, si sigue sin poder renombrar, se copia el
// contenido encima. Devuelve el error del último intento (vacío si salió bien).
std::error_code reemplazar(const std::filesystem::path& temporal,
                           const std::filesystem::path& destino);

}  // namespace archivos

#endif
