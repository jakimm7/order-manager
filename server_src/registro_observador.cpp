#include "registro_observador.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <random>
#include <sstream>
#include <stdexcept>

#include "../common_src/archivos.h"
#include "../common_src/fecha.h"
#include "../common_src/sha256.h"
#include "../common_src/texto.h"

#define NOMBRE_ARCHIVO "observador.db"
#define CARPETA_TEMPORAL "tmp_observador"
#define CABECERA "# gestor-observador v1"

namespace fs = std::filesystem;

namespace {

std::vector<std::string> separar(const std::string& linea) {
    std::vector<std::string> campos;
    std::string campo;
    std::istringstream entrada(linea);
    while (std::getline(entrada, campo, '\t')) {
        campos.push_back(campo);
    }
    if (!linea.empty() && linea.back() == '\t') {
        campos.emplace_back();
    }
    return campos;
}

// Sin tabulaciones ni saltos de línea (para que no rompan el archivo).
std::string limpio(std::string s) {
    for (char& c: s) {
        if (c == '\t' || c == '\n' || c == '\r') {
            c = ' ';
        }
    }
    return s;
}

std::string claveNueva() {
    std::random_device azar;
    std::ostringstream texto;
    for (int i = 0; i < 8; ++i) {
        texto << std::hex << azar();
    }
    return texto.str();
}

}  // namespace

std::string RegistroObservador::claveEmpresa(const std::string& empresa) {
    return texto::claveRazonSocial(empresa);
}

