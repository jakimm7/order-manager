#include "registro_pedidos.h"
#include "bitacora.h"

#include <chrono>

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <utility>

#include "../common_src/factura.h"
#include "../common_src/fecha.h"
#include "../common_src/texto.h"
#include "../common_src/vendedores.h"

namespace {

// Reglas entre estados. Devuelve si cambió algo.
//  - Entregado del todo: completo y en stock.
//  - Completo: la mercadería está en stock.
//  - Incompleto: nadie lo armó todavía y no hay nada que esperar para que salga.
bool aplicarReglas(Pedido& pedido) {
    Pedido antes = pedido;
    if (pedido.entrega == EstadoEntrega::Entregado) {
        pedido.completo = true;
    }
    if (pedido.completo) {
        pedido.enStock = true;
    } else {
        pedido.armadoPor.clear();
        pedido.fechaArmado.clear();
        pedido.bultos = 0;
    }
    return pedido.completo != antes.completo || pedido.enStock != antes.enStock ||
           pedido.armadoPor != antes.armadoPor || pedido.esperaPago != antes.esperaPago ||
           pedido.fechaArmado != antes.fechaArmado || pedido.bultos != antes.bultos;
}

// Si el cliente informó quién repartió y el pedido quedó entregado (parcial o total), agrega
// la entrega con la fecha de hoy.
void registrarReparto(Pedido& pedido) {
    if (!pedido.repartidorNuevo.empty() && pedido.entrega != EstadoEntrega::NoEntregado) {
        pedido.repartos.push_back(
                {fecha::hoy(), pedido.repartidorNuevo, pedido.entrega == EstadoEntrega::Entregado});
    }
    pedido.repartidorNuevo.clear();
}

}  // namespace

RegistroPedidos::RegistroPedidos(const std::string& rutaArchivo):
        archivo(rutaArchivo), notas(rutaArchivo) {
    ContenidoArchivo contenido = archivo.cargar();
    archivo.respaldoDiario();
    pedidos = std::move(contenido.pedidos);
    proximoId = contenido.maximoId + 1;
    copiaFormatoAnterior = archivo.copiaDelTexto();
    // Los pedidos guardados con el número de vendedor de la nota ("5") pasan a sus iniciales,
    // y los que quedaron completos con mercadería faltante pasan a "en stock".
    bool corregidos = false;
    for (Pedido& pedido: pedidos) {
        proximoId = std::max(proximoId, pedido.id + 1);
        if (aplicarReglas(pedido)) {
            corregidos = true;
        }
        std::string iniciales = vendedores::normalizar(pedido.vendedor);
        if (iniciales != pedido.vendedor) {
            pedido.vendedor = iniciales;
            corregidos = true;
        }
    }
    // Sólo cuentan las notas de pedidos que existen, archivados incluidos (si quedó alguna
    // suelta, se ignora).
    std::vector<uint32_t> existentes = archivo.ids();
    std::set<uint32_t> existe(existentes.begin(), existentes.end());
    for (uint32_t id: notas.guardadas()) {
        if (existe.count(id) > 0) {
            conNota.insert(id);
        }
    }
    if (contenido.formatoAnterior || corregidos) {
        archivo.guardarTodos(pedidos);
    }
    archivarViejos();
}

std::string RegistroPedidos::fechaDeCorte() {
    // 1 de enero del año pasado: el año actual y el anterior quedan siempre completos (para
    // las estadísticas que comparan con el año anterior).
    std::string hoy = fecha::hoy();
    int anio = std::stoi(hoy.substr(6, 4));
    return "01/01/" + std::to_string(anio - 1);
}

void RegistroPedidos::archivarViejos() {
    std::string hoy = fecha::hoy();
    if (hoy == ultimoArchivado) {
        return;
    }
    ultimoArchivado = hoy;
    std::string corte = fecha::clave(fechaDeCorte());
    std::vector<uint32_t> ids;
    for (const Pedido& p: pedidos) {
        if (p.cerrado() && fecha::clave(p.fechaCarga) < corte) {
            ids.push_back(p.id);
        }
    }
    if (ids.empty()) {
        return;
    }
    try {
        archivo.archivar(ids);
    } catch (const std::exception&) {
        return;  // se vuelve a intentar mañana
    }
    std::set<uint32_t> archivados(ids.begin(), ids.end());
    pedidos.erase(std::remove_if(pedidos.begin(), pedidos.end(),
                                 [&](const Pedido& p) { return archivados.count(p.id) > 0; }),
                  pedidos.end());
    registrarCambio(ids);
}

