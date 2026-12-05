#include "archivo_pedidos.h"

#include <algorithm>
#include <filesystem>
#include <functional>
#include <fstream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <utility>

#include "../common_src/archivos.h"
#include "../common_src/fecha.h"
#include "../common_src/texto.h"

#include "base_datos.h"

#define CABECERA "# gestor-pedidos v12"
#define CABECERA_V11 "# gestor-pedidos v11"
#define CABECERA_V10 "# gestor-pedidos v10"
#define CABECERA_V9 "# gestor-pedidos v9"
#define CABECERA_V8 "# gestor-pedidos v8"
#define CABECERA_V7 "# gestor-pedidos v7"
#define CABECERA_V6 "# gestor-pedidos v6"
#define CABECERA_V5 "# gestor-pedidos v5"
#define CABECERA_V4 "# gestor-pedidos v4"
#define CABECERA_V3 "# gestor-pedidos v3"
#define CABECERA_V1 "# gestor-pedidos v1"
#define CABECERA_V2 "# gestor-pedidos v2"
#define SEPARADOR '\t'
#define CAMPOS 18
#define POSICION_VENDEDOR 3
#define POSICION_STOCK 8
#define VERSION_ACTUAL 13
#define CARPETA_RESPALDOS "respaldos"
#define DIAS_DE_RESPALDO 30
#define CAMPOS_PEDIDO_ANTERIOR 7

namespace {

std::vector<std::string> separar(const std::string& linea) {
    std::vector<std::string> campos;
    std::string campo;
    std::istringstream flujo(linea);
    while (std::getline(flujo, campo, SEPARADOR)) {
        campos.push_back(campo);
    }
    // getline no devuelve el último campo si está vacío.
    if (!linea.empty() && linea.back() == SEPARADOR) {
        campos.emplace_back();
    }
    return campos;
}

std::string campo(const std::string& valor) { return texto::sinSeparadores(valor); }

// Entregas en una columna: "fecha,T,nombre;fecha,P,nombre" (T total, P parcial). El nombre va
// último, así puede tener comas; el servidor ya le sacó los ';'.
std::string escribirRepartos(const std::vector<Reparto>& repartos) {
    std::string resultado;
    for (const Reparto& reparto: repartos) {
        if (!resultado.empty()) {
            resultado += ';';
        }
        resultado += campo(reparto.fecha) + ',' + (reparto.total ? 'T' : 'P') + ',' +
                     campo(reparto.repartidor);
    }
    return resultado;
}

std::vector<Reparto> leerRepartos(const std::string& columna) {
    std::vector<Reparto> repartos;
    std::istringstream entradas(columna);
    std::string entrada;
    while (std::getline(entradas, entrada, ';')) {
        size_t primera = entrada.find(',');
        size_t segunda = primera == std::string::npos ? primera : entrada.find(',', primera + 1);
        if (segunda == std::string::npos) {
            continue;  // entrada rota: se ignora
        }
        Reparto reparto;
        reparto.fecha = entrada.substr(0, primera);
        reparto.total = entrada.substr(primera + 1, segunda - primera - 1) == "T";
        reparto.repartidor = entrada.substr(segunda + 1);
        repartos.push_back(std::move(reparto));
    }
    return repartos;
}

// Lee una línea sin el \r final (archivos editados en Windows).
bool leerLinea(std::istream& entrada, std::string& linea) {
    if (!std::getline(entrada, linea)) {
        return false;
    }
    if (!linea.empty() && linea.back() == '\r') {
        linea.pop_back();
    }
    return true;
}

}  // namespace

