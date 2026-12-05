#include "protocolo.h"

#include <algorithm>

#include <limits>
#include <stdexcept>
#include <utility>

#ifdef _WIN32
#include <winsock2.h>
#else
#include <arpa/inet.h>
#endif

#define STATUS_EXITO 0
#define STATUS_ERROR 1
#define FLAG_FACTURADO 0x01
#define FLAG_COMPLETO 0x02
#define FLAG_FALTA_MERCADERIA 0x04
#define FLAG_TIENE_NOTA 0x08
#define FLAG_ESPERA_PAGO 0x10
#define MENSAJE_CONEXION_CERRADA "La conexión fue cerrada por el otro extremo."

// Saludo: 4 bytes que identifican al programa y 1 byte de versión del protocolo.
#define MARCA_SALUDO "TPED"
#define LARGO_MARCA 4
#define VERSION_PROTOCOLO 15  // 15: factura a la que se aplica cada nota de crédito

Protocolo::Protocolo(Socket socket): socket(std::move(socket)) {}

void Protocolo::interrumpir() { socket.interrumpir(); }

std::string Protocolo::direccionRemota() const { return socket.direccionRemota(); }

void Protocolo::establecerTiempoDeEspera(int milisegundos) {
    socket.establecerTiempoDeEspera(milisegundos);
}

// Lo escrito se junta y sale de una vez: cuando se va a leer la respuesta (o al juntar mucho).
// Así cada mensaje viaja en un solo paquete en vez de uno por campo.
#define TAMANIO_MAXIMO_SALIDA (64u * 1024u)

void Protocolo::vaciar() {
    if (salida.empty()) {
        return;
    }
    std::vector<uint8_t> pendiente;
    pendiente.swap(salida);
    if (socket.sendall(pendiente.data(), static_cast<unsigned int>(pendiente.size())) == 0) {
        throw ConexionCerradaError(MENSAJE_CONEXION_CERRADA);
    }
}

void Protocolo::recibirExacto(void* buffer, unsigned int tamanio) {
    vaciar();
    if (socket.recvall(buffer, tamanio) == 0) {
        throw ConexionCerradaError(MENSAJE_CONEXION_CERRADA);
    }
}

void Protocolo::enviarExacto(const void* buffer, unsigned int tamanio) {
    const uint8_t* bytes = static_cast<const uint8_t*>(buffer);
    salida.insert(salida.end(), bytes, bytes + tamanio);
    if (salida.size() >= TAMANIO_MAXIMO_SALIDA) {
        vaciar();
    }
}

uint8_t Protocolo::leerCadena1Byte() {
    uint8_t valor = 0;
    recibirExacto(&valor, sizeof(valor));
    return valor;
}

uint16_t Protocolo::leerCadena2Bytes() {
    uint16_t valor = 0;
    recibirExacto(&valor, sizeof(valor));
    return ntohs(valor);
}

void Protocolo::enviarCadena8Bytes(uint64_t valor) {
    enviarCadena4Bytes(static_cast<uint32_t>(valor >> 32));
    enviarCadena4Bytes(static_cast<uint32_t>(valor & 0xFFFFFFFFu));
}

uint64_t Protocolo::leerCadena8Bytes() {
    uint64_t alto = leerCadena4Bytes();
    uint64_t bajo = leerCadena4Bytes();
    return (alto << 32) | bajo;
}

uint32_t Protocolo::leerCadena4Bytes() {
    uint32_t valor = 0;
    recibirExacto(&valor, sizeof(valor));
    return ntohl(valor);
}

std::string Protocolo::leerString() {
    uint16_t largo = leerCadena2Bytes();
    std::string texto(largo, '\0');
    if (largo > 0) {
        recibirExacto(&texto[0], largo);
    }
    return texto;
}

void Protocolo::enviarCadena1Byte(uint8_t valor) { enviarExacto(&valor, sizeof(valor)); }

void Protocolo::enviarCadena2Bytes(uint16_t valor) {
    uint16_t valorRed = htons(valor);
    enviarExacto(&valorRed, sizeof(valorRed));
}

void Protocolo::enviarCadena4Bytes(uint32_t valor) {
    uint32_t valorRed = htonl(valor);
    enviarExacto(&valorRed, sizeof(valorRed));
}

void Protocolo::enviarString(const std::string& texto) {
    if (texto.size() > std::numeric_limits<uint16_t>::max()) {
        throw std::length_error("Texto demasiado largo para el protocolo.");
    }
    enviarCadena2Bytes(static_cast<uint16_t>(texto.size()));
    if (!texto.empty()) {
        enviarExacto(texto.data(), static_cast<unsigned int>(texto.size()));
    }
}

