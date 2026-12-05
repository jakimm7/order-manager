#include "manejador_cliente.h"

#include <algorithm>

#include <chrono>

namespace {
// Operaciones que tardan más que esto en la PC principal quedan anotadas como LENTO.
constexpr long long UMBRAL_LENTO_MS = 300;
}  // namespace

#include <exception>
#include <stdexcept>
#include <utility>

#include "bitacora.h"
#include "../common_src/reporte.h"
#include "../common_src/texto.h"

namespace {

std::string describir(const Factura& factura) {
    return factura.descripcion() + " de " + factura.razonSocial + " (" + factura.vendedor + ")";
}

std::string describir(const Pedido& pedido) {
    return pedido.razonSocial + " (" + pedido.referencia() + ")";
}

}  // namespace

ManejadorCliente::ManejadorCliente(Socket peer, RegistroPedidos& registro,
                                   RegistroFacturas& facturas, RegistroCompras& compras,
                                   RegistroUsuarios& usuarios, RegistroCatalogo& catalogo,
                                   const Distribucion& distribucion):
        protocolo(std::move(peer)),
        registro(registro),
        facturas(facturas),
        compras(compras),
        usuarios(usuarios),
        catalogo(catalogo),
        distribucion(distribucion) {
    direccion = protocolo.direccionRemota();
    nombre = direccion;
}

bool ManejadorCliente::puede(std::initializer_list<Rol> roles) const {
    if (!conSesion) {
        return false;
    }
    if (rol == Rol::Administrador) {
        return true;
    }
    return std::find(roles.begin(), roles.end(), rol) != roles.end();
}

Respuesta ManejadorCliente::sinPermiso() const {
    if (!conSesion) {
        return {false,
                "Para hacer cambios hay que entrar con usuario y contraseña. Cerrá el programa y "
                "volvé a abrirlo.",
                0};
    }
    return {false, "El usuario " + usuario + " (" + rol::nombre(rol) + ") no puede hacer esto.",
            0};
}

ResultadoSesion ManejadorCliente::iniciarSesion(const std::string& pedido,
                                                const std::string& contrasenia) {
    ResultadoSesion sesion = usuarios.iniciar(pedido, contrasenia);
    if (!sesion.exito) {
        bitacora::anotar("Contraseña incorrecta para \"" + pedido + "\" desde " + direccion + ".");
        // Un segundo de espera: probar contraseñas a lo bruto lleva mucho.
        std::this_thread::sleep_for(std::chrono::seconds(1));
        return sesion;
    }
    // Con la contraseña inicial todavía no hay sesión: primero hay que cambiarla.
    if (!sesion.debeCambiar) {
        bool nueva = !conSesion || usuario != sesion.usuario;
        conSesion = true;
        usuario = sesion.usuario;
        rol = sesion.rol;
        nombre = usuario + " (" + direccion + ")";
        if (nueva) {
            bitacora::anotar(usuario + " entró desde " + direccion + ".");
        }
    }
    return sesion;
}

Respuesta ManejadorCliente::cambiarContrasenia(const Comando& comando) {
    ResultadoSesion sesion;
    try {
        sesion = usuarios.cambiar(comando.usuario, comando.contrasenia, comando.contraseniaNueva);
    } catch (const std::exception& e) {
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        return {false, e.what(), 0};
    }
    conSesion = true;
    usuario = sesion.usuario;
    rol = sesion.rol;
    nombre = usuario + " (" + direccion + ")";
    bitacora::anotar(usuario + " cambió su contraseña.");
    return {true, "Contraseña cambiada.", 0};
}

Respuesta ManejadorCliente::pedirCatalogo() const {
    return {true, catalogo.texto(), usuarios.vacio() ? 1u : 0u};
}

namespace {

Rol rolDeTexto(const std::string& texto) {
    if (texto.size() != 1 || texto[0] < '0' || texto[0] > '0' + static_cast<int>(Rol::Facturacion)) {
        throw std::invalid_argument("Rol inválido.");
    }
    return static_cast<Rol>(texto[0] - '0');
}

}  // namespace

