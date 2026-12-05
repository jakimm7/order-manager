#include "red.h"

#include "liberror.h"

namespace red {

#ifdef _WIN32

const descriptor_socket DESCRIPTOR_INVALIDO = INVALID_SOCKET;

namespace {

// Objeto estático: WSAStartup al construirse, WSACleanup al terminar el programa.
class Winsock {
public:
    Winsock() {
        WSADATA datos;
        int error = WSAStartup(MAKEWORD(2, 2), &datos);
        if (error != 0) {
            throw LibError(error, "No se pudo iniciar la red de Windows (WSAStartup): ");
        }
    }

    ~Winsock() { WSACleanup(); }

    Winsock(const Winsock&) = delete;
    Winsock& operator=(const Winsock&) = delete;
};

}  // namespace

void inicializar() { static Winsock winsock; }

int ultimoError() { return WSAGetLastError(); }

int cerrar(descriptor_socket descriptor) { return closesocket(descriptor); }

bool esTiempoAgotado(int error) { return error == WSAETIMEDOUT || error == WSAEWOULDBLOCK; }

bool esCierreDelOtroExtremo(int error) {
    return error == WSAECONNRESET || error == WSAECONNABORTED || error == WSAESHUTDOWN;
}

#else

const descriptor_socket DESCRIPTOR_INVALIDO = -1;

void inicializar() {}

int ultimoError() { return errno; }

int cerrar(descriptor_socket descriptor) { return ::close(descriptor); }

bool esCierreDelOtroExtremo(int error) { return error == EPIPE; }

bool esTiempoAgotado(int error) { return error == EAGAIN || error == EWOULDBLOCK; }

#endif

}  // namespace red
