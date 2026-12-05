#ifndef DIALOGO_PEDIDO_H
#define DIALOGO_PEDIDO_H

#include <vector>

#include <QDialog>

#include "../common_src/pedido.h"

class QAbstractButton;
class QButtonGroup;
class QDateEdit;
class QLabel;
class QComboBox;
class QLineEdit;
class QSpinBox;
class QRadioButton;

/*
 * Formulario de un pedido (nuevo o existente): fecha de carga, razón social, NP, orden de
 * compra y los tres estados.
 * */
class DialogoPedido: public QDialog {
    Q_OBJECT

public:
    // `completoDefinido`: si es false (pedido nuevo), "Completo / Incompleto" arranca sin
    // elegir y hay que marcarlo. `existentes` se usa para avisar de una NP repetida.
    DialogoPedido(const Pedido& inicial, bool completoDefinido,
                  const std::vector<Pedido>& existentes, const QString& titulo,
                  QWidget* parent = nullptr);

    // Pedido con lo que quedó en el formulario. Válido después de que se acepta.
    Pedido pedido() const;

public slots:
    void accept() override;

private:
    Pedido base;
    const std::vector<Pedido>& existentes;

    QDateEdit* campoFecha;
    QLineEdit* campoRazonSocial;
    QComboBox* campoVendedor;
    QLineEdit* campoNP;
    QLineEdit* campoOrdenCompra;
    QLineEdit* campoMonto;  // monto neto (SUBTOTAL de la nota)
    QLineEdit* campoArmadoPor;  // sólo habilitado si el pedido está completo
    QSpinBox* campoBultos;      // ídem: en cuántos bultos quedó armado
    QButtonGroup* grupoPago;    // ídem: 0 puede salir sin pago, 1 esperar el pago
    QButtonGroup* grupoEnvio;  // Expreso / Retiro / Entrega: obligatorio al cargar uno nuevo
    QButtonGroup* grupoFacturado;
    QButtonGroup* grupoCompleto;
    QButtonGroup* grupoMercaderia;
    QButtonGroup* grupoBordado;
    QButtonGroup* grupoEntrega;
    QRadioButton* opcionIncompleto;
    QRadioButton* opcionFalta;
    QLabel* vistaPrevia;

    // Fila de opciones excluyentes. Devuelve el grupo (ids = valores).
    QButtonGroup* agregarOpciones(QWidget* contenedor, const QStringList& textos,
                                  const std::vector<int>& ids);

    // Entregado implica completo y en stock.
    void ajustarCompleto();

    void actualizarVistaPrevia();
};

#endif