void RegistroPedidos::registrarCambio(const std::vector<uint32_t>& ids) {
    ++version;
    cambios[version] = ids;
    while (cambios.size() > MAXIMO_CAMBIOS_RECORDADOS) {
        cambios.erase(cambios.begin());
    }
    huboCambios.notify_all();
}

bool RegistroPedidos::traerDelArchivo(uint32_t id) {
    for (const Pedido& p: pedidos) {
        if (p.id == id) {
            return true;
        }
    }
    std::optional<Pedido> pedido = archivo.sacarDelArchivo(id);
    if (!pedido) {
        return false;
    }
    pedidos.push_back(*pedido);
    std::sort(pedidos.begin(), pedidos.end(),
              [](const Pedido& a, const Pedido& b) { return a.id < b.id; });
    registrarCambio({id});
    return true;
}

Pedido RegistroPedidos::normalizar(const Pedido& recibido) const {
    Pedido pedido = recibido;
    pedido.tieneNota = false;  // lo decide el servidor, no el cliente
    if (pedido.montoNeto < 0) {
        pedido.montoNeto = -1;  // desconocido
    }
    pedido.razonSocial = texto::normalizar(texto::sinSeparadores(pedido.razonSocial));
    pedido.vendedor = vendedores::normalizar(texto::sinSeparadores(pedido.vendedor));
    pedido.numeroNP = texto::recortar(texto::sinSeparadores(pedido.numeroNP));
    pedido.ordenCompra = texto::recortar(texto::sinSeparadores(pedido.ordenCompra));
    pedido.armadoPor = texto::recortar(texto::sinSeparadores(pedido.armadoPor));
    pedido.repartidorNuevo = texto::recortar(texto::sinSeparadores(pedido.repartidorNuevo));
    std::replace(pedido.repartidorNuevo.begin(), pedido.repartidorNuevo.end(), ';', ' ');

    std::optional<std::string> fechaValida = fecha::normalizar(pedido.fechaCarga);
    if (!fechaValida) {
        throw std::invalid_argument("La fecha de carga '" + pedido.fechaCarga +
                                    "' no es válida (dd/mm/aaaa).");
    }
    pedido.fechaCarga = *fechaValida;

    if (pedido.razonSocial.empty()) {
        throw std::invalid_argument("Falta la razón social.");
    }
    if (pedido.numeroNP.empty() && pedido.ordenCompra.empty()) {
        throw std::invalid_argument("Falta el número de NP o de orden de compra.");
    }
    aplicarReglas(pedido);
    return pedido;
}

void RegistroPedidos::verificarNPUnico(const Pedido& pedido) const {
    if (pedido.numeroNP.empty()) {
        return;
    }
    for (const Pedido& otro: pedidos) {
        if (otro.id != pedido.id && otro.numeroNP == pedido.numeroNP) {
            throw std::invalid_argument("La NP " + pedido.numeroNP + " ya está cargada (" +
                                        otro.razonSocial +
                                        (otro.cerrado() ? ", en el historial)." : ")."));
        }
    }
    if (std::optional<Pedido> viejo = archivo.archivadoConNp(pedido.numeroNP, pedido.id)) {
        throw std::invalid_argument("La NP " + pedido.numeroNP + " ya está cargada (" +
                                    viejo->razonSocial + ", en lo archivado).");
    }
}

size_t RegistroPedidos::buscar(uint32_t id) const {
    for (size_t i = 0; i < pedidos.size(); ++i) {
        if (pedidos[i].id == id) {
            return i;
        }
    }
    throw std::invalid_argument("El pedido ya no existe (puede que lo hayan eliminado desde "
                                "otra PC).");
}

