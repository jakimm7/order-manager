// Parte de ManejadorCliente: lo que manda el observador de facturas (ver registro_observador.h).

#include <algorithm>
#include <ctime>
#include <exception>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <system_error>

#include "../app_src/factura_pdf.h"
#include "../common_src/archivos_factura.h"
#include "../common_src/fecha.h"
#include "../common_src/texto.h"

#include "bitacora.h"
#include "manejador_cliente.h"

namespace fs = std::filesystem;

namespace {

std::tm local(std::time_t t) {
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    return tm;
}

std::string ddmmaaaa(std::time_t t) {
    std::tm tm = local(t);
    char texto[48];
    std::snprintf(texto, sizeof(texto), "%02d/%02d/%04d", tm.tm_mday, tm.tm_mon + 1,
                  tm.tm_year + 1900);
    return texto;
}

// Medianoche (hora local) del día dd/mm/aaaa.
std::time_t inicioDe(const std::string& dia) {
    std::tm tm{};
    tm.tm_mday = std::stoi(dia.substr(0, 2));
    tm.tm_mon = std::stoi(dia.substr(3, 2)) - 1;
    tm.tm_year = std::stoi(dia.substr(6, 4)) - 1900;
    tm.tm_isdst = -1;
    return std::mktime(&tm);
}

// "0010-00003669" -> "3669".
std::string numeroSolo(const std::string& numero) {
    std::string digitos;
    size_t guion = numero.find_last_of('-');
    std::string tramo = guion == std::string::npos ? numero : numero.substr(guion + 1);
    for (char c: tramo) {
        if (c >= '0' && c <= '9') {
            digitos += c;
        }
    }
    return digitos.empty() ? "" : archivos_factura::sinCerosAdelante(digitos);
}

std::string nombreSolo(const std::string& archivo) {
    size_t barra = archivo.find_last_of("/\\");
    return barra == std::string::npos ? archivo : archivo.substr(barra + 1);
}

bool esPdf(const std::vector<uint8_t>& datos) {
    static const std::string MARCA = "%PDF-";
    return datos.size() >= MARCA.size() && std::equal(MARCA.begin(), MARCA.end(), datos.begin());
}

std::vector<std::string> renglones(const std::string& texto) {
    std::vector<std::string> lista;
    std::istringstream entrada(texto);
    std::string linea;
    while (std::getline(entrada, linea)) {
        linea = texto::recortar(linea);
        if (!linea.empty()) {
            lista.push_back(linea);
        }
    }
    return lista;
}

}  // namespace

std::string ManejadorCliente::vendedorDelCliente(const std::string& razonSocial) const {
    std::string clave = texto::claveRazonSocial(razonSocial);
    if (clave.empty()) {
        return "";
    }
    std::set<std::string> encontrados = facturas.vendedoresDelCliente(clave);
    for (const Pedido& pedido: registro.listar(0).pedidos) {
        if (!pedido.vendedor.empty() && texto::claveRazonSocial(pedido.razonSocial) == clave) {
            encontrados.insert(pedido.vendedor);
        }
    }
    // Sólo si el cliente es de un único vendedor; si tiene varios, se pregunta.
    return encontrados.size() == 1 ? *encontrados.begin() : "";
}

Respuesta ManejadorCliente::registrarObservador(const std::string& nombrePc) {
    try {
        std::string clave = facturas.observador().registrar(nombrePc);
        bitacora::anotar(nombre + " autorizó al observador de facturas de la PC " + nombrePc + ".");
        return {true, clave, 0};
    } catch (const std::exception& e) {
        return {false, e.what(), 0};
    }
}

