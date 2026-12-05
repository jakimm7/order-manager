#ifndef MENSAJES_H
#define MENSAJES_H

#include <cstdint>
#include <string>
#include <vector>

#include "compra.h"
#include "factura.h"
#include "usuarios.h"
#include "pedido.h"

// Primer byte de todo mensaje cliente -> servidor.
enum class Operacion : uint8_t {
    Listar = 0x01,
    Crear = 0x02,
    Actualizar = 0x03,
    Eliminar = 0x04,
    SubirNota = 0x05,  // guarda el PDF de la nota de pedido de un pedido
    PedirNota = 0x06,  // devuelve ese PDF
    // Espera (hasta ~20 s) a que los pedidos cambien de la versión dada y devuelve la nueva.
    // Así las PCs se enteran al instante de cada cambio, sin esperar al próximo sondeo.
    EsperarCambios = 0x07,
    // Facturas de la PC de facturación (agregadas sin cambiar la versión del protocolo: las
    // demás PCs no las usan).
    ListarFacturas = 0x08,
    CrearFactura = 0x09,
    ActualizarFactura = 0x0A,
    EliminarFactura = 0x0B,
    SubirPdfFactura = 0x0C,  // guarda el PDF de una factura (como SubirNota, con su id)
    PedirPdfFactura = 0x0D,  // devuelve ese PDF (como PedirNota)
    // Usuarios. Sin sesión iniciada sólo se puede mirar (Listar, EsperarCambios, PedirNota):
    // para cambiar algo hay que iniciar sesión, y cada rol puede hacer lo suyo.
    IniciarSesion = 0x10,        // usuario y contraseña -> ResultadoSesion
    CambiarContrasenia = 0x11,   // usuario, actual y nueva -> Respuesta (y deja la sesión iniciada)
    // Ya no se usa (ver ResetearConTemporal): el servidor responde que hay que actualizar.
    ResetearContrasenia = 0x12,  // usuario -> Respuesta
    ListarUsuarios = 0x13,       // -> lista de usuarios (sólo el administrador)
    // Observador de facturas: programa oculto en la PC donde se guardan los PDF, que le manda
    // al servidor cada archivo nuevo. No inicia sesión: se identifica con una clave que le da
    // el servidor (RegistrarObservador, desde la pestaña de facturas).
    RegistrarObservador = 0x14,       // [facturación] nombre de la PC -> Respuesta (mensaje = clave)
    ConsultarArchivos = 0x15,         // clave, empresa, carpeta, archivos -> ConsultaArchivos
    EntregarArchivo = 0x16,           // clave, empresa, archivo, modificado, PDF -> Respuesta
    PedirImpagasAnteriores = 0x17,    // [facturación] empresa -> Respuesta (mensaje = números)
    GuardarImpagasAnteriores = 0x18,  // [facturación] empresa, números -> Respuesta
    EstadoObservadores = 0x19,        // [facturación] -> Respuesta (mensaje = estado)
    AgregarArchivosVistos = 0x1A,     // [facturación] empresa, archivos -> Respuesta
    // Como Listar, pero si el cliente ya tiene una versión, sólo lo que cambió desde ella.
    ListarCambios = 0x1B,     // versión conocida -> CambiosPedidos
    ListarArchivados = 0x1C,  // -> Archivados (los pedidos viejos ya cerrados)
    // Compras: órdenes de compra nuestras, con su PDF (todos menos facturación).
    ListarCompras = 0x1D,      // versión conocida -> ListadoCompras
    CrearCompra = 0x1E,        // compra + PDF -> Respuesta (idPedido = id de la compra)
    ActualizarCompra = 0x1F,   // compra (fecha, proveedor, OC) -> Respuesta
    EliminarCompra = 0x20,     // id -> Respuesta
    PedirPdfCompra = 0x21,     // id -> Nota (el PDF)
    // Reporte de pedidos (administrador): pendientes y fecha estimada de entrega de cada
    // pedido (formato en reporte.h). Agregadas sin cambiar la versión del protocolo.
    PedirDatosReporte = 0x22,    // ids ("1,5,23") -> Respuesta (mensaje = datos)
    GuardarDatosReporte = 0x23,  // datos -> Respuesta
    // Configuración de cada instalación (catálogo de empresas y vendedores, y usuarios): nada
    // de eso está en el código. Agregadas sin cambiar la versión del protocolo.
    // Sin sesión: -> Respuesta (mensaje = catálogo en texto, ver catalogo.h; idPedido = 1 si
    // el sistema todavía no tiene usuarios y hay que hacer la configuración inicial).
    PedirCatalogo = 0x24,
    // Todas las que siguen mandan usuario, contraseña y texto (vacíos si no se usan) y
    // responden con Respuesta.
    // Sólo si todavía no hay ningún usuario: crea el administrador (usuario y contraseña) y
    // guarda el catálogo (texto).
    ConfiguracionInicial = 0x25,
    GuardarCatalogo = 0x26,     // [administrador] texto = catálogo
    CrearUsuario = 0x27,        // [administrador] usuario, contraseña temporal, texto = rol
    EliminarUsuario = 0x28,     // [administrador] usuario
    CambiarRolUsuario = 0x29,   // [administrador] usuario, texto = rol
    // [administrador] usuario y contraseña temporal (que pide cambiar al entrar). Reemplaza a
    // ResetearContrasenia, que volvía a una contraseña inicial fija.
    ResetearConTemporal = 0x2A,
};

