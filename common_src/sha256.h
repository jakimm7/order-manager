#ifndef SHA256_H
#define SHA256_H

#include <string>

// SHA-256 de `datos`, en hexadecimal (64 caracteres). Para guardar las contraseñas sin
// guardarlas en claro (ver usuarios en el servidor).
std::string sha256Hex(const std::string& datos);

#endif