ContenidoArchivo ArchivoPedidos::cargarTexto(const std::filesystem::path& rutaTexto) const {
    ContenidoArchivo contenido;
    std::ifstream archivo(rutaTexto);
    if (!archivo.is_open()) {
        return contenido;
    }

    std::string cabecera;
    while (leerLinea(archivo, cabecera) && texto::recortar(cabecera).empty()) {
    }
    cabecera = texto::recortar(cabecera);

    if (cabecera == CABECERA) {
        contenido.pedidos = leerFormatoActual(archivo, VERSION_ACTUAL);
    } else if (cabecera == CABECERA_V11 || cabecera == CABECERA_V10 || cabecera == CABECERA_V9 ||
               cabecera == CABECERA_V8 ||
               cabecera == CABECERA_V7 || cabecera == CABECERA_V6 || cabecera == CABECERA_V5 ||
               cabecera == CABECERA_V4 || cabecera == CABECERA_V3) {
        int version = cabecera == CABECERA_V11  ? 11
                      : cabecera == CABECERA_V10 ? 10
                      : cabecera == CABECERA_V9 ? 9
                      : cabecera == CABECERA_V8 ? 8
                      : cabecera == CABECERA_V7 ? 7
                      : cabecera == CABECERA_V6 ? 6
                      : cabecera == CABECERA_V5 ? 5
                      : cabecera == CABECERA_V4 ? 4
                                                : 3;
        contenido.pedidos = leerFormatoActual(archivo, version);
        contenido.formatoAnterior = true;
    } else if (cabecera == CABECERA_V1 || cabecera == CABECERA_V2) {
        contenido.pedidos = leerFormatoAnterior(archivo);
        contenido.formatoAnterior = true;
    } else if (!cabecera.empty()) {
        throw std::runtime_error(ruta + " no es un archivo de pedidos (cabecera '" + cabecera +
                                 "').");
    }
    return contenido;
}

ArchivoPedidos::ArchivoPedidos(std::string rutaArchivo): ruta(std::move(rutaArchivo)) {
    namespace fs = std::filesystem;
    fs::path destino = archivos::ruta(ruta);
    std::error_code error;
    if (fs::exists(destino, error) && !BaseDatos::esSqlite(destino)) {
        // Archivo de texto de las versiones anteriores: se pasa a la base nueva y el original
        // queda al lado, sin tocar, como "<ruta>.texto".
        ContenidoArchivo contenido = cargarTexto(destino);
        fs::path nueva = destino;
        nueva += ".nuevo";
        fs::remove(nueva, error);
        {
            BaseDatos base(nueva);
            std::vector<BaseDatos::Fila> filas;
            for (const Pedido& p: contenido.pedidos) {
                filas.push_back({p.id, p.numeroNP, lineaDe(p)});
            }
            base.guardar(filas, {});
            base.ponerMeta("formato", std::to_string(VERSION_ACTUAL));
        }
        fs::path copia = destino;
        copia += ".texto";
        for (int i = 2; fs::exists(copia, error); ++i) {
            copia = destino;
            copia += ".texto" + std::to_string(i);
        }
        fs::rename(destino, copia, error);
        if (error) {
            throw std::runtime_error("No se pudo renombrar " + ruta + ": " + error.message());
        }
        fs::rename(nueva, destino, error);
        if (error) {
            fs::rename(copia, destino, error);
            throw std::runtime_error("No se pudo crear la base " + ruta);
        }
        copiaTexto = copia.u8string();
    }
    base = std::make_unique<BaseDatos>(destino);
    respaldo = std::make_unique<RespaldoDiario>(ruta);
    if (base->meta("formato").empty()) {
        base->ponerMeta("formato", std::to_string(VERSION_ACTUAL));
    }
}

ArchivoPedidos::~ArchivoPedidos() = default;

std::vector<Pedido> ArchivoPedidos::parsear(const std::vector<std::string>& lineas) const {
    std::string todo;
    for (const std::string& l: lineas) {
        todo += l;
        todo += '\n';
    }
    std::istringstream flujo(todo);
    int version = std::stoi(base->meta("formato"));
    return leerFormatoActual(flujo, version);
}

ContenidoArchivo ArchivoPedidos::cargar() const {
    ContenidoArchivo contenido;
    contenido.pedidos = parsear(base->lineas(false));
    contenido.formatoAnterior = std::stoi(base->meta("formato")) < VERSION_ACTUAL;
    for (uint32_t id: base->ids()) {
        contenido.maximoId = std::max(contenido.maximoId, id);
    }
    return contenido;
}

