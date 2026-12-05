#include "factura.h"

#include "pedido.h"

bool montosCoinciden(int64_t a, int64_t b) {
    constexpr int64_t TOLERANCIA_CENTAVOS = 100;
    return a >= 0 && b >= 0 && (a > b ? a - b : b - a) <= TOLERANCIA_CENTAVOS;
}

namespace comprobante {

std::string normalizarNumero(const std::string& numero) {
    std::string puntoVenta, resto;
    bool guion = false;
    for (char c: numero) {
        if (c >= '0' && c <= '9') {
            (guion ? resto : puntoVenta) += c;
        } else if (c == '-' && !guion && !puntoVenta.empty()) {
            guion = true;
        } else if (c != ' ') {
            return "";
        }
    }
    if (!guion) {
        // "001000002724": 4 del punto de venta y 8 del número.
        if (puntoVenta.size() != 12) {
            return "";
        }
        resto = puntoVenta.substr(4);
        puntoVenta = puntoVenta.substr(0, 4);
    }
    if (puntoVenta.empty() || resto.empty() || puntoVenta.size() > 4 || resto.size() > 8) {
        return "";
    }
    return std::string(4 - puntoVenta.size(), '0') + puntoVenta + "-" +
           std::string(8 - resto.size(), '0') + resto;
}

std::string sigla(TipoComprobante tipo) {
    switch (tipo) {
        case TipoComprobante::Proforma:
            return "FP";
        case TipoComprobante::NotaCredito:
            return "NC";
        case TipoComprobante::NotaDebito:
            return "ND";
        case TipoComprobante::Factura:
            break;
    }
    return "FC";
}

std::string pago(EstadoPago estado) {
    switch (estado) {
        case EstadoPago::Pagada:
            return "PAGADA";
        case EstadoPago::Parcial:
            return "PAGO PARCIAL";
        case EstadoPago::Impaga:
            break;
    }
    return "IMPAGA";
}

std::string nombre(TipoComprobante tipo) {
    switch (tipo) {
        case TipoComprobante::Proforma:
            return "Proforma";
        case TipoComprobante::NotaCredito:
            return "Nota de crédito";
        case TipoComprobante::NotaDebito:
            return "Nota de débito";
        case TipoComprobante::Factura:
            break;
    }
    return "Factura";
}

}  // namespace comprobante

std::string Factura::tipoYLetra() const {
    std::string resultado = comprobante::sigla(tipo);
    if (!letra.empty()) {
        resultado += " " + letra;
    }
    return resultado;
}

std::string Factura::descripcion() const {
    return tipoYLetra() + (numero.empty() ? "" : " " + numeroCorto(numero));
}

int64_t Factura::totalConSigno() const {
    if (montoTotal < 0) {
        return 0;
    }
    return tipo == TipoComprobante::NotaCredito ? -montoTotal : montoTotal;
}

int64_t Factura::netoConSigno() const {
    if (montoNeto < 0) {
        return 0;
    }
    return tipo == TipoComprobante::NotaCredito ? -montoNeto : montoNeto;
}