void Protocolo::enviarPedido(const Pedido& pedido) {
    uint8_t flags = (pedido.facturado ? FLAG_FACTURADO : 0) | (pedido.completo ? FLAG_COMPLETO : 0) |
                    (pedido.enStock ? 0 : FLAG_FALTA_MERCADERIA) |
                    (pedido.tieneNota ? FLAG_TIENE_NOTA : 0) |
                    (pedido.esperaPago ? FLAG_ESPERA_PAGO : 0);
    enviarCadena4Bytes(pedido.id);
    enviarString(pedido.fechaCarga);
    enviarString(pedido.razonSocial);
    enviarString(pedido.vendedor);
    enviarString(pedido.numeroNP);
    enviarString(pedido.ordenCompra);
    enviarCadena1Byte(flags);
    enviarCadena1Byte(static_cast<uint8_t>(pedido.entrega));
    enviarCadena1Byte(static_cast<uint8_t>(pedido.bordado));
    enviarString(pedido.armadoPor);
    enviarCadena1Byte(static_cast<uint8_t>(pedido.envio));
    enviarCadena8Bytes(static_cast<uint64_t>(pedido.montoNeto));
    enviarString(pedido.fechaArmado);
    enviarString(pedido.repartidorNuevo);
    if (pedido.repartos.size() > 0xFFFF) {
        throw std::length_error("Demasiadas entregas en un pedido.");
    }
    enviarCadena2Bytes(static_cast<uint16_t>(pedido.repartos.size()));
    for (const Reparto& reparto: pedido.repartos) {
        enviarString(reparto.fecha);
        enviarString(reparto.repartidor);
        enviarCadena1Byte(reparto.total ? 1 : 0);
    }
    enviarCadena2Bytes(pedido.bultos);
}

Pedido Protocolo::recibirPedido() {
    Pedido pedido;
    pedido.id = leerCadena4Bytes();
    pedido.fechaCarga = leerString();
    pedido.razonSocial = leerString();
    pedido.vendedor = leerString();
    pedido.numeroNP = leerString();
    pedido.ordenCompra = leerString();
    uint8_t flags = leerCadena1Byte();
    pedido.facturado = flags & FLAG_FACTURADO;
    pedido.completo = flags & FLAG_COMPLETO;
    pedido.enStock = !(flags & FLAG_FALTA_MERCADERIA);
    pedido.tieneNota = flags & FLAG_TIENE_NOTA;
    pedido.esperaPago = flags & FLAG_ESPERA_PAGO;
    uint8_t entrega = leerCadena1Byte();
    if (entrega > static_cast<uint8_t>(EstadoEntrega::Entregado)) {
        throw std::runtime_error("Estado de entrega inválido: " + std::to_string(entrega));
    }
    pedido.entrega = static_cast<EstadoEntrega>(entrega);
    uint8_t bordado = leerCadena1Byte();
    if (bordado > static_cast<uint8_t>(EstadoBordado::NoLleva)) {
        throw std::runtime_error("Estado de bordado inválido: " + std::to_string(bordado));
    }
    pedido.bordado = static_cast<EstadoBordado>(bordado);
    pedido.armadoPor = leerString();
    uint8_t envio = leerCadena1Byte();
    if (envio > static_cast<uint8_t>(TipoEnvio::Entrega)) {
        throw std::runtime_error("Tipo de envío inválido: " + std::to_string(envio));
    }
    pedido.envio = static_cast<TipoEnvio>(envio);
    pedido.montoNeto = static_cast<int64_t>(leerCadena8Bytes());
    pedido.fechaArmado = leerString();
    pedido.repartidorNuevo = leerString();
    uint16_t entregas = leerCadena2Bytes();
    pedido.repartos.reserve(entregas);
    for (uint16_t i = 0; i < entregas; ++i) {
        Reparto reparto;
        reparto.fecha = leerString();
        reparto.repartidor = leerString();
        reparto.total = leerCadena1Byte() != 0;
        pedido.repartos.push_back(std::move(reparto));
    }
    pedido.bultos = leerCadena2Bytes();
    return pedido;
}

void Protocolo::enviarFactura(const Factura& factura) {
    enviarCadena4Bytes(factura.id);
    enviarString(factura.archivo);
    enviarCadena1Byte(static_cast<uint8_t>(factura.tipo));
    enviarString(factura.letra);
    enviarString(factura.numero);
    enviarString(factura.fecha);
    enviarString(factura.empresa);
    enviarString(factura.razonSocial);
    enviarString(factura.vendedor);
    enviarString(factura.ordenCompra);
    enviarCadena8Bytes(static_cast<uint64_t>(factura.montoNeto));
    enviarCadena1Byte(static_cast<uint8_t>(factura.pago));
    enviarCadena4Bytes(factura.idPedido);
    enviarCadena1Byte(factura.tienePdf ? 1 : 0);
    enviarCadena8Bytes(static_cast<uint64_t>(factura.montoCobrado));
    enviarCadena8Bytes(static_cast<uint64_t>(factura.montoTotal));
    enviarString(factura.aplicaA);
}

