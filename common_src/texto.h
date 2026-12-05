#ifndef TEXTO_H
#define TEXTO_H

#include <string>

namespace texto {

// Quita espacios, tabs y saltos de línea al principio y al final.
std::string recortar(const std::string& s);

// Pasa a mayúsculas los caracteres ASCII.
std::string mayusculas(std::string s);

// Recorta, colapsa espacios internos repetidos y pasa a mayúsculas.
// Se usa para que la misma razón social escrita distinto se agrupe junta.
std::string normalizar(const std::string& s);

// Reemplaza tabs y saltos de línea por espacios (para el archivo de persistencia).
std::string sinSeparadores(std::string s);

// Indica si `s` contiene `prefijo` al comienzo de alguna palabra (ej: "REMERAS" contiene
// "REMERA", pero "SOBRETODO" no contiene "TODO").
bool contieneInicioDePalabra(const std::string& s, const std::string& prefijo);

// Indica si `s` es no vacío y sólo tiene dígitos.
bool esNumero(const std::string& s);

// Completa con espacios a la derecha hasta `ancho` caracteres visibles. A diferencia de
// std::setw, cuenta caracteres UTF-8 y no bytes ("Código" ocupa 6, no 7).
std::string columna(const std::string& s, size_t ancho);

// "1 pedido", "2 pedidos".
std::string plural(size_t cantidad, const std::string& singular, const std::string& plural);

// Razón social para comparar: mayúsculas sin acentos y sólo letras y números ("Cliente
// Ejemplo S.A." y "CLIENTE EJEMPLO S A" dan "CLIENTEEJEMPLOSA").
std::string claveRazonSocial(const std::string& s);

}  // namespace texto

#endif
