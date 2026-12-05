#ifndef FECHA_H
#define FECHA_H

#include <optional>
#include <string>

namespace fecha {

// Fecha de hoy en formato dd/mm/aaaa (hora local).
std::string hoy();

// Valida una fecha dd/mm/aaaa (acepta d/m/aaaa) y la devuelve con dos dígitos en día y mes.
// Devuelve nada si el formato es inválido o la fecha no existe (ej: 31/02/2026).
std::optional<std::string> normalizar(const std::string& texto);

// Clave "aaaammdd" de una fecha dd/mm/aaaa ya normalizada, para compararlas como texto.
std::string clave(const std::string& ddmmaaaa);

}  // namespace fecha

#endif