void Protocolo::enviarCompra(const Compra& compra) {
    enviarCadena4Bytes(compra.id);
    enviarString(compra.fecha);
    enviarString(compra.proveedor);
    enviarString(compra.numeroOC);
    enviarString(compra.archivo);
    enviarString(compra.cargadaPor);
    enviarString(compra.fechaCarga);
    enviarCadena1Byte(compra.tienePdf ? 1 : 0);
}

Compra Protocolo::recibirCompra() {
    Compra compra;
    compra.id = leerCadena4Bytes();
    compra.fecha = leerString();
    compra.proveedor = leerString();
    compra.numeroOC = leerString();
    compra.archivo = leerString();
    compra.cargadaPor = leerString();
    compra.fechaCarga = leerString();
    compra.tienePdf = leerCadena1Byte() != 0;
    return compra;
}

Factura Protocolo::recibirFactura() {
    Factura factura;
    factura.id = leerCadena4Bytes();
    factura.archivo = leerString();
    uint8_t tipo = leerCadena1Byte();
    if (tipo > static_cast<uint8_t>(TipoComprobante::NotaDebito)) {
        throw std::runtime_error("Tipo de comprobante inválido: " + std::to_string(tipo));
    }
    factura.tipo = static_cast<TipoComprobante>(tipo);
    factura.letra = leerString();
    factura.numero = leerString();
    factura.fecha = leerString();
    factura.empresa = leerString();
    factura.razonSocial = leerString();
    factura.vendedor = leerString();
    factura.ordenCompra = leerString();
    factura.montoNeto = static_cast<int64_t>(leerCadena8Bytes());
    uint8_t pago = leerCadena1Byte();
    factura.pago = pago <= static_cast<uint8_t>(EstadoPago::Parcial) ? static_cast<EstadoPago>(pago)
                                                                     : EstadoPago::Impaga;
    factura.idPedido = leerCadena4Bytes();
    factura.tienePdf = leerCadena1Byte() != 0;
    factura.montoCobrado = static_cast<int64_t>(leerCadena8Bytes());
    factura.montoTotal = static_cast<int64_t>(leerCadena8Bytes());
    factura.aplicaA = leerString();
    return factura;
}

void Protocolo::enviarBytes(const std::vector<uint8_t>& datos) {
    if (datos.size() > TAMANIO_MAXIMO_NOTA) {
        throw std::length_error("El archivo es demasiado grande.");
    }
    enviarCadena4Bytes(static_cast<uint32_t>(datos.size()));
    if (!datos.empty()) {
        enviarExacto(datos.data(), static_cast<unsigned int>(datos.size()));
    }
}

std::vector<uint8_t> Protocolo::recibirBytes() {
    uint32_t tamanio = leerCadena4Bytes();
    if (tamanio > TAMANIO_MAXIMO_NOTA) {
        throw std::runtime_error("Archivo demasiado grande en el protocolo: " +
                                 std::to_string(tamanio) + " bytes.");
    }
    std::vector<uint8_t> datos(tamanio);
    if (tamanio > 0) {
        recibirExacto(datos.data(), tamanio);
    }
    return datos;
}

// ---------------------------------------------------------------- Server

TipoConexion ProtocoloServer::recibirSaludo() {
    char marca[LARGO_MARCA];
    recibirExacto(marca, LARGO_MARCA);
    if (std::string(marca, LARGO_MARCA) == MARCA_ACTUALIZACION) {
        uint8_t version = leerCadena1Byte();
        enviarExacto(MARCA_ACTUALIZACION, LARGO_MARCA_ACTUALIZACION);
        enviarCadena1Byte(VERSION_ACTUALIZACION);
        vaciar();
        if (version != VERSION_ACTUALIZACION) {
            throw ProtocoloIncompatibleError("actualizador de otra versión");
        }
        return TipoConexion::Actualizacion;
    }
    if (std::string(marca, LARGO_MARCA) != MARCA_SALUDO) {
        throw ProtocoloIncompatibleError("no es un programa del tablero de pedidos");
    }
    uint8_t version = leerCadena1Byte();
    enviarExacto(MARCA_SALUDO, LARGO_MARCA);
    enviarCadena1Byte(VERSION_PROTOCOLO);
    vaciar();
    if (version != VERSION_PROTOCOLO) {
        throw ProtocoloIncompatibleError("es de otra versión del programa (protocolo " +
                                         std::to_string(version) + ")");
    }
    return TipoConexion::Pedidos;
}

uint8_t ProtocoloServer::recibirOperacionActualizacion() { return leerCadena1Byte(); }

std::string ProtocoloServer::recibirNombreArchivo() { return leerString(); }