Respuesta ManejadorCliente::administrar(const Comando& comando) {
    const std::string& otro = comando.usuario;
    try {
        if (comando.operacion == Operacion::ConfiguracionInicial) {
            // Sin sesión: sólo se puede mientras el sistema no tenga ningún usuario. Primero
            // se valida el catálogo, así un error no deja el administrador creado a medias.
            if (!usuarios.vacio()) {
                return {false, "El sistema ya está configurado: entrá con tu usuario.", 0};
            }
            catalogo::desdeTexto(comando.texto);
            usuarios.crearAdministradorInicial(texto::recortar(otro), comando.contrasenia);
            catalogo.guardar(comando.texto);
            bitacora::anotar("Configuración inicial desde " + direccion + ": administrador " +
                             texto::recortar(otro) + ".");
            return {true, "Sistema configurado.", 0};
        }
        if (!puede({})) {
            return sinPermiso();
        }
        switch (comando.operacion) {
            case Operacion::GuardarCatalogo:
                catalogo.guardar(comando.texto);
                bitacora::anotar(nombre + " cambió las empresas y los vendedores.");
                return {true, "Empresas y vendedores guardados.", 0};
            case Operacion::CrearUsuario: {
                Rol nuevoRol = rolDeTexto(comando.texto);
                usuarios.crear(texto::recortar(otro), nuevoRol, comando.contrasenia);
                bitacora::anotar(nombre + " creó el usuario " + texto::recortar(otro) + " (" +
                                 rol::nombre(nuevoRol) + ").");
                return {true, "Usuario " + texto::recortar(otro) + " creado. Al entrar le va a "
                              "pedir elegir su contraseña.",
                        0};
            }
            case Operacion::EliminarUsuario:
                usuarios.eliminar(otro, usuario);
                bitacora::anotar(nombre + " quitó el usuario " + otro + ".");
                return {true, "Usuario " + otro + " quitado.", 0};
            case Operacion::CambiarRolUsuario: {
                Rol nuevoRol = rolDeTexto(comando.texto);
                usuarios.cambiarRol(otro, nuevoRol, usuario);
                bitacora::anotar(nombre + " cambió el rol de " + otro + " a " +
                                 rol::nombre(nuevoRol) + ".");
                return {true, otro + " ahora es " + rol::nombre(nuevoRol) + ".", 0};
            }
            case Operacion::ResetearConTemporal:
                usuarios.resetear(otro, comando.contrasenia);
                bitacora::anotar(nombre + " reseteó la contraseña de " + otro + ".");
                return {true, "Contraseña de " + otro + " reseteada. Al entrar le va a pedir "
                              "una nueva.",
                        0};
            default:
                return {false, "Operación inválida.", 0};
        }
    } catch (const std::invalid_argument& e) {
        return {false, e.what(), 0};
    } catch (const std::exception& e) {
        bitacora::anotar(std::string("Error de configuración: ") + e.what());
        return {false, std::string("No se pudo guardar: ") + e.what(), 0};
    }
}

void ManejadorCliente::iniciar() { hilo = std::thread(&ManejadorCliente::atender, this); }

bool ManejadorCliente::termino() const { return terminado; }

void ManejadorCliente::detener() {
    deteniendo = true;
    protocolo.interrumpir();
    esperar();
}

void ManejadorCliente::esperar() {
    if (hilo.joinable()) {
        hilo.join();
    }
}

