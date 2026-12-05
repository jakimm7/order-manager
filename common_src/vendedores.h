#ifndef VENDEDORES_H
#define VENDEDORES_H

#include <optional>
#include <string>
#include <vector>

#include "catalogo.h"

/*
 * Los vendedores del catálogo (ver catalogo.h): los carga el administrador desde el programa.
 * */
namespace vendedores {

// En el orden en que se muestran en la lista de la carga.
std::vector<Vendedor> todos();

// El vendedor con esas iniciales, si está en la lista.
std::optional<Vendedor> porIniciales(const std::string& iniciales);

// El vendedor que figura con ese número en las notas ("5", "05"), si está en la lista.
std::optional<Vendedor> porNumeroEnNota(const std::string& numero);

// Lleva un valor (iniciales, número de la nota o nombre) a las iniciales del vendedor. Si no
// es ninguno de la lista, lo devuelve limpio (mayúsculas, sin espacios de más) tal cual.
std::string normalizar(const std::string& valor);

// "JP · Juan Pérez", o el valor tal cual si no está en la lista.
std::string descripcion(const std::string& iniciales);

}  // namespace vendedores

#endif
