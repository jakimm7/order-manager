#ifndef VENDEDORES_H
#define VENDEDORES_H

#include <string>
#include <vector>

constexpr int SIN_NUMERO = -1;

struct Vendedor {
    // Lo que se guarda en el pedido y se muestra en el tablero (ej. "PA").
    std::string iniciales;

    std::string nombre;

    // Número con el que figura en las notas de pedido ("VENDEDOR: 5"). SIN_NUMERO si todavía no
    // se sabe: en ese caso hay que elegirlo a mano al cargar la nota.
    int numeroEnNota;
};

/*
 * Lista fija de vendedores. Para agregar o cambiar uno, editar la tabla en vendedores.cpp y
 * volver a compilar (el servidor y la carga).
 * */
namespace vendedores {

// En el orden en que se muestran en la lista de la carga.
const std::vector<Vendedor>& todos();

// El vendedor con esas iniciales, o nullptr.
const Vendedor* porIniciales(const std::string& iniciales);

// El vendedor que figura con ese número en las notas ("5", "05"), o nullptr.
const Vendedor* porNumeroEnNota(const std::string& numero);

// Lleva un valor (iniciales, número de la nota o nombre) a las iniciales del vendedor. Si no
// es ninguno de la lista, lo devuelve limpio (mayúsculas, sin espacios de más) tal cual.
std::string normalizar(const std::string& valor);

// "PA · Pablo Amato", o el valor tal cual si no está en la lista.
std::string descripcion(const std::string& iniciales);

}  // namespace vendedores

#endif
