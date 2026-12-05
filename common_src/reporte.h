#ifndef REPORTE_H
#define REPORTE_H

#include <cstdint>
#include <map>
#include <string>
#include <vector>

/*
 * Reporte de pedidos (botón del administrador): por cada pedido en pantalla se escribe qué le
 * falta (PENDIENTES) y cuándo se estima entregarlo. Lo guarda el servidor (en pedidos.db) para
 * que el próximo reporte arranque con lo último escrito.
 *
 * Viajan como texto, un pedido por renglón: "<id>\t<pendientes>\t<fecha estimada>", con los
 * saltos de línea, tabulaciones y barras invertidas escritos como \n, \t y \\.
 * */
struct DatoReporte {
    std::string pendientes;      // puede tener varios renglones
    std::string fechaEstimada;   // texto libre ("15/12/2026", "la semana que viene")

    bool vacio() const { return pendientes.empty() && fechaEstimada.empty(); }
    bool operator==(const DatoReporte& otro) const {
        return pendientes == otro.pendientes && fechaEstimada == otro.fechaEstimada;
    }
    bool operator!=(const DatoReporte& otro) const { return !(*this == otro); }
};

namespace reporte {

constexpr size_t LARGO_MAXIMO_PENDIENTES = 1000;
constexpr size_t LARGO_MAXIMO_FECHA = 60;
// De a cuántos pedidos se piden los datos (para que la respuesta entre en un mensaje).
constexpr size_t PEDIDOS_POR_CONSULTA = 25;

std::string escapar(const std::string& texto);
std::string desescapar(const std::string& texto);

std::string serializar(const std::map<uint32_t, DatoReporte>& datos);
std::map<uint32_t, DatoReporte> parsear(const std::string& texto);

// "1,5,23" <-> ids.
std::string listaIds(const std::vector<uint32_t>& ids);
std::vector<uint32_t> idsDe(const std::string& texto);

// Recorta a los largos máximos (sin cortar un carácter UTF-8 por la mitad) y saca los
// espacios de más de las puntas.
DatoReporte limpiar(const DatoReporte& dato);

}  // namespace reporte

#endif