void ManejadorCliente::atender() {
    TipoConexion tipo = TipoConexion::Pedidos;
    try {
        tipo = protocolo.recibirSaludo();
    } catch (const std::exception& e) {
        if (!deteniendo) {
            bitacora::anotar("Se rechazó una conexión de " + nombre +
                             ": no es un programa del tablero o es de otra versión (" + e.what() +
                             ").");
        }
        // Cortar ya: si no, el otro programa se queda esperando una respuesta.
        protocolo.interrumpir();
        terminado = true;
        return;
    }

    if (tipo == TipoConexion::Actualizacion) {
        atenderActualizacion();
        terminado = true;
        return;
    }

    bitacora::anotar("Se conectó " + nombre + ".");
    try {
        while (true) {
            Comando comando = protocolo.recibirComando();
            auto inicio = std::chrono::steady_clock::now();
            procesar(comando);
            auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                              std::chrono::steady_clock::now() - inicio)
                              .count();
            // Para encontrar demoras: lo que tarda en la PC principal (sin la red). EsperarCambios
            // espera a propósito, y el observador lee PDF: ésos no cuentan.
            if (ms >= UMBRAL_LENTO_MS && comando.operacion != Operacion::EsperarCambios &&
                comando.operacion != Operacion::EntregarArchivo) {
                bitacora::anotar("LENTO: " + nombre + ", operación " +
                                 std::to_string(static_cast<int>(comando.operacion)) +
                                 ", tardó " + std::to_string(ms) + " ms en esta PC.");
            }
        }
    } catch (const ConexionCerradaError&) {
        // El cliente cerró la conexión: es lo normal al cerrar el programa.
    } catch (const std::exception& e) {
        if (!deteniendo) {
            bitacora::anotar("Se cortó la conexión con " + nombre + ": " + e.what());
        }
    }
    if (!deteniendo) {
        bitacora::anotar("Se desconectó " + nombre + ".");
    }
    terminado = true;
}

void ManejadorCliente::atenderActualizacion() {
    size_t enviados = 0;
    std::string version;
    try {
        while (true) {
            uint8_t operacion = protocolo.recibirOperacionActualizacion();
            if (operacion == actualizacion::OP_MANIFIESTO) {
                actualizacion::Manifiesto manifiesto = distribucion.manifiesto();
                version = manifiesto.version;
                protocolo.enviarManifiesto(manifiesto);
            } else if (operacion == actualizacion::OP_ARCHIVO) {
                std::string archivo = protocolo.recibirNombreArchivo();
                std::vector<uint8_t> datos;
                try {
                    datos = distribucion.leer(archivo);
                } catch (const std::exception& e) {
                    protocolo.enviarArchivoPrograma(false, e.what(), {});
                    continue;
                }
                protocolo.enviarArchivoPrograma(true, "", datos);
                ++enviados;
            } else {
                throw std::runtime_error("operación de actualización desconocida");
            }
        }
    } catch (const ConexionCerradaError&) {
        // El actualizador terminó.
    } catch (const std::exception& e) {
        if (!deteniendo) {
            bitacora::anotar("Se cortó la actualización de " + nombre + ": " + e.what());
        }
    }
    if (enviados > 0 && !deteniendo) {
        bitacora::anotar(nombre + " se actualizó a la versión " + version + " (" +
                         std::to_string(enviados) + " archivos).");
    }
}

uint32_t ManejadorCliente::esperarCambios(uint32_t versionConocida) const {
    // De a medio segundo, para poder cerrar el servidor sin esperar los 20 segundos.
    constexpr auto TRAMO = std::chrono::milliseconds(500);
    constexpr int TRAMOS = 40;
    uint32_t version = versionConocida;
    for (int i = 0; i < TRAMOS && version == versionConocida && !deteniendo; ++i) {
        version = registro.esperarCambios(versionConocida, TRAMO);
    }
    return version;
}

