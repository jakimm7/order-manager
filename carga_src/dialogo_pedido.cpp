#include "dialogo_pedido.h"

#include <QAbstractButton>
#include <QButtonGroup>
#include <QComboBox>
#include <QDate>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include "../app_src/visual.h"
#include "../common_src/importes.h"
#include "../common_src/texto.h"
#include "../common_src/vendedores.h"

#define FORMATO_FECHA "dd/MM/yyyy"
#define SIN_ELEGIR -1

using visual::qs;

DialogoPedido::DialogoPedido(const Pedido& inicial, bool completoDefinido,
                             const std::vector<Pedido>& existentes, const QString& titulo,
                             QWidget* parent):
        QDialog(parent), base(inicial), existentes(existentes) {
    setWindowTitle(titulo);
    setMinimumWidth(620);

    auto* layout = new QVBoxLayout(this);
    auto* formulario = new QFormLayout();
    formulario->setRowWrapPolicy(QFormLayout::DontWrapRows);
    formulario->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);

    QDate fecha = QDate::fromString(qs(inicial.fechaCarga), FORMATO_FECHA);
    campoFecha = new QDateEdit(fecha.isValid() ? fecha : QDate::currentDate());
    campoFecha->setDisplayFormat(FORMATO_FECHA);
    campoFecha->setCalendarPopup(true);
    campoFecha->setMinimumDate(QDate(2000, 1, 1));
    campoFecha->setMaximumDate(QDate(2100, 12, 31));
    auto* filaFecha = new QHBoxLayout();
    filaFecha->addWidget(campoFecha);
    filaFecha->addStretch();
    formulario->addRow("Fecha de carga", filaFecha);

    campoRazonSocial = new QLineEdit(qs(inicial.razonSocial));
    formulario->addRow("Razón social", campoRazonSocial);

    campoVendedor = new QComboBox();
    for (const Vendedor& vendedor: vendedores::todos()) {
        campoVendedor->addItem(qs(vendedor.iniciales + " — " + vendedor.nombre),
                               qs(vendedor.iniciales));
    }
    campoVendedor->setPlaceholderText("Elegí el vendedor…");
    campoVendedor->setMaxVisibleItems(static_cast<int>(vendedores::todos().size()));
    std::string codigo = vendedores::normalizar(inicial.vendedor);
    campoVendedor->setCurrentIndex(campoVendedor->findData(qs(codigo)));
    formulario->addRow("Vendedor", campoVendedor);

    // La nota (o el pedido guardado) trae un vendedor que no está en la lista.
    if (!codigo.empty() && campoVendedor->currentIndex() < 0) {
        auto* aviso = new QLabel(QString("La nota indica el vendedor «%1», que no está en la "
                                         "lista. Elegí el que corresponde.")
                                         .arg(qs(codigo)));
        aviso->setWordWrap(true);
        aviso->setStyleSheet("color: #c77700;");
        formulario->addRow("", aviso);
    }

    campoNP = new QLineEdit(qs(inicial.numeroNP));
    campoNP->setPlaceholderText("ej. 0010-00003268");
    formulario->addRow("Número de NP", campoNP);

    campoOrdenCompra = new QLineEdit(qs(inicial.ordenCompra));
    campoOrdenCompra->setPlaceholderText("Vacío si no tiene");
    formulario->addRow("Orden de compra", campoOrdenCompra);

    campoMonto = new QLineEdit(qs(importes::formatear(inicial.montoNeto)));
    campoMonto->setPlaceholderText("Subtotal neto de la nota, sin IVA (ej. 53.616,00)");
    campoMonto->setToolTip("Se toma del SUBTOTAL de la nota. Es para las estadísticas de la "
                           "carga; no se ve en la pantalla grande.");
    formulario->addRow("Monto neto", campoMonto);

    auto* filaEnvio = new QWidget();
    grupoEnvio = agregarOpciones(filaEnvio, {"Expreso (EXP)", "Retiro (RET)", "Entrega (ENT)"},
                                 {static_cast<int>(TipoEnvio::Expreso),
                                  static_cast<int>(TipoEnvio::Retiro),
                                  static_cast<int>(TipoEnvio::Entrega)});
    if (inicial.envio != TipoEnvio::SinDefinir) {
        grupoEnvio->button(static_cast<int>(inicial.envio))->setChecked(true);
    }
    formulario->addRow("Envío", filaEnvio);

    // Si la mercadería puede salir sin que el cliente pague. No depende de que el pedido esté
    // completo: es obligatorio al cargar uno nuevo (como el envío); en uno ya cargado viene
    // con lo que tenía.
    auto* filaPago = new QWidget();
    grupoPago = agregarOpciones(filaPago, {"Puede salir sin pago", "Esperar a que abonen (rojo)"},
                                {0, 1});
    if (inicial.id != 0) {
        grupoPago->button(inicial.esperaPago ? 1 : 0)->setChecked(true);
    }
    formulario->addRow("Pago", filaPago);

    auto* filaFacturado = new QWidget();
    grupoFacturado = agregarOpciones(filaFacturado, {"No facturado", "Facturado"}, {0, 1});
    grupoFacturado->button(inicial.facturado ? 1 : 0)->setChecked(true);
    formulario->addRow("Facturación", filaFacturado);

    auto* filaCompleto = new QWidget();
    grupoCompleto = agregarOpciones(filaCompleto, {"Incompleto", "Completo"}, {0, 1});
    opcionIncompleto = static_cast<QRadioButton*>(grupoCompleto->button(0));
    if (completoDefinido) {
        grupoCompleto->button(inicial.completo ? 1 : 0)->setChecked(true);
    }
    formulario->addRow("Pedido", filaCompleto);

    campoArmadoPor = new QLineEdit(qs(inicial.armadoPor));
    campoArmadoPor->setPlaceholderText("Quién armó el pedido (al marcarlo completo)");
    campoArmadoPor->setMaxLength(60);
    formulario->addRow("Armado por", campoArmadoPor);

    campoBultos = new QSpinBox();
    campoBultos->setRange(0, 999);
    campoBultos->setSpecialValueText("—");  // 0: sin dato
    campoBultos->setValue(inicial.bultos);
    campoBultos->setToolTip("En cuántos bultos quedó armado (al marcarlo completo)");
    campoBultos->setMaximumWidth(90);
    formulario->addRow("Bultos", campoBultos);

    auto* filaMercaderia = new QWidget();
    grupoMercaderia = agregarOpciones(filaMercaderia, {"Falta", "En stock"}, {0, 1});
    opcionFalta = static_cast<QRadioButton*>(grupoMercaderia->button(0));
    if (completoDefinido) {
        grupoMercaderia->button(inicial.enStock ? 1 : 0)->setChecked(true);
    }
    formulario->addRow("Mercadería", filaMercaderia);

    auto* filaBordado = new QWidget();
    grupoBordado = agregarOpciones(filaBordado,
                                   {"No entregado", "En proceso", "Terminado", "No lleva"},
                                   {static_cast<int>(EstadoBordado::NoEntregado),
                                    static_cast<int>(EstadoBordado::EnProceso),
                                    static_cast<int>(EstadoBordado::Terminado),
                                    static_cast<int>(EstadoBordado::NoLleva)});
    grupoBordado->button(static_cast<int>(inicial.bordado))->setChecked(true);
    formulario->addRow("Bordado / estampado", filaBordado);

    auto* filaEntrega = new QWidget();
    grupoEntrega = agregarOpciones(filaEntrega, {"No entregado", "Entregado parcial", "Entregado"},
                                   {static_cast<int>(EstadoEntrega::NoEntregado),
                                    static_cast<int>(EstadoEntrega::Parcial),
                                    static_cast<int>(EstadoEntrega::Entregado)});
    grupoEntrega->button(static_cast<int>(inicial.entrega))->setChecked(true);
    formulario->addRow("Entrega", filaEntrega);

    layout->addLayout(formulario);

    vistaPrevia = new QLabel();
    vistaPrevia->setWordWrap(true);
    vistaPrevia->setTextFormat(Qt::RichText);
    vistaPrevia->setContentsMargins(0, 8, 0, 8);
    layout->addWidget(vistaPrevia);

    auto* botones = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    botones->button(QDialogButtonBox::Save)->setText("Guardar");
    botones->button(QDialogButtonBox::Cancel)->setText("Cancelar");
    connect(botones, &QDialogButtonBox::accepted, this, &DialogoPedido::accept);
    connect(botones, &QDialogButtonBox::rejected, this, &DialogoPedido::reject);
    layout->addWidget(botones);

    for (QButtonGroup* grupo:
         {grupoEnvio, grupoFacturado, grupoCompleto, grupoMercaderia, grupoBordado, grupoEntrega,
          grupoPago}) {
        connect(grupo, &QButtonGroup::idClicked, this, [this] {
            ajustarCompleto();
            actualizarVistaPrevia();
        });
    }
    for (QLineEdit* campo: {campoRazonSocial, campoNP, campoOrdenCompra, campoMonto}) {
        connect(campo, &QLineEdit::textChanged, this, &DialogoPedido::actualizarVistaPrevia);
    }
    ajustarCompleto();
    actualizarVistaPrevia();

    if (inicial.razonSocial.empty()) {
        campoRazonSocial->setFocus();
    }
}