std::string RegistroObservador::claveArchivo(const std::string& archivo) {
    std::string clave = archivo;
    std::replace(clave.begin(), clave.end(), '\\', '/');
    std::transform(clave.begin(), clave.end(), clave.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return clave;
}

RegistroObservador::RegistroObservador(const fs::path& carpeta):
        ruta(carpeta / NOMBRE_ARCHIVO) {
    cargar();
}

void RegistroObservador::cargar() {
    std::ifstream archivo(ruta, std::ios::binary);
    if (!archivo.is_open()) {
        notasDeCredito = true;  // nuevo: nunca se descartaron notas de crédito
        return;
    }
    std::string linea;
    bool primera = true;
    while (std::getline(archivo, linea)) {
        if (!linea.empty() && linea.back() == '\r') {
            linea.pop_back();
        }
        if (primera) {
            primera = false;
            if (linea != CABECERA) {
                throw std::runtime_error(ruta.u8string() + " no es un archivo del observador.");
            }
            continue;
        }
        std::vector<std::string> c = separar(linea);
        if (c.empty()) {
            continue;
        }
        if (c[0] == "G" && c.size() >= 2) {
            generacion = static_cast<uint32_t>(std::stoul(c[1]));
        } else if (c[0] == "O" && c.size() >= 4) {
            observadores.push_back({c[1], c[2], c[3]});
        } else if (c[0] == "V" && c.size() >= 4) {
            vistas.insert({c[1], c[2]});
            motivos[{c[1], c[2]}] = c[3];
        } else if (c[0] == "I" && c.size() >= 3) {
            impagas[c[1]].push_back(c[2]);
        } else if (c[0] == "N" && c.size() >= 2) {
            notasDeCredito = c[1] == "1";
        }
    }
    if (!notasDeCredito) {
        // Antes las notas de crédito se descartaban: se olvidan los descartes "no es factura ni
        // proforma" y el observador vuelve a preguntar por todo, así llegan las que faltan.
        for (auto it = vistas.begin(); it != vistas.end();) {
            auto motivo = motivos.find(*it);
            if (motivo != motivos.end() && motivo->second == "no es factura ni proforma") {
                motivos.erase(motivo);
                it = vistas.erase(it);
            } else {
                ++it;
            }
        }
        notasDeCredito = true;
        ++generacion;
        try {
            guardar();
        } catch (const std::exception&) {
            // No es grave: ya quedó así en memoria; se guarda con el próximo cambio.
        }
    }
}

void RegistroObservador::guardar() const {
    fs::path temporal = ruta;
    temporal += ".tmp";
    {
        std::ofstream archivo(temporal, std::ios::trunc | std::ios::binary);
        if (!archivo.is_open()) {
            throw std::runtime_error("No se pudo escribir " + temporal.u8string());
        }
        archivo << CABECERA << '\n' << "G\t" << generacion << '\n'
                << "N\t" << (notasDeCredito ? 1 : 0) << '\n';
        for (const Observador& o: observadores) {
            archivo << "O\t" << o.hash << '\t' << o.nombrePc << '\t' << o.alta << '\n';
        }
        for (const auto& [empresa, numeros]: impagas) {
            for (const std::string& n: numeros) {
                archivo << "I\t" << empresa << '\t' << n << '\n';
            }
        }
        for (const auto& clave: vistas) {
            auto motivo = motivos.find(clave);
            archivo << "V\t" << clave.first << '\t' << clave.second << '\t'
                    << (motivo == motivos.end() ? std::string() : motivo->second) << '\n';
        }
        archivo.flush();
        if (!archivo.good()) {
            throw std::runtime_error("Error al escribir " + temporal.u8string());
        }
    }
    std::error_code error = archivos::reemplazar(temporal, ruta);
    if (error) {
        throw std::runtime_error("No se pudo reemplazar " + ruta.u8string() + ": " +
                                 error.message());
    }
}

std::optional<std::string> RegistroObservador::hashValido(const std::string& clave) const {
    if (clave.empty()) {
        return std::nullopt;
    }
    std::string hash = sha256Hex(clave);
    for (const Observador& o: observadores) {
        if (o.hash == hash) {
            return hash;
        }
    }
    return std::nullopt;
}

std::string RegistroObservador::registrar(const std::string& nombrePc) {
    std::lock_guard<std::mutex> lock(mutex);
    std::string clave = claveNueva();
    std::string pc = limpio(texto::recortar(nombrePc));
    auto anteriores = observadores;
    observadores.erase(std::remove_if(observadores.begin(), observadores.end(),
                                      [&](const Observador& o) { return o.nombrePc == pc; }),
                       observadores.end());
    observadores.push_back({sha256Hex(clave), pc, fecha::hoy()});
    try {
        guardar();
    } catch (...) {
        observadores = anteriores;
        throw;
    }
    return clave;
}

std::optional<std::string> RegistroObservador::pcDe(const std::string& clave) const {
    std::lock_guard<std::mutex> lock(mutex);
    std::optional<std::string> hash = hashValido(clave);
    if (!hash) {
        return std::nullopt;
    }
    for (const Observador& o: observadores) {
        if (o.hash == *hash) {
            return o.nombrePc;
        }
    }
    return std::nullopt;
}

void RegistroObservador::senal(const std::string& clave, const std::string& empresa,
                               const std::string& carpeta) {
    std::lock_guard<std::mutex> lock(mutex);
    std::optional<std::string> hash = hashValido(clave);
    if (!hash) {
        return;
    }
    Estado& e = estados[{*hash, claveEmpresa(empresa)}];
    for (const Observador& o: observadores) {
        if (o.hash == *hash) {
            e.nombrePc = o.nombrePc;
        }
    }
    e.empresa = empresa;
    e.carpeta = carpeta;
    e.ultimaSenal = std::time(nullptr);
}

void RegistroObservador::anotar(const std::string& clave, const std::string& empresa,
                                const std::string& mensaje) {
    std::lock_guard<std::mutex> lock(mutex);
    std::optional<std::string> hash = hashValido(clave);
    if (!hash) {
        return;
    }
    auto it = estados.find({*hash, claveEmpresa(empresa)});
    if (it != estados.end()) {
        it->second.ultimo = limpio(mensaje);
        it->second.cuandoUltimo = std::time(nullptr);
    }
}

bool RegistroObservador::visto(const std::string& empresa, const std::string& archivo) const {
    std::lock_guard<std::mutex> lock(mutex);
    return vistas.count({claveEmpresa(empresa), claveArchivo(archivo)}) > 0;
}

void RegistroObservador::marcarVisto(const std::string& empresa, const std::string& archivo,
                                     const std::string& motivo) {
    marcarVistos(empresa, {archivo}, motivo);
}

size_t RegistroObservador::marcarVistos(const std::string& empresa,
                                        const std::vector<std::string>& archivos,
                                        const std::string& motivo) {
    std::lock_guard<std::mutex> lock(mutex);
    std::string e = claveEmpresa(empresa);
    size_t nuevos = 0;
    for (const std::string& archivo: archivos) {
        std::string a = limpio(claveArchivo(texto::recortar(archivo)));
        if (a.empty()) {
            continue;
        }
        if (vistas.insert({e, a}).second) {
            motivos[{e, a}] = limpio(motivo);
            ++nuevos;
        }
    }
    if (nuevos > 0) {
        guardar();
    }
    return nuevos;
}

std::vector<std::string> RegistroObservador::impagasDe(const std::string& empresa) const {
    std::lock_guard<std::mutex> lock(mutex);
    auto it = impagas.find(claveEmpresa(empresa));
    return it == impagas.end() ? std::vector<std::string>() : it->second;
}

void RegistroObservador::guardarImpagas(const std::string& empresa,
                                        const std::vector<std::string>& numeros) {
    std::lock_guard<std::mutex> lock(mutex);
    auto anteriores = impagas;
    std::vector<std::string>& lista = impagas[claveEmpresa(empresa)];
    lista.clear();
    for (const std::string& n: numeros) {
        std::string limpioN = limpio(texto::recortar(n));
        if (!limpioN.empty() && std::find(lista.begin(), lista.end(), limpioN) == lista.end()) {
            lista.push_back(limpioN);
        }
    }
    // Con la lista nueva el servidor puede querer archivos que antes no quiso: que el
    // observador vuelva a preguntar por todos.
    ++generacion;
    try {
        guardar();
    } catch (...) {
        impagas = anteriores;
        --generacion;
        throw;
    }
}

bool RegistroObservador::enImpagas(const std::string& empresa, const std::string& numero) const {
    std::lock_guard<std::mutex> lock(mutex);
    auto it = impagas.find(claveEmpresa(empresa));
    return !numero.empty() && it != impagas.end() &&
           std::find(it->second.begin(), it->second.end(), numero) != it->second.end();
}

void RegistroObservador::consumirImpaga(const std::string& empresa, const std::string& numero) {
    std::lock_guard<std::mutex> lock(mutex);
    auto it = impagas.find(claveEmpresa(empresa));
    if (it == impagas.end()) {
        return;
    }
    auto n = std::find(it->second.begin(), it->second.end(), numero);
    if (n != it->second.end()) {
        it->second.erase(n);
        guardar();
    }
}

uint32_t RegistroObservador::generacionActual() const {
    std::lock_guard<std::mutex> lock(mutex);
    return generacion;
}

std::string RegistroObservador::estado() const {
    std::lock_guard<std::mutex> lock(mutex);
    std::time_t ahora = std::time(nullptr);
    std::ostringstream texto;
    for (const auto& [clave, e]: estados) {
        // Sólo los observadores todavía autorizados.
        bool valido = std::any_of(observadores.begin(), observadores.end(),
                                  [&](const Observador& o) { return o.hash == clave.first; });
        if (!valido) {
            continue;
        }
        texto << e.nombrePc << '\t' << e.empresa << '\t' << e.carpeta << '\t'
              << (ahora - e.ultimaSenal) << '\t'
              << (e.ultimo.empty() ? std::string()
                                   : e.ultimo + " (hace " +
                                             std::to_string((ahora - e.cuandoUltimo) / 60) +
                                             " min)")
              << '\n';
    }
    return texto.str();
}

fs::path RegistroObservador::carpetaTemporal() const {
    fs::path carpeta = ruta.parent_path() / CARPETA_TEMPORAL;
    std::error_code error;
    fs::create_directories(carpeta, error);
    return carpeta;
}
