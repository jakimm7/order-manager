#ifndef FACTURA_H
#define FACTURA_H

#include <cstdint>
#include <string>

// Estado del cobro. Los valores 0 y 1 son los del dato "pagada" de antes.
enum class EstadoPago : uint8_t {
    Impaga = 0,
    Pagada = 1,
    Parcial = 2,
};

// Clase de comprobante. Las notas de crédito restan.
enum class TipoComprobante : uint8_t {
    Factura = 0,
    Proforma = 1,
    NotaCredito = 2,
    NotaDebito = 3,
};

/*
 * Una factura (o proforma) que se levantó de la carpeta de facturas de la PC de facturación.
 * La guarda el servidor (facturas.db, junto a pedidos.db).
 * */
struct Factura {
    uint32_t id = 0;

    // Nombre del PDF en la carpeta de facturas. Sirve para no levantarla dos veces.
    std::string archivo;

    TipoComprobante tipo = TipoComprobante::Factura;
    std::string letra;   // "A", "B", "X"...
    std::string numero;  // "0010-00003669"
    std::string fecha;   // dd/mm/aaaa (la del comprobante)
    std::string empresa;  // quien factura: "FERRECENTRO S.R.L.", "RODINIA S.A."; vacío si no dice
    std::string razonSocial;  // el cliente
    std::string vendedor;     // iniciales
    std::string ordenCompra;  // si figura en el comprobante

    // Sólo notas de crédito: el número de la factura a la que se aplica ("0010-00002724", de
    // "APLICACION: FC 001000002724A"); vacío si no se sabe. Su monto se descuenta de esa factura.
    std::string aplicaA;

    // Neto (sin IVA), en centavos; -1 si no se sabe. Siempre positivo: si es una nota de
    // crédito, resta al sumar (ver netoConSigno).
    int64_t montoNeto = -1;

    // Total (neto + IVA), en centavos; -1 si no se sabe. En las proformas (sin IVA) es el neto.
    int64_t montoTotal = -1;

    EstadoPago pago = EstadoPago::Impaga;

    // Con pago parcial: cuánto se cobró, en centavos (-1 si no se anotó).
    int64_t montoCobrado = -1;

    // Pedido que esta factura marcó como facturado (0 si ninguno). Lo pone el servidor.
    uint32_t idPedido = 0;

    // Si el servidor tiene guardado el PDF (se puede ver desde cualquier PC). Lo pone el servidor.
    bool tienePdf = false;

    // "FC A 3669", "FP X 108", "NC A 12".
    std::string descripcion() const;

    // "FC A", "FP X"...
    std::string tipoYLetra() const;

    // Neto para sumar: negativo si es nota de crédito, 0 si no se sabe.
    int64_t netoConSigno() const;

    // Lo mismo con el total.
    int64_t totalConSigno() const;
};

// Si el neto de una factura y el de un pedido son el mismo (hasta $ 1 de diferencia, por
// redondeos). Los dos en centavos y conocidos (>= 0).
bool montosCoinciden(int64_t a, int64_t b);

namespace comprobante {

// "0010-00002724" a partir de "001000002724", "10-2724", "0010-00002724"; vacío si no es un
// número de comprobante.
std::string normalizarNumero(const std::string& numero);

// "FC", "FP", "NC", "ND".
std::string sigla(TipoComprobante tipo);

// "IMPAGA", "PAGO PARCIAL", "PAGADA".
std::string pago(EstadoPago estado);

// "Factura", "Proforma", "Nota de crédito", "Nota de débito".
std::string nombre(TipoComprobante tipo);

}  // namespace comprobante

#endif
