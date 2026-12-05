#ifndef PEDIDO_H
#define PEDIDO_H

#include <cstdint>
#include <string>
#include <vector>

enum class EstadoEntrega : uint8_t {
    NoEntregado = 0,
    Parcial = 1,
    Entregado = 2,
};

// Bordado / estampado del pedido (lo hace un taller aparte).
enum class EstadoBordado : uint8_t {
    NoEntregado = 0,  // todavía no se mandó al taller
    EnProceso = 1,
    Terminado = 2,
    NoLleva = 3,  // el pedido no lleva bordado ni estampado
};

// Una entrega (parcial o total) y quién la llevó. La fecha la pone el servidor.
struct Reparto {
    std::string fecha;       // dd/mm/aaaa
    std::string repartidor;  // como lo escribieron
    bool total = false;      // ENTREGADO (true) o ENTREGADO PARCIAL (false)
};

// Cómo sale el pedido. Se ve en el depósito (EXP / RET / ENT), no en la pantalla grande.
enum class TipoEnvio : uint8_t {
    SinDefinir = 0,  // pedidos cargados antes de que existiera el dato
    Expreso = 1,
    Retiro = 2,
    Entrega = 3,
};

struct Pedido {
    // Identificador interno. Lo asigna el servidor al crear el pedido (0 = todavía no creado).
    uint32_t id = 0;

    // Fecha de carga (dd/mm/aaaa). Por defecto, la fecha de la nota de pedido.
    std::string fechaCarga;

    // Razón social del cliente.
    std::string razonSocial;

    // Vendedor que figura en la nota de pedido (ej. "26"). Puede estar vacío.
    std::string vendedor;

    // Número de la nota de pedido (ej. "0010-00003268"). Vacío si sólo hay orden de compra.
    std::string numeroNP;

    // Número de orden de compra del cliente. Vacío si no tiene.
    std::string ordenCompra;

    bool facturado = false;
    bool completo = false;

    // Mercadería: true = en stock, false = falta.
    bool enStock = true;
    EstadoEntrega entrega = EstadoEntrega::NoEntregado;
    EstadoBordado bordado = EstadoBordado::NoEntregado;

    // Quién armó el pedido (texto libre). Sólo tiene sentido si está completo; no se muestra
    // en la pantalla grande.
    std::string armadoPor;

    // Día en que se marcó completo (dd/mm/aaaa), para el ranking de armadores. Lo pone el
    // servidor; vacío si está incompleto o se completó antes de que se guardara el dato.
    std::string fechaArmado;

    // Entregas registradas desde que existe el ranking de repartidores (los pedidos anteriores
    // no tienen). El servidor la mantiene: los clientes no la modifican.
    std::vector<Reparto> repartos;

    // Sólo de ida (cliente -> servidor): si viene con un nombre y el pedido queda entregado
    // (parcial o total), el servidor agrega un Reparto con la fecha de hoy.
    std::string repartidorNuevo;

    // Con el pedido completo: en cuántos bultos quedó armado (se pide al marcarlo completo).
    // 0: no se cargó (pedidos completados antes de que existiera el dato). Se ve en el
    // programa, no en la pantalla grande.
    uint16_t bultos = 0;

    // La mercadería no puede salir hasta que el cliente pague. Se elige (obligatorio) al cargar
    // el pedido, y no depende de que esté completo. No es una columna: la fila se ve en rojo
    // hasta que se entregue todo.
    bool esperaPago = false;

    TipoEnvio envio = TipoEnvio::SinDefinir;

    // Monto neto (SUBTOTAL de la nota, sin IVA) en centavos; -1 si no se conoce. Para las
    // estadísticas de la carga: no se muestra en la pantalla grande.
    int64_t montoNeto = -1;

    // El servidor tiene guardado el PDF de la nota de pedido. Lo informa el servidor; no se
    // guarda en el archivo de pedidos (sale de la carpeta de notas).
    bool tieneNota = false;

    // Entregado y facturado: sale de la pantalla y queda en el historial.
    bool cerrado() const;

    // Completo pero sin entregar todo: la mercadería está lista y espera en el depósito.
    // Se resalta en turquesa.
    bool retenido() const;

    // Retenido y esperando el pago: se resalta en rojo en lugar de turquesa.
    bool esperandoPago() const;

    // Columna "Orden / NP": la orden de compra si tiene ("OC 51522"); si no, la nota de pedido
    // sin el punto de venta ni los ceros ("NP 3268" para "0010-00003268").
    std::string referencia() const;
};

// "0010-00005246" -> "5246". Lo que no tiene esa forma ("OC-2025-1188", "PO 4500129") queda igual.
std::string numeroCorto(const std::string& numero);

// Textos de cada estado, tal como se muestran.
namespace estado {

std::string facturado(bool facturado);
std::string completo(bool completo);
std::string mercaderia(bool enStock);
std::string entrega(EstadoEntrega entrega);
std::string bordado(EstadoBordado bordado);
// "EXP", "RET", "ENT"; vacío si no está definido.
std::string envio(TipoEnvio envio);
// "Expreso", "Retiro", "Entrega"; vacío si no está definido.
std::string envioCompleto(TipoEnvio envio);

}  // namespace estado

#endif