void ManejadorCliente::procesar(const Comando& comando) {
    switch (comando.operacion) {
        case Operacion::Listar:
            protocolo.enviarListado(registro.listar(comando.versionConocida));
            break;
        case Operacion::EsperarCambios:
            protocolo.enviarVersion(esperarCambios(comando.versionConocida));
            break;
        case Operacion::ListarCambios:
            protocolo.enviarCambios(registro.listarCambios(comando.versionConocida));
            break;
        case Operacion::ListarArchivados:
            protocolo.enviarArchivados(registro.listarArchivados());
            break;
        case Operacion::Crear:
            protocolo.enviarRespuesta(puede({Rol::Carga}) ? crear(comando.pedido) : sinPermiso());
            break;
        case Operacion::Actualizar:
            protocolo.enviarRespuesta(
                    puede({Rol::Carga, Rol::Deposito, Rol::Facturacion})
                            ? actualizar(comando.pedido)
                            : sinPermiso());
            break;
        case Operacion::Eliminar:
            protocolo.enviarRespuesta(puede({Rol::Carga}) ? eliminar(comando.pedido.id)
                                                          : sinPermiso());
            break;
        case Operacion::SubirNota:
            protocolo.enviarRespuesta(puede({Rol::Carga})
                                              ? subirNota(comando.pedido.id, comando.datos)
                                              : sinPermiso());
            break;
        case Operacion::PedirNota:
            protocolo.enviarNota(pedirNota(comando.pedido.id));
            break;
        case Operacion::ListarFacturas:
            // Sin permiso: como si no hubiera cambios (no se ven las facturas).
            protocolo.enviarListadoFacturas(puede({Rol::Facturacion})
                                                    ? facturas.listar(comando.versionConocida)
                                                    : ListadoFacturas{});
            break;
        case Operacion::CrearFactura:
            protocolo.enviarRespuesta(puede({Rol::Facturacion}) ? crearFactura(comando.factura)
                                                                : sinPermiso());
            break;
        case Operacion::ActualizarFactura:
            protocolo.enviarRespuesta(puede({Rol::Facturacion}) ? actualizarFactura(comando.factura)
                                                                : sinPermiso());
            break;
        case Operacion::EliminarFactura:
            protocolo.enviarRespuesta(puede({Rol::Facturacion})
                                              ? eliminarFactura(comando.factura.id)
                                              : sinPermiso());
            break;
        case Operacion::SubirPdfFactura:
            protocolo.enviarRespuesta(puede({Rol::Facturacion})
                                              ? subirPdfFactura(comando.pedido.id, comando.datos)
                                              : sinPermiso());
            break;
        case Operacion::ListarCompras:
            if (puede({Rol::Carga, Rol::Deposito})) {
                protocolo.enviarListadoCompras(compras.listar(comando.versionConocida));
            } else {
                ListadoCompras vacio;  // sin permiso: nunca hay compras para mostrar
                vacio.version = comando.versionConocida;
                protocolo.enviarListadoCompras(vacio);
            }
            break;
        case Operacion::CrearCompra:
        case Operacion::ActualizarCompra:
        case Operacion::EliminarCompra:
            protocolo.enviarRespuesta(puede({Rol::Carga, Rol::Deposito}) ? operacionCompra(comando)
                                                                        : sinPermiso());
            break;
        case Operacion::PedirPdfCompra:
            if (puede({Rol::Carga, Rol::Deposito})) {
                protocolo.enviarNota(pedirPdfCompra(comando.compra.id));
            } else {
                Nota nota;
                nota.mensaje = sinPermiso().mensaje;
                protocolo.enviarNota(nota);
            }
            break;
        case Operacion::PedirPdfFactura:
            if (puede({Rol::Facturacion})) {
                protocolo.enviarNota(pedirPdfFactura(comando.pedido.id));
            } else {
                Nota nota;
                nota.mensaje = sinPermiso().mensaje;
                protocolo.enviarNota(nota);
            }
            break;
        case Operacion::RegistrarObservador:
            protocolo.enviarRespuesta(puede({Rol::Facturacion}) ? registrarObservador(comando.texto)
                                                                : sinPermiso());
            break;
        case Operacion::ConsultarArchivos:
            // El observador no inicia sesión: se identifica con su clave.
            protocolo.enviarConsulta(consultarArchivos(comando));
            break;
        case Operacion::EntregarArchivo:
            protocolo.enviarRespuesta(entregarArchivo(comando));
            break;
        case Operacion::PedirImpagasAnteriores:
        case Operacion::GuardarImpagasAnteriores:
        case Operacion::EstadoObservadores:
        case Operacion::AgregarArchivosVistos:
            protocolo.enviarRespuesta(puede({Rol::Facturacion}) ? operacionObservador(comando)
                                                                : sinPermiso());
            break;
        case Operacion::PedirDatosReporte:
            protocolo.enviarRespuesta(
                    puede({}) ? Respuesta{true, registro.datosReporte(reporte::idsDe(comando.texto)),
                                          0}
                              : sinPermiso());
            break;
        case Operacion::GuardarDatosReporte:
            protocolo.enviarRespuesta(puede({}) ? guardarDatosReporte(comando.texto)
                                                : sinPermiso());
            break;
        case Operacion::IniciarSesion:
            protocolo.enviarSesion(iniciarSesion(comando.usuario, comando.contrasenia));
            break;
        case Operacion::CambiarContrasenia:
            protocolo.enviarRespuesta(cambiarContrasenia(comando));
            break;
        case Operacion::ResetearContrasenia:
            protocolo.enviarRespuesta({false,
                                       "Este programa es de una versión anterior: cerralo y "
                                       "volvé a abrirlo para actualizarlo.",
                                       0});
            break;
        case Operacion::PedirCatalogo:
            protocolo.enviarRespuesta(pedirCatalogo());
            break;
        case Operacion::ConfiguracionInicial:
        case Operacion::GuardarCatalogo:
        case Operacion::CrearUsuario:
        case Operacion::EliminarUsuario:
        case Operacion::CambiarRolUsuario:
        case Operacion::ResetearConTemporal:
            protocolo.enviarRespuesta(administrar(comando));
            break;
        case Operacion::ListarUsuarios:
            protocolo.enviarUsuarios(puede({}) ? usuarios.listar() : std::vector<InfoUsuario>{});
            break;
    }
}