void RegistroPedidos::guardarORevertir(std::vector<Pedido> anteriores,
                                       const std::vector<uint32_t>& cambiados,
                                       const std::vector<uint32_t>& eliminados) {
    // La primera vez que se guarda en el día, queda una copia de cómo estaba antes (en otro
    // hilo: no frena este cambio).
    archivo.respaldoDiario();
    auto inicio = std::chrono::steady_clock::now();
    try {
        std::vector<Pedido> aGuardar;
        for (uint32_t id: cambiados) {
            for (const Pedido& p: pedidos) {
                if (p.id == id) {
                    aGuardar.push_back(p);
                }
            }
        }
        archivo.guardar(aGuardar, eliminados);
    } catch (...) {
        pedidos = std::move(anteriores);
        throw;
    }
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                      std::chrono::steady_clock::now() - inicio)
                      .count();
    if (ms >= 200) {
        bitacora::anotar("LENTO: guardar en pedidos.db tardó " + std::to_string(ms) +
                         " ms. Si pasa seguido: el antivirus o un programa que sincroniza "
                         "carpetas (OneDrive, Google Drive) está frenando la carpeta del "
                         "programa.");
    }
    std::vector<uint32_t> ids = cambiados;
    ids.insert(ids.end(), eliminados.begin(), eliminados.end());
    registrarCambio(ids);
    archivarViejos();  // una vez por día
}

uint32_t RegistroPedidos::esperarCambios(uint32_t versionConocida,
                                         std::chrono::milliseconds maximo) const {
    std::unique_lock<std::mutex> lock(mutex);
    huboCambios.wait_for(lock, maximo, [&] { return version != versionConocida; });
    return version;
}

CambiosPedidos RegistroPedidos::listarCambios(uint32_t versionConocida) const {
    std::lock_guard<std::mutex> lock(mutex);
    CambiosPedidos respuesta;
    respuesta.version = version;
    if (versionConocida == version) {
        respuesta.modo = CambiosPedidos::Modo::SinCambios;
        return respuesta;
    }
    auto conNotaMarcada = [this](Pedido p) {
        p.tieneNota = conNota.count(p.id) > 0;
        return p;
    };
    // Sólo lo que cambió, si se recuerda todo lo que pasó desde esa versión; si no (versión
    // muy vieja, o de antes de que se abriera el servidor), todo.
    bool alcanza = versionConocida != 0 && versionConocida < version && !cambios.empty() &&
                   cambios.begin()->first <= versionConocida + 1;
    if (!alcanza) {
        respuesta.modo = CambiosPedidos::Modo::Todo;
        for (const Pedido& p: pedidos) {
            respuesta.pedidos.push_back(conNotaMarcada(p));
        }
        return respuesta;
    }
    respuesta.modo = CambiosPedidos::Modo::Parcial;
    std::set<uint32_t> ids;
    for (auto it = cambios.upper_bound(versionConocida); it != cambios.end(); ++it) {
        ids.insert(it->second.begin(), it->second.end());
    }
    for (uint32_t id: ids) {
        auto p = std::find_if(pedidos.begin(), pedidos.end(),
                              [id](const Pedido& x) { return x.id == id; });
        if (p != pedidos.end()) {
            respuesta.pedidos.push_back(conNotaMarcada(*p));
        } else {
            respuesta.eliminados.push_back(id);  // eliminado o archivado
        }
    }
    return respuesta;
}

Archivados RegistroPedidos::listarArchivados() const {
    std::lock_guard<std::mutex> lock(mutex);
    Archivados respuesta;
    respuesta.fechaCorte = fechaDeCorte();
    respuesta.pedidos = archivo.archivados();
    for (Pedido& p: respuesta.pedidos) {
        p.tieneNota = conNota.count(p.id) > 0;
    }
    return respuesta;
}

Listado RegistroPedidos::listar(uint32_t versionConocida) const {
    std::lock_guard<std::mutex> lock(mutex);
    Listado listado;
    listado.version = version;
    listado.hayCambios = versionConocida != version;
    if (listado.hayCambios) {
        listado.pedidos = pedidos;
        for (Pedido& pedido: listado.pedidos) {
            pedido.tieneNota = conNota.count(pedido.id) > 0;
        }
    }
    return listado;
}

