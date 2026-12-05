#ifndef BITACORA_H
#define BITACORA_H

#include <string>

// Mensajes del servidor por salida estándar, con hora. Se puede llamar desde varios hilos.
namespace bitacora {

void anotar(const std::string& mensaje);

}  // namespace bitacora

#endif
