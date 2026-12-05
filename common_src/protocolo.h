#ifndef PROTOCOLO_H
#define PROTOCOLO_H

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include "manifiesto.h"
#include "mensajes.h"
#include "pedido.h"
#include "socket.h"

// Se lanza cuando el otro extremo cierra la conexión.
// Saludo del actualizador (no cambia nunca).
#define MARCA_ACTUALIZACION "TACT"
#define LARGO_MARCA_ACTUALIZACION 4
#define VERSION_ACTUALIZACION 1

// Cuántos archivos como máximo en una ConsultarArchivos (el observador los manda de a tandas).
constexpr uint32_t MAXIMO_ARCHIVOS_CONSULTA = 2000;

class ConexionCerradaError: public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Se lanza si del otro lado no hay un programa del tablero de pedidos (o es de otra versión).
class ProtocoloIncompatibleError: public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class Protocolo {
protected:
    // Recibe exactamente `tamanio` bytes o lanza ConexionCerradaError.
    void recibirExacto(void* buffer, unsigned int tamanio);

    // Envía exactamente `tamanio` bytes o lanza ConexionCerradaError.
    void enviarExacto(const void* buffer, unsigned int tamanio);

    // Socket del cual el protocolo lee y al cual envía bytes.
    Socket socket;

    // Lo escrito que todavía no se mandó (ver vaciar).
    std::vector<uint8_t> salida;

    uint8_t leerCadena1Byte();

    // Lee 2 o 4 bytes y los convierte al endianness del host.
    uint16_t leerCadena2Bytes();
    uint32_t leerCadena4Bytes();

    // Lee un string precedido por su largo (2 bytes).
    std::string leerString();

    void enviarCadena1Byte(uint8_t valor);

    // Convierte al endianness de la red y envía 2 o 4 bytes.
    void enviarCadena2Bytes(uint16_t valor);
    void enviarCadena4Bytes(uint32_t valor);
    void enviarCadena8Bytes(uint64_t valor);
    uint64_t leerCadena8Bytes();

    // Envía un string precedido por su largo (2 bytes). Lanza si supera los 65535 bytes.
    void enviarString(const std::string& texto);

    void enviarPedido(const Pedido& pedido);
    void enviarFactura(const Factura& factura);
    Factura recibirFactura();
    void enviarCompra(const Compra& compra);
    Compra recibirCompra();
    Pedido recibirPedido();

    // Bytes precedidos por su largo (4 bytes). Al recibir, lanza si supera TAMANIO_MAXIMO_NOTA.
    void enviarBytes(const std::vector<uint8_t>& datos);
    std::vector<uint8_t> recibirBytes();

public:
    explicit Protocolo(Socket socket);

    virtual ~Protocolo() = default;

    // Hace fallar la lectura que otro hilo tenga bloqueada en esta conexión (para cerrar
    // el servidor). Después de llamarlo, la conexión no se puede usar más.
    void interrumpir();

    // Manda lo que se escribió y todavía no salió. Se hace solo antes de cada lectura; hay
    // que llamarlo a mano sólo si después de escribir no se lee nada (por ejemplo, antes de
    // cerrar la conexión).
    void vaciar();

    // IP del otro extremo, para mensajes.
    std::string direccionRemota() const;

    // Ver Socket::establecerTiempoDeEspera.
    void establecerTiempoDeEspera(int milisegundos);
};

class ProtocoloServer: public Protocolo {
public:
    using Protocolo::Protocolo;

    // Primer mensaje de cada conexión: verifica que el cliente sea del tablero y de esta
    // versión, y le responde. Lanza ProtocoloIncompatibleError si no. Si el cliente es el
    // actualizador (de cualquier versión), devuelve TipoConexion::Actualizacion.
    TipoConexion recibirSaludo();

    // Bloquea hasta recibir el próximo comando del cliente.
    Comando recibirComando();

    void enviarRespuesta(const Respuesta& respuesta);

    // Respuesta de EsperarCambios: la versión actual de los pedidos.
    void enviarVersion(uint32_t version);
    void enviarListado(const Listado& listado);
    void enviarListadoFacturas(const ListadoFacturas& listado);
    void enviarListadoCompras(const ListadoCompras& listado);
    void enviarSesion(const ResultadoSesion& sesion);
    void enviarUsuarios(const std::vector<InfoUsuario>& usuarios);
    void enviarConsulta(const ConsultaArchivos& consulta);
    void enviarCambios(const CambiosPedidos& cambios);
    void enviarArchivados(const Archivados& archivados);