Pedido RegistroPedidos::crear(const Pedido& recibido) {
    std::lock_guard<std::mutex> lock(mutex);
    Pedido pedido = normalizar(recibido);
    pedido.id = 0;
    if (pedido.envio == TipoEnvio::SinDefinir) {
        throw std::invalid_argument("Falta indicar el envío: Expreso, Retiro o Entrega.");
    }
    verificarNPUnico(pedido);
    pedido.id = proximoId;
    // La fecha de armado la pone el servidor: hoy, si ya se carga completo.
    pedido.fechaArmado = pedido.completo ? fecha::hoy() : std::string();
    // Las entregas también: sólo la que se informa ahora, si se carga ya entregado.
    pedido.repartos.clear();
    registrarReparto(pedido);

    std::vector<Pedido> anteriores = pedidos;
    pedidos.push_back(pedido);
    guardarORevertir(std::move(anteriores), {pedido.id});
    ++proximoId;
    // Una nota suelta con este id (de un pedido viejo) no es de este pedido.
    notas.eliminar(pedido.id);
    return pedido;
}

Pedido RegistroPedidos::actualizar(const Pedido& recibido) {
    std::lock_guard<std::mutex> lock(mutex);
    traerDelArchivo(recibido.id);  // si se edita uno archivado, vuelve al historial
    size_t posicion = buscar(recibido.id);
    Pedido pedido = normalizar(recibido);
    verificarNPUnico(pedido);
    // Fecha de armado: la del día en que pasó a completo; si ya estaba completo, se conserva
    // (corregir el nombre de quien lo armó no la cambia).
    const Pedido& anterior = pedidos[posicion];
    if (!pedido.completo) {
        pedido.fechaArmado.clear();
    } else if (!anterior.completo) {
        pedido.fechaArmado = fecha::hoy();
    } else {
        pedido.fechaArmado = anterior.fechaArmado;
    }
    // Las entregas registradas no las cambia el cliente; se agrega la que informe ahora.
    pedido.repartos = anterior.repartos;
    registrarReparto(pedido);

    std::vector<Pedido> anteriores = pedidos;
    pedidos[posicion] = pedido;
    guardarORevertir(std::move(anteriores), {pedido.id});
    return pedido;
}

Pedido RegistroPedidos::eliminar(uint32_t id) {
    std::lock_guard<std::mutex> lock(mutex);
    traerDelArchivo(id);
    size_t posicion = buscar(id);
    Pedido eliminado = pedidos[posicion];

    std::vector<Pedido> anteriores = pedidos;
    pedidos.erase(pedidos.begin() + static_cast<std::ptrdiff_t>(posicion));
    guardarORevertir(std::move(anteriores), {}, {id});
    notas.eliminar(id);
    conNota.erase(id);
    return eliminado;
}

Pedido RegistroPedidos::guardarNota(uint32_t id, const std::vector<uint8_t>& datos) {
    std::lock_guard<std::mutex> lock(mutex);
    traerDelArchivo(id);
    Pedido pedido = pedidos[buscar(id)];
    static const std::string MARCA_PDF = "%PDF-";
    if (datos.size() < MARCA_PDF.size() ||
        !std::equal(MARCA_PDF.begin(), MARCA_PDF.end(), datos.begin())) {
        throw std::invalid_argument("El archivo no es un PDF.");
    }
    notas.guardar(id, datos);
    conNota.insert(id);
    registrarCambio({id});  // así las PCs se enteran de que el pedido ya tiene nota
    pedido.tieneNota = true;
    return pedido;
}

std::vector<uint8_t> RegistroPedidos::leerNota(uint32_t id, Pedido& pedido) const {
    std::lock_guard<std::mutex> lock(mutex);
    std::optional<Pedido> viejo = archivo.archivado(id);
    pedido = viejo ? *viejo : pedidos[buscar(id)];
    if (conNota.count(id) == 0) {
        throw std::invalid_argument("Este pedido no tiene guardado el PDF de la nota de pedido.");
    }
    return notas.leer(id);
}

