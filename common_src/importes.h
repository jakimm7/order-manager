#ifndef IMPORTES_H
#define IMPORTES_H

#include <cstdint>
#include <optional>
#include <string>

/*
 * Importes en pesos, guardados en centavos (entero) para no arrastrar errores de redondeo.
 * */
namespace importes {

// Monto que no se conoce (pedidos cargados antes de que se guardara, o sin el dato).
constexpr int64_t SIN_MONTO = -1;

// "53,616.00", "53.616,00", "$ 53616", "53616,5" -> centavos. Acepta los dos formatos: el
// último separador seguido de 1 o 2 dígitos es el decimal; los demás son de miles.
// Vacío o inválido -> std::nullopt.
std::optional<int64_t> parsear(const std::string& texto);

// 5361600 -> "$ 53.616,00" (formato argentino). SIN_MONTO -> "".
std::string formatear(int64_t centavos);

// Versión corta para gráficos: "$ 53,6 mil", "$ 1,25 M". SIN_MONTO -> "".
std::string formatearCorto(int64_t centavos);

}  // namespace importes

#endif