QButtonGroup* DialogoPedido::agregarOpciones(QWidget* contenedor, const QStringList& textos,
                                             const std::vector<int>& ids) {
    auto* fila = new QHBoxLayout(contenedor);
    fila->setContentsMargins(0, 0, 0, 0);
    auto* grupo = new QButtonGroup(this);
    grupo->setExclusive(true);
    for (int i = 0; i < textos.size(); ++i) {
        auto* opcion = new QRadioButton(textos[i]);
        grupo->addButton(opcion, ids[static_cast<size_t>(i)]);
        fila->addWidget(opcion);
    }
    fila->addStretch();
    return grupo;
}

void DialogoPedido::ajustarCompleto() {
    bool entregado = grupoEntrega->checkedId() == static_cast<int>(EstadoEntrega::Entregado);
    if (entregado) {
        grupoCompleto->button(1)->setChecked(true);
    }
    opcionIncompleto->setEnabled(!entregado);
    opcionIncompleto->setToolTip(entregado ? "Si se entregó todo, el pedido está completo." : "");

    // Completo: la mercadería está en stock y se puede anotar quién lo armó.
    bool completo = grupoCompleto->checkedId() == 1;
    if (completo) {
        grupoMercaderia->button(1)->setChecked(true);
    }
    opcionFalta->setEnabled(!completo);
    opcionFalta->setToolTip(completo ? "El pedido está completo: la mercadería está en stock."
                                     : "");
    bool estabaHabilitado = campoArmadoPor->isEnabled();
    campoArmadoPor->setEnabled(completo);
    campoBultos->setEnabled(completo);
    if (completo && !estabaHabilitado && campoArmadoPor->text().isEmpty() && isVisible()) {
        campoArmadoPor->setFocus();
    }
}