void ProtocoloServer::enviarManifiesto(const actualizacion::Manifiesto& manifiesto) {
    if (manifiesto.archivos.size() > 0xFFFF) {
        throw std::length_error("Demasiados archivos en el programa.");
    }
    enviarString(manifiesto.version);
    enviarCadena2Bytes(static_cast<uint16_t>(manifiesto.archivos.size()));
    for (const actualizacion::ArchivoPrograma& archivo: manifiesto.archivos) {
        enviarString(archivo.nombre);
        enviarCadena4Bytes(archivo.tamanio);
        enviarCadena8Bytes(archivo.hash);
    }
}

void ProtocoloServer::enviarArchivoPrograma(bool exito, const std::string& mensaje,
                                            const std::vector<uint8_t>& datos) {
    enviarCadena1Byte(exito ? STATUS_EXITO : STATUS_ERROR);
    enviarString(mensaje);
    uint32_t tamanio = exito ? static_cast<uint32_t>(datos.size()) : 0;
    enviarCadena4Bytes(tamanio);
    if (tamanio > 0) {
        enviarExacto(datos.data(), tamanio);
    }
}

Comando ProtocoloServer::recibirComando() {
    Comando comando;
    uint8_t codigo = leerCadena1Byte();
    comando.operacion = static_cast<Operacion>(codigo);

    switch (comando.operacion) {
        case Operacion::Listar:
        case Operacion::EsperarCambios:
        case Operacion::ListarFacturas:
        case Operacion::ListarCambios:
        case Operacion::ListarCompras:
            comando.versionConocida = leerCadena4Bytes();
            break;
        case Operacion::CrearCompra:
            comando.compra = recibirCompra();
            comando.datos = recibirBytes();
            break;
        case Operacion::ActualizarCompra:
            comando.compra = recibirCompra();
            break;
        case Operacion::EliminarCompra:
        case Operacion::PedirPdfCompra:
            comando.compra.id = leerCadena4Bytes();
            break;
        case Operacion::CrearFactura:
        case Operacion::ActualizarFactura:
            comando.factura = recibirFactura();
            break;
        case Operacion::EliminarFactura:
            comando.factura.id = leerCadena4Bytes();
            break;
        case Operacion::IniciarSesion:
            comando.usuario = leerString();
            comando.contrasenia = leerString();
            break;
        case Operacion::CambiarContrasenia:
            comando.usuario = leerString();
            comando.contrasenia = leerString();
            comando.contraseniaNueva = leerString();
            break;
        case Operacion::ResetearContrasenia:
            comando.usuario = leerString();
            break;
        case Operacion::ListarUsuarios:
            break;
        case Operacion::Crear:
        case Operacion::Actualizar:
            comando.pedido = recibirPedido();
            break;
        case Operacion::Eliminar:
        case Operacion::PedirNota:
        case Operacion::PedirPdfFactura:
            comando.pedido.id = leerCadena4Bytes();
            break;
        case Operacion::SubirNota:
        case Operacion::SubirPdfFactura:
            comando.pedido.id = leerCadena4Bytes();
            comando.datos = recibirBytes();
            break;
        case Operacion::RegistrarObservador:
            comando.texto = leerString();
            break;
        case Operacion::ConsultarArchivos: {
            comando.clave = leerString();
            comando.empresa = leerString();
            comando.carpeta = leerString();
            uint32_t cantidad = leerCadena4Bytes();
            if (cantidad > MAXIMO_ARCHIVOS_CONSULTA) {
                throw std::runtime_error("Demasiados archivos en una consulta.");
            }
            comando.archivos.resize(cantidad);
            for (ArchivoObservado& a: comando.archivos) {
                a.archivo = leerString();
                a.tamanio = leerCadena8Bytes();
                a.modificado = static_cast<int64_t>(leerCadena8Bytes());
            }
            break;
        }
        case Operacion::EntregarArchivo:
            comando.clave = leerString();
            comando.empresa = leerString();
            comando.archivo = leerString();
            comando.modificado = static_cast<int64_t>(leerCadena8Bytes());
            comando.datos = recibirBytes();
            break;
        case Operacion::PedirImpagasAnteriores:
            comando.empresa = leerString();
            break;
        case Operacion::PedirDatosReporte:
        case Operacion::GuardarDatosReporte:
            comando.texto = leerString();
            break;
        case Operacion::GuardarImpagasAnteriores:
        case Operacion::AgregarArchivosVistos:
            comando.empresa = leerString();
            comando.texto = leerString();
            break;
        case Operacion::EstadoObservadores:
        case Operacion::ListarArchivados:
        case Operacion::PedirCatalogo:
            break;
        case Operacion::ConfiguracionInicial:
        case Operacion::GuardarCatalogo:
        case Operacion::CrearUsuario:
        case Operacion::EliminarUsuario:
        case Operacion::CambiarRolUsuario:
        case Operacion::ResetearConTemporal:
            comando.usuario = leerString();
            comando.contrasenia = leerString();
            comando.texto = leerString();
            break;
        default:
            throw std::runtime_error("Código de operación desconocido: " +
                                     std::to_string(codigo));
    }
    return comando;
}

