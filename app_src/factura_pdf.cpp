#include "factura_pdf.h"

#include <cstdlib>
#include <filesystem>
#include <optional>
#include <regex>
#include <sstream>

#include "../common_src/archivos.h"
#include "../common_src/fecha.h"
#include "../common_src/importes.h"
#include "../common_src/texto.h"

#include "nota_pedido.h"

namespace {

// "0010-00003669"
const std::regex REGEX_NUMERO(R"((\d{4}-\d{8}))");
// "A          Nº 0010-00003669": la letra suelta antes del número.
const std::regex REGEX_LETRA_NUMERO(R"((?:^|\s)([A-EMX])\s+N\S{0,3}\s*\d{4}-\d{8})");
// "FP   001000000108X"
const std::regex REGEX_NUMERO_PROFORMA(R"(\b(FP|FC|NC|ND)\s+(\d{4})(\d{8})([A-Z])\b)");
// "APLICACION:      FC      001000002724A" (notas de crédito): la factura a la que se aplica.
const std::regex REGEX_APLICACION(
        R"(APLICACI(?:O|Ó|ó)N\s*:?\s*(?:(?:FC|ND|FP)\s*)?([A-Z]\s+)?(\d{4}-?\d{8}))");
// "X        PROFORMA"
const std::regex REGEX_LETRA_PROFORMA(R"((?:^|\s)([A-EMX])\s{2,}PROFORMA)");
// "Fecha 06/10/2026", "FECHA          10/29/2026" (no "FECHA VTO PAGO:")
const std::regex REGEX_FECHA(R"(FECHA\s+(\d{1,2})/(\d{1,2})/(\d{4}))");
// "ORDEN DE COMPRA Nº 000100105908"
const std::regex REGEX_ORDEN_COMPRA(R"(ORDEN DE COMPRA\D*(\d[\d\-/]*))");
// Importe con dos decimales: "554,400.00", "87.303,00", "5,082.00".
const std::regex REGEX_IMPORTE(R"((\d{1,3}(?:[.,]\d{3})+[.,]\d{2}|\d+[.,]\d{2})(?![\d]))");
// "$ 169,100.00"
const std::regex REGEX_IMPORTE_CON_PESOS(R"(\$\s*(\d[\d.,]*\d))");
// "TOTAL        $ 670,824.00" (no "SUBTOTAL").
const std::regex REGEX_TOTAL(
        R"(\bTOTAL\b[^\d]*?(\d{1,3}(?:[.,]\d{3})+[.,]\d{2}|\d+[.,]\d{2})(?!\d))");
// Separa columnas de pdftotext -layout.
const std::regex REGEX_SEPARADOR_COLUMNAS(R"(\s{3,})");

// Después de "SUBTOTAL", en cuántas líneas con texto se busca el importe.
constexpr int LINEAS_BUSCANDO_SUBTOTAL = 3;
// Cuánto se puede correr el importe de la columna del rótulo (caracteres).
constexpr long DISTANCIA_MAXIMA_COLUMNA = 25;

std::string primeraColumna(const std::string& linea) {
    std::string recortada = texto::recortar(linea);
    std::smatch separador;
    if (std::regex_search(recortada, separador, REGEX_SEPARADOR_COLUMNAS)) {
        return recortada.substr(0, separador.position(0));
    }
    return recortada;
}

std::vector<std::string> lineasDe(const std::string& contenido) {
    std::vector<std::string> lineas;
    std::istringstream entrada(contenido);
    std::string linea;
    while (std::getline(entrada, linea)) {
        if (!linea.empty() && linea.back() == '\r') {
            linea.pop_back();
        }
        // Salto de página de pdftotext.
        if (!linea.empty() && linea[0] == '\f') {
            linea.erase(0, 1);
        }
        lineas.push_back(linea);
    }
    return lineas;
}

// Días desde una fecha fija (para comparar fechas).
long diasDesdeCivil(int anio, int mes, int dia) {
    anio -= mes <= 2;
    const long era = (anio >= 0 ? anio : anio - 399) / 400;
    const long yoe = anio - era * 400;
    const long doy = (153 * (mes + (mes > 2 ? -3 : 9)) + 2) / 5 + dia - 1;
    const long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

std::string formatear(int dia, int mes, int anio) {
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%02d/%02d/%04d", dia, mes, anio);
    return buffer;
}

bool fechaValida(int dia, int mes, int anio) {
    return fecha::normalizar(formatear(dia, mes, anio)).has_value();
}

// Elige entre dd/mm y mm/dd. `mesPrimero`: lo que se usa si las dos son posibles y no hay
// referencia.
std::string resolverFecha(int a, int b, int anio, bool mesPrimero,
                          const std::string& fechaReferencia) {
    bool ddmm = fechaValida(a, b, anio);
    bool mmdd = fechaValida(b, a, anio);
    if (ddmm && !mmdd) {
        return formatear(a, b, anio);
    }
    if (mmdd && !ddmm) {
        return formatear(b, a, anio);
    }
    if (!ddmm) {
        return "";
    }
    if (a == b) {
        return formatear(a, b, anio);
    }
    if (std::optional<std::string> ref = fecha::normalizar(fechaReferencia)) {
        int rd = std::atoi(ref->substr(0, 2).c_str());
        int rm = std::atoi(ref->substr(3, 2).c_str());
        int ra = std::atoi(ref->substr(6, 4).c_str());
        long referencia = diasDesdeCivil(ra, rm, rd);
        long distanciaDdmm = std::labs(diasDesdeCivil(anio, b, a) - referencia);
        long distanciaMmdd = std::labs(diasDesdeCivil(anio, a, b) - referencia);
        if (distanciaDdmm != distanciaMmdd) {
            return distanciaDdmm < distanciaMmdd ? formatear(a, b, anio) : formatear(b, a, anio);
        }
    }
    return mesPrimero ? formatear(b, a, anio) : formatear(a, b, anio);
}

// El importe de la línea que está más cerca (en columna) de `columna`.
std::optional<int64_t> importeEnColumna(const std::string& linea, long columna) {
    std::optional<int64_t> mejor;
    long mejorDistancia = DISTANCIA_MAXIMA_COLUMNA + 1;
    for (auto it = std::sregex_iterator(linea.begin(), linea.end(), REGEX_IMPORTE);
         it != std::sregex_iterator(); ++it) {
        long inicio = static_cast<long>(it->position(1));
        long fin = inicio + static_cast<long>(it->length(1));
        long distancia = (columna >= inicio && columna <= fin)
                                 ? 0
                                 : std::min(std::labs(columna - inicio), std::labs(columna - fin));
        if (distancia < mejorDistancia) {
            if (auto monto = importes::parsear((*it)[1].str())) {
                mejor = monto;
                mejorDistancia = distancia;
            }
        }
    }
    return mejor;
}

// Datos que da el nombre del archivo, por si el texto no los tiene.
struct DatosDelNombre {
    std::optional<TipoComprobante> tipo;
    std::string letra;
    std::string numero;
    std::string razonSocial;
};

DatosDelNombre leerNombre(const std::string& nombreArchivo) {
    DatosDelNombre datos;
    std::string nombre = std::filesystem::u8path(nombreArchivo).stem().u8string();
    std::string mayus = texto::mayusculas(nombre);
    // Sin el "_-_CARGADO" (o "CARGADO") del final.
    std::smatch m;
    static const std::regex finCargado(R"([_\-\s]*CARGADO\s*$)");
    mayus = std::regex_replace(mayus, finCargado, "");
    static const std::regex conNumero(R"(^(FC|FP|NC|ND)[-_ ]*(\d{4})(\d{8})([A-Z])?[_\- ]+(.*)$)");
    static const std::regex conLetra(R"(^(FC|FP|NC|ND)[-_ ]+([A-Z])[_\- ]+(\d+)[_\- ]+(.*)$)");
    std::string resto;
    if (std::regex_match(mayus, m, conNumero)) {
        datos.numero = m[2].str() + "-" + m[3].str();
        datos.letra = m[4];
        resto = m[5];
    } else if (std::regex_match(mayus, m, conLetra)) {
        datos.letra = m[2];
        std::string n = m[3];
        if (n.size() < 8) {
            n = std::string(8 - n.size(), '0') + n;
        }
        datos.numero = n;  // sin punto de venta: sólo el número
        resto = m[4];
    } else {
        return datos;
    }
    std::string sigla = m[1];
    datos.tipo = sigla == "FP"   ? TipoComprobante::Proforma
                 : sigla == "NC" ? TipoComprobante::NotaCredito
                 : sigla == "ND" ? TipoComprobante::NotaDebito
                                 : TipoComprobante::Factura;
    for (char& c: resto) {
        if (c == '_') {
            c = ' ';
        }
    }
    datos.razonSocial = texto::normalizar(texto::recortar(resto));
    return datos;
}

}  // namespace

LecturaFactura interpretarFactura(const std::string& contenido, const std::string& nombreArchivo,
                                  const std::string& fechaReferencia) {
    LecturaFactura lectura;
    Factura& f = lectura.factura;
    f.archivo = std::filesystem::u8path(nombreArchivo).filename().u8string();
    std::vector<std::string> lineas = lineasDe(contenido);
    std::string todo = texto::mayusculas(contenido);

    // Tipo.
    if (todo.find("PROFORMA") != std::string::npos) {
        f.tipo = TipoComprobante::Proforma;
    } else if (todo.find("NOTA DE CREDITO") != std::string::npos ||
               todo.find("NOTA DE CRÉDITO") != std::string::npos) {
        f.tipo = TipoComprobante::NotaCredito;
    } else if (todo.find("NOTA DE DEBITO") != std::string::npos ||
               todo.find("NOTA DE DÉBITO") != std::string::npos) {
        f.tipo = TipoComprobante::NotaDebito;
    } else {
        f.tipo = TipoComprobante::Factura;
    }
    lectura.reconocido = todo.find("PROFORMA") != std::string::npos ||
                         todo.find("FACTURA") != std::string::npos ||
                         todo.find("NOTA DE CREDITO") != std::string::npos ||
                         todo.find("NOTA DE CRÉDITO") != std::string::npos ||
                         todo.find("NOTA DE DEBITO") != std::string::npos ||
                         todo.find("NOTA DE DÉBITO") != std::string::npos;
    const bool proforma = f.tipo == TipoComprobante::Proforma;

    int buscandoSubtotal = 0;
    long columnaSubtotal = 0;
    bool razonEnLasProximas = false;
    std::optional<int64_t> ultimoConPesos;

    for (const std::string& linea: lineas) {
        std::string mayus = texto::mayusculas(linea);
        std::smatch m;

        // Neto: el importe debajo del rótulo SUBTOTAL (vale el último, si hay varias hojas).
        size_t rotulo = mayus.find("SUBTOTAL");
        if (rotulo != std::string::npos) {
            buscandoSubtotal = LINEAS_BUSCANDO_SUBTOTAL;
            columnaSubtotal = static_cast<long>(rotulo);
            std::string resto = linea.substr(rotulo + 8);
            if (std::regex_search(resto, m, REGEX_IMPORTE)) {
                if (auto monto = importes::parsear(m[1].str())) {
                    f.montoNeto = *monto;
                    buscandoSubtotal = 0;
                }
            }
            continue;
        }
        if (buscandoSubtotal > 0 && !texto::recortar(linea).empty()) {
            --buscandoSubtotal;
            if (auto monto = importeEnColumna(linea, columnaSubtotal + 4)) {
                f.montoNeto = *monto;
                buscandoSubtotal = 0;
            }
        }
        if (std::regex_search(mayus, m, REGEX_TOTAL)) {
            if (auto monto = importes::parsear(m[1].str())) {
                f.montoTotal = *monto;  // vale el último (por si hay varias hojas)
            }
        }
        if (std::regex_search(linea, m, REGEX_IMPORTE_CON_PESOS)) {
            if (auto monto = importes::parsear(m[1].str())) {
                ultimoConPesos = monto;
            }
        }

        // Nota de crédito: la factura a la que se aplica. Esa línea tiene otro número de
        // comprobante: no es el de la nota.
        if (std::regex_search(mayus, m, REGEX_APLICACION)) {
            if (f.aplicaA.empty()) {
                f.aplicaA = comprobante::normalizarNumero(m[2].str());
            }
            continue;
        }

        // Número, letra y empresa (la empresa es la primera columna de la línea del número).
        if (f.numero.empty() && std::regex_search(mayus, m, REGEX_NUMERO_PROFORMA)) {
            f.numero = m[2].str() + "-" + m[3].str();
            if (f.letra.empty()) {
                f.letra = m[4];
            }
        }
        if (f.numero.empty() && std::regex_search(linea, m, REGEX_NUMERO)) {
            f.numero = m[1];
            std::smatch l;
            if (std::regex_search(linea, l, REGEX_LETRA_NUMERO)) {
                f.letra = l[1];
            }
            std::string empresa = primeraColumna(linea);
            if (empresa.size() > 1 && !std::regex_search(empresa, REGEX_NUMERO) &&
                texto::mayusculas(empresa).find("FACTURA") == std::string::npos) {
                f.empresa = texto::normalizar(empresa);
            }
        }
        if (f.letra.empty() && std::regex_search(mayus, m, REGEX_LETRA_PROFORMA)) {
            f.letra = m[1];
        }

        if (f.fecha.empty() && std::regex_search(mayus, m, REGEX_FECHA)) {
            f.fecha = resolverFecha(std::atoi(m[1].str().c_str()), std::atoi(m[2].str().c_str()),
                                    std::atoi(m[3].str().c_str()), proforma, fechaReferencia);
        }

        // Razón social.
        //  - Proforma: "CLIENTE        PEREZ, JUAN CARLOS        LOCALIDAD ..."
        //  - Factura: la primera línea del cliente, después de los datos de la empresa
        //    (que terminan con "Inicio de Actividades", el mail y "IVA: ...").
        std::string recortada = texto::recortar(linea);
        if (f.razonSocial.empty() && texto::mayusculas(recortada).rfind("CLIENTE", 0) == 0) {
            std::string resto = texto::recortar(recortada.substr(7));
            if (!resto.empty() && resto[0] == ':') {
                resto = texto::recortar(resto.substr(1));
            }
            f.razonSocial = texto::normalizar(primeraColumna(resto));
            continue;
        }
        if (mayus.find("INICIO DE ACTIVIDADES") != std::string::npos) {
            razonEnLasProximas = true;
            continue;
        }
        if (razonEnLasProximas && f.razonSocial.empty() && !recortada.empty()) {
            std::string columna = primeraColumna(linea);
            std::string columnaMayus = texto::mayusculas(columna);
            if (columna.find('@') == std::string::npos && columnaMayus.rfind("IVA", 0) != 0 &&
                columnaMayus.rfind("TEL", 0) != 0 && columnaMayus.rfind("WWW", 0) != 0) {
                f.razonSocial = texto::normalizar(columna);
                razonEnLasProximas = false;
            }
        }

        if (f.ordenCompra.empty() && std::regex_search(mayus, m, REGEX_ORDEN_COMPRA)) {
            f.ordenCompra = m[1];
        }
    }

    // La proforma no tiene IVA: el neto es el total.
    if (f.montoNeto < 0 && ultimoConPesos) {
        if (proforma) {
            f.montoNeto = *ultimoConPesos;
        }
    }
    if (proforma && f.montoTotal < 0) {
        f.montoTotal = f.montoNeto;
    }

    // Lo que falte, del nombre del archivo.
    DatosDelNombre delNombre = leerNombre(nombreArchivo);
    if (delNombre.tipo && todo.find("PROFORMA") == std::string::npos &&
        todo.find("FACTURA") == std::string::npos && todo.find("NOTA DE") == std::string::npos) {
        f.tipo = *delNombre.tipo;
    }
    if (f.numero.empty()) {
        f.numero = delNombre.numero;
    }
    if (f.letra.empty()) {
        f.letra = delNombre.letra;
    }
    if (f.razonSocial.empty()) {
        f.razonSocial = delNombre.razonSocial;
    }

    if (f.tipo != TipoComprobante::NotaCredito) {
        f.aplicaA.clear();
    }

    if (f.fecha.empty()) {
        lectura.faltantes.push_back("fecha");
    }
    if (f.razonSocial.empty()) {
        lectura.faltantes.push_back("razón social");
    }
    if (f.montoNeto < 0) {
        lectura.faltantes.push_back("monto neto");
    }
    if (f.numero.empty()) {
        lectura.faltantes.push_back("número");
    }
    return lectura;
}

LecturaFactura leerFacturaPdf(const std::string& ruta, const std::string& fechaReferencia) {
    return interpretarFactura(textoDePdf(ruta), ruta, fechaReferencia);
}
