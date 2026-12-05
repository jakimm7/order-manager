#include "reporte.h"

#include <sstream>

#include "texto.h"

namespace reporte {

std::string escapar(const std::string& texto) {
    std::string resultado;
    resultado.reserve(texto.size());
    for (char c: texto) {
        switch (c) {
            case '\\':
                resultado += "\\\\";
                break;
            case '\n':
                resultado += "\\n";
                break;
            case '\t':
                resultado += "\\t";
                break;
            case '\r':
                break;
            default:
                resultado += c;
        }
    }
    return resultado;
}

std::string desescapar(const std::string& texto) {
    std::string resultado;
    resultado.reserve(texto.size());
    for (size_t i = 0; i < texto.size(); ++i) {
        if (texto[i] == '\\' && i + 1 < texto.size()) {
            char siguiente = texto[++i];
            resultado += siguiente == 'n' ? '\n' : siguiente == 't' ? '\t' : siguiente;
        } else {
            resultado += texto[i];
        }
    }
    return resultado;
}

std::string serializar(const std::map<uint32_t, DatoReporte>& datos) {
    std::string resultado;
    for (const auto& [id, dato]: datos) {
        resultado += std::to_string(id) + '\t' + escapar(dato.pendientes) + '\t' +
                     escapar(dato.fechaEstimada) + '\n';
    }
    return resultado;
}

std::map<uint32_t, DatoReporte> parsear(const std::string& texto) {
    std::map<uint32_t, DatoReporte> datos;
    std::istringstream entrada(texto);
    std::string linea;
    while (std::getline(entrada, linea)) {
        size_t primera = linea.find('\t');
        if (primera == std::string::npos) {
            continue;
        }
        size_t segunda = linea.find('\t', primera + 1);
        std::string id = linea.substr(0, primera);
        if (!texto::esNumero(id) || id.size() > 9) {
            continue;
        }
        DatoReporte dato;
        if (segunda == std::string::npos) {
            dato.pendientes = desescapar(linea.substr(primera + 1));
        } else {
            dato.pendientes = desescapar(linea.substr(primera + 1, segunda - primera - 1));
            dato.fechaEstimada = desescapar(linea.substr(segunda + 1));
        }
        datos[static_cast<uint32_t>(std::stoul(id))] = dato;
    }
    return datos;
}

std::string listaIds(const std::vector<uint32_t>& ids) {
    std::string resultado;
    for (uint32_t id: ids) {
        if (!resultado.empty()) {
            resultado += ',';
        }
        resultado += std::to_string(id);
    }
    return resultado;
}

std::vector<uint32_t> idsDe(const std::string& texto) {
    std::vector<uint32_t> ids;
    std::istringstream entrada(texto);
    std::string parte;
    while (std::getline(entrada, parte, ',')) {
        parte = texto::recortar(parte);
        if (texto::esNumero(parte) && parte.size() <= 9) {
            ids.push_back(static_cast<uint32_t>(std::stoul(parte)));
        }
    }
    return ids;
}

namespace {

std::string recortarUtf8(std::string texto, size_t maximo) {
    if (texto.size() <= maximo) {
        return texto;
    }
    size_t corte = maximo;
    // No dejar un carácter de varios bytes por la mitad.
    while (corte > 0 && (static_cast<unsigned char>(texto[corte]) & 0xC0) == 0x80) {
        --corte;
    }
    return texto.substr(0, corte);
}

}  // namespace

DatoReporte limpiar(const DatoReporte& dato) {
    DatoReporte limpio;
    std::string pendientes;
    for (char c: dato.pendientes) {
        if (c != '\r') {
            pendientes += c == '\t' ? ' ' : c;
        }
    }
    limpio.pendientes = recortarUtf8(texto::recortar(pendientes), LARGO_MAXIMO_PENDIENTES);
    std::string fecha;
    for (char c: dato.fechaEstimada) {
        fecha += (c == '\n' || c == '\r' || c == '\t') ? ' ' : c;
    }
    limpio.fechaEstimada = recortarUtf8(texto::recortar(fecha), LARGO_MAXIMO_FECHA);
    return limpio;
}

}  // namespace reporte