void ProtocoloServer::enviarRespuesta(const Respuesta& respuesta) {
    enviarCadena1Byte(respuesta.exito ? STATUS_EXITO : STATUS_ERROR);
    enviarString(respuesta.mensaje);
    enviarCadena4Bytes(respuesta.idPedido);
}

void ProtocoloServer::enviarCambios(const CambiosPedidos& cambios) {
    enviarCadena4Bytes(cambios.version);
    enviarCadena1Byte(static_cast<uint8_t>(cambios.modo));
    if (cambios.modo == CambiosPedidos::Modo::SinCambios) {
        return;
    }
    enviarCadena4Bytes(static_cast<uint32_t>(cambios.pedidos.size()));
    for (const Pedido& pedido: cambios.pedidos) {
        enviarPedido(pedido);
    }
    if (cambios.modo == CambiosPedidos::Modo::Parcial) {
        enviarCadena4Bytes(static_cast<uint32_t>(cambios.eliminados.size()));
        for (uint32_t id: cambios.eliminados) {
            enviarCadena4Bytes(id);
        }
    }
}

void ProtocoloServer::enviarArchivados(const Archivados& archivados) {
    enviarString(archivados.fechaCorte);
    enviarCadena4Bytes(static_cast<uint32_t>(archivados.pedidos.size()));
    for (const Pedido& pedido: archivados.pedidos) {
        enviarPedido(pedido);
    }
}

void ProtocoloServer::enviarConsulta(const ConsultaArchivos& consulta) {
    enviarCadena1Byte(consulta.exito ? STATUS_EXITO : STATUS_ERROR);
    enviarString(consulta.mensaje);
    enviarCadena4Bytes(consulta.generacion);
    enviarCadena4Bytes(static_cast<uint32_t>(consulta.pedidos.size()));
    for (uint32_t posicion: consulta.pedidos) {
        enviarCadena4Bytes(posicion);
    }
}

void ProtocoloServer::enviarNota(const Nota& nota) {
    enviarCadena1Byte(nota.exito ? STATUS_EXITO : STATUS_ERROR);
    enviarString(nota.mensaje);
    enviarBytes(nota.exito ? nota.datos : std::vector<uint8_t>());
}

void ProtocoloServer::enviarVersion(uint32_t version) { enviarCadena4Bytes(version); }

void ProtocoloServer::enviarListado(const Listado& listado) {
    enviarCadena4Bytes(listado.version);
    enviarCadena1Byte(listado.hayCambios ? 1 : 0);
    if (!listado.hayCambios) {
        return;
    }
    if (listado.pedidos.size() > std::numeric_limits<uint16_t>::max()) {
        throw std::length_error("Demasiados pedidos para el protocolo.");
    }
    enviarCadena2Bytes(static_cast<uint16_t>(listado.pedidos.size()));
    for (const Pedido& pedido: listado.pedidos) {
        enviarPedido(pedido);
    }
}

void ProtocoloServer::enviarListadoFacturas(const ListadoFacturas& listado) {
    enviarCadena4Bytes(listado.version);
    enviarCadena1Byte(listado.hayCambios ? 1 : 0);
    if (!listado.hayCambios) {
        return;
    }
    enviarCadena4Bytes(static_cast<uint32_t>(listado.facturas.size()));
    for (const Factura& factura: listado.facturas) {
        enviarFactura(factura);
    }
}

void ProtocoloServer::enviarListadoCompras(const ListadoCompras& listado) {
    enviarCadena4Bytes(listado.version);
    enviarCadena1Byte(listado.hayCambios ? 1 : 0);
    if (!listado.hayCambios) {
        return;
    }
    enviarCadena4Bytes(static_cast<uint32_t>(listado.compras.size()));
    for (const Compra& compra: listado.compras) {
        enviarCompra(compra);
    }
}

void ProtocoloServer::enviarSesion(const ResultadoSesion& sesion) {
    enviarCadena1Byte(sesion.exito ? 0 : 1);
    enviarString(sesion.mensaje);
    enviarString(sesion.usuario);
    enviarCadena1Byte(static_cast<uint8_t>(sesion.rol));
    enviarCadena1Byte(sesion.debeCambiar ? 1 : 0);
}

void ProtocoloServer::enviarUsuarios(const std::vector<InfoUsuario>& usuarios) {
    enviarCadena2Bytes(static_cast<uint16_t>(usuarios.size()));
    for (const InfoUsuario& u: usuarios) {
        enviarString(u.usuario);
        enviarCadena1Byte(static_cast<uint8_t>(u.rol));
        enviarCadena1Byte(u.debeCambiar ? 1 : 0);
    }
}

