#include "orden_compra_pdf.h"

#include <regex>

#include "../common_src/fecha.h"
#include "../common_src/texto.h"
#include "nota_pedido.h"

namespace {

std::string nombreSolo(const std::string& ruta) {
    size_t barra = ruta.find_last_of("/\\");
    return barra == std::string::npos ? ruta : ruta.substr(barra + 1);
}

// "1/12/2026" -> "01/12/2026"; "1/12/26" -> "01/12/2026". Vacío si no es una fecha.
std::string fechaCompleta(const std::string& dia, const std::string& mes, std::string anio) {
    if (anio.size() == 2) {
        anio = "20" + anio;
    }
    std::string texto = (dia.size() == 1 ? "0" : "") + dia + "/" + (mes.size() == 1 ? "0" : "") +
                        mes + "/" + anio;
    std::optional<std::string> valida = fecha::normalizar(texto);
    return valida ? *valida : std::string();
}

}  // namespace

LecturaOrdenCompra interpretarOrdenCompra(const std::string& texto, const std::string& archivo) {
    LecturaOrdenCompra lectura;
    Compra& c = lectura.compra;
    c.archivo = nombreSolo(archivo);
    const auto icase = std::regex::icase;
    std::smatch m;

    // Número: "O. C.   2031" (o "ORDEN DE COMPRA N° 2031").
    static const std::regex oc(R"((?:\bO\s*\.\s*C\s*\.?|ORDEN\s+DE\s+COMPRA)\s*(?:N\s*[º°o.]?\s*)?:?\s*(\d{1,10})\b)",
                               icase);
    if (std::regex_search(texto, m, oc)) {
        c.numeroOC = m[1].str();
    }
    // Fecha: "FECHA   1/12/2026" (no "FECHA ESTIMADA DE ENTREGA", que va sin número al lado).
    static const std::regex conFecha(R"(\bFECHA\s*:?\s+(\d{1,2})[/.-](\d{1,2})[/.-](\d{2,4})\b)",
                                     icase);
    if (std::regex_search(texto, m, conFecha)) {
        c.fecha = fechaCompleta(m[1].str(), m[2].str(), m[3].str());
    }
    // Proveedor: lo que sigue a "PROVEEDOR" hasta dos espacios seguidos o el fin del renglón.
    static const std::regex proveedor(R"(\bPROVEEDOR\s*:?[ \t]+([^\n]*?)(?:[ \t]{2,}|[ \t]*\n|$))",
                                      icase);
    if (std::regex_search(texto, m, proveedor)) {
        c.proveedor = texto::recortar(m[1].str());
    }

    // Lo que falte, del nombre del archivo: "ORDENES DE COMPRA 4 - SEGUCENTRO 2031.pdf".
    static const std::regex delNombre(R"(-\s*(.+?)\s+(\d{1,10})\s*\.pdf$)", icase);
    if (std::regex_search(c.archivo, m, delNombre)) {
        if (c.proveedor.empty()) {
            c.proveedor = texto::recortar(m[1].str());
        }
        if (c.numeroOC.empty()) {
            c.numeroOC = m[2].str();
        }
    }

    if (c.fecha.empty()) {
        lectura.faltantes.push_back("fecha");
    }
    if (c.proveedor.empty()) {
        lectura.faltantes.push_back("proveedor");
    }
    if (c.numeroOC.empty()) {
        lectura.faltantes.push_back("número de OC");
    }
    return lectura;
}

LecturaOrdenCompra leerOrdenCompraPdf(const std::string& ruta) {
    std::string texto;
    try {
        texto = textoDePdf(ruta);
    } catch (const std::exception&) {
        // Sin texto: lo que diga el nombre del archivo.
    }
    return interpretarOrdenCompra(texto, ruta);
}
