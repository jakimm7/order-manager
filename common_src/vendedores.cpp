#include "vendedores.h"

#include "texto.h"

#define LARGO_MAXIMO_NUMERO 6

namespace vendedores {

std::vector<Vendedor> todos() { return catalogo::actual().vendedores; }

std::optional<Vendedor> porIniciales(const std::string& iniciales) {
    std::string buscadas = texto::normalizar(iniciales);
    for (const Vendedor& vendedor: todos()) {
        if (vendedor.iniciales == buscadas) {
            return vendedor;
        }
    }
    return std::nullopt;
}

std::optional<Vendedor> porNumeroEnNota(const std::string& numero) {
    std::string limpio = texto::recortar(numero);
    if (!texto::esNumero(limpio) || limpio.size() > LARGO_MAXIMO_NUMERO) {
        return std::nullopt;
    }
    int valor = std::stoi(limpio);
    for (const Vendedor& vendedor: todos()) {
        if (vendedor.numeroEnNota == valor) {
            return vendedor;
        }
    }
    return std::nullopt;
}

std::string normalizar(const std::string& valor) {
    std::string limpio = texto::normalizar(valor);
    if (limpio.empty()) {
        return limpio;
    }
    if (auto vendedor = porIniciales(limpio)) {
        return vendedor->iniciales;
    }
    if (auto vendedor = porNumeroEnNota(limpio)) {
        return vendedor->iniciales;
    }
    for (const Vendedor& vendedor: todos()) {
        if (texto::normalizar(vendedor.nombre) == limpio) {
            return vendedor.iniciales;
        }
    }
    return limpio;
}

std::string descripcion(const std::string& iniciales) {
    auto vendedor = porIniciales(iniciales);
    return vendedor ? vendedor->iniciales + " · " + vendedor->nombre : iniciales;
}

}  // namespace vendedores
