#include "importes.h"

#include <cctype>
#include <cstdio>
#include <string>

namespace importes {

std::optional<int64_t> parsear(const std::string& texto) {
    std::string limpio;
    bool negativo = false;
    for (char c: texto) {
        if (std::isdigit(static_cast<unsigned char>(c)) || c == '.' || c == ',') {
            limpio += c;
        } else if (c == '-' && limpio.empty()) {
            negativo = true;
        } else if (c != '$' && c != ' ' && c != '\t' && c != '\xc2' && c != '\xa0') {
            return std::nullopt;  // letras u otros símbolos: no es un importe
        }
    }
    if (limpio.empty() || negativo) {
        return std::nullopt;
    }
    // Separador decimal: el último '.' o ',' si después tiene 1 o 2 dígitos.
    size_t ultimo = limpio.find_last_of(".,");
    std::string enteros = limpio, decimales;
    if (ultimo != std::string::npos) {
        size_t despues = limpio.size() - ultimo - 1;
        if (despues >= 1 && despues <= 2) {
            enteros = limpio.substr(0, ultimo);
            decimales = limpio.substr(ultimo + 1);
        }
    }
    std::string digitos;
    for (char c: enteros) {
        if (std::isdigit(static_cast<unsigned char>(c))) {
            digitos += c;
        }
    }
    if (digitos.empty()) {
        digitos = "0";
    }
    if (digitos.size() > 15) {
        return std::nullopt;
    }
    while (decimales.size() < 2) {
        decimales += '0';
    }
    return std::stoll(digitos) * 100 + std::stoll(decimales);
}

std::string formatear(int64_t centavos) {
    if (centavos < 0) {
        return "";
    }
    std::string enteros = std::to_string(centavos / 100);
    std::string conMiles;
    for (size_t i = 0; i < enteros.size(); ++i) {
        if (i > 0 && (enteros.size() - i) % 3 == 0) {
            conMiles += '.';
        }
        conMiles += enteros[i];
    }
    char decimales[4];
    std::snprintf(decimales, sizeof(decimales), "%02d", static_cast<int>(centavos % 100));
    return "$ " + conMiles + "," + decimales;
}

std::string formatearCorto(int64_t centavos) {
    if (centavos < 0) {
        return "";
    }
    double pesos = static_cast<double>(centavos) / 100.0;
    char texto[48];
    if (pesos >= 1e6) {
        std::snprintf(texto, sizeof(texto), "$ %.2f M", pesos / 1e6);
    } else if (pesos >= 1e3) {
        std::snprintf(texto, sizeof(texto), "$ %.1f mil", pesos / 1e3);
    } else {
        std::snprintf(texto, sizeof(texto), "$ %.0f", pesos);
    }
    std::string resultado = texto;
    for (char& c: resultado) {
        if (c == '.') {
            c = ',';  // coma decimal
        }
    }
    return resultado;
}

}  // namespace importes
