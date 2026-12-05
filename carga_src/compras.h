#ifndef COMPRAS_H
#define COMPRAS_H

#include <map>
#include <vector>

#include <QDialog>
#include <QString>
#include <QStringList>
#include <QWidget>

#include "../app_src/orden_compra_pdf.h"
#include "../common_src/compra.h"

class ClienteServidor;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

// Formulario de una orden de compra: al adjuntarla (con lo leído del PDF, para corregir) o
// para editar una ya cargada.
class DialogoCompra: public QDialog {
    Q_OBJECT

public:
    enum class Decision { Cargar, Saltear, Cancelar };

    // Nueva: lo leído del PDF `rutaPdf`; `posicion` / `total` para "1 de 3".
    DialogoCompra(const LecturaOrdenCompra& lectura, const QString& rutaPdf, int posicion,
                  int total, const QStringList& proveedores, QWidget* parent = nullptr);
    // Edición de una ya cargada.
    DialogoCompra(const Compra& compra, const QStringList& proveedores, QWidget* parent = nullptr);

    Compra resultado() const;
    Decision decision() const { return eleccion; }

private:
    Compra original;
    Decision eleccion = Decision::Cancelar;
    QLineEdit* fecha;
    QLineEdit* proveedor;
    QLineEdit* numeroOC;
    QLabel* error;
    QPushButton* botonAceptar = nullptr;

    void construir(const QString& titulo, const QString& explicacion,
                   const QStringList& proveedores);
    void validar();
};

/*
 * Pestaña "Compras": las órdenes de compra que emitimos, con su PDF guardado en la PC
 * principal. Se adjuntan los PDF (botón o arrastrándolos a la pestaña); se leen la fecha, el
 * proveedor y el número de OC, se confirman y se suben. La ven todos menos facturación.
 * */
class PestaniaCompras: public QWidget {
    Q_OBJECT

public:
    explicit PestaniaCompras(ClienteServidor& cliente, QWidget* parent = nullptr);

    // La búsqueda de arriba de la ventana.
    void filtrar(const QString& texto);

    // Para pegar desde fuera (por ejemplo, arrastrar a la ventana).
    void adjuntar(const QStringList& rutas);

signals:
    void cantidadCambiada(int cantidad);

protected:
    void dragEnterEvent(QDragEnterEvent* evento) override;
    void dropEvent(QDropEvent* evento) override;

private:
    ClienteServidor& cliente;
    std::vector<Compra> compras;
    QString filtro;
    std::map<quint64, QString> solicitudes;  // id -> qué era (para el mensaje)
    std::map<quint64, quint32> pdfsPedidos;  // solicitud de PDF -> compra

    QComboBox* selectorMes;
    QTableWidget* tabla;
    QLabel* resumen;

    void construir();
    void elegirArchivos();
    void llenarMeses();
    void llenarTabla();
    bool coincide(const Compra& compra) const;
    QStringList proveedores() const;
    const Compra* seleccionada() const;
    void menuContextual(const QPoint& posicion);
    void editar(const Compra& compra);
    void eliminar(const Compra& compra);
    void verPdf(quint32 id);
    void alRecibirCompras(const std::vector<Compra>& recibidas);
    void alRecibirRespuesta(quint64 idSolicitud, bool exito, const QString& mensaje);
    void alRecibirPdf(quint64 idSolicitud, bool exito, const QString& mensaje,
                      const QByteArray& datos);
};

#endif
