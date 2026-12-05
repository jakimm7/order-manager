#include "texto.h"

#include <cctype>

#define BLANCOS " \t\r\n"

namespace texto {

std::string recortar(const std::string& s) {
    size_t inicio = s.find_first_not_of(BLANCOS);
    if (inicio == std::string::npos) {
        return "";
    }
    size_t fin = s.find_last_not_of(BLANCOS);
    return s.substr(inicio, fin - inicio + 1);
}

std::string mayusculas(std::string s) {
    for (char& c: s) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return s;
}

std::string normalizar(const std::string& s) {
    std::string recortado = recortar(s);
    std::string resultado;
    resultado.reserve(recortado.size());
    bool anteriorEspacio = false;
    for (char c: recortado) {
        bool esEspacio = std::isspace(static_cast<unsigned char>(c));
        if (esEspacio && anteriorEspacio) {
            continue;
        }
        resultado += esEspacio ? ' ' : c;
        anteriorEspacio = esEspacio;
    }
    return mayusculas(resultado);
}

std::string sinSeparadores(std::string s) {
    for (char& c: s) {
        if (c == '\t' || c == '\n' || c == '\r') {
            c = ' ';
        }
    }
    return s;
}

bool contieneInicioDePalabra(const std::string& s, const std::string& prefijo) {
    size_t pos = s.find(prefijo);
    while (pos != std::string::npos) {
        if (pos == 0 || !std::isalpha(static_cast<unsigned char>(s[pos - 1]))) {
            return true;
        }
        pos = s.find(prefijo, pos + 1);
    }
    return false;
}

bool esNumero(const std::string& s) {
    if (s.empty()) {
        return false;
    }
    for (char c: s) {
        if (!std::isdigit(static_cast<unsigned char>(c))) {
            return false;
        }
    }
    return true;
}

std::string columna(const std::string& s, size_t ancho) {
    size_t visibles = 0;
    for (unsigned char c: s) {
        // Los bytes de continuación UTF-8 son 10xxxxxx.
        if ((c & 0xC0) != 0x80) {
            ++visibles;
        }
    }
    return visibles >= ancho ? s : s + std::string(ancho - visibles, ' ');
}

std::string plural(size_t cantidad, const std::string& singular, const std::string& plural) {
    return std::to_string(cantidad) + " " + (cantidad == 1 ? singular : plural);
}

std::string claveRazonSocial(const std::string& s) {
    // Letras con tilde en UTF-8 (2 bytes, empiezan con 0xC3) -> su letra sin tilde.
    static const std::string conTilde = "ÁÉÍÓÚÜÑáéíóúüñ";
    static const std::string sinTilde = "AEIOUUNAEIOUUN";
    std::string clave;
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == 0xC3 && i + 1 < s.size()) {
            for (size_t j = 0; j + 1 < conTilde.size(); j += 2) {
                if (conTilde[j + 1] == s[i + 1]) {
                    clave += sinTilde[j / 2];
                    break;
                }
            }
            ++i;
            continue;
        }
        if (std::isalnum(c)) {
            clave += static_cast<char>(std::toupper(c));
        }
    }
    return clave;
}

}  // namespace texto