ConsultaArchivos ManejadorCliente::consultarArchivos(const Comando& comando) {
    RegistroObservador& observador = facturas.observador();
    ConsultaArchivos consulta;
    consulta.generacion = observador.generacionActual();
    if (!observador.pcDe(comando.clave)) {
        consulta.mensaje = "La clave del observador no es válida: en la PC de facturación, volvé "
                           "a elegir la carpeta en la pestaña de facturas.";
        return consulta;
    }
    observador.senal(comando.clave, comando.empresa, comando.carpeta);
    consulta.exito = true;
    if (comando.archivos.empty()) {
        return consulta;  // sólo avisa que sigue andando
    }
    const std::time_t inicio = inicioDe(archivos_factura::FECHA_INICIO);
    std::map<std::string, bool> cargados = facturas.archivosDe(comando.empresa);
    for (uint32_t i = 0; i < comando.archivos.size(); ++i) {
        const ArchivoObservado& a = comando.archivos[i];
        std::string clave = RegistroObservador::claveArchivo(a.archivo);
        auto cargado = cargados.find(clave);
        if (cargado != cargados.end()) {
            // Ya está cargada: sólo se pide si falta su PDF (las cargadas antes del observador).
            if (!cargado->second) {
                consulta.pedidos.push_back(i);
            }
            continue;
        }
        if (observador.visto(comando.empresa, a.archivo)) {
            continue;
        }
        std::string sigla = archivos_factura::sigla(a.archivo);
        if (sigla == "ND") {
            continue;  // notas de débito: no se cargan
        }
        if (static_cast<std::time_t>(a.modificado) >= inicio ||
            observador.enImpagas(comando.empresa, archivos_factura::numero(a.archivo))) {
            consulta.pedidos.push_back(i);
        }
    }
    return consulta;
}

Respuesta ManejadorCliente::entregarArchivo(const Comando& comando) {
    RegistroObservador& observador = facturas.observador();
    std::optional<std::string> pc = observador.pcDe(comando.clave);
    if (!pc) {
        return {false, "La clave del observador no es válida.", 0};
    }
    const std::string& empresa = comando.empresa;
    const std::string& archivo = comando.archivo;
    // Siempre se responde con éxito si el archivo quedó resuelto (cargado, descartado o
    // repetido): así el observador no lo vuelve a mandar. Error sólo si conviene reintentar.
    auto resuelto = [&](const std::string& mensaje, uint32_t id = 0) -> Respuesta {
        observador.anotar(comando.clave, empresa, nombreSolo(archivo) + ": " + mensaje);
        return {true, mensaje, id};
    };
    auto descartar = [&](const std::string& motivo) -> Respuesta {
        observador.marcarVisto(empresa, archivo, motivo);
        return resuelto("se descarta (" + motivo + ")");
    };
    try {
        if (!esPdf(comando.datos)) {
            return descartar("no es un PDF");
        }
        // Ya cargada (por ejemplo, desde la versión anterior, que no guardaba el PDF).
        if (std::optional<Factura> ya = facturas.porArchivo(empresa, archivo)) {
            if (!ya->tienePdf) {
                facturas.guardarPdf(ya->id, comando.datos);
                return resuelto("se guardó el PDF de " + ya->descripcion(), ya->id);
            }
            return resuelto("ya estaba cargada", ya->id);
        }
        if (observador.visto(empresa, archivo)) {
            return resuelto("ya se había descartado");
        }

        // Leer el PDF (pdftotext lee de un archivo: se guarda un momento y se borra).
        const std::string referencia = ddmmaaaa(static_cast<std::time_t>(comando.modificado));
        std::random_device azar;
        fs::path temporal = observador.carpetaTemporal() /
                            ("f" + std::to_string(azar()) + std::to_string(azar()) + ".pdf");
        {
            std::ofstream salida(temporal, std::ios::binary | std::ios::trunc);
            salida.write(reinterpret_cast<const char*>(comando.datos.data()),
                         static_cast<std::streamsize>(comando.datos.size()));
        }
        LecturaFactura lectura;
        try {
            lectura = leerFacturaPdf(temporal.u8string(), referencia);
        } catch (const std::exception&) {
            // No se pudo leer el texto: lo que diga el nombre del archivo; el resto, a mano.
            lectura = interpretarFactura("", nombreSolo(archivo), referencia);
        }
        std::error_code error;
        fs::remove(temporal, error);

        Factura factura = lectura.factura;
        factura.archivo = archivo;
        if (factura.empresa.empty()) {
            factura.empresa = empresa;  // las proformas no dicen la empresa
        }
        if (!archivos_factura::seCarga(archivo, factura.tipo, lectura.reconocido)) {
            return descartar("no es factura ni proforma");
        }

        // Anteriores a FECHA_INICIO: sólo las de la lista de impagas.
        std::string numero = archivos_factura::numero(archivo);
        if (numero.empty()) {
            numero = numeroSolo(factura.numero);
        }
        const bool deLista = observador.enImpagas(empresa, numero);
        const std::time_t inicio = inicioDe(archivos_factura::FECHA_INICIO);
        std::optional<std::string> fechaFactura = fecha::normalizar(factura.fecha);
        bool vieja = static_cast<std::time_t>(comando.modificado) < inicio ||
                     (fechaFactura && fecha::clave(*fechaFactura) <
                                              fecha::clave(archivos_factura::FECHA_INICIO));
        if (vieja && !deLista) {
            return descartar(std::string("anterior al ") + archivos_factura::FECHA_INICIO);
        }

        // El mismo comprobante en otro archivo (una copia, una reimpresión): no va dos veces.
        if (std::optional<Factura> igual = facturas.porComprobante(factura)) {
            if (!igual->tienePdf) {
                facturas.guardarPdf(igual->id, comando.datos);
            }
            return descartar("repetida: " + igual->descripcion() + " ya está cargada");
        }

        // Si se leyó todo y el cliente es de un solo vendedor, se carga sola; si no, queda
        // esperando que en la PC de facturación le asignen el vendedor.
        factura.vendedor = lectura.faltantes.empty() ? vendedorDelCliente(factura.razonSocial) : "";
        factura.pago = EstadoPago::Impaga;
        Factura creada;
        try {
            creada = facturas.crearObservada(factura, comando.datos);
        } catch (const std::invalid_argument& e) {
            // Ya cargada (por ejemplo, la mandaron dos observadores a la vez).
            observador.marcarVisto(empresa, archivo, "repetida");
            return resuelto(e.what());
        }
        if (deLista) {
            observador.consumirImpaga(empresa, numero);
        }
        // Era de la otra empresa (estaba en la carpeta que no le corresponde): que esta carpeta
        // no la vuelva a mandar.
        if (RegistroObservador::claveEmpresa(creada.empresa) !=
            RegistroObservador::claveEmpresa(empresa)) {
            observador.marcarVisto(empresa, archivo, "cargada como de " + creada.empresa);
        }
        std::string mensaje;
        if (creada.vendedor.empty()) {
            mensaje = creada.descripcion() + " de " +
                      (creada.razonSocial.empty() ? std::string("?") : creada.razonSocial) +
                      ": espera que le asignen el vendedor";
            bitacora::anotar("Observador de " + *pc + ": llegó " + creada.descripcion() + " (" +
                             archivo + "), espera vendedor.");
        } else {
            std::string vinculo = facturarPedidoDe(creada);
            mensaje = creada.descripcion() + " de " + creada.razonSocial + " cargada sola (" +
                      creada.vendedor + ")" + vinculo;
            bitacora::anotar("Observador de " + *pc + ": " + mensaje);
        }
        return resuelto(mensaje, creada.id);
    } catch (const std::exception& e) {
        // Error del servidor (disco, etc.): el observador lo vuelve a intentar más tarde.
        bitacora::anotar("Observador de " + *pc + ": no se pudo procesar " + archivo + ": " +
                         e.what());
        observador.anotar(comando.clave, empresa,
                          nombreSolo(archivo) + ": error, se reintenta (" + e.what() + ")");
        return {false, e.what(), 0};
    }
}

