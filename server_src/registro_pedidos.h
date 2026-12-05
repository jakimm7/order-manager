#ifndef REGISTRO_PEDIDOS_H
#define REGISTRO_PEDIDOS_H

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "../common_src/mensajes.h"
#include "../common_src/pedido.h"
#include "../common_src/reporte.h"

#include "archivo_notas.h"
#include "archivo_pedidos.h"

/*
 * Todos los pedidos, compartidos por los hilos de los clientes (monitor: cada método toma
 * el mutex). Cada cambio se guarda en disco al momento y aumenta la versión.
 * */
class RegistroPedidos {
private:
    mutable std::mutex mutex;
    mutable std::condition_variable huboCambios;
    ArchivoPedidos archivo;
    std::vector<Pedido> pedidos;
    ArchivoNotas notas;

    // Ids de los pedidos con el PDF de la nota guardado.
    std::set<uint32_t> conNota;
    uint32_t proximoId = 1;
    uint32_t version = 1;

    // Ruta de la copia del archivo anterior si hubo que convertirlo, si no vacío.
    std::string copiaFormatoAnterior;

    // Valida y limpia los datos de un pedido recibido. Lanza std::invalid_argument.
    Pedido normalizar(const Pedido& recibido) const;

    // Lanza std::invalid_argument si otro pedido ya tiene el mismo número de NP.
    void verificarNPUnico(const Pedido& pedido) const;

    // Posición del pedido con ese id. Lanza std::invalid_argument si no existe.
    size_t buscar(uint32_t id) const;

    // Guarda los pedidos que cambiaron o se eliminaron. Si falla, vuelve a `anteriores` y
    // relanza.
    void guardarORevertir(std::vector<Pedido> anteriores, const std::vector<uint32_t>& cambiados,
                          const std::vector<uint32_t>& eliminados = {});

    // Qué pedidos cambiaron en cada versión (las últimas), para mandar sólo eso.
    static constexpr size_t MAXIMO_CAMBIOS_RECORDADOS = 5000;
    std::map<uint32_t, std::vector<uint32_t>> cambios;
    // Aumenta la versión y anota qué pedidos cambiaron.
    void registrarCambio(const std::vector<uint32_t>& ids);

    // Archiva (una vez por día) los pedidos cerrados de antes de la fecha de corte.
    std::string ultimoArchivado;
    void archivarViejos();
    // Si el pedido está archivado, lo vuelve a la memoria (para editarlo). false si no existe.
    bool traerDelArchivo(uint32_t id);

public:
    // Carga los pedidos guardados en `rutaArchivo`. Si el archivo es de la versión anterior
    // del programa, lo convierte (dejando una copia del original).
    explicit RegistroPedidos(const std::string& rutaArchivo);

    // Todos los pedidos (no archivados), salvo que la versión sea `versionConocida`.
    Listado listar(uint32_t versionConocida) const;

    // Lo que cambió desde `versionConocida` (o todo, si no se sabe).
    CambiosPedidos listarCambios(uint32_t versionConocida) const;

    // Los pedidos archivados: cerrados (entregados y facturados) con fecha de carga anterior a
    // `fechaDeCorte()`. No se mandan con los demás; se piden aparte.
    Archivados listarArchivados() const;
    static std::string fechaDeCorte();

    // Espera hasta `maximo` a que la versión deje de ser `versionConocida` y devuelve la
    // versión actual (la misma si no cambió nada).
    uint32_t esperarCambios(uint32_t versionConocida, std::chrono::milliseconds maximo) const;

    // Crea un pedido y devuelve cómo quedó guardado (con su id).
    Pedido crear(const Pedido& pedido);

    // Reemplaza los datos del pedido `pedido.id` y devuelve cómo quedó guardado.
    Pedido actualizar(const Pedido& pedido);

    // Elimina el pedido (y su nota) y devuelve sus datos.
    Pedido eliminar(uint32_t id);

    // Guarda el PDF de la nota de pedido del pedido `id` y devuelve el pedido. Lanza
    // std::invalid_argument si el pedido no existe o el archivo no es un PDF.
    Pedido guardarNota(uint32_t id, const std::vector<uint8_t>& datos);

    // PDF de la nota del pedido `id` (y el pedido, para el mensaje). Lanza
    // std::invalid_argument si no tiene.
    std::vector<uint8_t> leerNota(uint32_t id, Pedido& pedido) const;

    size_t cantidad() const;

    // Para una factura que llega: marca facturado el pedido más viejo sin facturar de ese
    // cliente (clave de texto::claveRazonSocial) y ese monto neto. Devuelve el pedido marcado.
    std::optional<Pedido> facturarSiCoincide(const std::string& claveRazon, int64_t montoNeto);

    // Marca facturado el pedido `id` si no lo está. Devuelve el pedido si lo marcó.
    std::optional<Pedido> facturar(uint32_t id);

    // Pedidos que se muestran en la pantalla (los que no están entregados y facturados).
    size_t cantidadEnPantalla() const;

    const std::string& copiaDelFormatoAnterior() const;

    // Reporte de pedidos: lo último que se escribió de esos pedidos (formato de reporte.h; los
    // que no tienen nada no van).
    std::string datosReporte(const std::vector<uint32_t>& ids) const;
    // Guarda los datos de esos pedidos y devuelve cuántos cambiaron. Lanza
    // std::invalid_argument si algún pedido no existe.
    size_t guardarDatosReporte(const std::map<uint32_t, DatoReporte>& datos);
};

#endif
