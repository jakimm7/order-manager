#ifndef PLATAFORMA_H
#define PLATAFORMA_H

#include <string>
#include <vector>

namespace plataforma {

// En Windows pone la consola en UTF-8 (entrada y salida) para que se vean bien las tildes.
// En Linux no hace nada.
void configurarConsola();

// Argumentos del programa en UTF-8. En Windows `argv` viene en la página de códigos local
// (una ruta con tildes llegaría mal), así que se leen de nuevo como UTF-16 y se convierten.
std::vector<std::string> argumentos(int argc, char* argv[]);

}  // namespace plataforma

#endif