Respuesta ManejadorCliente::crear(const Pedido& recibido) {
    Pedido pedido;
    try {
        pedido = registro.crear(recibido);
    } catch (const std::exception& e) {
        return {false, e.what(), 0};
    }
    std::string mensaje = "Pedido de " + describir(pedido) + " cargado.";
    if (pedido.cerrado()) {
        mensaje += " Está entregado y facturado: queda en el historial.";
    }
    bitacora::anotar(nombre + " cargó " + describir(pedido) + ".");
    mensaje += facturarSiYaLlegoLaFactura(pedido);
    return {true, mensaje, pedido.id};
}

Respuesta ManejadorCliente::actualizar(const Pedido& recibido) {
    Pedido pedido;
    try {
        pedido = registro.actualizar(recibido);
    } catch (const std::exception& e) {
        return {false, e.what(), 0};
    }
    std::string mensaje = "Pedido de " + describir(pedido) + " actualizado.";
    if (pedido.cerrado()) {
        mensaje += " Está entregado y facturado: pasó al historial.";
    }
    bitacora::anotar(nombre + " actualizó " + describir(pedido) + ": " +
                     estado::facturado(pedido.facturado) + ", " +
                     estado::completo(pedido.completo) + ", " +
                     estado::mercaderia(pedido.enStock) + ", bordado " +
                     estado::bordado(pedido.bordado) + ", " + estado::entrega(pedido.entrega) +
                     (pedido.armadoPor.empty() ? "" : ", armado por " + pedido.armadoPor) +
                     (pedido.bultos == 0 ? "" : ", " + std::to_string(pedido.bultos) + " bultos") +
                     (pedido.esperaPago ? ", ESPERA EL PAGO" : "") +
                     (recibido.repartidorNuevo.empty() || pedido.entrega == EstadoEntrega::NoEntregado
                              ? ""
                              : ", repartido por " + texto::recortar(recibido.repartidorNuevo)) +
                     (pedido.envio == TipoEnvio::SinDefinir
                              ? ""
                              : ", envío " + estado::envioCompleto(pedido.envio)) +
                     ".");
    // Por ejemplo, si se le acaba de poner el monto: quizás su factura ya llegó.
    mensaje += facturarSiYaLlegoLaFactura(pedido);
    return {true, mensaje, pedido.id};
}

Respuesta ManejadorCliente::subirNota(uint32_t id, const std::vector<uint8_t>& datos) {
    Pedido pedido;
    try {
        pedido = registro.guardarNota(id, datos);
    } catch (const std::exception& e) {
        return {false, std::string("No se pudo guardar el PDF de la nota: ") + e.what(), id};
    }
    bitacora::anotar(nombre + " guardó el PDF de la nota de " + describir(pedido) + ".");
    return {true, "PDF de la nota de " + describir(pedido) + " guardado.", id};
}

