#include "socket.h"

#include <stdexcept>

#include <assert.h>
#include <stdio.h>
#include <string.h>

#ifndef _WIN32
#include <sys/time.h>
#endif

#include "liberror.h"
#include "red.h"
#include "resolver.h"

#define STREAM_SEND_CLOSED 0x01
#define STREAM_RECV_CLOSED 0x02
#define STREAM_BOTH_CLOSED 0x03
#define STREAM_BOTH_OPEN 0x00


namespace {

/*
 * Sin esto, cada pedido o respuesta (que se manda en varios pedacitos) queda frenada por el
 * algoritmo de Nagle esperando el "acuse de recibo demorado" del otro lado: en Windows son
 * 200 ms por mensaje, y crear + subir la nota + listar sumaba más de un segundo. Con
 * TCP_NODELAY cada pedacito sale apenas se escribe.
 * */
void sinDemora(descriptor_socket skt) {
    int activado = 1;
    setsockopt(skt, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&activado),
               sizeof(activado));
}

}  // namespace

Socket::Socket(const char* hostname, const char* servname) {
    Resolver resolver(hostname, servname, false);

    int s = -1;
    descriptor_socket skt = red::DESCRIPTOR_INVALIDO;
    this->closed = true;
    this->stream_status = STREAM_BOTH_CLOSED;

    /*
     * Por cada dirección obtenida tenemos que ver cual es realmente funcional.
     * `getaddrinfo` puede darnos direcciones IP validas pero que apuntan
     * a servidores que no están activos (`getaddrinfo` simplemente no
     * lo puede saber).
     *
     * Es responsabilidad nuestra probar cada una de ellas hasta encontrar
     * una que funcione.
     * */
    while (resolver.has_next()) {
        struct addrinfo* addr = resolver.next();

        /* Cerramos el socket si nos quedo abierto de la iteración
         * anterior
         * */
        if (skt != red::DESCRIPTOR_INVALIDO)
            red::cerrar(skt);

        /*
         * Con esta llamada creamos/obtenemos un socket.
         * */
        skt = socket(addr->ai_family, addr->ai_socktype, addr->ai_protocol);
        if (skt == red::DESCRIPTOR_INVALIDO) {
            continue;
        }

        /* Intentamos conectarnos al servidor cuya dirección
         * fue dada por `getaddrinfo`
         *
         * Esta operación es **bloqueante** lo que significa que el programa
         * va a detenerse unos momentos hasta poder conectarse al server
         * o detectar y notificar de un error.
         * */
        s = connect(skt, addr->ai_addr, addr->ai_addrlen);
        if (s == -1) {
            continue;
        }

        /*
         * Conexión exitosa!
         * */
        sinDemora(skt);
        this->closed = false;
        this->stream_status = STREAM_BOTH_OPEN;
        this->skt = skt;
        return;
    }

    /*
     * Si terminamos el while-loop es por que no nos pudimos
     * conectar.
     * */
    int saved_errno = red::ultimoError();

    /*
     * Si el `skt` es -1 es por q (1) no entramos nunca al for-loop
     * o (2) la ultima llamada `socket` fallo y retorno -1.
     * En ambos casos no debemos cerrar ningun socket.
     *
     * Si en cambio `skt` es distinto de -1 significa q tenemos
     * un socket abierto.
     * */
    if (skt != red::DESCRIPTOR_INVALIDO)
        red::cerrar(skt);

    throw LibError(saved_errno, "No se pudo conectar con %s:%s: ",
                   (hostname ? hostname : ""), (servname ? servname : ""));
}

