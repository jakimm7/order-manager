#ifndef SERVIDOR_H
#define SERVIDOR_H

#include <atomic>
#include <list>
#include <memory>
#include <thread>

#include "../common_src/socket.h"

#include "manejador_cliente.h"
#include "registro_catalogo.h"
#include "registro_compras.h"
#include "registro_facturas.h"
#include "registro_pedidos.h"
#include "registro_usuarios.h"

/*
 * Acepta conexiones en un hilo propio y atiende a cada PC en un hilo aparte, así la PC de
 * carga y la pantalla (o varias de cada una) pueden estar conectadas al mismo tiempo.
 * */
class Servidor {
private:
    Socket aceptador;
    RegistroPedidos& registro;
    RegistroFacturas& facturas;
    RegistroCompras& compras;
    RegistroUsuarios& usuarios;
    RegistroCatalogo& catalogo;
    const Distribucion& distribucion;
    std::atomic<bool> activo{true};

    // Sólo los usa el hilo aceptador.
    std::list<std::unique_ptr<ManejadorCliente>> clientes;

    std::thread hilo;

    // Loop del hilo aceptador.
    void aceptar();

    // Libera los clientes que ya se desconectaron.
    void limpiarTerminados();

public:
    // Empieza a escuchar en el puerto. Lanza si el puerto está ocupado.
    Servidor(const char* puerto, RegistroPedidos& registro, RegistroFacturas& facturas,
             RegistroCompras& compras, RegistroUsuarios& usuarios,
             RegistroCatalogo& catalogo, const Distribucion& distribucion);

    Servidor(const Servidor&) = delete;
    Servidor& operator=(const Servidor&) = delete;

    // Lanza el hilo aceptador.
    void iniciar();

    // Deja de aceptar, desconecta a todos los clientes y espera a que terminen sus hilos.
    void detener();

    // Bloquea hasta que el servidor se detenga.
    void esperar();

    ~Servidor();
};

#endif
