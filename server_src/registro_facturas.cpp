#include "registro_facturas.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <utility>

#include "../common_src/archivos.h"
#include "../common_src/fecha.h"
#include "../common_src/texto.h"
#include "../common_src/vendedores.h"
#include "../app_src/factura_pdf.h"

#include "archivo_pedidos.h"
#include "base_datos.h"
#include "bitacora.h"

#define NOMBRE_ARCHIVO "facturas.db"
#define CARPETA_PDFS "pdf_facturas"
#define CABECERA "# gestor-facturas v4"
#define CABECERA_V3 "# gestor-facturas v3"
#define CABECERA_V2 "# gestor-facturas v2"
#define CABECERA_V1 "# gestor-facturas v1"
#define SEPARADOR '\t'
#define CAMPOS 16     // + factura a la que se aplica la nota de crédito
#define CAMPOS_V4 15  // v4: + monto total (con IVA)
#define CAMPOS_V3 14  // v3: + monto cobrado (pago parcial)
#define CAMPOS_V2 13  // v2: + id del pedido marcado facturado
#define CAMPOS_V1 12

namespace {

std::vector<std::string> separar(const std::string& linea) {
    std::vector<std::string> campos;
    std::string campo;
    std::istringstream entrada(linea);
    while (std::getline(entrada, campo, SEPARADOR)) {
        campos.push_back(campo);
    }
    if (!linea.empty() && linea.back() == SEPARADOR) {
        campos.emplace_back();
    }
    return campos;
}

std::string limpio(const std::string& valor) { return texto::recortar(texto::sinSeparadores(valor)); }

// Quita el \r de los archivos editados en Windows.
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

RegistroFacturas::RegistroFacturas(const std::string& carpeta):
        ruta((std::filesystem::u8path(carpeta) / NOMBRE_ARCHIVO).u8string()),
        pdfs(ruta, CARPETA_PDFS),
        observadorFacturas(std::filesystem::u8path(carpeta)) {
    namespace fs = std::filesystem;
    fs::path destino = archivos::ruta(ruta);
    std::error_code error;
    if (fs::exists(destino, error) && !BaseDatos::esSqlite(destino)) {
        // Archivo de texto de las versiones anteriores: se pasa a la base y el original queda
        // como "facturas.db.texto".
        std::vector<Factura> deTexto = cargarTexto(destino);
        fs::path nueva = destino;
        nueva += ".nuevo";
        fs::remove(nueva, error);
        {
            BaseDatos base(nueva);
            std::vector<BaseDatos::Fila> filas;
            for (const Factura& f: deTexto) {
                filas.push_back({f.id, f.archivo, lineaDe(f)});
            }
            base.guardar(filas, {});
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
    }
    base = std::make_unique<BaseDatos>(destino);
    respaldo = std::make_unique<RespaldoDiario>(ruta);
    std::string todo;
    for (const std::string& linea: base->lineas(false)) {
        todo += linea + "\n";
    }
    std::istringstream flujo(todo);
    facturas = leerLineas(flujo, CAMPOS, 0);
    for (const Factura& f: facturas) {
        proximoId = std::max(proximoId, f.id + 1);
    }
    for (uint32_t id: pdfs.guardadas()) {
        conPdf.insert(id);
    }
    leerAplicacionesDeNotasDeCredito();
    respaldoDiario();
}

// Una sola vez (al pasar a la versión que lo anota): las notas de crédito ya cargadas no tienen
// la factura a la que se aplican; se vuelve a leer su PDF guardado para sacarla.
void RegistroFacturas::leerAplicacionesDeNotasDeCredito() {
    namespace fs = std::filesystem;
    const std::string META = "aplicacionNotasCredito";
    try {
        if (base->meta(META) == "1") {
            return;
        }
        std::vector<BaseDatos::Fila> filas;
        int leidas = 0;
        for (Factura& f: facturas) {
            if (f.tipo != TipoComprobante::NotaCredito || !f.aplicaA.empty() ||
                conPdf.count(f.id) == 0) {
                continue;
            }
            fs::path temporal = fs::temp_directory_path() /
                                ("nc" + std::to_string(f.id) + "_" +
                                 std::to_string(reinterpret_cast<uintptr_t>(this)) + ".pdf");
            try {
                std::vector<uint8_t> datos = pdfs.leer(f.id);
                {
                    std::ofstream salida(temporal, std::ios::binary | std::ios::trunc);
                    salida.write(reinterpret_cast<const char*>(datos.data()),
                                 static_cast<std::streamsize>(datos.size()));
                }
                LecturaFactura lectura = leerFacturaPdf(temporal.u8string(), f.fecha);
                ++leidas;
                if (!lectura.factura.aplicaA.empty()) {
                    f.aplicaA = lectura.factura.aplicaA;
                    filas.push_back({f.id, f.archivo, lineaDe(f)});
                }
            } catch (const std::exception&) {
                // Sin poder leerla: queda sin aplicar (se puede completar a mano).
            }
            std::error_code error;
            fs::remove(temporal, error);
        }
        if (!filas.empty()) {
            base->guardar(filas, {});
        }
        base->ponerMeta(META, "1");
        if (leidas > 0) {
            bitacora::anotar("Notas de crédito: se leyó a qué factura se aplican (" +
                             std::to_string(filas.size()) + " de " + std::to_string(leidas) +
                             ").");
        }
    } catch (const std::exception& e) {
        bitacora::anotar(std::string("No se pudo revisar las notas de crédito: ") + e.what());
    }
}

RegistroFacturas::~RegistroFacturas() = default;

void RegistroFacturas::respaldoDiario() const { respaldo->pedir(); }

std::vector<Factura> RegistroFacturas::cargarTexto(const std::filesystem::path& rutaTexto) const {
    std::ifstream archivo(rutaTexto, std::ios::binary);
    if (!archivo.is_open()) {
        return {};
    }
    std::string linea;
    if (!leerLinea(archivo, linea)) {
        return {};
    }
    if (linea != CABECERA && linea != CABECERA_V3 && linea != CABECERA_V2 &&
        linea != CABECERA_V1) {
        throw std::runtime_error(ruta + " no es un archivo de facturas válido.");
    }
    const size_t campos = linea == CABECERA      ? CAMPOS
                          : linea == CABECERA_V3 ? CAMPOS_V3
                          : linea == CABECERA_V2 ? CAMPOS_V2
                                                 : CAMPOS_V1;
    return leerLineas(archivo, campos, 1);
}

std::vector<Factura> RegistroFacturas::leerLineas(std::istream& archivo, size_t campos,
                                                 int numeroLinea) const {
    std::vector<Factura> leidas;
    std::string linea;
    while (leerLinea(archivo, linea)) {
        ++numeroLinea;
        if (texto::recortar(linea).empty()) {
            continue;
        }
        std::vector<std::string> c = separar(linea);
        if (campos == CAMPOS && c.size() == CAMPOS_V4) {
            c.emplace_back();  // de antes de anotar a qué factura se aplica cada nota de crédito
        }
        if (c.size() != campos) {
            throw std::runtime_error(ruta + ", línea " + std::to_string(numeroLinea) +
                                     ": cantidad de campos inválida.");
        }
        try {
            Factura factura;
            factura.id = static_cast<uint32_t>(std::stoul(c[0]));
            factura.archivo = c[1];
            int tipo = std::stoi(c[2]);
            if (tipo < 0 || tipo > static_cast<int>(TipoComprobante::NotaDebito)) {
                throw std::invalid_argument("tipo");
            }
            factura.tipo = static_cast<TipoComprobante>(tipo);
            factura.letra = c[3];
            factura.numero = c[4];
            factura.fecha = c[5];
            factura.empresa = c[6];
            factura.razonSocial = c[7];
            factura.vendedor = c[8];
            factura.ordenCompra = c[9];
            factura.montoNeto = c[10].empty() ? -1 : std::stoll(c[10]);
            int pago = c[11].empty() ? 0 : std::stoi(c[11]);
            if (pago < 0 || pago > static_cast<int>(EstadoPago::Parcial)) {
                throw std::invalid_argument("pago");
            }
            factura.pago = static_cast<EstadoPago>(pago);
            factura.montoCobrado = campos >= CAMPOS_V3 && !c[13].empty() ? std::stoll(c[13]) : -1;
            factura.montoTotal = campos >= CAMPOS && !c[14].empty() ? std::stoll(c[14]) : -1;
            factura.aplicaA = campos >= CAMPOS ? c[15] : std::string();
            factura.idPedido = campos >= CAMPOS_V2 && !c[12].empty()
                                       ? static_cast<uint32_t>(std::stoul(c[12]))
                                       : 0;
            leidas.push_back(std::move(factura));
        } catch (const std::logic_error&) {
            throw std::runtime_error(ruta + ", línea " + std::to_string(numeroLinea) +
                                     ": dato inválido.");
        }
    }
    return leidas;
}

std::string RegistroFacturas::lineaDe(const Factura& f) {
    std::ostringstream archivo;
    archivo << f.id << SEPARADOR << f.archivo << SEPARADOR << static_cast<int>(f.tipo)
            << SEPARADOR << f.letra << SEPARADOR << f.numero << SEPARADOR << f.fecha
            << SEPARADOR << f.empresa << SEPARADOR << f.razonSocial << SEPARADOR << f.vendedor
            << SEPARADOR << f.ordenCompra << SEPARADOR
            << (f.montoNeto < 0 ? std::string() : std::to_string(f.montoNeto)) << SEPARADOR
            << static_cast<int>(f.pago) << SEPARADOR << f.idPedido << SEPARADOR
            << (f.montoCobrado < 0 ? std::string() : std::to_string(f.montoCobrado))
            << SEPARADOR << (f.montoTotal < 0 ? std::string() : std::to_string(f.montoTotal))
            << SEPARADOR << f.aplicaA;
    return archivo.str();
}

void RegistroFacturas::guardarORevertir(std::vector<Factura> anteriores,
                                        const std::vector<uint32_t>& cambiadas,
                                        const std::vector<uint32_t>& eliminadas) {
    respaldoDiario();
    try {
        std::vector<BaseDatos::Fila> filas;
        for (uint32_t id: cambiadas) {
            for (const Factura& f: facturas) {
                if (f.id == id) {
                    filas.push_back({f.id, f.archivo, lineaDe(f)});
                }
            }
        }
        base->guardar(filas, eliminadas);
    } catch (...) {
        facturas = std::move(anteriores);
        throw;
    }
    ++version;
}

Factura RegistroFacturas::normalizar(const Factura& recibida, bool pendiente) const {
    Factura f = recibida;
    f.archivo = limpio(f.archivo);
    f.letra = texto::mayusculas(limpio(f.letra));
    f.numero = limpio(f.numero);
    f.empresa = texto::normalizar(limpio(f.empresa));
    f.razonSocial = texto::normalizar(limpio(f.razonSocial));
    f.vendedor = vendedores::normalizar(limpio(f.vendedor));
    f.ordenCompra = limpio(f.ordenCompra);
    f.aplicaA = f.tipo == TipoComprobante::NotaCredito
                        ? comprobante::normalizarNumero(limpio(f.aplicaA))
                        : std::string();
    if (f.montoNeto < 0) {
        f.montoNeto = -1;
    }
    if (f.montoTotal < 0) {
        f.montoTotal = -1;
    }
    if (f.pago != EstadoPago::Parcial || f.montoCobrado < 0) {
        f.montoCobrado = -1;  // sólo tiene sentido con pago parcial
    }
    std::optional<std::string> fechaValida = fecha::normalizar(f.fecha);
    if (pendiente && !fechaValida) {
        f.fecha.clear();  // se completa al asignarle el vendedor
        f.vendedor.clear();
        return f;
    }
    if (!fechaValida) {
        throw std::invalid_argument("La fecha '" + f.fecha + "' no es válida (dd/mm/aaaa).");
    }
    f.fecha = *fechaValida;
    if (pendiente && (f.razonSocial.empty() || f.vendedor.empty())) {
        f.vendedor.clear();
        return f;
    }
    if (f.razonSocial.empty()) {
        throw std::invalid_argument("Falta la razón social.");
    }
    if (f.vendedor.empty()) {
        throw std::invalid_argument("Falta indicar el vendedor.");
    }
    return f;
}

void RegistroFacturas::verificarUnica(const Factura& factura) const {
    for (const Factura& otra: facturas) {
        if (otra.id == factura.id) {
            continue;
        }
        if (!factura.archivo.empty() &&
            RegistroObservador::claveArchivo(otra.archivo) ==
                    RegistroObservador::claveArchivo(factura.archivo) &&
            (otra.empresa.empty() || factura.empresa.empty() ||
             RegistroObservador::claveEmpresa(otra.empresa) ==
                     RegistroObservador::claveEmpresa(factura.empresa))) {
            throw std::invalid_argument("El archivo " + factura.archivo + " ya está cargado (" +
                                        otra.descripcion() + ").");
        }
        if (!factura.numero.empty() && otra.tipo == factura.tipo &&
            otra.letra == factura.letra && otra.numero == factura.numero &&
            otra.empresa == factura.empresa) {
            std::string nombre = comprobante::nombre(factura.tipo);
            nombre[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(nombre[0])));
            throw std::invalid_argument("La " + nombre + " " +
                                        factura.descripcion() + " ya está cargada (" +
                                        otra.razonSocial + ").");
        }
    }
}

size_t RegistroFacturas::buscar(uint32_t id) const {
    for (size_t i = 0; i < facturas.size(); ++i) {
        if (facturas[i].id == id) {
            return i;
        }
    }
    throw std::invalid_argument("No existe la factura " + std::to_string(id) +
                                " (quizás la borraron desde otra PC).");
}

ListadoFacturas RegistroFacturas::listar(uint32_t versionConocida) const {
    std::lock_guard<std::mutex> lock(mutex);
    ListadoFacturas listado;
    listado.version = version;
    listado.hayCambios = versionConocida != version;
    if (listado.hayCambios) {
        listado.facturas = facturas;
        for (Factura& f: listado.facturas) {
            f.tienePdf = conPdf.count(f.id) > 0;
        }
    }
    return listado;
}

Factura RegistroFacturas::crear(const Factura& recibida) {
    std::lock_guard<std::mutex> lock(mutex);
    Factura factura = normalizar(recibida);
    factura.id = 0;
    factura.idPedido = 0;  // lo pone el servidor al vincularla
    verificarUnica(factura);
    factura.id = proximoId;
    std::vector<Factura> anteriores = facturas;
    facturas.push_back(factura);
    guardarORevertir(std::move(anteriores), {factura.id});
    ++proximoId;
    return factura;
}

Factura RegistroFacturas::actualizar(const Factura& recibida) {
    std::lock_guard<std::mutex> lock(mutex);
    size_t i = buscar(recibida.id);
    Factura factura = normalizar(recibida);
    factura.idPedido = facturas[i].idPedido;  // el vínculo no lo cambia el cliente
    verificarUnica(factura);
    std::vector<Factura> anteriores = facturas;
    facturas[i] = factura;
    guardarORevertir(std::move(anteriores), {factura.id});
    return factura;
}

Factura RegistroFacturas::eliminar(uint32_t id) {
    std::lock_guard<std::mutex> lock(mutex);
    size_t i = buscar(id);
    Factura factura = facturas[i];
    std::vector<Factura> anteriores = facturas;
    facturas.erase(facturas.begin() + static_cast<long>(i));
    guardarORevertir(std::move(anteriores), {}, {id});
    pdfs.eliminar(id);
    conPdf.erase(id);
    return factura;
}

size_t RegistroFacturas::cantidad() const {
    std::lock_guard<std::mutex> lock(mutex);
    return facturas.size();
}

bool RegistroFacturas::cuentaParaVincular(const Factura& factura) {
    // Las pendientes (sin vendedor) todavía no cuentan: puede que ni sean para cargar.
    return factura.tipo == TipoComprobante::Factura && factura.idPedido == 0 &&
           factura.montoNeto >= 0 && !factura.vendedor.empty();
}

Factura RegistroFacturas::crearObservada(const Factura& recibida,
                                         const std::vector<uint8_t>& pdf) {
    std::lock_guard<std::mutex> lock(mutex);
    Factura factura = normalizar(recibida, true);
    factura.id = 0;
    factura.idPedido = 0;
    verificarUnica(factura);
    factura.id = proximoId;
    // Primero el PDF: si no se puede guardar, no queda una factura sin él.
    pdfs.guardar(factura.id, pdf);
    std::vector<Factura> anteriores = facturas;
    facturas.push_back(factura);
    try {
        guardarORevertir(std::move(anteriores), {factura.id});
    } catch (...) {
        pdfs.eliminar(factura.id);
        throw;
    }
    conPdf.insert(factura.id);
    ++proximoId;
    factura.tienePdf = true;
    return factura;
}

std::optional<Factura> RegistroFacturas::porArchivo(const std::string& empresa,
                                                    const std::string& archivo) const {
    std::lock_guard<std::mutex> lock(mutex);
    std::string clave = RegistroObservador::claveArchivo(archivo);
    std::string claveEmpresa = RegistroObservador::claveEmpresa(empresa);
    for (const Factura& f: facturas) {
        if (!f.archivo.empty() && RegistroObservador::claveArchivo(f.archivo) == clave &&
            (f.empresa.empty() || RegistroObservador::claveEmpresa(f.empresa) == claveEmpresa)) {
            Factura copia = f;
            copia.tienePdf = conPdf.count(f.id) > 0;
            return copia;
        }
    }
    return std::nullopt;
}

std::optional<Factura> RegistroFacturas::porComprobante(const Factura& factura) const {
    std::lock_guard<std::mutex> lock(mutex);
    if (factura.numero.empty()) {
        return std::nullopt;
    }
    std::string claveEmpresa = RegistroObservador::claveEmpresa(factura.empresa);
    for (const Factura& f: facturas) {
        if (f.tipo == factura.tipo && texto::mayusculas(f.letra) == texto::mayusculas(factura.letra) &&
            f.numero == factura.numero &&
            RegistroObservador::claveEmpresa(f.empresa) == claveEmpresa) {
            Factura copia = f;
            copia.tienePdf = conPdf.count(f.id) > 0;
            return copia;
        }
    }
    return std::nullopt;
}

std::map<std::string, bool> RegistroFacturas::archivosDe(const std::string& empresa) const {
    std::lock_guard<std::mutex> lock(mutex);
    std::string claveEmpresa = RegistroObservador::claveEmpresa(empresa);
    std::map<std::string, bool> archivos;
    for (const Factura& f: facturas) {
        if (!f.archivo.empty() &&
            (f.empresa.empty() || RegistroObservador::claveEmpresa(f.empresa) == claveEmpresa)) {
            archivos[RegistroObservador::claveArchivo(f.archivo)] = conPdf.count(f.id) > 0;
        }
    }
    return archivos;
}

std::set<std::string> RegistroFacturas::vendedoresDelCliente(const std::string& claveRazon) const {
    std::lock_guard<std::mutex> lock(mutex);
    std::set<std::string> encontrados;
    for (const Factura& f: facturas) {
        if (!f.vendedor.empty() && !claveRazon.empty() &&
            texto::claveRazonSocial(f.razonSocial) == claveRazon) {
            encontrados.insert(f.vendedor);
        }
    }
    return encontrados;
}

void RegistroFacturas::vincular(uint32_t idFactura, uint32_t idPedido) {
    std::lock_guard<std::mutex> lock(mutex);
    for (Factura& f: facturas) {
        if (f.id == idFactura) {
            std::vector<Factura> anteriores = facturas;
            f.idPedido = idPedido;
            guardarORevertir(std::move(anteriores), {idFactura});
            return;
        }
    }
}

std::optional<Factura> RegistroFacturas::buscarParaPedido(const std::string& claveRazon,
                                                          int64_t montoNeto) const {
    std::lock_guard<std::mutex> lock(mutex);
    if (claveRazon.empty() || montoNeto < 0) {
        return std::nullopt;
    }
    for (const Factura& f: facturas) {  // en orden de carga: la más vieja primero
        if (cuentaParaVincular(f) && montosCoinciden(f.montoNeto, montoNeto) &&
            texto::claveRazonSocial(f.razonSocial) == claveRazon) {
            return f;
        }
    }
    return std::nullopt;
}

std::optional<Factura> RegistroFacturas::porId(uint32_t id) const {
    std::lock_guard<std::mutex> lock(mutex);
    for (const Factura& f: facturas) {
        if (f.id == id) {
            return f;
        }
    }
    return std::nullopt;
}

bool RegistroFacturas::vinculadaA(uint32_t idPedido) const {
    std::lock_guard<std::mutex> lock(mutex);
    for (const Factura& f: facturas) {
        if (f.idPedido == idPedido) {
            return true;
        }
    }
    return false;
}

Factura RegistroFacturas::guardarPdf(uint32_t id, const std::vector<uint8_t>& datos) {
    std::lock_guard<std::mutex> lock(mutex);
    Factura factura = facturas[buscar(id)];
    static const std::string MARCA_PDF = "%PDF-";
    if (datos.size() < MARCA_PDF.size() ||
        !std::equal(MARCA_PDF.begin(), MARCA_PDF.end(), datos.begin())) {
        throw std::invalid_argument("El archivo no es un PDF.");
    }
    pdfs.guardar(id, datos);
    conPdf.insert(id);
    ++version;  // así las PCs se enteran de que ya se puede ver
    factura.tienePdf = true;
    return factura;
}

std::vector<uint8_t> RegistroFacturas::leerPdf(uint32_t id, Factura& factura) const {
    std::lock_guard<std::mutex> lock(mutex);
    factura = facturas[buscar(id)];
    if (conPdf.count(id) == 0) {
        throw std::invalid_argument("El PDF de esta factura todavía no está guardado en la PC "
                                    "principal (lo sube la PC que la tiene en su carpeta).");
    }
    return pdfs.leer(id);
}