Socket::Socket(const char* servname) {
    Resolver resolver(nullptr, servname, true);

    int s = -1;
    descriptor_socket skt = red::DESCRIPTOR_INVALIDO;
    this->closed = true;
    this->stream_status = STREAM_BOTH_CLOSED;
    while (resolver.has_next()) {
        struct addrinfo* addr = resolver.next();

        if (skt != red::DESCRIPTOR_INVALIDO)
            red::cerrar(skt);

        skt = socket(addr->ai_family, addr->ai_socktype, addr->ai_protocol);
        if (skt == red::DESCRIPTOR_INVALIDO) {
            continue;
        }

        /*
         * Configuramos al socket para q no falle si la dirección local
         * en la que queremos levantar el servidor (con el bind)
         * "estuvo ocupada hace poco".
         *
         * Nota el uso del tiempo pasado: "estuvo ocupada hace poco".
         *
         * Cuando un servidor cualquiera bind'ea en una dirección/puerto
         * local, ese puerto queda en el estado LISTEN (o ESCUCHANDO).
         *
         * Ningún otro programa puede levantase y escuchar en ese puerto
         * "que esta siendo usado".
         *
         * Cuando dicho programa finaliza, podrías pensar q el puerto
         * queda libre, pero no.
         *
         * Queda en el estado WAIT, una especie de estado tipo
         * "estuvo ocupado hace poco".
         *
         * Recién luego de unos segundos el OS deja realmente libre el puerto.
         *
         * Por que? Long story short: el OS no sabe si hay paquetes de red
         * "aun viajando" hacia el puerto y prefiere reservar el puerto
         * para evitar q algún otro servidor desprevenido se levanta ahí
         * y se "morfe" paquetes destinados para el server anterior.
         *
         * Con SO_REUSEADDR le decimos al OS q "esta todo bien" si el
         * puerto aun esta en WAIT, y q nos debe dejar hacer un bind.
         *
         * De ahí el nombre "reuse address" o "SO_REUSEADDR".
         **/
        int optval = 1;
#ifdef _WIN32
        /*
         * En Windows no hace falta: el puerto no queda bloqueado en TIME_WAIT para un
         * nuevo bind, y SO_REUSEADDR tiene otro significado (permitiría que otro proceso
         * "robe" el puerto). Se usa SO_EXCLUSIVEADDRUSE, que impide justamente eso.
         * */
        s = setsockopt(skt, SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
                       reinterpret_cast<const char*>(&optval), sizeof(optval));
#else
        s = setsockopt(skt, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(optval));
#endif
        if (s == -1) {
            continue;
        }

        /*
         * Hacemos le bind: enlazamos el socket a una dirección local.
         * A diferencia de lo que hacemos en `Socket::init_for_connection`
         * que obtenemos una dirección de una máquina remota y nos conectamos
         * a ella, el resolver nos dará direcciones locales (véase el flag
         * `is_passive` de `Resolver`).
         *
         * Con `bind` asociaremos el socket a dicha dirección local
         * y con `listen` pondremos el socket a escuchar conexiones entrantes.
         * */
        s = bind(skt, addr->ai_addr, addr->ai_addrlen);
        if (s == -1) {
            continue;
        }

        /*
         * Ponemos el socket a escuchar. Ese 20 (podría ser otro valor)
         * indica cuantas conexiones a la espera de ser aceptadas se toleraran
         *
         * No tiene nada q ver con cuantas conexiones totales el server tendrá.
         * */
        s = listen(skt, 20);
        if (s == -1) {
            continue;
        }

        /*
         * Setup exitoso!
         * */
        this->closed = false;
        this->stream_status = STREAM_BOTH_OPEN;
        this->skt = skt;
        return;
    }

    int saved_errno = red::ultimoError();

    if (skt != red::DESCRIPTOR_INVALIDO)
        red::cerrar(skt);

    throw LibError(saved_errno, "No se pudo escuchar en el puerto %s: ",
                   (servname ? servname : ""));
}

Socket::Socket(Socket&& other) {
    /* Nos copiamos del otro socket... */
    this->skt = other.skt;
    this->closed = other.closed;
    this->stream_status = other.stream_status;

    /* ...pero luego le sacamos al otro socket
     * el ownership del recurso.
     * Efectivamente el ownership pasó de él
     * a nosotros: el ownership se movió.
     *
     * En el caso de `Socket` podemos marcar el file
     * descriptor del otro socket como invalido (-1)
     * y marcarlo como cerrado (closed).
     * De esa manera el destructor de `other` no
     * va a intentar cerrar el file descriptor.
     * */
    other.skt = red::DESCRIPTOR_INVALIDO;
    other.closed = true;
    other.stream_status = STREAM_BOTH_CLOSED;
}

Socket& Socket::operator=(Socket&& other) {
    /* Si el usuario hace algo como tratar de moverse
     * a si mismo (`skt = skt;`) simplemente no hacemos
     * nada.
     * */
    if (this == &other)
        return *this;

    /* A diferencia del constructor por movimiento,
     * `this` (nosotros) es un socket completamente creado
     * y debemos desinicializarlo primero antes de pisarle
     * el recurso con el que le robaremos al otro socket (`other`)
     * */
    if (not this->closed) {
        ::shutdown(this->skt, 2);
        red::cerrar(this->skt);
    }

    /* Ahora hacemos los mismos pasos que en el move constructor */
    this->skt = other.skt;
    this->closed = other.closed;
    this->stream_status = other.stream_status;
    other.skt = red::DESCRIPTOR_INVALIDO;
    other.closed = true;
    other.stream_status = STREAM_BOTH_CLOSED;

    return *this;
}