// ---------------------------------------------------------------- Client

void ProtocoloClient::saludar() {
    enviarExacto(MARCA_SALUDO, LARGO_MARCA);
    enviarCadena1Byte(VERSION_PROTOCOLO);

    char marca[LARGO_MARCA];
    uint8_t version = 0;
    try {
        recibirExacto(marca, LARGO_MARCA);
        version = leerCadena1Byte();
    } catch (const ConexionCerradaError&) {
        // Un programa que no entiende el saludo corta la conexión.
        throw ProtocoloIncompatibleError("cortó la conexión al saludar");
    }
    if (std::string(marca, LARGO_MARCA) != MARCA_SALUDO) {
        throw ProtocoloIncompatibleError("no respondió como el servidor del tablero");
    }
    if (version != VERSION_PROTOCOLO) {
        throw ProtocoloIncompatibleError("es de otra versión del programa");
    }
}

Respuesta ProtocoloClient::recibirRespuesta() {
    Respuesta respuesta;
    respuesta.exito = leerCadena1Byte() == STATUS_EXITO;
    respuesta.mensaje = leerString();
    respuesta.idPedido = leerCadena4Bytes();
    return respuesta;
}

uint32_t ProtocoloClient::esperarCambios(uint32_t versionConocida) {
    enviarCadena1Byte(static_cast<uint8_t>(Operacion::EsperarCambios));
    enviarCadena4Bytes(versionConocida);
    return leerCadena4Bytes();
}

Listado ProtocoloClient::listar(uint32_t versionConocida) {
    enviarCadena1Byte(static_cast<uint8_t>(Operacion::Listar));
    enviarCadena4Bytes(versionConocida);

    Listado listado;
    listado.version = leerCadena4Bytes();
    listado.hayCambios = leerCadena1Byte() != 0;
    if (listado.hayCambios) {
        uint16_t cantidad = leerCadena2Bytes();
        listado.pedidos.reserve(cantidad);
        for (uint16_t i = 0; i < cantidad; ++i) {
            listado.pedidos.push_back(recibirPedido());
        }
    }
    return listado;
}

Respuesta ProtocoloClient::crear(const Pedido& pedido) {
    enviarCadena1Byte(static_cast<uint8_t>(Operacion::Crear));
    enviarPedido(pedido);
    return recibirRespuesta();
}

Respuesta ProtocoloClient::actualizar(const Pedido& pedido) {
    enviarCadena1Byte(static_cast<uint8_t>(Operacion::Actualizar));
    enviarPedido(pedido);
    return recibirRespuesta();
}

Respuesta ProtocoloClient::eliminar(uint32_t idPedido) {
    enviarCadena1Byte(static_cast<uint8_t>(Operacion::Eliminar));
    enviarCadena4Bytes(idPedido);
    return recibirRespuesta();
}

Respuesta ProtocoloClient::subirNota(uint32_t idPedido, const std::vector<uint8_t>& datos,
                                     Operacion operacion) {
    if (datos.size() > TAMANIO_MAXIMO_NOTA) {
        return {false, "El PDF pesa más de 25 MB: no se puede guardar.", idPedido};
    }
    enviarCadena1Byte(static_cast<uint8_t>(operacion));
    enviarCadena4Bytes(idPedido);
    enviarBytes(datos);
    return recibirRespuesta();
}

Nota ProtocoloClient::pedirNota(uint32_t idPedido, Operacion operacion) {
    enviarCadena1Byte(static_cast<uint8_t>(operacion));
    enviarCadena4Bytes(idPedido);
    Nota nota;
    nota.exito = leerCadena1Byte() == STATUS_EXITO;
    nota.mensaje = leerString();
    nota.datos = recibirBytes();
    return nota;
}

ListadoFacturas ProtocoloClient::listarFacturas(uint32_t versionConocida) {
    enviarCadena1Byte(static_cast<uint8_t>(Operacion::ListarFacturas));
    enviarCadena4Bytes(versionConocida);
    ListadoFacturas listado;
    listado.version = leerCadena4Bytes();
    listado.hayCambios = leerCadena1Byte() != 0;
    if (!listado.hayCambios) {
        return listado;
    }
    uint32_t cantidad = leerCadena4Bytes();
    if (cantidad > 1000000) {
        throw std::runtime_error("Cantidad de facturas inválida.");
    }
    listado.facturas.reserve(cantidad);
    for (uint32_t i = 0; i < cantidad; ++i) {
        listado.facturas.push_back(recibirFactura());
    }
    return listado;
}

Respuesta ProtocoloClient::crearFactura(const Factura& factura) {
    enviarCadena1Byte(static_cast<uint8_t>(Operacion::CrearFactura));
    enviarFactura(factura);
    return recibirRespuesta();
}

