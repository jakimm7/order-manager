#include "catalogo.h"

#include <algorithm>
#include <cctype>
#include <mutex>
#include <set>
#include <sstream>
#include <stdexcept>

#include "texto.h"

#define CABECERA "# gestor-catalogo v1"
#define LARGO_MAXIMO_NOMBRE 80
#define LARGO_MAXIMO_INICIALES 6
#define NUMERO_MAXIMO 999999

namespace catalogo {

namespace {

std::mutex mutex;
Catalogo vigente;

std::vector<std::string> campos(const std::string& linea) {
    std::vector<std::string> resultado;
    std::istringstream entrada(linea);
    std::string campo;
    while (std::getline(entrada, campo, '\t')) {
        resultado.push_back(campo);
    }
    if (!linea.empty() && linea.back() == '\t') {
        resultado.emplace_back();
    }
    return resultado;
}

void verificarTexto(const std::string& valor, const std::string& que) {
    if (valor.find_first_of("\t\r\n") != std::string::npos) {
        throw std::invalid_argument(que + " no puede tener tabulaciones ni saltos de línea.");
    }
    if (valor.size() > LARGO_MAXIMO_NOMBRE) {
        throw std::invalid_argument(que + " es demasiado largo (\"" + valor + "\").");
    }
}

}  // namespace

std::string aTexto(const Catalogo& catalogo) {
    std::ostringstream salida;
    salida << CABECERA << '\n';
    for (const Empresa& e: catalogo.empresas) {
        salida << "empresa\t" << e.nombre << '\t' << e.titulo << '\n';
    }
    for (const Apodo& a: catalogo.apodos) {
        salida << "apodo\t" << a.apodo << '\t' << a.nombre << '\n';
    }
    for (const Vendedor& v: catalogo.vendedores) {
        salida << "vendedor\t" << v.iniciales << '\t' << v.nombre << '\t'
               << (v.numeroEnNota == SIN_NUMERO ? std::string() : std::to_string(v.numeroEnNota))
               << '\t' << (v.solapaFija ? '1' : '0') << '\n';
    }
    return salida.str();
}

Catalogo desdeTexto(const std::string& texto) {
    Catalogo catalogo;
    std::istringstream entrada(texto);
    std::string linea;
    bool primera = true;
    while (std::getline(entrada, linea)) {
        if (!linea.empty() && linea.back() == '\r') {
            linea.pop_back();
        }
        if (primera) {
            primera = false;
            if (linea != CABECERA) {
                throw std::invalid_argument("No es un catálogo de empresas y vendedores válido.");
            }
            continue;
        }
        if (texto::recortar(linea).empty() || linea[0] == '#') {
            continue;
        }
        std::vector<std::string> c = campos(linea);
        if (c[0] == "empresa" && c.size() == 3) {
            catalogo.empresas.push_back({c[1], c[2]});
        } else if (c[0] == "apodo" && c.size() == 3) {
            catalogo.apodos.push_back({c[1], c[2]});
        } else if (c[0] == "vendedor" && c.size() == 5) {
            Vendedor v;
            v.iniciales = c[1];
            v.nombre = c[2];
            std::string numero = texto::recortar(c[3]);
            if (!numero.empty()) {
                if (!texto::esNumero(numero) || numero.size() > 6) {
                    throw std::invalid_argument("Número de vendedor inválido: \"" + numero +
                                                "\".");
                }
                v.numeroEnNota = std::stoi(numero);
            }
            v.solapaFija = c[4] == "1";
            catalogo.vendedores.push_back(v);
        } else {
            throw std::invalid_argument("Línea inválida en el catálogo: \"" + linea + "\".");
        }
    }
    if (primera) {
        throw std::invalid_argument("El catálogo está vacío.");
    }
    validar(catalogo);
    return catalogo;
}

void validar(Catalogo& catalogo) {
    std::set<std::string> nombres, titulos, iniciales;
    std::set<int> numeros;
    for (Empresa& e: catalogo.empresas) {
        e.nombre = texto::recortar(e.nombre);
        e.titulo = texto::recortar(e.titulo);
        verificarTexto(e.nombre, "El nombre de la empresa");
        verificarTexto(e.titulo, "El nombre corto de la empresa");
        if (e.nombre.empty()) {
            throw std::invalid_argument("Falta el nombre de una empresa.");
        }
        if (e.titulo.empty()) {
            e.titulo = e.nombre;
        }
        if (claveEmpresa(e).empty()) {
            throw std::invalid_argument("El nombre corto de " + e.nombre +
                                        " tiene que tener alguna letra o número.");
        }
        if (!nombres.insert(texto::claveRazonSocial(e.nombre)).second) {
            throw std::invalid_argument("La empresa " + e.nombre + " está repetida.");
        }
        if (!titulos.insert(claveEmpresa(e)).second) {
            throw std::invalid_argument("El nombre corto \"" + e.titulo + "\" está repetido.");
        }
    }
    std::set<std::string> apodos;
    for (Apodo& a: catalogo.apodos) {
        a.apodo = texto::recortar(a.apodo);
        a.nombre = texto::recortar(a.nombre);
        verificarTexto(a.apodo, "El apodo");
        verificarTexto(a.nombre, "El nombre");
        if (a.apodo.empty() || a.nombre.empty()) {
            throw std::invalid_argument("Cada apodo tiene que tener el apodo y el nombre.");
        }
        if (claveDePersona(a.apodo) == claveDePersona(a.nombre)) {
            throw std::invalid_argument("El apodo \"" + a.apodo + "\" es igual al nombre.");
        }
        if (!apodos.insert(claveDePersona(a.apodo)).second) {
            throw std::invalid_argument("El apodo \"" + a.apodo + "\" está repetido.");
        }
    }
    for (Vendedor& v: catalogo.vendedores) {
        v.iniciales = texto::normalizar(v.iniciales);
        v.nombre = texto::recortar(v.nombre);
        verificarTexto(v.iniciales, "Las iniciales");
        verificarTexto(v.nombre, "El nombre del vendedor");
        if (v.iniciales.empty() || v.nombre.empty()) {
            throw std::invalid_argument("Cada vendedor tiene que tener iniciales y nombre.");
        }
        if (v.iniciales.size() > LARGO_MAXIMO_INICIALES || texto::esNumero(v.iniciales)) {
            throw std::invalid_argument("Iniciales inválidas: \"" + v.iniciales +
                                        "\" (hasta 6 letras, no sólo números).");
        }
        if (!iniciales.insert(v.iniciales).second) {
            throw std::invalid_argument("Las iniciales " + v.iniciales + " están repetidas.");
        }
        if (v.numeroEnNota != SIN_NUMERO) {
            if (v.numeroEnNota < 0 || v.numeroEnNota > NUMERO_MAXIMO) {
                throw std::invalid_argument("Número de vendedor inválido para " + v.nombre + ".");
            }
            if (!numeros.insert(v.numeroEnNota).second) {
                throw std::invalid_argument("El número " + std::to_string(v.numeroEnNota) +
                                            " está repetido entre los vendedores.");
            }
        }
    }
}

std::string claveDePersona(const std::string& nombre) {
    // Letras con tilde en UTF-8 (2 bytes, empiezan con 0xC3) -> su letra sin tilde.
    static const std::string conTilde = "ÁÉÍÓÚÜÑáéíóúüñ";
    static const std::string sinTilde = "aeiouunaeiouun";
    std::string clave;
    for (size_t i = 0; i < nombre.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(nombre[i]);
        if (c == 0xC3 && i + 1 < nombre.size()) {
            for (size_t j = 0; j + 1 < conTilde.size(); j += 2) {
                if (conTilde[j + 1] == nombre[i + 1]) {
                    clave += sinTilde[j / 2];
                    break;
                }
            }
            ++i;
            continue;
        }
        if (std::isspace(c)) {
            if (!clave.empty() && clave.back() != ' ') {
                clave += ' ';
            }
            continue;
        }
        clave += static_cast<char>(std::tolower(c));
    }
    if (!clave.empty() && clave.back() == ' ') {
        clave.pop_back();
    }
    return clave;
}

std::string nombreDeApodo(const std::string& clave) {
    std::lock_guard<std::mutex> lock(mutex);
    for (const Apodo& a: vigente.apodos) {
        if (claveDePersona(a.apodo) == clave) {
            return claveDePersona(a.nombre);
        }
    }
    return clave;
}

void establecer(const Catalogo& catalogo) {
    std::lock_guard<std::mutex> lock(mutex);
    vigente = catalogo;
}

Catalogo actual() {
    std::lock_guard<std::mutex> lock(mutex);
    return vigente;
}

std::string claveEmpresa(const Empresa& empresa) {
    std::string clave = texto::claveRazonSocial(empresa.titulo);
    std::transform(clave.begin(), clave.end(), clave.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return clave;
}

}  // namespace catalogo
