#ifndef CATALOGO_H
#define CATALOGO_H

#include <string>
#include <vector>

constexpr int SIN_NUMERO = -1;

// Una empresa que factura (una pestaña de facturas por empresa).
struct Empresa {
    // Como figura en las facturas ("EMPRESA EJEMPLO S.R.L.").
    std::string nombre;

    // Nombre corto, para el título de la pestaña ("Ejemplo" -> "Facturas Ejemplo").
    std::string titulo;
};

struct Vendedor {
    // Lo que se guarda en el pedido y se muestra en el tablero (ej. "JP").
    std::string iniciales;

    std::string nombre;

    // Número con el que figura en las notas de pedido ("VENDEDOR: 5"). SIN_NUMERO si no se
    // sabe: en ese caso hay que elegirlo a mano al cargar la nota.
    int numeroEnNota = SIN_NUMERO;

    // En las facturas, su solapa está siempre, aunque en el mes no tenga ninguna.
    bool solapaFija = false;
};

// Otro nombre (apodo) de una misma persona en los rankings de armadores y repartidores.
struct Apodo {
    std::string apodo;   // como lo escriben a veces ("Juancito")
    std::string nombre;  // con el que se lo cuenta ("Juan")
};

// Datos propios de cada instalación: no están en el código. Los carga el administrador la
// primera vez (asistente inicial) y los cambia desde la pestaña Configuración. Los guarda el
// servidor (catalogo.db, junto a pedidos.db) y los programas lo piden al entrar.
struct Catalogo {
    std::vector<Empresa> empresas;
    std::vector<Vendedor> vendedores;
    std::vector<Apodo> apodos;
};

namespace catalogo {

// Formato de texto (el del archivo y el que viaja por la red), una línea por dato y campos
// separados por tabulaciones:
//     # gestor-catalogo v1
//     empresa <nombre> <titulo>
//     vendedor <iniciales> <nombre> <número en la nota o vacío> <solapa fija: 0/1>
//     apodo <apodo> <nombre>
std::string aTexto(const Catalogo& catalogo);

// Lanza std::invalid_argument (con un mensaje para mostrar) si el texto o los datos no son
// válidos (ver validar).
Catalogo desdeTexto(const std::string& texto);

// Deja los datos limpios (sin espacios de más, iniciales en mayúsculas) y lanza
// std::invalid_argument si falta algo, hay repetidos o hay tabulaciones o saltos de línea.
void validar(Catalogo& catalogo);

// El catálogo que usa este programa. Se puede llamar desde varios hilos.
void establecer(const Catalogo& catalogo);
Catalogo actual();

// Si `clave` (minúsculas, sin acentos) es el apodo de alguien, la clave de su nombre; si no,
// `clave` tal cual. Usa el catálogo vigente (sin copiarlo).
std::string nombreDeApodo(const std::string& clave);

// Minúsculas, sin acentos y con un solo espacio entre palabras ("  Juán  Pérez" ->
// "juan perez"): la forma en que se comparan los nombres de personas.
std::string claveDePersona(const std::string& nombre);

// Para los ajustes de cada pestaña de empresa: el título en minúsculas, sin acentos ni
// espacios ("Ejemplo Sur" -> "ejemplosur").
std::string claveEmpresa(const Empresa& empresa);

}  // namespace catalogo

#endif