void DialogoPedido::actualizarVistaPrevia() {
    Pedido actual = pedido();
    QString referencia = actual.numeroNP.empty() && actual.ordenCompra.empty()
                                 ? QString("—")
                                 : qs(actual.referencia());
    QString destino;
    if (base.id == 0 && grupoEnvio->checkedId() == SIN_ELEGIR) {
        destino = "Falta indicar el <b>envío</b>: Expreso, Retiro o Entrega.";
    } else if (grupoPago->checkedId() == SIN_ELEGIR) {
        destino = "Falta indicar si la mercadería <b>puede salir sin pago</b> o hay que "
                  "<b>esperar a que abonen</b>.";
    } else if (grupoCompleto->checkedId() == SIN_ELEGIR) {
        destino = "Falta indicar si el pedido está <b>completo</b> o <b>incompleto</b>.";
    } else if (grupoMercaderia->checkedId() == SIN_ELEGIR) {
        destino = "Falta indicar si la mercadería está <b>en stock</b> o <b>falta</b>.";
    } else if (actual.cerrado()) {
        destino = "Entregado y facturado: <b>no se proyecta</b>, queda en el historial.";
    } else if (actual.esperandoPago()) {
        destino = "Se muestra en la pantalla <b>en rojo</b>: no puede salir hasta que abonen.";
    } else if (actual.retenido()) {
        destino = "Se muestra en la pantalla en turquesa: listo para salir.";
    } else {
        destino = "Se muestra en la pantalla.";
    }
    vistaPrevia->setText(QString("En la columna Orden / NP se verá: <b>%1</b><br>%2")
                                 .arg(referencia.toHtmlEscaped(), destino));
}

