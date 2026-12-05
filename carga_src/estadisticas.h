#ifndef ESTADISTICAS_H
#define ESTADISTICAS_H

#include <QWidget>
#include <map>
#include <vector>

#include "../common_src/pedido.h"

class QComboBox;
class QLabel;
class QPushButton;
class QTableWidget;

/*
 * Pestañas de estadísticas del programa de carga. Se calculan con todos los pedidos (los que
 * están en pantalla y los del historial), agrupados por el mes de la fecha de la nota de
 * pedido. El monto es el neto (SUBTOTAL de la nota, sin IVA); los pedidos sin monto cuentan
 * como pedidos, pero no suman al monto.
 * */

// Mes como número ordenable: año * 100 + mes (202611 = noviembre de 2026). 0 si la fecha no
// es válida.
int mesDe(const Pedido& pedido);

// Ranking de vendedores de un mes: monto neto, cantidad de pedidos, % del mes y promedio.
class PestaniaRanking: public QWidget {
    Q_OBJECT

private:
    QComboBox* selectorMes;
    QTableWidget* tabla;
    QLabel* resumen;
    std::vector<Pedido> pedidos;

    void llenar();

public:
    explicit PestaniaRanking(QWidget* parent = nullptr);

    void actualizar(const std::vector<Pedido>& todos);
};

enum class TipoRanking { Armadores, Repartidores };

// Ranking de personas por mes, juntando los nombres sin distinguir mayúsculas, acentos ni
// espacios ("marta", "MARTA" y " Martá " son la misma), más los apodos conocidos.
//  - Armadores: quién armó los pedidos (marcados completos), por mes de armado.
//  - Repartidores: quién repartió cada entrega (parcial o total), por mes de la entrega.
class PestaniaPersonas: public QWidget {
    Q_OBJECT

private:
    const TipoRanking tipo;
    QComboBox* selectorMes;
    QTableWidget* tabla;
    QLabel* resumen;
    std::vector<Pedido> pedidos;

    void llenar();

public:
    PestaniaPersonas(TipoRanking tipo, QWidget* parent = nullptr);

    void actualizar(const std::vector<Pedido>& todos);
};

// Nombre para mostrar: si está todo en minúsculas o mayúsculas, capitalizado ("marta gomez"
// -> "Marta Gomez"); si no, como está.
QString nombreProlijo(const QString& nombre);

// Nombre para agrupar: minúsculas, sin acentos y con los espacios normalizados.
QString claveDeNombre(const QString& nombre);

// Mes en que se armó el pedido (año * 100 + mes): el de la fecha de armado, o el de la nota si
// se completó antes de que se guardara esa fecha. 0 si no está armado.
int mesDeArmado(const Pedido& pedido);

// Barras de los 12 meses de un año.
class GraficoMeses: public QWidget {
    Q_OBJECT

private:
    std::vector<int64_t> montos;  // 12 valores, en centavos
    int mesDestacado = -1;        // 0..11, el mes actual si es el año en curso

protected:
    void paintEvent(QPaintEvent* evento) override;

public:
    explicit GraficoMeses(QWidget* parent = nullptr);

    void mostrar(const std::vector<int64_t>& montosPorMes, int destacado);
    QSize sizeHint() const override;
};

// Ventas por mes (de un año) y por año.
class PestaniaVentas: public QWidget {
    Q_OBJECT

private:
    QComboBox* selectorAnio;
    QLabel* resumen;
    GraficoMeses* grafico;
    QTableWidget* tablaMeses;
    QTableWidget* tablaAnios;
    QPushButton* botonCompletar;
    QLabel* avisoMontos;
    std::vector<Pedido> pedidos;

    void llenar();

public:
    explicit PestaniaVentas(QWidget* parent = nullptr);

    void actualizar(const std::vector<Pedido>& todos);

signals:
    // Pide leer el monto de los PDF guardados de los pedidos que no lo tienen.
    void completarMontos();
};

// Tiempo de entrega: días desde que se carga el pedido (su fecha) hasta que sale entregado
// (la entrega total que anotó el repartidor), promediado por mes de la entrega. También
// cuánto de eso fue hasta que se armó y cuánto desde el armado hasta la entrega.
class PestaniaTiempos: public QWidget {
    Q_OBJECT

private:
    QComboBox* selectorAnio;
    QLabel* resumen;
    QTableWidget* tablaMeses;
    QTableWidget* tablaEnvios;
    QLabel* aviso;
    std::vector<Pedido> pedidos;

    void llenar();

public:
    explicit PestaniaTiempos(QWidget* parent = nullptr);

    void actualizar(const std::vector<Pedido>& todos);
};

#endif