    void enviarNota(const Nota& nota);

    // Conexiones del actualizador (ver actualizacion.h).
    uint8_t recibirOperacionActualizacion();
    std::string recibirNombreArchivo();
    void enviarManifiesto(const actualizacion::Manifiesto& manifiesto);
    void enviarArchivoPrograma(bool exito, const std::string& mensaje,
                               const std::vector<uint8_t>& datos);
};

class ProtocoloClient: public Protocolo {
private:
    Respuesta recibirRespuesta();

public:
    using Protocolo::Protocolo;

    // Se presenta al servidor al conectarse. Lanza ProtocoloIncompatibleError si del otro
    // lado no hay un servidor del tablero de esta versión (por ejemplo, el servidor del
    // programa anterior, que usa el mismo puerto).
    void saludar();

    // Pide todos los pedidos. Si la versión del servidor es `versionConocida`, no los manda.
    Listado listar(uint32_t versionConocida);

    // Espera a que los pedidos dejen de estar en `versionConocida` (o unos 20 s) y devuelve
    // la versión actual.
    uint32_t esperarCambios(uint32_t versionConocida);

    Respuesta crear(const Pedido& pedido);

    // Reemplaza los datos del pedido `pedido.id`.
    Respuesta actualizar(const Pedido& pedido);

    Respuesta eliminar(uint32_t idPedido);

    // Guarda el PDF de la nota de pedido del pedido `idPedido` (reemplaza el anterior).
    // Con `operacion` = SubirPdfFactura, guarda el PDF de la factura `idPedido`.
    Respuesta subirNota(uint32_t idPedido, const std::vector<uint8_t>& datos,
                        Operacion operacion = Operacion::SubirNota);

    // Trae el PDF de la nota de pedido del pedido `idPedido`.
    // Con `operacion` = PedirPdfFactura, trae el PDF de la factura `idPedido`.
    Nota pedirNota(uint32_t idPedido, Operacion operacion = Operacion::PedirNota);

    // Facturas: como listar / crear / actualizar / eliminar.
    ListadoFacturas listarFacturas(uint32_t versionConocida);
    Respuesta crearFactura(const Factura& factura);
    Respuesta actualizarFactura(const Factura& factura);
    Respuesta eliminarFactura(uint32_t idFactura);

    // Compras (el PDF de una, con pedirNota(id, Operacion::PedirPdfCompra)).
    ListadoCompras listarCompras(uint32_t versionConocida);
    Respuesta crearCompra(const Compra& compra, const std::vector<uint8_t>& pdf);
    Respuesta actualizarCompra(const Compra& compra);
    Respuesta eliminarCompra(uint32_t idCompra);

    // Usuarios (ver Operacion::IniciarSesion y siguientes).
    ResultadoSesion iniciarSesion(const std::string& usuario, const std::string& contrasenia);
    Respuesta cambiarContrasenia(const std::string& usuario, const std::string& actual,
                                 const std::string& nueva);
    std::vector<InfoUsuario> listarUsuarios();

    // Catálogo de empresas y vendedores (ver Operacion::PedirCatalogo).
    Respuesta pedirCatalogo();

    // ConfiguracionInicial, GuardarCatalogo, CrearUsuario, EliminarUsuario, CambiarRolUsuario
    // y ResetearConTemporal (lo que no use la operación va vacío).
    Respuesta administrar(Operacion operacion, const std::string& usuario,
                          const std::string& contrasenia, const std::string& texto);

    // Lo que cambió desde `versionConocida` (0: todo).
    CambiosPedidos listarCambios(uint32_t versionConocida);
    Archivados listarArchivados();

    // Observador de facturas (ver Operacion::RegistrarObservador y siguientes).
    Respuesta registrarObservador(const std::string& nombrePc);
    ConsultaArchivos consultarArchivos(const std::string& clave, const std::string& empresa,
                                       const std::string& carpeta,
                                       const std::vector<ArchivoObservado>& lista);
    Respuesta entregarArchivo(const std::string& clave, const std::string& empresa,
                              const std::string& archivo, int64_t modificado,
                              const std::vector<uint8_t>& datos);
    // PedirImpagasAnteriores, GuardarImpagasAnteriores, EstadoObservadores y
    // AgregarArchivosVistos (lo que no use la operación se ignora).
    Respuesta operacionConTexto(Operacion operacion, const std::string& empresa,
                                const std::string& texto);
};

#endif