Pedido DialogoPedido::pedido() const {
    Pedido pedido;
    pedido.id = base.id;
    pedido.fechaCarga = campoFecha->date().toString(FORMATO_FECHA).toStdString();
    pedido.razonSocial = texto::normalizar(campoRazonSocial->text().toStdString());
    pedido.vendedor = campoVendedor->currentData().toString().toStdString();
    pedido.envio = grupoEnvio->checkedId() == SIN_ELEGIR
                           ? base.envio
                           : static_cast<TipoEnvio>(grupoEnvio->checkedId());
    pedido.numeroNP = texto::recortar(campoNP->text().toStdString());
    pedido.ordenCompra = texto::recortar(campoOrdenCompra->text().toStdString());
    pedido.montoNeto = importes::parsear(campoMonto->text().toStdString()).value_or(-1);
    pedido.facturado = grupoFacturado->checkedId() == 1;
    pedido.completo = grupoCompleto->checkedId() == 1;
    pedido.enStock = grupoMercaderia->checkedId() != 0;
    pedido.entrega = static_cast<EstadoEntrega>(grupoEntrega->checkedId());
    pedido.bordado = static_cast<EstadoBordado>(grupoBordado->checkedId());
    pedido.esperaPago = grupoPago->checkedId() == SIN_ELEGIR ? base.esperaPago
                                                             : grupoPago->checkedId() == 1;
    if (pedido.completo) {
        pedido.armadoPor = campoArmadoPor->text().simplified().toStdString();
        pedido.bultos = static_cast<uint16_t>(campoBultos->value());
    } else {
        pedido.bultos = 0;
    }
    return pedido;
}

void DialogoPedido::accept() {
    Pedido actual = pedido();
    QString problema;
    QWidget* campoConProblema = nullptr;

    if (actual.razonSocial.empty()) {
        problema = "Falta la razón social.";
        campoConProblema = campoRazonSocial;
    } else if (!campoMonto->text().trimmed().isEmpty() &&
               !importes::parsear(campoMonto->text().toStdString())) {
        problema = "El monto neto no es un importe válido (ej. 53.616,00).";
        campoConProblema = campoMonto;
    } else if (actual.numeroNP.empty() && actual.ordenCompra.empty()) {
        problema = "Falta el número de NP o de orden de compra (al menos uno de los dos).";
        campoConProblema = campoNP;
    } else if (campoVendedor->currentIndex() < 0) {
        problema = "Elegí el vendedor.";
        campoConProblema = campoVendedor;
    } else if (base.id == 0 && grupoEnvio->checkedId() == SIN_ELEGIR) {
        problema = "Indicá el envío: Expreso, Retiro o Entrega.";
    } else if (grupoPago->checkedId() == SIN_ELEGIR) {
        problema = "Indicá el pago: si la mercadería puede salir sin pago o si hay que esperar "
                   "a que abonen.";
    } else if (grupoCompleto->checkedId() == SIN_ELEGIR) {
        problema = "Indicá si el pedido está completo o incompleto.";
    } else if (actual.completo && !base.completo && actual.bultos == 0) {
        // Al marcarlo completo hay que decir en cuántos bultos quedó (los que ya estaban
        // completos de antes pueden quedar sin el dato).
        problema = "Indicá la cantidad de bultos.";
        campoConProblema = campoBultos;
    } else if (grupoMercaderia->checkedId() == SIN_ELEGIR) {
        problema = "Indicá si la mercadería está en stock o falta.";
    } else if (!actual.numeroNP.empty()) {
        for (const Pedido& otro: existentes) {
            if (otro.id != actual.id && otro.numeroNP == actual.numeroNP) {
                problema = QString("La NP %1 ya está cargada (%2%3).")
                                   .arg(qs(actual.numeroNP), qs(otro.razonSocial),
                                        otro.cerrado() ? ", en el historial" : "");
                campoConProblema = campoNP;
                break;
            }
        }
    }

    if (!problema.isEmpty()) {
        QMessageBox::warning(this, windowTitle(), problema);
        if (campoConProblema != nullptr) {
            campoConProblema->setFocus();
        }
        return;
    }
    QDialog::accept();
}