int Socket::recvsome(void* data, unsigned int sz) {
    chk_skt_or_fail();
    int s = recv(this->skt, (char*)data, sz, 0);
    if (s == 0) {
        /*
         * Puede ser o no un error, dependerá del protocolo.
         * Alguno protocolo podría decir "se reciben datos hasta
         * que la conexión se cierra" en cuyo caso el cierre del socket
         * no es un error sino algo esperado.
         * */
        stream_status |= STREAM_RECV_CLOSED;
        return 0;
    } else if (s == -1) {
        /*
         * 99% casi seguro que es un error real
         * */
        int error = red::ultimoError();
        if (red::esTiempoAgotado(error)) {
            throw std::runtime_error("El otro extremo no respondió a tiempo.");
        }
        throw LibError(error, "Error al recibir datos: ");
    } else {
        return s;
    }
}

int Socket::sendsome(const void* data, unsigned int sz) {
    chk_skt_or_fail();
    /*
     * Cuando se hace un send, el sistema operativo puede aceptar
     * la data pero descubrir luego que el socket fue cerrado
     * por el otro endpoint quedando la data sin enviar.
     *
     * Esto se lo conoce como "tubería rota" o "broken pipe".
     *
     * En Linux, el sistema operativo envía una señal (`SIGPIPE`) que
     * si no es manejada termina matando al proceso.
     * Manejo de señales esta fuera del alcance de este proyecto.
     *
     * Por suerte si le pasamos a send el flag `MSG_NOSIGNAL`
     * la señal `SIGPIPE` no es enviada y por ende no nos matara el proceso.
     *
     * Esta en nosotros luego hace el chequeo correspondiente
     * (ver más abajo).
     * */
    int s = send(this->skt, (char*)data, sz, MSG_NOSIGNAL);
    if (s == -1) {
        int error = red::ultimoError();
        /*
         * Este es un caso especial: cuando enviamos algo pero en el medio
         * se detecta un cierre del socket no se sabe bien cuanto se logro
         * enviar (y fue recibido por el peer) y cuanto se perdió.
         *
         * Este es el famoso broken pipe.
         * */
        if (red::esCierreDelOtroExtremo(error)) {
            /*
             * Puede o no ser un error (véase el comentario en `Socket::recvsome`)
             * */
            stream_status |= STREAM_SEND_CLOSED;
            return 0;
        }

        /* En cualquier otro caso supondremos un error
         * y lanzamos una excepción.
         * */
        if (red::esTiempoAgotado(error)) {
            throw std::runtime_error("El otro extremo no recibió los datos a tiempo.");
        }
        throw LibError(error, "Error al enviar datos: ");
    } else if (s == 0) {
        /*
         * Jamas debería pasar.
         * */
        stream_status |= STREAM_SEND_CLOSED;
        return 0;
    } else {
        return s;
    }
}

int Socket::recvall(void* data, unsigned int sz) {
    unsigned int received = 0;

    while (received < sz) {
        int s = recvsome((char*)data + received, sz - received);

        if (s <= 0) {
            /*
             * Si el socket fue cerrado (`s == 0`) o hubo un error
             * `Socket::recvsome` ya debería haber seteado `stream_status`
             * y haber notificado el error.
             *
             * Nosotros podemos entonces meramente
             *  - lanzar excepción si recibimos algunos bytes pero no todos los pedidos
             *  - propagar la excepción `Socket::recvsome` si esto falló.
             *  - retornar end of stream (0) si es lo q recibimos de `Socket::recvsome`
             * */
            assert(s == 0);
            if (received)
                throw LibError(EPIPE, "socket received only %d of %d bytes", received, sz);
            else
                return 0;
        } else {
            /*
             * OK, recibimos algo pero no necesariamente todo lo que
             * esperamos. La condición del `while` checkea eso justamente.
             * */
            received += s;
        }
    }

    return sz;
}


int Socket::sendall(const void* data, unsigned int sz) {
    unsigned int sent = 0;

    while (sent < sz) {
        int s = sendsome((char*)data + sent, sz - sent);

        /* Véase los comentarios de `Socket::recvall` */
        if (s <= 0) {
            assert(s == 0);
            if (sent)
                throw LibError(EPIPE, "socket sent only %d of %d bytes", sent, sz);
            else
                return 0;
        } else {
            sent += s;
        }
    }

    return sz;
}

Socket::Socket(descriptor_socket skt) {
    this->skt = skt;
    this->closed = false;
    this->stream_status = STREAM_BOTH_OPEN;
}