std::string ArchivoPedidos::lineaDe(const Pedido& pedido) {
    std::ostringstream archivo;
    archivo << pedido.id << SEPARADOR << campo(pedido.fechaCarga) << SEPARADOR
            << campo(pedido.razonSocial) << SEPARADOR << campo(pedido.vendedor) << SEPARADOR
            << campo(pedido.numeroNP) << SEPARADOR << campo(pedido.ordenCompra) << SEPARADOR
            << (pedido.facturado ? '1' : '0') << SEPARADOR << (pedido.completo ? '1' : '0')
            << SEPARADOR << (pedido.enStock ? '1' : '0') << SEPARADOR
            << static_cast<int>(pedido.entrega) << SEPARADOR << static_cast<int>(pedido.bordado)
            << SEPARADOR << campo(pedido.armadoPor) << SEPARADOR
            << (pedido.esperaPago ? '1' : '0') << SEPARADOR << static_cast<int>(pedido.envio)
            << SEPARADOR
            << (pedido.montoNeto < 0 ? std::string() : std::to_string(pedido.montoNeto))
            << SEPARADOR << campo(pedido.fechaArmado) << SEPARADOR
            << escribirRepartos(pedido.repartos) << SEPARADOR << pedido.bultos;
    return archivo.str();
}

void ArchivoPedidos::guardar(const std::vector<Pedido>& cambiados,
                             const std::vector<uint32_t>& eliminados) {
    std::vector<BaseDatos::Fila> filas;
    for (const Pedido& p: cambiados) {
        filas.push_back({p.id, p.numeroNP, lineaDe(p)});
    }
    base->guardar(filas, eliminados);
}

void ArchivoPedidos::guardarTodos(const std::vector<Pedido>& pedidos) {
    guardar(pedidos, {});
    base->ponerMeta("formato", std::to_string(VERSION_ACTUAL));
}

std::vector<Pedido> ArchivoPedidos::archivados() const { return parsear(base->lineas(true)); }

void ArchivoPedidos::archivar(const std::vector<uint32_t>& ids) { base->archivar(ids, true); }

std::optional<Pedido> ArchivoPedidos::archivado(uint32_t id) const {
    bool estaArchivado = false;
    std::optional<std::string> l = base->linea(id, &estaArchivado);
    if (!l || !estaArchivado) {
        return std::nullopt;
    }
    std::vector<Pedido> uno = parsear({*l});
    return uno.empty() ? std::nullopt : std::optional<Pedido>(uno.front());
}

std::optional<Pedido> ArchivoPedidos::sacarDelArchivo(uint32_t id) {
    std::optional<Pedido> pedido = archivado(id);
    if (pedido) {
        base->archivar({id}, false);
    }
    return pedido;
}

std::optional<Pedido> ArchivoPedidos::archivadoConNp(const std::string& np, uint32_t salvo) const {
    std::optional<std::string> l = base->archivadoConClave(np, salvo);
    if (!l) {
        return std::nullopt;
    }
    std::vector<Pedido> uno = parsear({*l});
    return uno.empty() ? std::nullopt : std::optional<Pedido>(uno.front());
}

std::vector<uint32_t> ArchivoPedidos::ids() const { return base->ids(); }

std::string ArchivoPedidos::dato(const std::string& nombre) const { return base->meta(nombre); }

void ArchivoPedidos::ponerDato(const std::string& nombre, const std::string& valor) {
    base->ponerMeta(nombre, valor);
}

size_t ArchivoPedidos::cantidadArchivados() const { return base->cantidadArchivados(); }

const std::string& ArchivoPedidos::copiaDelTexto() const { return copiaTexto; }