Nota ManejadorCliente::pedirNota(uint32_t id) {
    Nota nota;
    Pedido pedido;
    try {
        nota.datos = registro.leerNota(id, pedido);
    } catch (const std::exception& e) {
        nota.mensaje = e.what();
        return nota;
    }
    nota.exito = true;
    nota.mensaje = describir(pedido);
    return nota;
}

Respuesta ManejadorCliente::eliminar(uint32_t id) {
    Pedido pedido;
    try {
        pedido = registro.eliminar(id);
    } catch (const std::exception& e) {
        return {false, e.what(), 0};
    }
    bitacora::anotar(nombre + " eliminó " + describir(pedido) + ".");
    return {true, "Pedido de " + describir(pedido) + " eliminado.", pedido.id};
}

std::string ManejadorCliente::facturarPedidoDe(const Factura& factura) {
    if (!RegistroFacturas::cuentaParaVincular(factura)) {
        return "";
    }
    try {
        std::optional<Pedido> pedido = registro.facturarSiCoincide(
                texto::claveRazonSocial(factura.razonSocial), factura.montoNeto);
        if (!pedido) {
            return "";
        }
        facturas.vincular(factura.id, pedido->id);
        bitacora::anotar("La factura " + describir(factura) + " coincide con " +
                         describir(*pedido) + ": se marcó facturado.");
        return " Coincide con el pedido " + describir(*pedido) + ": se marcó facturado.";
    } catch (const std::exception& e) {
        bitacora::anotar("No se pudo marcar facturado el pedido de la factura " +
                         describir(factura) + ": " + e.what());
        return "";
    }
}

std::string ManejadorCliente::facturarSiYaLlegoLaFactura(const Pedido& pedido) {
    if (pedido.montoNeto < 0) {
        return "";
    }
    if (pedido.facturado) {
        // Marcado facturado a mano: nunca se crea una factura; sólo se anota cuál de las ya
        // cargadas le corresponde (si hay una del mismo cliente y monto). Si no, nada.
        try {
            if (facturas.vinculadaA(pedido.id)) {
                return "";
            }
            std::optional<Factura> factura = facturas.buscarParaPedido(
                    texto::claveRazonSocial(pedido.razonSocial), pedido.montoNeto);
            if (!factura) {
                return "";
            }
            facturas.vincular(factura->id, pedido.id);
            bitacora::anotar("El pedido " + describir(pedido) + " (marcado facturado) es de la "
                             "factura " + describir(*factura) + ".");
            return " Es de la factura " + factura->descripcion() + ".";
        } catch (const std::exception& e) {
            bitacora::anotar("No se pudo vincular " + describir(pedido) + " con su factura: " +
                             e.what());
            return "";
        }
    }
    try {
        std::optional<Factura> factura = facturas.buscarParaPedido(
                texto::claveRazonSocial(pedido.razonSocial), pedido.montoNeto);
        if (!factura) {
            return "";
        }
        std::optional<Pedido> marcado = registro.facturar(pedido.id);
        if (!marcado) {
            return "";
        }
        facturas.vincular(factura->id, pedido.id);
        bitacora::anotar("El pedido " + describir(*marcado) + " coincide con la factura " +
                         describir(*factura) + ": se marcó facturado.");
        return " Ya llegó su factura (" + factura->descripcion() + "): se marcó facturado.";
    } catch (const std::exception& e) {
        bitacora::anotar("No se pudo marcar facturado " + describir(pedido) + ": " + e.what());
        return "";
    }
}

Respuesta ManejadorCliente::crearFactura(const Factura& recibida) {
    Factura factura;
    try {
        factura = facturas.crear(recibida);
    } catch (const std::exception& e) {
        return {false, e.what(), 0};
    }
    bitacora::anotar(nombre + " cargó la factura " + describir(factura) + ".");
    std::string vinculo = facturarPedidoDe(factura);
    return {true,
            comprobante::nombre(factura.tipo) + " " + describir(factura) + " cargada." + vinculo,
            factura.id};
}

