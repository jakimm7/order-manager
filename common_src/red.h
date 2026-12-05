#ifndef RED_H
#define RED_H

/*
 * Diferencias entre sockets POSIX (Linux) y Winsock (Windows), para que socket.cpp y
 * resolver.cpp sean los mismos en ambos sistemas. Sólo se incluye desde archivos .cpp.
 * */

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#include <cerrno>

#include "socket.h"

// Linux necesita MSG_NOSIGNAL para que un send a un socket cerrado no mate al proceso con
// SIGPIPE. Windows no tiene SIGPIPE.
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

namespace red {

// Valor de un descriptor inválido (-1 en Linux, INVALID_SOCKET en Windows).
extern const descriptor_socket DESCRIPTOR_INVALIDO;

// Inicializa la biblioteca de sockets. En Windows llama a WSAStartup una única vez (y a
// WSACleanup al terminar el programa). En Linux no hace nada.
void inicializar();

// Código del último error de sockets (errno en Linux, WSAGetLastError en Windows).
int ultimoError();

// Cierra el descriptor (close en Linux, closesocket en Windows).
int cerrar(descriptor_socket descriptor);

// Indica si el error de un send significa que el otro extremo cerró la conexión.
bool esCierreDelOtroExtremo(int error);

// Indica si el error de un recv/send es que se agotó el tiempo de espera (ver
// Socket::establecerTiempoDeEspera).
bool esTiempoAgotado(int error);

}  // namespace red

#endif
