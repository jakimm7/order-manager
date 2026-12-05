#include "vendedores.h"

#include "texto.h"

#define LARGO_MAXIMO_NUMERO 6

namespace vendedores {

const std::vector<Vendedor>& todos() {
    static const std::vector<Vendedor> LISTA = {
            {"PA", "Pablo Amato", 5},
            {"PZ", "Paulo Zalazar", 22},
            {"MB", "Mariana Bergonselli", 21},
            {"MZ", "Micaela Zalazar", 23},
            {"NZ", "Nicolas Zalazar", 16},
            {"SJ", "Santiago Jakim", 28},
            {"LG", "Lucas Giraud", 25},
            {"GL", "Gabriela Lareu", 27},
            {"RC", "Ricardo Castillo", 1},
            {"MV", "Maria Victoria", 7},
            {"W", "Walter", 6},
            {"FT", "Franco Trabucci", 11},
            {"MM", "Matias Marzano", 8},
            {"FR", "FERRECENTRO", 3},
            {"VD", "Vanesa Dome", SIN_NUMERO},  // número en las notas: a confirmar
    };
    return LISTA;
}

const Vendedor* porIniciales(const std::string& iniciales) {
    std::string buscadas = texto::normalizar(iniciales);
    for (const Vendedor& vendedor: todos()) {
        if (vendedor.iniciales == buscadas) {
            return &vendedor;
        }
    }
    return nullptr;
}

const Vendedor* porNumeroEnNota(const std::string& numero) {
    std::string limpio = texto::recortar(numero);
    if (!texto::esNumero(limpio) || limpio.size() > LARGO_MAXIMO_NUMERO) {
        return nullptr;
    }
    int valor = std::stoi(limpio);
    for (const Vendedor& vendedor: todos()) {
        if (vendedor.numeroEnNota == valor) {
            return &vendedor;
        }
    }
    return nullptr;
}

std::string normalizar(const std::string& valor) {
    std::string limpio = texto::normalizar(valor);
    if (limpio.empty()) {
        return limpio;
    }
    if (const Vendedor* vendedor = porIniciales(limpio)) {
        return vendedor->iniciales;
    }
    if (const Vendedor* vendedor = porNumeroEnNota(limpio)) {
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
    const Vendedor* vendedor = porIniciales(iniciales);
    return vendedor != nullptr ? vendedor->iniciales + " · " + vendedor->nombre : iniciales;
}

}  // namespace vendedores
