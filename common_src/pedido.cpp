#include "pedido.h"

#include <cctype>

bool Pedido::cerrado() const { return entrega == EstadoEntrega::Entregado && facturado; }

bool Pedido::retenido() const { return completo && entrega != EstadoEntrega::Entregado; }

bool Pedido::esperandoPago() const { return esperaPago && entrega != EstadoEntrega::Entregado; }

std::string numeroCorto(const std::string& numero) {
    // Forma "<punto de venta>-<número>", sólo dígitos: se queda el número sin ceros adelante.
    size_t guion = numero.find('-');
    if (guion == std::string::npos || guion == 0 || guion + 1 >= numero.size() ||
        numero.find('-', guion + 1) != std::string::npos) {
        return numero;
    }
    for (size_t i = 0; i < numero.size(); ++i) {
        if (i != guion && !std::isdigit(static_cast<unsigned char>(numero[i]))) {
            return numero;
        }
    }
    size_t inicio = numero.find_first_not_of('0', guion + 1);
    return inicio == std::string::npos ? "0" : numero.substr(inicio);
}

std::string Pedido::referencia() const {
    if (!ordenCompra.empty()) {
        // Si ya viene como "OC-2025-1188" no se repite el prefijo.
        bool yaDiceOC = ordenCompra.size() >= 2 &&
                        std::toupper(static_cast<unsigned char>(ordenCompra[0])) == 'O' &&
                        std::toupper(static_cast<unsigned char>(ordenCompra[1])) == 'C';
        return yaDiceOC ? ordenCompra : "OC " + numeroCorto(ordenCompra);
    }
    return "NP " + numeroCorto(numeroNP);
}

namespace estado {

std::string facturado(bool facturado) { return facturado ? "FACTURADO" : "NO FACTURADO"; }

std::string completo(bool completo) { return completo ? "COMPLETO" : "INCOMPLETO"; }

std::string mercaderia(bool enStock) { return enStock ? "EN STOCK" : "FALTA"; }

std::string entrega(EstadoEntrega entrega) {
    switch (entrega) {
        case EstadoEntrega::Entregado:
            return "ENTREGADO";
        case EstadoEntrega::Parcial:
            return "ENTREGADO PARCIAL";
        case EstadoEntrega::NoEntregado:
            break;
    }
    return "NO ENTREGADO";
}

std::string bordado(EstadoBordado bordado) {
    switch (bordado) {
        case EstadoBordado::Terminado:
            return "TERMINADO";
        case EstadoBordado::EnProceso:
            return "EN PROCESO";
        case EstadoBordado::NoLleva:
            return "NO LLEVA";
        case EstadoBordado::NoEntregado:
            break;
    }
    return "NO ENTREGADO";
}

std::string envio(TipoEnvio envio) {
    switch (envio) {
        case TipoEnvio::Expreso:
            return "EXP";
        case TipoEnvio::Retiro:
            return "RET";
        case TipoEnvio::Entrega:
            return "ENT";
        case TipoEnvio::SinDefinir:
            break;
    }
    return "";
}

std::string envioCompleto(TipoEnvio envio) {
    switch (envio) {
        case TipoEnvio::Expreso:
            return "Expreso";
        case TipoEnvio::Retiro:
            return "Retiro";
        case TipoEnvio::Entrega:
            return "Entrega";
        case TipoEnvio::SinDefinir:
            break;
    }
    return "";
}

}  // namespace estado