Respuesta ManejadorCliente::actualizarFactura(const Factura& recibida) {
    Factura factura;
    try {
        factura = facturas.actualizar(recibida);
    } catch (const std::exception& e) {
        return {false, e.what(), 0};
    }
    bitacora::anotar(nombre + " actualizó la factura " + describir(factura) + ": " +
                     comprobante::pago(factura.pago) + ".");
    // Si se corrigió el monto o el cliente, puede que ahora coincida con un pedido.
    std::string vinculo = facturarPedidoDe(factura);
    return {true, comprobante::nombre(factura.tipo) + " " + describir(factura) + " actualizada." + vinculo,
            factura.id};
}

Respuesta ManejadorCliente::eliminarFactura(uint32_t id) {
    Factura factura;
    try {
        factura = facturas.eliminar(id);
    } catch (const std::exception& e) {
        return {false, e.what(), 0};
    }
    bitacora::anotar(nombre + " eliminó la factura " + describir(factura) + ".");
    // El observador no la vuelve a mandar (como "No cargar").
    if (!factura.archivo.empty()) {
        try {
            facturas.observador().marcarVisto(
                    factura.empresa, factura.archivo,
                    factura.vendedor.empty() ? "no cargar" : "eliminada");
        } catch (const std::exception& e) {
            bitacora::anotar(std::string("No se pudo anotar el archivo eliminado: ") + e.what());
        }
    }
    return {true, comprobante::nombre(factura.tipo) + " " + describir(factura) + " eliminada.",
            factura.id};
}

Respuesta ManejadorCliente::subirPdfFactura(uint32_t id, const std::vector<uint8_t>& datos) {
    Factura factura;
    try {
        factura = facturas.guardarPdf(id, datos);
    } catch (const std::exception& e) {
        return {false, std::string("No se pudo guardar el PDF de la factura: ") + e.what(), id};
    }
    return {true, "PDF de la factura " + describir(factura) + " guardado.", id};
}

Respuesta ManejadorCliente::guardarDatosReporte(const std::string& texto) {
    try {
        size_t cambiados = registro.guardarDatosReporte(reporte::parsear(texto));
        if (cambiados > 0) {
            bitacora::anotar(nombre + " anotó pendientes / fecha estimada de " +
                             std::to_string(cambiados) +
                             (cambiados == 1 ? " pedido" : " pedidos") + " (reporte).");
        }
        return {true, "", 0};
    } catch (const std::exception& e) {
        return {false, e.what(), 0};
    }
}

Respuesta ManejadorCliente::operacionCompra(const Comando& comando) {
    try {
        Compra c;
        std::string accion;
        if (comando.operacion == Operacion::CrearCompra) {
            c = compras.crear(comando.compra, comando.datos, usuario);
            accion = "adjuntó";
        } else if (comando.operacion == Operacion::ActualizarCompra) {
            c = compras.actualizar(comando.compra);
            accion = "modificó";
        } else {
            c = compras.eliminar(comando.compra.id);
            accion = "eliminó";
        }
        bitacora::anotar(nombre + " " + accion + " la orden de compra " + c.descripcion() + " (" +
                         c.fecha + ").");
        std::string mensaje = "Orden de compra " + c.descripcion() + " " +
                              (accion == "adjuntó" ? "cargada" : accion == "modificó"
                                                                         ? "modificada"
                                                                         : "eliminada") +
                              ".";
        return {true, mensaje, c.id};
    } catch (const std::invalid_argument& e) {
        return {false, e.what(), 0};
    } catch (const std::exception& e) {
        bitacora::anotar(std::string("Error con una orden de compra: ") + e.what());
        return {false, std::string("No se pudo guardar: ") + e.what(), 0};
    }
}

Nota ManejadorCliente::pedirPdfCompra(uint32_t id) {
    Nota nota;
    Compra compra;
    try {
        nota.datos = compras.leerPdf(id, compra);
    } catch (const std::exception& e) {
        nota.mensaje = e.what();
        return nota;
    }
    nota.exito = true;
    nota.mensaje = compra.descripcion();
    return nota;
}

Nota ManejadorCliente::pedirPdfFactura(uint32_t id) {
    Nota nota;
    Factura factura;
    try {
        nota.datos = facturas.leerPdf(id, factura);
    } catch (const std::exception& e) {
        nota.mensaje = e.what();
        return nota;
    }
    nota.exito = true;
    nota.mensaje = describir(factura);
    return nota;
}