Socket Socket::accept() {
    chk_skt_or_fail();
    /*
     * `accept` nos bloqueara hasta que algún cliente se conecte a nosotros
     * y la conexión se establezca.
     *
     * Una vez que eso suceda, `accept` retornara el file descriptor
     * de un *nuevo* socket (`peer_skt`) que representara a la
     * conexión establecida con *ese* cliente.
     *
     * En todo momento podemos seguir usando *nuestro* file descriptor
     * (`this->skt`) para seguir haciendo más llamadas a `accept`
     * independientemente de que enviemos/recibamos del socket `peer`.
     * */
    descriptor_socket peer_skt = ::accept(this->skt, nullptr, nullptr);
    if (peer_skt == red::DESCRIPTOR_INVALIDO)
        throw LibError(red::ultimoError(), "socket accept failed");
    sinDemora(peer_skt);

    /*
     * `peer_skt` es un file descriptor crudo y no queremos
     * que nuestro cliente manipule recursos crudos sino que
     * los use a través de un TDA.
     *
     * Por eso creamos un `Socket` y lo pasamos por movimiento
     * */
    return Socket(peer_skt);
}

void Socket::shutdown(int how) {
    chk_skt_or_fail();
    if (::shutdown(this->skt, how) == -1) {
        throw LibError(red::ultimoError(), "socket shutdown failed");
    }

    switch (how) {
        case 0:
            stream_status |= STREAM_RECV_CLOSED;
            break;
        case 1:
            stream_status |= STREAM_SEND_CLOSED;
            break;
        case 2:
            stream_status |= STREAM_BOTH_CLOSED;
            break;
        default:
            throw std::runtime_error("Unknow shutdown value");
    }
}

bool Socket::is_stream_send_closed() const { return stream_status & STREAM_SEND_CLOSED; }

bool Socket::is_stream_recv_closed() const { return stream_status & STREAM_RECV_CLOSED; }

int Socket::close() {
    chk_skt_or_fail();
    this->closed = true;
    this->stream_status = STREAM_BOTH_CLOSED;
    return red::cerrar(this->skt);
}

Socket::~Socket() {
    if (not this->closed) {
        ::shutdown(this->skt, 2);
        red::cerrar(this->skt);
    }
}

void Socket::chk_skt_or_fail() const {
    if (skt == red::DESCRIPTOR_INVALIDO) {
        throw std::runtime_error("socket with invalid file descriptor (-1), "
                                 "perhaps you are using a *previously moved* "
                                 "socket (and therefore invalid).");
    }
}

void Socket::interrumpir() {
    if (skt == red::DESCRIPTOR_INVALIDO || closed) {
        return;
    }
    /*
     * Hace fallar un accept/recv/send que otro hilo tenga bloqueado sobre este socket.
     * Se usa para cerrar el servidor: el aceptador y los hilos de los clientes están
     * bloqueados esperando datos.
     * */
    ::shutdown(this->skt, 2);
#ifdef _WIN32
    /*
     * En Windows `shutdown` no despierta a un accept/recv bloqueado: hay que cerrar el
     * socket. Se marca como cerrado para que el destructor no lo cierre otra vez.
     * */
    red::cerrar(this->skt);
    this->closed = true;
#endif
}

std::string Socket::direccionRemota() const {
    chk_skt_or_fail();
    struct sockaddr_storage direccion;
    memset(&direccion, 0, sizeof(direccion));
    socklen_t largo = sizeof(direccion);
    if (getpeername(this->skt, reinterpret_cast<struct sockaddr*>(&direccion), &largo) != 0) {
        return "?";
    }
    char texto[INET6_ADDRSTRLEN] = {0};
    if (direccion.ss_family == AF_INET) {
        auto* ipv4 = reinterpret_cast<struct sockaddr_in*>(&direccion);
        inet_ntop(AF_INET, &ipv4->sin_addr, texto, sizeof(texto));
    } else if (direccion.ss_family == AF_INET6) {
        auto* ipv6 = reinterpret_cast<struct sockaddr_in6*>(&direccion);
        inet_ntop(AF_INET6, &ipv6->sin6_addr, texto, sizeof(texto));
    } else {
        return "?";
    }
    return texto;
}

void Socket::establecerTiempoDeEspera(int milisegundos) {
    chk_skt_or_fail();
#ifdef _WIN32
    DWORD valor = static_cast<DWORD>(milisegundos);
    const char* puntero = reinterpret_cast<const char*>(&valor);
    int largo = sizeof(valor);
#else
    struct timeval valor;
    valor.tv_sec = milisegundos / 1000;
    valor.tv_usec = (milisegundos % 1000) * 1000;
    const void* puntero = &valor;
    socklen_t largo = sizeof(valor);
#endif
    if (setsockopt(this->skt, SOL_SOCKET, SO_RCVTIMEO, puntero, largo) != 0 ||
        setsockopt(this->skt, SOL_SOCKET, SO_SNDTIMEO, puntero, largo) != 0) {
        throw LibError(red::ultimoError(), "No se pudo configurar el tiempo de espera: ");
    }
}