Respuesta ProtocoloClient::actualizarFactura(const Factura& factura) {
    enviarCadena1Byte(static_cast<uint8_t>(Operacion::ActualizarFactura));
    enviarFactura(factura);
    return recibirRespuesta();
}

Respuesta ProtocoloClient::eliminarFactura(uint32_t idFactura) {
    enviarCadena1Byte(static_cast<uint8_t>(Operacion::EliminarFactura));
    enviarCadena4Bytes(idFactura);
    return recibirRespuesta();
}

ListadoCompras ProtocoloClient::listarCompras(uint32_t versionConocida) {
    enviarCadena1Byte(static_cast<uint8_t>(Operacion::ListarCompras));
    enviarCadena4Bytes(versionConocida);
    ListadoCompras listado;
    listado.version = leerCadena4Bytes();
    listado.hayCambios = leerCadena1Byte() != 0;
    if (!listado.hayCambios) {
        return listado;
    }
    uint32_t cantidad = leerCadena4Bytes();
    for (uint32_t i = 0; i < cantidad; ++i) {
        listado.compras.push_back(recibirCompra());
    }
    return listado;
}

Respuesta ProtocoloClient::crearCompra(const Compra& compra, const std::vector<uint8_t>& pdf) {
    if (pdf.size() > TAMANIO_MAXIMO_NOTA) {
        return {false, "El PDF pesa más de 25 MB.", 0};
    }
    enviarCadena1Byte(static_cast<uint8_t>(Operacion::CrearCompra));
    enviarCompra(compra);
    enviarBytes(pdf);
    return recibirRespuesta();
}

Respuesta ProtocoloClient::actualizarCompra(const Compra& compra) {
    enviarCadena1Byte(static_cast<uint8_t>(Operacion::ActualizarCompra));
    enviarCompra(compra);
    return recibirRespuesta();
}

Respuesta ProtocoloClient::eliminarCompra(uint32_t idCompra) {
    enviarCadena1Byte(static_cast<uint8_t>(Operacion::EliminarCompra));
    enviarCadena4Bytes(idCompra);
    return recibirRespuesta();
}

namespace {

Rol rolValido(uint8_t valor) {
    if (valor > static_cast<uint8_t>(Rol::Facturacion)) {
        throw std::runtime_error("Rol inválido.");
    }
    return static_cast<Rol>(valor);
}

}  // namespace

ResultadoSesion ProtocoloClient::iniciarSesion(const std::string& usuario,
                                               const std::string& contrasenia) {
    enviarCadena1Byte(static_cast<uint8_t>(Operacion::IniciarSesion));
    enviarString(usuario);
    enviarString(contrasenia);
    ResultadoSesion sesion;
    sesion.exito = leerCadena1Byte() == 0;
    sesion.mensaje = leerString();
    sesion.usuario = leerString();
    sesion.rol = rolValido(leerCadena1Byte());
    sesion.debeCambiar = leerCadena1Byte() != 0;
    return sesion;
}

Respuesta ProtocoloClient::cambiarContrasenia(const std::string& usuario, const std::string& actual,
                                              const std::string& nueva) {
    enviarCadena1Byte(static_cast<uint8_t>(Operacion::CambiarContrasenia));
    enviarString(usuario);
    enviarString(actual);
    enviarString(nueva);
    return recibirRespuesta();
}

CambiosPedidos ProtocoloClient::listarCambios(uint32_t versionConocida) {
    enviarCadena1Byte(static_cast<uint8_t>(Operacion::ListarCambios));
    enviarCadena4Bytes(versionConocida);
    CambiosPedidos cambios;
    cambios.version = leerCadena4Bytes();
    uint8_t modo = leerCadena1Byte();
    if (modo > static_cast<uint8_t>(CambiosPedidos::Modo::Parcial)) {
        throw std::runtime_error("Respuesta inválida del servidor.");
    }
    cambios.modo = static_cast<CambiosPedidos::Modo>(modo);
    if (cambios.modo == CambiosPedidos::Modo::SinCambios) {
        return cambios;
    }
    uint32_t cantidad = leerCadena4Bytes();
    cambios.pedidos.reserve(std::min<uint32_t>(cantidad, 100000));
    for (uint32_t i = 0; i < cantidad; ++i) {
        cambios.pedidos.push_back(recibirPedido());
    }
    if (cambios.modo == CambiosPedidos::Modo::Parcial) {
        uint32_t eliminados = leerCadena4Bytes();
        for (uint32_t i = 0; i < eliminados; ++i) {
            cambios.eliminados.push_back(leerCadena4Bytes());
        }
    }
    return cambios;
}

Archivados ProtocoloClient::listarArchivados() {
    enviarCadena1Byte(static_cast<uint8_t>(Operacion::ListarArchivados));
    Archivados archivados;
    archivados.fechaCorte = leerString();
    uint32_t cantidad = leerCadena4Bytes();
    for (uint32_t i = 0; i < cantidad; ++i) {
        archivados.pedidos.push_back(recibirPedido());
    }
    return archivados;
}