// Un PDF de la carpeta de facturas, como lo ve el observador.
struct ArchivoObservado {
    std::string archivo;     // relativo a la carpeta, con '/'
    uint64_t tamanio = 0;
    int64_t modificado = 0;  // segundos desde 1970 (UTC)
};

// Respuesta a ConsultarArchivos: cuáles de los archivos consultados quiere el servidor.
struct ConsultaArchivos {
    bool exito = false;
    std::string mensaje;
    // Cambia cuando cambia algo que puede hacer que el servidor quiera un archivo que antes no
    // quiso (por ejemplo, la lista de impagas anteriores): el observador vuelve a consultar
    // todos.
    uint32_t generacion = 0;
    std::vector<uint32_t> pedidos;  // posiciones en la lista consultada
};

// Tamaño máximo del PDF de una nota de pedido.
constexpr uint32_t TAMANIO_MAXIMO_NOTA = 25u * 1024u * 1024u;

// Pedido de un cliente, tal como lo recibe el servidor.
struct Comando {
    Operacion operacion = Operacion::Listar;

    // Listar y EsperarCambios: versión de los datos que el cliente ya tiene (0 = ninguna).
    uint32_t versionConocida = 0;

    // Crear y Actualizar: el pedido. Actualizar, Eliminar, SubirNota y PedirNota:
    // `pedido.id` indica cuál.
    Pedido pedido;

    // CrearFactura y ActualizarFactura: la factura. EliminarFactura: `factura.id`.
    Factura factura;

    // CrearCompra (con el PDF en `datos`) y ActualizarCompra: la compra. EliminarCompra y
    // PedirPdfCompra: `compra.id`.
    Compra compra;

    // IniciarSesion, CambiarContrasenia y ResetearContrasenia.
    std::string usuario;
    std::string contrasenia;
    std::string contraseniaNueva;

    // SubirNota y SubirPdfFactura: el PDF (el id va en `pedido.id`, también para facturas).
    // EntregarArchivo: el PDF.
    std::vector<uint8_t> datos;

    // Observador (0x14 a 0x1A).
    std::string clave;    // la del observador
    std::string empresa;  // "EMPRESA EJEMPLO S.R.L."
    std::string carpeta;  // la que mira (para mostrarla)
    std::string archivo;  // EntregarArchivo
    std::string texto;    // nombre de la PC, lista de números o de archivos
    int64_t modificado = 0;
    std::vector<ArchivoObservado> archivos;
};

// Respuesta a Crear, Actualizar y Eliminar.
struct Respuesta {
    bool exito = false;
    std::string mensaje;

    // Crear y CrearFactura: id asignado al pedido o factura nueva.
    uint32_t idPedido = 0;
};

// Respuesta a PedirNota.
struct Nota {
    bool exito = false;
    std::string mensaje;
    std::vector<uint8_t> datos;
};

// Respuesta a Listar.
struct Listado {
    // Aumenta con cada cambio. El cliente la manda en el próximo Listar.
    uint32_t version = 0;

    // false si el cliente ya tenía esta versión: `pedidos` viene vacío.
    bool hayCambios = false;

    // Todos los pedidos (en pantalla e historial).
    std::vector<Pedido> pedidos;
};

// Respuesta a ListarCambios.
struct CambiosPedidos {
    enum class Modo : uint8_t {
        SinCambios = 0,
        Todo = 1,     // `pedidos` son todos
        Parcial = 2,  // `pedidos` son los que cambiaron; `eliminados`, los que ya no están
    };
    uint32_t version = 0;
    Modo modo = Modo::SinCambios;
    std::vector<Pedido> pedidos;
    std::vector<uint32_t> eliminados;  // eliminados o archivados
};

// Respuesta a ListarArchivados.
struct Archivados {
    std::string fechaCorte;  // se archivan los cerrados con fecha de carga anterior a ésta
    std::vector<Pedido> pedidos;
};

// Respuesta a ListarFacturas (como Listado, pero de facturas).
struct ListadoFacturas {
    uint32_t version = 0;
    bool hayCambios = false;
    std::vector<Factura> facturas;
};

// Respuesta a ListarCompras.
struct ListadoCompras {
    uint32_t version = 0;
    bool hayCambios = false;
    std::vector<Compra> compras;
};

#endif