Respuesta ManejadorCliente::operacionObservador(const Comando& comando) {
    RegistroObservador& observador = facturas.observador();
    try {
        switch (comando.operacion) {
            case Operacion::PedirImpagasAnteriores: {
                std::string texto;
                for (const std::string& n: observador.impagasDe(comando.empresa)) {
                    texto += n + "\n";
                }
                return {true, texto, 0};
            }
            case Operacion::GuardarImpagasAnteriores: {
                std::vector<std::string> numeros = renglones(comando.texto);
                observador.guardarImpagas(comando.empresa, numeros);
                bitacora::anotar(nombre + " guardó la lista de impagas anteriores de " +
                                 comando.empresa + ": " + std::to_string(numeros.size()) +
                                 " facturas.");
                return {true, "Lista guardada.", static_cast<uint32_t>(numeros.size())};
            }
            case Operacion::EstadoObservadores:
                return {true, observador.estado(), 0};
            case Operacion::AgregarArchivosVistos: {
                size_t nuevos = observador.marcarVistos(comando.empresa, renglones(comando.texto),
                                                        "descartada en la PC de facturación");
                return {true, "Listo.", static_cast<uint32_t>(nuevos)};
            }
            default:
                return {false, "Operación inválida.", 0};
        }
    } catch (const std::exception& e) {
        return {false, e.what(), 0};
    }
}