Respuesta ProtocoloClient::registrarObservador(const std::string& nombrePc) {
    enviarCadena1Byte(static_cast<uint8_t>(Operacion::RegistrarObservador));
    enviarString(nombrePc);
    return recibirRespuesta();
}

ConsultaArchivos ProtocoloClient::consultarArchivos(const std::string& clave,
                                                    const std::string& empresa,
                                                    const std::string& carpeta,
                                                    const std::vector<ArchivoObservado>& lista) {
    if (lista.size() > MAXIMO_ARCHIVOS_CONSULTA) {
        throw std::invalid_argument("Demasiados archivos en una consulta.");
    }
    enviarCadena1Byte(static_cast<uint8_t>(Operacion::ConsultarArchivos));
    enviarString(clave);
    enviarString(empresa);
    enviarString(carpeta);
    enviarCadena4Bytes(static_cast<uint32_t>(lista.size()));
    for (const ArchivoObservado& a: lista) {
        enviarString(a.archivo);
        enviarCadena8Bytes(a.tamanio);
        enviarCadena8Bytes(static_cast<uint64_t>(a.modificado));
    }
    ConsultaArchivos consulta;
    consulta.exito = leerCadena1Byte() == STATUS_EXITO;
    consulta.mensaje = leerString();
    consulta.generacion = leerCadena4Bytes();
    uint32_t cantidad = leerCadena4Bytes();
    if (cantidad > lista.size()) {
        throw std::runtime_error("Respuesta inválida del servidor.");
    }
    consulta.pedidos.resize(cantidad);
    for (uint32_t& posicion: consulta.pedidos) {
        posicion = leerCadena4Bytes();
    }
    return consulta;
}

Respuesta ProtocoloClient::entregarArchivo(const std::string& clave, const std::string& empresa,
                                           const std::string& archivo, int64_t modificado,
                                           const std::vector<uint8_t>& datos) {
    if (datos.size() > TAMANIO_MAXIMO_NOTA) {
        return {false, "El PDF pesa más de 25 MB.", 0};
    }
    enviarCadena1Byte(static_cast<uint8_t>(Operacion::EntregarArchivo));
    enviarString(clave);
    enviarString(empresa);
    enviarString(archivo);
    enviarCadena8Bytes(static_cast<uint64_t>(modificado));
    enviarBytes(datos);
    return recibirRespuesta();
}

Respuesta ProtocoloClient::operacionConTexto(Operacion operacion, const std::string& empresa,
                                             const std::string& texto) {
    enviarCadena1Byte(static_cast<uint8_t>(operacion));
    switch (operacion) {
        case Operacion::PedirImpagasAnteriores:
            enviarString(empresa);
            break;
        case Operacion::GuardarImpagasAnteriores:
        case Operacion::AgregarArchivosVistos:
            enviarString(empresa);
            enviarString(texto);
            break;
        case Operacion::EstadoObservadores:
            break;
        case Operacion::PedirDatosReporte:
        case Operacion::GuardarDatosReporte:
            enviarString(texto);
            break;
        default:
            throw std::invalid_argument("Operación sin texto.");
    }
    return recibirRespuesta();
}

Respuesta ProtocoloClient::pedirCatalogo() {
    enviarCadena1Byte(static_cast<uint8_t>(Operacion::PedirCatalogo));
    return recibirRespuesta();
}

Respuesta ProtocoloClient::administrar(Operacion operacion, const std::string& usuario,
                                       const std::string& contrasenia, const std::string& texto) {
    switch (operacion) {
        case Operacion::ConfiguracionInicial:
        case Operacion::GuardarCatalogo:
        case Operacion::CrearUsuario:
        case Operacion::EliminarUsuario:
        case Operacion::CambiarRolUsuario:
        case Operacion::ResetearConTemporal:
            break;
        default:
            throw std::invalid_argument("Operación de administración inválida.");
    }
    enviarCadena1Byte(static_cast<uint8_t>(operacion));
    enviarString(usuario);
    enviarString(contrasenia);
    enviarString(texto);
    return recibirRespuesta();
}

std::vector<InfoUsuario> ProtocoloClient::listarUsuarios() {
    enviarCadena1Byte(static_cast<uint8_t>(Operacion::ListarUsuarios));
    uint16_t cantidad = leerCadena2Bytes();
    std::vector<InfoUsuario> usuarios;
    for (uint16_t i = 0; i < cantidad; ++i) {
        InfoUsuario u;
        u.usuario = leerString();
        u.rol = rolValido(leerCadena1Byte());
        u.debeCambiar = leerCadena1Byte() != 0;
        usuarios.push_back(u);
    }
    return usuarios;
}
