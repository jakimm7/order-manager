#include "fecha.h"

#include <cstdio>
#include <ctime>
#include <regex>

#include "texto.h"

namespace {

bool esBisiesto(int anio) { return (anio % 4 == 0 && anio % 100 != 0) || anio % 400 == 0; }

int diasDelMes(int mes, int anio) {
    static const int DIAS[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return mes == 2 && esBisiesto(anio) ? 29 : DIAS[mes - 1];
}

}  // namespace

namespace fecha {

std::string hoy() {
    std::time_t ahora = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &ahora);
#else
    localtime_r(&ahora, &local);
#endif
    char buffer[11];
    std::strftime(buffer, sizeof(buffer), "%d/%m/%Y", &local);
    return buffer;
}

std::optional<std::string> normalizar(const std::string& texto) {
    static const std::regex FORMATO(R"((\d{1,2})/(\d{1,2})/(\d{4}))");
    std::smatch m;
    std::string limpio = texto::recortar(texto);
    if (!std::regex_match(limpio, m, FORMATO)) {
        return std::nullopt;
    }

    int dia = std::stoi(m[1]);
    int mes = std::stoi(m[2]);
    int anio = std::stoi(m[3]);
    if (anio < 2000 || anio > 2100 || mes < 1 || mes > 12 || dia < 1 ||
        dia > diasDelMes(mes, anio)) {
        return std::nullopt;
    }

    // Más grande que "dd/mm/aaaa" para que el compilador no avise de un posible recorte
    // (los valores ya están validados).
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%02d/%02d/%04d", dia, mes, anio);
    return std::string(buffer);
}

std::string clave(const std::string& ddmmaaaa) {
    if (ddmmaaaa.size() != 10) {
        return ddmmaaaa;
    }
    return ddmmaaaa.substr(6, 4) + ddmmaaaa.substr(3, 2) + ddmmaaaa.substr(0, 2);
}

}  // namespace fecha
