#include "distribucion.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <system_error>
#include <utility>

#include "../common_src/actualizacion.h"

namespace fs = std::filesystem;

namespace {

std::string minusculas(std::string texto) {
    std::transform(texto.begin(), texto.end(), texto.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return texto;
}

bool terminaEn(const std::string& texto, const std::string& final) {
    return texto.size() >= final.size() &&
           texto.compare(texto.size() - final.size(), final.size(), final) == 0;
}

}  // namespace

Distribucion::Distribucion(fs::path carpeta): carpeta(std::move(carpeta)) {}

bool Distribucion::seReparte(const std::string& nombre) {
    std::string n = minusculas(nombre);
    if (n.empty() || n.find("..") != std::string::npos || n[0] == '/') {
        return false;
    }
    std::string primero = n.substr(0, n.find('/'));
    // Datos de la PC principal y de cada PC: nunca se reparten.
    // (Cualquier base: pedidos.db, facturas.db, usuarios.db, observador.db y sus restos.)
    if (primero == "notas" || primero == "pdf_facturas" || primero == "pdf_compras" ||
        primero == "respaldos" ||
        primero == "tmp_observador" || primero.find(".db") != std::string::npos ||
        n == "servidor de carga.txt" || n == "version.txt" || n == "observador.txt" ||
        n.rfind("observador_", 0) == 0) {
        return false;
    }
    // Los .bat no se reemplazan mientras corren (cmd los lee de a pedazos); los temporales y
    // restos de actualizaciones tampoco van.
    for (const char* final: {".bat", ".tmp", ".nuevo", ".viejo", ".anterior", ".log"}) {
        if (terminaEn(n, final)) {
            return false;
        }
    }
    return n.find(".viejo") == std::string::npos;
}

actualizacion::Manifiesto Distribucion::manifiesto() const {
    std::lock_guard<std::mutex> lock(mutex);
    actualizacion::Manifiesto resultado;
    resultado.version = actualizacion::leerVersion(carpeta);
    if (resultado.version.empty()) {
        return resultado;  // sin versión publicada no se reparte nada
    }
    std::error_code error;
    for (auto it = fs::recursive_directory_iterator(carpeta, error);
         !error && it != fs::recursive_directory_iterator(); it.increment(error)) {
        if (!it->is_regular_file(error)) {
            continue;
        }
        std::string nombre = it->path().lexically_relative(carpeta).generic_u8string();
        if (!seReparte(nombre)) {
            if (it->is_directory(error)) {
                it.disable_recursion_pending();
            }
            continue;
        }
        uintmax_t tamanio = it->file_size(error);
        fs::file_time_type modificado = it->last_write_time(error);
        if (error || tamanio > actualizacion::TAMANIO_MAXIMO) {
            error.clear();
            continue;
        }
        EnCache& guardado = cache[nombre];
        if (guardado.tamanio != tamanio || guardado.modificado != modificado ||
            guardado.hash == 0) {
            try {
                guardado.hash = actualizacion::hashArchivo(it->path());
            } catch (const std::exception&) {
                continue;
            }
            guardado.tamanio = tamanio;
            guardado.modificado = modificado;
        }
        resultado.archivos.push_back({nombre, static_cast<uint32_t>(tamanio), guardado.hash});
    }
    std::sort(resultado.archivos.begin(), resultado.archivos.end(),
              [](const auto& a, const auto& b) { return a.nombre < b.nombre; });
    return resultado;
}

std::vector<uint8_t> Distribucion::leer(const std::string& nombre) const {
    if (!seReparte(nombre)) {
        throw std::invalid_argument(nombre + " no es parte del programa.");
    }
    fs::path ruta = carpeta / fs::u8path(nombre);
    // Que no se salga de la carpeta (por ejemplo, con enlaces).
    std::error_code error;
    fs::path real = fs::weakly_canonical(ruta, error);
    fs::path base = fs::weakly_canonical(carpeta, error);
    std::string r = real.generic_u8string(), b = base.generic_u8string() + "/";
    if (error || r.rfind(b, 0) != 0) {
        throw std::invalid_argument(nombre + " no es parte del programa.");
    }
    std::ifstream archivo(ruta, std::ios::binary);
    if (!archivo.is_open()) {
        throw std::runtime_error("No se pudo leer " + nombre + " en la PC principal.");
    }
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(archivo)),
                                std::istreambuf_iterator<char>());
}