size_t RegistroPedidos::cantidad() const {
    std::lock_guard<std::mutex> lock(mutex);
    return pedidos.size();
}

size_t RegistroPedidos::cantidadEnPantalla() const {
    std::lock_guard<std::mutex> lock(mutex);
    return static_cast<size_t>(std::count_if(pedidos.begin(), pedidos.end(),
                                             [](const Pedido& p) { return !p.cerrado(); }));
}

const std::string& RegistroPedidos::copiaDelFormatoAnterior() const { return copiaFormatoAnterior; }

std::optional<Pedido> RegistroPedidos::facturarSiCoincide(const std::string& claveRazon,
                                                         int64_t montoNeto) {
    std::lock_guard<std::mutex> lock(mutex);
    if (claveRazon.empty() || montoNeto < 0) {
        return std::nullopt;
    }
    // Una sola pasada por los pedidos; si hay varios iguales, el más viejo (menor id).
    size_t elegido = pedidos.size();
    for (size_t i = 0; i < pedidos.size(); ++i) {
        const Pedido& p = pedidos[i];
        if (!p.facturado && montosCoinciden(p.montoNeto, montoNeto) &&
            (elegido == pedidos.size() || p.id < pedidos[elegido].id) &&
            texto::claveRazonSocial(p.razonSocial) == claveRazon) {
            elegido = i;
        }
    }
    if (elegido == pedidos.size()) {
        return std::nullopt;
    }
    std::vector<Pedido> anteriores = pedidos;
    pedidos[elegido].facturado = true;
    Pedido marcado = pedidos[elegido];
    guardarORevertir(std::move(anteriores), {marcado.id});
    return marcado;
}

std::optional<Pedido> RegistroPedidos::facturar(uint32_t id) {
    std::lock_guard<std::mutex> lock(mutex);
    for (Pedido& p: pedidos) {
        if (p.id == id) {
            if (p.facturado) {
                return std::nullopt;
            }
            std::vector<Pedido> anteriores = pedidos;
            p.facturado = true;
            Pedido marcado = p;
            guardarORevertir(std::move(anteriores), {id});
            return marcado;
        }
    }
    return std::nullopt;
}

// ---------------------------------------------------------------- reporte de pedidos

namespace {

std::string claveReporte(uint32_t id) { return "reporte:" + std::to_string(id); }

}  // namespace

std::string RegistroPedidos::datosReporte(const std::vector<uint32_t>& ids) const {
    std::lock_guard<std::mutex> lock(mutex);
    std::map<uint32_t, DatoReporte> datos;
    for (uint32_t id: ids) {
        std::string guardado = archivo.dato(claveReporte(id));
        if (guardado.empty()) {
            continue;
        }
        // Guardado igual que viaja: "<pendientes>\t<fecha>" (escapados).
        std::map<uint32_t, DatoReporte> uno = reporte::parsear(std::to_string(id) + "\t" + guardado);
        if (!uno.empty() && !uno.begin()->second.vacio()) {
            datos[id] = uno.begin()->second;
        }
    }
    return reporte::serializar(datos);
}

size_t RegistroPedidos::guardarDatosReporte(const std::map<uint32_t, DatoReporte>& datos) {
    std::lock_guard<std::mutex> lock(mutex);
    for (const auto& [id, dato]: datos) {
        bool existe = false;
        for (const Pedido& p: pedidos) {
            if (p.id == id) {
                existe = true;
                break;
            }
        }
        if (!existe && !archivo.archivado(id)) {
            throw std::invalid_argument("No existe el pedido " + std::to_string(id) +
                                        " (quizás lo borraron desde otra PC).");
        }
    }
    size_t cambiados = 0;
    for (const auto& [id, recibido]: datos) {
        DatoReporte dato = reporte::limpiar(recibido);
        std::string valor = dato.vacio() ? std::string()
                                         : reporte::escapar(dato.pendientes) + "\t" +
                                                   reporte::escapar(dato.fechaEstimada);
        if (archivo.dato(claveReporte(id)) != valor) {
            archivo.ponerDato(claveReporte(id), valor);
            ++cambiados;
        }
    }
    return cambiados;
}