std::vector<Pedido> ArchivoPedidos::leerFormatoActual(std::istream& entrada,
                                                      int version) const {
    std::vector<Pedido> pedidos;
    std::string linea;
    size_t numero = 1;
    while (leerLinea(entrada, linea)) {
        ++numero;
        if (texto::recortar(linea).empty() || linea[0] == '#') {
            continue;
        }
        std::vector<std::string> campos = separar(linea);
        // Completar las columnas que los formatos anteriores no tenían.
        if (version <= 3 && campos.size() == CAMPOS - 10) {
            campos.insert(campos.begin() + POSICION_VENDEDOR, std::string());
        }
        if (version <= 4 && campos.size() == CAMPOS - 9) {
            campos.insert(campos.begin() + POSICION_STOCK, "1");
        }
        if (version <= 5 && campos.size() == CAMPOS - 8) {
            campos.emplace_back("0");
        }
        if (version <= 6 && campos.size() == CAMPOS - 7) {
            campos.emplace_back();
        }
        if (version <= 7 && campos.size() == CAMPOS - 6) {
            campos.emplace_back("0");
        }
        if (version <= 8 && campos.size() == CAMPOS - 5) {
            campos.emplace_back("0");  // envío sin definir
        }
        if (version <= 9 && campos.size() == CAMPOS - 4) {
            campos.emplace_back();  // monto neto desconocido
        }
        if (version <= 10 && campos.size() == CAMPOS - 3) {
            campos.emplace_back();  // fecha de armado desconocida
        }
        if (version <= 11 && campos.size() == CAMPOS - 2) {
            campos.emplace_back();  // sin entregas registradas
        }
        if (version <= 12 && campos.size() == CAMPOS - 1) {
            campos.emplace_back("0");  // sin cantidad de bultos
        }
        auto estadoValido = [](const std::string& c, char maximo) {
            return c.size() == 1 && c[0] >= '0' && c[0] <= maximo;
        };
        if (campos.size() != CAMPOS || !texto::esNumero(campos[0]) || campos[0].size() > 9 ||
            !estadoValido(campos[9], '2') || !estadoValido(campos[10], '3') ||
            !estadoValido(campos[13], '3') ||
            !(campos[14].empty() || (texto::esNumero(campos[14]) && campos[14].size() <= 15)) ||
            !(campos[17].empty() || (texto::esNumero(campos[17]) && campos[17].size() <= 5))) {
            throw std::runtime_error(ruta + ", línea " + std::to_string(numero) +
                                     ": registro mal formado.");
        }
        Pedido pedido;
        pedido.id = static_cast<uint32_t>(std::stoul(campos[0]));
        pedido.fechaCarga = campos[1];
        pedido.razonSocial = campos[2];
        pedido.vendedor = campos[3];
        pedido.numeroNP = campos[4];
        pedido.ordenCompra = campos[5];
        pedido.facturado = campos[6] == "1";
        pedido.completo = campos[7] == "1";
        pedido.enStock = campos[8] != "0";
        pedido.entrega = static_cast<EstadoEntrega>(campos[9][0] - '0');
        pedido.bordado = static_cast<EstadoBordado>(campos[10][0] - '0');
        pedido.armadoPor = campos[11];
        pedido.esperaPago = campos[12] == "1";
        pedido.envio = static_cast<TipoEnvio>(campos[13][0] - '0');
        pedido.montoNeto = campos[14].empty() ? -1 : std::stoll(campos[14]);
        pedido.fechaArmado = campos[15];
        pedido.repartos = leerRepartos(campos[16]);
        pedido.bultos = campos[17].empty()
                                ? 0
                                : static_cast<uint16_t>(std::min(std::stoul(campos[17]), 65535ul));
        pedidos.push_back(std::move(pedido));
    }
    return pedidos;
}

std::vector<Pedido> ArchivoPedidos::leerFormatoAnterior(std::istream& entrada) const {
    // Por cada pedido: si terminó, si tuvo alguna entrega y si le faltaba algo.
    struct Anterior {
        Pedido pedido;
        bool terminado = false;
        bool tuvoEntregas = false;
        bool conFaltantes = false;
    };
    std::vector<Anterior> anteriores;

    std::string linea;
    while (leerLinea(entrada, linea)) {
        std::vector<std::string> campos = separar(linea);
        if (campos.empty()) {
            continue;
        }
        if (campos[0] == "P" && campos.size() == CAMPOS_PEDIDO_ANTERIOR) {
            Anterior anterior;
            anterior.pedido.numeroNP = campos[1];
            std::optional<std::string> fechaNota = fecha::normalizar(campos[2]);
            anterior.pedido.fechaCarga = fechaNota ? *fechaNota : fecha::hoy();
            anterior.pedido.razonSocial = campos[3];
            anterior.pedido.ordenCompra = campos[4];
            anterior.terminado = campos[5] == "1";
            anteriores.push_back(std::move(anterior));
        } else if (anteriores.empty()) {
            continue;
        } else if (campos[0] == "I" && campos.size() >= 7) {
            // v1: I código descripción cantidad faltante estampado bordado
            // v2: ... + entregado
            if (campos[4] != "0") {
                anteriores.back().conFaltantes = true;
            }
            if (campos.size() >= 8 && campos[7] != "0") {
                anteriores.back().tuvoEntregas = true;
            }
        } else if (campos[0] == "E") {
            anteriores.back().tuvoEntregas = true;
        }
    }

    std::vector<Pedido> pedidos;
    uint32_t id = 1;
    for (Anterior& anterior: anteriores) {
        Pedido& pedido = anterior.pedido;
        pedido.id = id++;
        if (anterior.terminado) {
            pedido.entrega = EstadoEntrega::Entregado;
        } else if (anterior.tuvoEntregas) {
            pedido.entrega = EstadoEntrega::Parcial;
        }
        pedido.completo = anterior.terminado || !anterior.conFaltantes;
        pedido.facturado = false;
        pedidos.push_back(std::move(pedido));
    }
    return pedidos;
}

