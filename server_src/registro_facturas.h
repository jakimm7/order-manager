#ifndef REGISTRO_FACTURAS_H
#define REGISTRO_FACTURAS_H

#include <cstdint>
#include <filesystem>
#include <istream>
#include <memory>
#include <mutex>
#include <map>
#include <set>
#include <optional>
#include <string>
#include <vector>

#include "../common_src/factura.h"
#include "../common_src/mensajes.h"

#include "archivo_notas.h"
#include "registro_observador.h"

class BaseDatos;
class RespaldoDiario;

/*
 * Facturas que carga la PC de facturación. Se guardan en "facturas.db" (base SQLite, una
 * factura por fila; ver base_datos.h), en la carpeta de pedidos.db, con un respaldo diario en
 * "respaldos" (igual que los pedidos). Si es todavía el archivo de texto de antes, se convierte
 * al abrir y el original queda como "facturas.db.texto".
 *
 * Formato de cada fila (texto, UTF-8, campos separados por tabulaciones; el mismo del archivo
 * de texto de antes):
 *     # gestor-facturas v2
 *     id archivo tipo letra número fecha empresa razón vendedor oc montoNeto pagada idPedido
 * (v1 no tiene idPedido: se lee igual.) Después siguen montoCobrado, montoTotal y aplicaA
 * (sólo notas de crédito: el número de la factura a la que se aplican, "0010-00002724").
 * tipo: 0 factura, 1 proforma, 2 nota de crédito, 3 nota de débito. montoNeto en centavos
 * (vacío si no se sabe). pagada: 0 / 1.
 * */
class RegistroFacturas {
private:
    mutable std::mutex mutex;
    std::string ruta;
    std::vector<Factura> facturas;
    uint32_t proximoId = 1;
    uint32_t version = 1;
    ArchivoNotas pdfs;           // "pdf_facturas/<id>.pdf", junto a facturas.db
    std::set<uint32_t> conPdf;

    std::unique_ptr<BaseDatos> base;
    std::unique_ptr<RespaldoDiario> respaldo;  // la copia diaria, en otro hilo

    std::vector<Factura> cargarTexto(const std::filesystem::path& rutaTexto) const;
    std::vector<Factura> leerLineas(std::istream& entrada, size_t campos, int numeroLinea) const;
    static std::string lineaDe(const Factura& factura);
    void respaldoDiario() const;
    void leerAplicacionesDeNotasDeCredito();
    // Guarda las que cambiaron; si falla, vuelve a las facturas anteriores y relanza.
    void guardarORevertir(std::vector<Factura> anteriores, const std::vector<uint32_t>& cambiadas,
                          const std::vector<uint32_t>& eliminadas = {});

    RegistroObservador observadorFacturas;  // observador.db, junto a facturas.db

    // `pendiente`: llegó del observador y espera que le asignen el vendedor (puede faltarle
    // la fecha o la razón social, si no se pudieron leer).
    Factura normalizar(const Factura& recibida, bool pendiente = false) const;
    void verificarUnica(const Factura& factura) const;
    size_t buscar(uint32_t id) const;

public:
    // `carpeta`: la de pedidos.db.
    explicit RegistroFacturas(const std::string& carpeta);
    ~RegistroFacturas();

    ListadoFacturas listar(uint32_t versionConocida) const;

    // Valida (fecha, razón social, vendedor) y la agrega. Lanza std::invalid_argument si
    // falta algo o ya está cargada (mismo archivo, o mismo comprobante de la misma empresa).
    Factura crear(const Factura& factura);

    // Reemplaza los datos de la factura `factura.id`.
    Factura actualizar(const Factura& factura);

    Factura eliminar(uint32_t id);

    // Factura que mandó el observador, con su PDF. Si `factura.vendedor` está vacío queda
    // pendiente: no suma en ningún lado hasta que en la PC de facturación le asignen el
    // vendedor. Lanza std::invalid_argument si ya está cargada.
    Factura crearObservada(const Factura& factura, const std::vector<uint8_t>& pdf);

    // La factura de ese archivo (sin distinguir mayúsculas) o ese comprobante, de esa empresa.
    std::optional<Factura> porArchivo(const std::string& empresa, const std::string& archivo) const;
    std::optional<Factura> porComprobante(const Factura& factura) const;

    // Los archivos de las facturas de esa empresa (clave de archivo -> si tiene PDF guardado).
    std::map<std::string, bool> archivosDe(const std::string& empresa) const;

    // Las facturas con vendedor y las de los pedidos sirven para saber de qué vendedor es un
    // cliente; ésta devuelve los vendedores de las facturas de ese cliente.
    std::set<std::string> vendedoresDelCliente(const std::string& claveRazon) const;

    RegistroObservador& observador() { return observadorFacturas; }

    // PDF de la factura (lo sube la PC de facturación que lo tiene en su carpeta, para poder
    // verlo desde cualquier PC). Lanzan std::invalid_argument si no existe o no es un PDF.
    Factura guardarPdf(uint32_t id, const std::vector<uint8_t>& datos);
    std::vector<uint8_t> leerPdf(uint32_t id, Factura& factura) const;

    size_t cantidad() const;

    // --- Vínculo con los pedidos (factura que llega -> pedido facturado). ---

    // Si la factura todavía puede marcar un pedido: es factura (no proforma ni nota), no
    // marcó ninguno y tiene monto.
    static bool cuentaParaVincular(const Factura& factura);

    // Anota que la factura marcó ese pedido como facturado (así no marca otro).
    void vincular(uint32_t idFactura, uint32_t idPedido);

    // La factura más vieja sin vincular de ese cliente y ese monto (para un pedido que se carga
    // después de su factura).
    std::optional<Factura> buscarParaPedido(const std::string& claveRazon, int64_t montoNeto) const;

    // Si alguna factura ya está vinculada a ese pedido.
    bool vinculadaA(uint32_t idPedido) const;

    // La factura con ese id, como está guardada.
    std::optional<Factura> porId(uint32_t id) const;
};

#endif
