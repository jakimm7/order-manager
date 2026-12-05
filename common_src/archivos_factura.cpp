#include "archivos_factura.h"

#include <algorithm>
#include <cctype>
#include <regex>
#include <sstream>

namespace archivos_factura {

const char* const FECHA_INICIO = "20/11/2026";

namespace {

std::string nombreSolo(const std::string& archivo) {
    size_t barra = archivo.find_last_of("/\\");
    return barra == std::string::npos ? archivo : archivo.substr(barra + 1);
}

std::string mayusculas(std::string s) {
    for (char& c: s) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return s;
}

}  // namespace

std::string sinCerosAdelante(std::string numero) {
    while (numero.size() > 1 && numero[0] == '0') {
        numero.erase(0, 1);
    }
    return numero;
}

std::string sigla(const std::string& archivo) {
    static const std::regex patron(R"(^(FC|FP|NC|ND)[-_ 0-9])");
    std::string nombre = mayusculas(nombreSolo(archivo));
    std::smatch m;
    return std::regex_search(nombre, m, patron) ? m[1].str() : std::string();
}

std::string numero(const std::string& archivo) {
    static const std::regex conPuntoDeVenta(R"(^(FC|FP|NC|ND)[-_ ]*[0-9]{4}([0-9]{8}))");
    static const std::regex conLetra(R"(^(FC|FP|NC|ND)[-_ ]+[A-Z][-_ ]+([0-9]{1,8})([^0-9]|$))");
    std::string nombre = mayusculas(nombreSolo(archivo));
    std::smatch m;
    if (std::regex_search(nombre, m, conPuntoDeVenta) || std::regex_search(nombre, m, conLetra)) {
        return sinCerosAdelante(m[2].str());
    }
    return "";
}

std::vector<std::string> numerosDeLista(const std::string& texto) {
    static const std::regex completo(R"(([0-9]{4})-([0-9]{8}))");
    static const std::regex conTipo(
            R"((^|[^A-Z])(FC|FA|FAC|FACT|FP|NC|ND)\.?\s*([A-EMX](?=[^A-Z]|$))?\s*N?(º|°|O|\.)?\s*([0-9]{1,8})(?![0-9-]))");
    static const std::regex soloNumero(R"(^\s*([0-9]{1,8})\s*$)");
    std::vector<std::string> numeros;
    auto agregar = [&](const std::string& n) {
        std::string limpio = sinCerosAdelante(n);
        if (std::find(numeros.begin(), numeros.end(), limpio) == numeros.end()) {
            numeros.push_back(limpio);
        }
    };
    std::istringstream entrada(texto);
    std::string linea;
    while (std::getline(entrada, linea)) {
        if (!linea.empty() && linea.back() == '\r') {
            linea.pop_back();
        }
        std::string grande = mayusculas(linea);
        std::vector<std::string> deLinea;
        for (auto it = std::sregex_iterator(grande.begin(), grande.end(), completo);
             it != std::sregex_iterator(); ++it) {
            deLinea.push_back((*it)[2].str());
        }
        for (auto it = std::sregex_iterator(grande.begin(), grande.end(), conTipo);
             it != std::sregex_iterator(); ++it) {
            deLinea.push_back((*it)[5].str());
        }
        std::smatch m;
        if (deLinea.empty() && std::regex_search(grande, m, soloNumero)) {
            deLinea.push_back(m[1].str());
        }
        for (const std::string& n: deLinea) {
            agregar(n);
        }
    }
    return numeros;
}

bool seCarga(const std::string& archivo, TipoComprobante tipo, bool reconocido) {
    std::string s = sigla(archivo);
    if (s == "ND") {
        return false;
    }
    if (reconocido) {
        return tipo == TipoComprobante::Factura || tipo == TipoComprobante::Proforma ||
               tipo == TipoComprobante::NotaCredito;
    }
    return s == "FC" || s == "FP" || s == "NC";
}

}  // namespace archivos_factura
