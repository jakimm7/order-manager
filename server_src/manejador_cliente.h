#ifndef MANEJADOR_CLIENTE_H
#define MANEJADOR_CLIENTE_H

#include <atomic>
#include <string>
#include <thread>

#include "../common_src/protocolo.h"
#include "../common_src/socket.h"

#include "distribucion.h"
#include "registro_catalogo.h"
#include "registro_compras.h"
#include "registro_facturas.h"
#include "registro_pedidos.h"
#include "registro_usuarios.h"

// Atiende a una PC conectada (carga o pantalla) en su propio hilo.
class ManejadorCliente {
private:
    ProtocoloServer protocolo;
    RegistroPedidos& registro;
    RegistroFacturas& facturas;
    RegistroCompras& compras;
    RegistroUsuarios& usuarios;
    RegistroCatalogo& catalogo;
    const Distribucion& distribucion;

    // IP del cliente (y, con sesión, el usuario), para los mensajes.
    std::string direccion;
    std::string nombre;

    // Sesión iniciada en esta conexión (sin sesión sólo se puede mirar).
    bool conSesion = false;
    std::string usuario;
    Rol rol = Rol::Carga;

    // Si la sesión actual tiene alguno de esos roles (el administrador puede todo).
    bool puede(std::initializer_list<Rol> roles) const;
    // Respuesta de "no podés" para la operación.
    Respuesta sinPermiso() const;

    ResultadoSesion iniciarSesion(const std::string& usuario, const std::string& contrasenia);
    Respuesta cambiarContrasenia(const Comando& comando);
    // Catálogo y usuarios: configuración inicial y operaciones del administrador.
    Respuesta pedirCatalogo() const;
    Respuesta administrar(const Comando& comando);

    std::thread hilo;
    std::atomic<bool> terminado{false};
    std::atomic<bool> deteniendo{false};

    // Loop del hilo: recibe comandos hasta que el cliente se desconecta o se lo detiene.
    void atender();

    // Responde cuando los pedidos cambian (o a los ~20 s), salvo que se cierre el servidor.
    uint32_t esperarCambios(uint32_t versionConocida) const;

    void procesar(const Comando& comando);

    // Conexión del actualizador: manda la lista de archivos del programa y los que pida.
    void atenderActualizacion();

    // Ejecuta una operación sobre el registro y arma la respuesta. Los errores de validación
    // o de disco se le informan al cliente sin cortar la conexión.
    Respuesta crear(const Pedido& pedido);
    Respuesta actualizar(const Pedido& pedido);
    Respuesta eliminar(uint32_t id);
    Respuesta subirNota(uint32_t id, const std::vector<uint8_t>& datos);
    Nota pedirNota(uint32_t id);
    Respuesta crearFactura(const Factura& factura);

    // Vínculo factura -> pedido facturado (misma razón social y mismo monto neto). Devuelven
    // lo que se agrega al mensaje de la respuesta ("" si no se marcó nada).
    std::string facturarPedidoDe(const Factura& factura);
    std::string facturarSiYaLlegoLaFactura(const Pedido& pedido);
    Respuesta actualizarFactura(const Factura& factura);
    Respuesta eliminarFactura(uint32_t id);
    Respuesta subirPdfFactura(uint32_t id, const std::vector<uint8_t>& datos);
    Nota pedirPdfFactura(uint32_t id);

    // Compras (todos menos facturación).
    Respuesta operacionCompra(const Comando& comando);
    Respuesta guardarDatosReporte(const std::string& texto);
    Nota pedirPdfCompra(uint32_t id);

    // Observador de facturas (manejador_observador.cpp).
    Respuesta registrarObservador(const std::string& nombrePc);
    ConsultaArchivos consultarArchivos(const Comando& comando);
    Respuesta entregarArchivo(const Comando& comando);
    Respuesta operacionObservador(const Comando& comando);  // impagas, estado, vistos
    // El vendedor del cliente si, entre pedidos y facturas, es de uno solo; vacío si no.
    std::string vendedorDelCliente(const std::string& razonSocial) const;

public:
    ManejadorCliente(Socket peer, RegistroPedidos& registro, RegistroFacturas& facturas,
                     RegistroCompras& compras, RegistroUsuarios& usuarios,
                     RegistroCatalogo& catalogo, const Distribucion& distribucion);

    ManejadorCliente(const ManejadorCliente&) = delete;
    ManejadorCliente& operator=(const ManejadorCliente&) = delete;

    // Lanza el hilo.
    void iniciar();

    // true cuando el cliente se desconectó (el hilo terminó o está por terminar).
    bool termino() const;

    // Corta la conexión y espera a que el hilo termine.
    void detener();

    // Espera a que el hilo termine (para limpiar clientes que ya se desconectaron).
    void esperar();
};

#endif
