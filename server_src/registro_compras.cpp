#include "registro_compras.h"

#include <algorithm>
#include <filesystem>
#include <sstream>
#include <stdexcept>

#include "../common_src/fecha.h"
#include "../common_src/texto.h"

#include "archivo_pedidos.h"
#include "base_datos.h"

#define NOMBRE_ARCHIVO "compras.db"
#define CARPETA_PDFS "pdf_compras"
#define SEPARADOR '\t'

namespace {

std::string sinTabs(std::string s) {
    for (char& c: s) {
        if (c == '\t' || c == '\n' || c == '\r') {
            c = ' ';
        }
    }
    return texto::recortar(s);
}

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

bool esPdf(const std::vector<uint8_t>& datos) {
    static const std::string MARCA = "%PDF-";
    return datos.size() >= MARCA.size() && std::equal(MARCA.begin(), MARCA.end(), datos.begin());
}

}  // namespace

RegistroCompras::RegistroCompras(const std::string& carpeta):
        ruta((std::filesystem::u8path(carpeta) / NOMBRE_ARCHIVO).u8string()),
        pdfs(ruta, CARPETA_PDFS) {
    base = std::make_unique<BaseDatos>(std::filesystem::u8path(ruta));
    respaldo = std::make_unique<RespaldoDiario>(ruta);
    std::set<uint32_t> conPdf = pdfs.guardadas();
    for (const std::string& linea: base->lineas(false)) {
        Compra c = deLinea(linea);
        c.tienePdf = conPdf.count(c.id) > 0;
        proximoId = std::max(proximoId, c.id + 1);
        compras.push_back(std::move(c));
    }
    respaldo->pedir();
}

RegistroCompras::~RegistroCompras() = default;

std::string RegistroCompras::lineaDe(const Compra& c) {
    std::ostringstream linea;
    linea << c.id << SEPARADOR << c.fecha << SEPARADOR << c.proveedor << SEPARADOR << c.numeroOC
          << SEPARADOR << c.archivo << SEPARADOR << c.cargadaPor << SEPARADOR << c.fechaCarga;
    return linea.str();
}

Compra RegistroCompras::deLinea(const std::string& linea) {
    std::vector<std::string> c = separar(linea);
    if (c.size() < 7) {
        throw std::runtime_error("Compra mal formada en compras.db: " + linea);
    }
    Compra compra;
    compra.id = static_cast<uint32_t>(std::stoul(c[0]));
    compra.fecha = c[1];
    compra.proveedor = c[2];
    compra.numeroOC = c[3];
    compra.archivo = c[4];
    compra.cargadaPor = c[5];
    compra.fechaCarga = c[6];
    return compra;
}

Compra RegistroCompras::normalizar(const Compra& recibida) const {
    Compra c = recibida;
    c.proveedor = sinTabs(c.proveedor);
    c.numeroOC = sinTabs(c.numeroOC);
    c.archivo = sinTabs(c.archivo);
    std::optional<std::string> dia = fecha::normalizar(texto::recortar(c.fecha));
    if (!dia) {
        throw std::invalid_argument("La fecha '" + c.fecha + "' no es válida (dd/mm/aaaa).");
    }
    c.fecha = *dia;
    if (c.proveedor.empty()) {
        throw std::invalid_argument("Falta el proveedor.");
    }
    if (c.numeroOC.empty()) {
        throw std::invalid_argument("Falta el número de OC.");
    }
    return c;
}

void RegistroCompras::verificarUnica(const Compra& compra) const {
    for (const Compra& otra: compras) {
        // La misma OC (número y proveedor): un PDF adjuntado dos veces.
        if (otra.id != compra.id && otra.numeroOC == compra.numeroOC &&
            texto::claveRazonSocial(otra.proveedor) == texto::claveRazonSocial(compra.proveedor)) {
            throw std::invalid_argument("La OC " + compra.numeroOC + " ya está cargada (" +
                                        otra.proveedor + ", " + otra.fecha + ").");
        }
    }
}

size_t RegistroCompras::buscar(uint32_t id) const {
    for (size_t i = 0; i < compras.size(); ++i) {
        if (compras[i].id == id) {
            return i;
        }
    }
    throw std::invalid_argument("La orden de compra ya no existe (¿la borraron desde otra PC?).");
}

void RegistroCompras::guardar(const std::vector<Compra>& anteriores,
                              const std::vector<uint32_t>& cambiadas,
                              const std::vector<uint32_t>& eliminadas) {
    respaldo->pedir();
    try {
        std::vector<BaseDatos::Fila> filas;
        for (uint32_t id: cambiadas) {
            const Compra& c = compras[buscar(id)];
            filas.push_back({c.id, c.numeroOC, lineaDe(c)});
        }
        base->guardar(filas, eliminadas);
    } catch (...) {
        compras = anteriores;
        throw;
    }
    ++version;
}

ListadoCompras RegistroCompras::listar(uint32_t versionConocida) const {
    std::lock_guard<std::mutex> lock(mutex);
    ListadoCompras listado;
    listado.version = version;
    listado.hayCambios = versionConocida != version;
    if (listado.hayCambios) {
        listado.compras = compras;
    }
    return listado;
}

Compra RegistroCompras::crear(const Compra& recibida, const std::vector<uint8_t>& pdf,
                              const std::string& usuario) {
    std::lock_guard<std::mutex> lock(mutex);
    if (!esPdf(pdf)) {
        throw std::invalid_argument("El archivo no es un PDF.");
    }
    Compra c = normalizar(recibida);
    c.id = 0;
    verificarUnica(c);
    c.id = proximoId;
    c.cargadaPor = usuario;
    c.fechaCarga = fecha::hoy();
    pdfs.guardar(c.id, pdf);  // primero el PDF: si falla, no queda una compra sin él
    std::vector<Compra> anteriores = compras;
    compras.push_back(c);
    try {
        guardar(anteriores, {c.id}, {});
    } catch (...) {
        pdfs.eliminar(c.id);
        throw;
    }
    ++proximoId;
    c.tienePdf = true;
    compras.back().tienePdf = true;
    return c;
}

Compra RegistroCompras::actualizar(const Compra& recibida) {
    std::lock_guard<std::mutex> lock(mutex);
    size_t i = buscar(recibida.id);
    Compra c = normalizar(recibida);
    verificarUnica(c);
    // Lo que pone el servidor no lo cambia el cliente.
    c.archivo = compras[i].archivo;
    c.cargadaPor = compras[i].cargadaPor;
    c.fechaCarga = compras[i].fechaCarga;
    c.tienePdf = compras[i].tienePdf;
    std::vector<Compra> anteriores = compras;
    compras[i] = c;
    guardar(anteriores, {c.id}, {});
    return c;
}

Compra RegistroCompras::eliminar(uint32_t id) {
    std::lock_guard<std::mutex> lock(mutex);
    size_t i = buscar(id);
    Compra c = compras[i];
    std::vector<Compra> anteriores = compras;
    compras.erase(compras.begin() + static_cast<long>(i));
    guardar(anteriores, {}, {id});
    pdfs.eliminar(id);
    return c;
}

std::vector<uint8_t> RegistroCompras::leerPdf(uint32_t id, Compra& compra) const {
    std::lock_guard<std::mutex> lock(mutex);
    compra = compras[buscar(id)];
    return pdfs.leer(id);
}