void ArchivoPedidos::respaldoDiario() const { respaldo->pedir(); }

namespace {

// "respaldos/<nombre>-aaaa-mm-dd<extensión>" de hoy, junto al archivo `actual`.
std::filesystem::path copiaDeHoyDe(const std::filesystem::path& actual) {
    std::string clave = fecha::clave(fecha::hoy());
    std::string dia = clave.substr(0, 4) + "-" + clave.substr(4, 2) + "-" + clave.substr(6, 2);
    return actual.parent_path() / CARPETA_RESPALDOS /
           std::filesystem::u8path(actual.stem().u8string() + "-" + dia +
                                   actual.extension().u8string());
}

}  // namespace

RespaldoDiario::RespaldoDiario(std::string ruta): ruta(std::move(ruta)) {}

RespaldoDiario::~RespaldoDiario() {
    if (hilo.joinable()) {
        hilo.join();
    }
}

void RespaldoDiario::pedir() {
    std::error_code error;
    if (corriendo || std::filesystem::exists(copiaDeHoyDe(archivos::ruta(ruta)), error)) {
        return;
    }
    if (hilo.joinable()) {
        hilo.join();  // el de otro día, ya terminado
    }
    corriendo = true;
    hilo = std::thread([this] {
        respaldoDiarioDe(ruta, [this](const std::filesystem::path& destino) {
            BaseDatos::copiar(archivos::ruta(ruta), destino);
        });
        corriendo = false;
    });
}

void respaldoDiarioDe(const std::string& ruta,
                      const std::function<void(const std::filesystem::path&)>& copiar) {
    namespace fs = std::filesystem;
    std::error_code error;
    fs::path actual = archivos::ruta(ruta);
    if (!fs::exists(actual, error)) {
        return;
    }

    // "aaaammdd" -> "aaaa-mm-dd", así las copias quedan ordenadas por nombre.
    std::string clave = fecha::clave(fecha::hoy());
    std::string dia = clave.substr(0, 4) + "-" + clave.substr(4, 2) + "-" + clave.substr(6, 2);

    fs::path carpeta = actual.parent_path() / CARPETA_RESPALDOS;
    std::string prefijo = actual.stem().u8string() + "-";
    std::string extension = actual.extension().u8string();
    fs::path copiaDeHoy = carpeta / fs::u8path(prefijo + dia + extension);
    if (fs::exists(copiaDeHoy, error)) {
        return;
    }
    fs::create_directories(carpeta, error);
    if (copiar) {
        try {
            copiar(copiaDeHoy);  // una base abierta: copia consistente
        } catch (const std::exception&) {
            fs::remove(copiaDeHoy, error);
            return;
        }
    } else {
        fs::copy_file(actual, copiaDeHoy, fs::copy_options::overwrite_existing, error);
        if (error) {
            return;
        }
    }

    // Borrar las más viejas.
    std::vector<fs::path> copias;
    for (const fs::directory_entry& entrada: fs::directory_iterator(carpeta, error)) {
        std::string nombre = entrada.path().filename().u8string();
        if (nombre.rfind(prefijo, 0) == 0 && nombre.size() > extension.size() &&
            nombre.compare(nombre.size() - extension.size(), extension.size(), extension) == 0) {
            copias.push_back(entrada.path());
        }
    }
    std::sort(copias.begin(), copias.end());
    for (size_t i = 0; i + DIAS_DE_RESPALDO < copias.size(); ++i) {
        fs::remove(copias[i], error);
    }
}

