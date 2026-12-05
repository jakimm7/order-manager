#include "servidor.h"

#include <chrono>
#include <exception>
#include <string>
#include <utility>

#include "bitacora.h"

Servidor::Servidor(const char* puerto, RegistroPedidos& registro, RegistroFacturas& facturas,
                   RegistroCompras& compras, RegistroUsuarios& usuarios,
                   RegistroCatalogo& catalogo, const Distribucion& distribucion):
        aceptador(puerto),
        registro(registro),
        facturas(facturas),
        compras(compras),
        usuarios(usuarios),
        catalogo(catalogo),
        distribucion(distribucion) {}

void Servidor::iniciar() { hilo = std::thread(&Servidor::aceptar, this); }

void Servidor::aceptar() {
    while (activo) {
        try {
            Socket peer = aceptador.accept();
            limpiarTerminados();
            auto cliente = std::make_unique<ManejadorCliente>(std::move(peer), registro, facturas,
                                                             compras, usuarios, catalogo,
                                                             distribucion);
            cliente->iniciar();
            clientes.push_back(std::move(cliente));
        } catch (const std::exception& e) {
            if (!activo) {
                break;
            }
            bitacora::anotar(std::string("Error al aceptar una conexión: ") + e.what());
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
    }

    for (auto& cliente: clientes) {
        cliente->detener();
    }
    clientes.clear();
}

void Servidor::limpiarTerminados() {
    for (auto it = clientes.begin(); it != clientes.end();) {
        if ((*it)->termino()) {
            (*it)->esperar();
            it = clientes.erase(it);
        } else {
            ++it;
        }
    }
}

void Servidor::detener() {
    if (activo.exchange(false)) {
        aceptador.interrumpir();
    }
    esperar();
}

void Servidor::esperar() {
    if (hilo.joinable()) {
        hilo.join();
    }
}

Servidor::~Servidor() { detener(); }
