#include "estadisticas.h"

#include <QComboBox>
#include <QDate>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QSplitter>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <string>

#include "../common_src/importes.h"
#include "../common_src/texto.h"
#include "../common_src/vendedores.h"

namespace {

const char* const MESES[] = {"Enero",      "Febrero", "Marzo",     "Abril",
                             "Mayo",       "Junio",   "Julio",     "Agosto",
                             "Septiembre", "Octubre", "Noviembre", "Diciembre"};
const char* const MESES_CORTOS[] = {"Ene", "Feb", "Mar", "Abr", "May", "Jun",
                                    "Jul", "Ago", "Sep", "Oct", "Nov", "Dic"};

// Rol con la fracción (0..1) que dibuja la barra del ranking.
const int ROL_BARRA = Qt::UserRole + 10;

QString qs(const std::string& texto) { return QString::fromStdString(texto); }

QString nombreMes(int mes) {
    return QString("%1 %2").arg(MESES[mes % 100 - 1]).arg(mes / 100);
}

int mesActual() {
    QDate hoy = QDate::currentDate();
    return hoy.year() * 100 + hoy.month();
}

QString porcentaje(double valor) {
    return QLocale(QLocale::Spanish, QLocale::Argentina).toString(valor, 'f', 1) + " %";
}

// Variación entre dos montos: "+12,3 %", "−4,0 %"; vacío si no hay con qué comparar.
QString variacion(int64_t actual, int64_t anterior) {
    if (anterior <= 0) {
        return "";
    }
    double cambio = 100.0 * (static_cast<double>(actual) - static_cast<double>(anterior)) /
                    static_cast<double>(anterior);
    return (cambio >= 0 ? "+" : "−") + porcentaje(std::fabs(cambio));
}

QTableWidgetItem* celda(const QString& texto, Qt::Alignment alineacion = Qt::AlignLeft) {
    auto* item = new QTableWidgetItem(texto);
    item->setTextAlignment(alineacion | Qt::AlignVCenter);
    item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    return item;
}

QTableWidget* tablaNueva(const QStringList& titulos) {
    auto* tabla = new QTableWidget(0, static_cast<int>(titulos.size()));
    tabla->setHorizontalHeaderLabels(titulos);
    tabla->verticalHeader()->setVisible(false);
    tabla->verticalHeader()->setDefaultSectionSize(30);
    tabla->setSelectionBehavior(QAbstractItemView::SelectRows);
    tabla->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tabla->setAlternatingRowColors(true);
    tabla->horizontalHeader()->setStretchLastSection(true);
    return tabla;
}

// Barra horizontal proporcional al monto del vendedor.
class DelegadoBarra: public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter* p, const QStyleOptionViewItem& opcion,
               const QModelIndex& indice) const override {
        QStyledItemDelegate::paint(p, opcion, indice);
        double fraccion = indice.data(ROL_BARRA).toDouble();
        if (fraccion <= 0) {
            return;
        }
        QRectF zona = QRectF(opcion.rect).adjusted(6, 8, -6, -8);
        zona.setWidth(std::max(2.0, zona.width() * fraccion));
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(Qt::NoPen);
        p->setBrush(QColor("#2f6fd0"));
        p->drawRoundedRect(zona, 4, 4);
        p->restore();
    }
};

struct Acumulado {
    int pedidos = 0;
    int sinMonto = 0;
    int64_t monto = 0;  // centavos

    void sumar(const Pedido& pedido) {
        ++pedidos;
        if (pedido.montoNeto >= 0) {
            monto += pedido.montoNeto;
        } else {
            ++sinMonto;
        }
    }
    int conMonto() const { return pedidos - sinMonto; }
    int64_t promedio() const { return conMonto() > 0 ? monto / conMonto() : -1; }
};

}  // namespace

int mesDe(const Pedido& pedido) {
    QDate fecha = QDate::fromString(qs(pedido.fechaCarga), "dd/MM/yyyy");
    return fecha.isValid() ? fecha.year() * 100 + fecha.month() : 0;
}

// ---------------------------------------------------------------- ranking

PestaniaRanking::PestaniaRanking(QWidget* parent): QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    auto* arriba = new QHBoxLayout();
    arriba->addWidget(new QLabel("<b>Mes:</b>"));
    selectorMes = new QComboBox();
    selectorMes->setMinimumWidth(180);
    arriba->addWidget(selectorMes);
    arriba->addSpacing(16);
    arriba->addWidget(new QLabel("Ordenado por monto neto vendido (sin IVA)."));
    arriba->addStretch();
    layout->addLayout(arriba);

    tabla = tablaNueva({"Puesto", "Vendedor", "Pedidos", "Monto neto", "% del mes",
                        "Promedio por pedido", ""});
    tabla->setItemDelegateForColumn(6, new DelegadoBarra(tabla));
    tabla->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    tabla->horizontalHeader()->setSectionResizeMode(6, QHeaderView::Stretch);
    layout->addWidget(tabla, 1);

    resumen = new QLabel();
    resumen->setWordWrap(true);
    layout->addWidget(resumen);

    connect(selectorMes, &QComboBox::currentIndexChanged, this, [this] { llenar(); });
}

void PestaniaRanking::actualizar(const std::vector<Pedido>& todos) {
    pedidos = todos;

    // Meses con pedidos, del más nuevo al más viejo (y siempre el mes actual).
    std::vector<int> meses{mesActual()};
    for (const Pedido& pedido: pedidos) {
        int mes = mesDe(pedido);
        if (mes != 0 && std::find(meses.begin(), meses.end(), mes) == meses.end()) {
            meses.push_back(mes);
        }
    }
    std::sort(meses.rbegin(), meses.rend());

    int elegido = selectorMes->count() > 0 ? selectorMes->currentData().toInt() : mesActual();
    selectorMes->blockSignals(true);
    selectorMes->clear();
    for (int mes: meses) {
        selectorMes->addItem(nombreMes(mes), mes);
    }
    int posicion = selectorMes->findData(elegido);
    selectorMes->setCurrentIndex(posicion >= 0 ? posicion : 0);
    selectorMes->blockSignals(false);
    llenar();
}

void PestaniaRanking::llenar() {
    int mes = selectorMes->currentData().toInt();
    std::map<std::string, Acumulado> porVendedor;
    Acumulado total;
    for (const Pedido& pedido: pedidos) {
        if (mesDe(pedido) != mes) {
            continue;
        }
        porVendedor[pedido.vendedor].sumar(pedido);
        total.sumar(pedido);
    }

    std::vector<std::pair<std::string, Acumulado>> filas(porVendedor.begin(), porVendedor.end());
    std::sort(filas.begin(), filas.end(), [](const auto& a, const auto& b) {
        if (a.second.monto != b.second.monto) {
            return a.second.monto > b.second.monto;
        }
        return a.second.pedidos > b.second.pedidos;
    });
    int64_t maximo = filas.empty() ? 0 : filas.front().second.monto;

    tabla->setRowCount(static_cast<int>(filas.size()));
    for (int i = 0; i < static_cast<int>(filas.size()); ++i) {
        const auto& [iniciales, datos] = filas[static_cast<size_t>(i)];
        QString vendedor = iniciales.empty() ? QString("Sin vendedor")
                                             : qs(vendedores::descripcion(iniciales));
        auto* puesto = celda(QString("%1º").arg(i + 1), Qt::AlignCenter);
        if (i < 3 && datos.monto > 0) {
            QFont negrita = tabla->font();
            negrita.setBold(true);
            puesto->setFont(negrita);
        }
        tabla->setItem(i, 0, puesto);
        tabla->setItem(i, 1, celda(vendedor));
        tabla->setItem(i, 2, celda(QString::number(datos.pedidos), Qt::AlignRight));
        auto* monto = celda(datos.conMonto() > 0 ? qs(importes::formatear(datos.monto))
                                                 : QString("sin monto"),
                            Qt::AlignRight);
        tabla->setItem(i, 3, monto);
        tabla->setItem(i, 4,
                       celda(total.monto > 0 ? porcentaje(100.0 * static_cast<double>(datos.monto) /
                                                          static_cast<double>(total.monto))
                                             : QString(),
                             Qt::AlignRight));
        tabla->setItem(i, 5, celda(qs(importes::formatear(datos.promedio())), Qt::AlignRight));
        auto* barra = celda("");
        barra->setData(ROL_BARRA, maximo > 0 ? static_cast<double>(datos.monto) /
                                                       static_cast<double>(maximo)
                                             : 0.0);
        tabla->setItem(i, 6, barra);
        if (datos.sinMonto > 0) {
            QString aviso = QString("%1 pedido(s) sin monto: cuentan como pedidos, pero no "
                                    "suman al monto.")
                                    .arg(datos.sinMonto);
            for (int columna = 0; columna < tabla->columnCount(); ++columna) {
                tabla->item(i, columna)->setToolTip(aviso);
            }
        }
    }

    if (total.pedidos == 0) {
        resumen->setText("No hay pedidos con fecha en " + nombreMes(mes) + ".");
        return;
    }
    QString texto = QString("<b>Total %1:</b> %2 pedidos · %3 neto")
                            .arg(nombreMes(mes))
                            .arg(total.pedidos)
                            .arg(qs(importes::formatear(total.monto)));
    if (total.sinMonto > 0) {
        texto += QString(" · <span style='color:#d7443e'>%1 sin monto (no suman)</span>")
                         .arg(total.sinMonto);
    }
    resumen->setText(texto);
}

// ---------------------------------------------------------------- armadores

namespace {

// Apodos o nombres distintos de una misma persona (en minúsculas y sin acentos): se cuentan
// juntos. Para agregar otro: {"apodo", "nombre"}.
const std::map<QString, QString> MISMA_PERSONA = {
        {"polino", "paolillo"},
        {"ser", "sergio"},
};

}  // namespace

QString nombreProlijo(const QString& nombre) {
    QString limpio = nombre.simplified();
    if (limpio != limpio.toLower() && limpio != limpio.toUpper()) {
        return limpio;
    }
    QStringList palabras = limpio.toLower().split(' ', Qt::SkipEmptyParts);
    for (QString& palabra: palabras) {
        palabra[0] = palabra[0].toUpper();
    }
    return palabras.join(' ');
}

QString claveDeNombre(const QString& nombre) {
    QString sinAcentos;
    for (QChar c: nombre.normalized(QString::NormalizationForm_D)) {
        if (c.category() != QChar::Mark_NonSpacing) {
            sinAcentos += c;
        }
    }
    QString clave = sinAcentos.simplified().toLower();
    auto alias = MISMA_PERSONA.find(clave);
    return alias == MISMA_PERSONA.end() ? clave : alias->second;
}

QStringList separarPersonas(const QString& texto) {
    // Separadores: coma, barra, guion, "&", "+", y las palabras "y" / "e".
    static const QRegularExpression separador(
            R"(\s*(?:[,/&+;]|\s[-–—]\s|-|–|—)\s*|\s+(?:y|e)\s+)",
            QRegularExpression::CaseInsensitiveOption);
    QStringList personas;
    QStringList claves;
    for (const QString& parte: texto.simplified().split(separador, Qt::SkipEmptyParts)) {
        QString nombre = parte.simplified();
        QString clave = claveDeNombre(nombre);
        // "Ser y Sergio" es una sola persona: no se le cuenta dos veces.
        if (!clave.isEmpty() && !claves.contains(clave)) {
            claves << clave;
            personas << nombre;
        }
    }
    return personas;
}

int mesDeArmado(const Pedido& pedido) {
    if (!pedido.completo || texto::recortar(pedido.armadoPor).empty()) {
        return 0;
    }
    QDate fecha = QDate::fromString(qs(pedido.fechaArmado), "dd/MM/yyyy");
    return fecha.isValid() ? fecha.year() * 100 + fecha.month() : mesDe(pedido);
}

namespace {

// "marta  gomez" -> "Marta Gomez" (para mostrar cuando se escribió todo en minúsculas o
// mayúsculas).
QString capitalizar(const QString& nombre) {
    QStringList palabras = nombre.simplified().toLower().split(' ', Qt::SkipEmptyParts);
    for (QString& palabra: palabras) {
        palabra[0] = palabra[0].toUpper();
    }
    return palabras.join(' ');
}

}  // namespace

namespace {

// Una línea del ranking: alguien armó un pedido, o repartió una entrega.
struct Registro {
    QString nombre;
    int mes = 0;
    bool total = false;      // repartidores: entrega total (no parcial)
    bool sinFecha = false;   // armadores: completado antes de que se guardara la fecha
    const Pedido* pedido = nullptr;
    double parte = 1.0;      // lo que le toca: 1 si lo hizo solo, 1/2 si eran dos, etc.
};

// Un registro por persona: si lo hicieron varios ("Ser y Mica"), cada uno se lleva su parte.
void agregarPorPersona(std::vector<Registro>& registros, const QString& texto, int mes,
                       bool total, bool sinFecha, const Pedido& pedido) {
    QStringList personas = separarPersonas(texto);
    for (const QString& persona: personas) {
        registros.push_back({persona, mes, total, sinFecha, &pedido,
                             1.0 / static_cast<double>(personas.size())});
    }
}

// "3", "2,5", "1,33": sin decimales si es entero.
QString cantidadTexto(double valor) {
    double redondeado = std::round(valor * 100.0) / 100.0;
    QLocale local(QLocale::Spanish, QLocale::Argentina);
    if (std::abs(redondeado - std::round(redondeado)) < 0.005) {
        return local.toString(static_cast<qlonglong>(std::llround(redondeado)));
    }
    QString texto = local.toString(redondeado, 'f', 2);
    if (texto.endsWith('0')) {
        texto.chop(1);
    }
    return texto;
}

std::vector<Registro> registrosDe(const std::vector<Pedido>& pedidos, TipoRanking tipo) {
    std::vector<Registro> registros;
    for (const Pedido& pedido: pedidos) {
        if (tipo == TipoRanking::Armadores) {
            int mes = mesDeArmado(pedido);
            if (mes != 0) {
                agregarPorPersona(registros, qs(pedido.armadoPor), mes, false,
                                  pedido.fechaArmado.empty(), pedido);
            }
            continue;
        }
        for (const Reparto& reparto: pedido.repartos) {
            QDate fecha = QDate::fromString(qs(reparto.fecha), "dd/MM/yyyy");
            QString nombre = qs(reparto.repartidor).simplified();
            if (fecha.isValid() && !nombre.isEmpty()) {
                agregarPorPersona(registros, nombre, fecha.year() * 100 + fecha.month(),
                                  reparto.total, false, pedido);
            }
        }
    }
    return registros;
}

}  // namespace

PestaniaPersonas::PestaniaPersonas(TipoRanking tipo, QWidget* parent):
        QWidget(parent), tipo(tipo) {
    const bool armadores = tipo == TipoRanking::Armadores;
    auto* layout = new QVBoxLayout(this);
    auto* arriba = new QHBoxLayout();
    arriba->addWidget(new QLabel("<b>Mes:</b>"));
    selectorMes = new QComboBox();
    selectorMes->setMinimumWidth(180);
    arriba->addWidget(selectorMes);
    arriba->addSpacing(16);
    arriba->addWidget(new QLabel(armadores
                                         ? "Pedidos marcados completos en el mes, por quién los "
                                           "armó."
                                         : "Entregas (parciales y totales) del mes, por quién las "
                                           "repartió."));
    arriba->addStretch();
    layout->addLayout(arriba);

    tabla = armadores ? tablaNueva({"Puesto", "Armado por", "Pedidos armados", "% del mes",
                                    "Monto neto armado", ""})
                      : tablaNueva({"Puesto", "Repartidor", "Entregas", "Totales", "Parciales",
                                    "% del mes", ""});
    const int columnaBarra = tabla->columnCount() - 1;
    tabla->setItemDelegateForColumn(columnaBarra, new DelegadoBarra(tabla));
    tabla->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    tabla->horizontalHeader()->setSectionResizeMode(columnaBarra, QHeaderView::Stretch);
    layout->addWidget(tabla, 1);

    resumen = new QLabel();
    resumen->setWordWrap(true);
    layout->addWidget(resumen);

    connect(selectorMes, &QComboBox::currentIndexChanged, this, [this] { llenar(); });
}

void PestaniaPersonas::actualizar(const std::vector<Pedido>& todos) {
    pedidos = todos;
    std::vector<int> meses{mesActual()};
    for (const Registro& registro: registrosDe(pedidos, tipo)) {
        if (std::find(meses.begin(), meses.end(), registro.mes) == meses.end()) {
            meses.push_back(registro.mes);
        }
    }
    std::sort(meses.rbegin(), meses.rend());
    int elegido = selectorMes->count() > 0 ? selectorMes->currentData().toInt() : mesActual();
    selectorMes->blockSignals(true);
    selectorMes->clear();
    for (int mes: meses) {
        selectorMes->addItem(nombreMes(mes), mes);
    }
    int posicion = selectorMes->findData(elegido);
    selectorMes->setCurrentIndex(posicion >= 0 ? posicion : 0);
    selectorMes->blockSignals(false);
    llenar();
}

void PestaniaPersonas::llenar() {
    const int mes = selectorMes->currentData().toInt();
    const bool armadores = tipo == TipoRanking::Armadores;
    // Si un pedido (o una entrega) lo hicieron varios, cada uno suma su parte: con dos
    // personas, medio pedido y la mitad del monto cada una.
    struct Persona {
        std::map<QString, int> formas;  // cómo lo escribieron, y cuántas veces
        double cantidad = 0, totales = 0;
        double monto = 0;  // centavos (la parte de cada pedido)
        int conMonto = 0;
        int solo = 0, compartidos = 0;
    };
    std::map<QString, Persona> porClave;
    double total = 0, sinFecha = 0;
    for (const Registro& registro: registrosDe(pedidos, tipo)) {
        if (registro.mes != mes) {
            continue;
        }
        Persona& persona = porClave[claveDeNombre(registro.nombre)];
        ++persona.formas[registro.nombre];
        persona.cantidad += registro.parte;
        persona.totales += registro.total ? registro.parte : 0;
        if (registro.pedido->montoNeto >= 0) {
            persona.monto += static_cast<double>(registro.pedido->montoNeto) * registro.parte;
            ++persona.conMonto;
        }
        (registro.parte < 1.0 ? persona.compartidos : persona.solo) += 1;
        total += registro.parte;
        sinFecha += registro.sinFecha ? registro.parte : 0;
    }

    struct Fila {
        QString nombre;
        QStringList variantes;
        Persona datos;
    };
    std::vector<Fila> filas;
    for (const auto& [clave, persona]: porClave) {
        // Se muestra la forma más usada; si está toda en minúsculas o mayúsculas, capitalizada.
        auto masUsada = std::max_element(persona.formas.begin(), persona.formas.end(),
                                         [](const auto& a, const auto& b) {
                                             return a.second < b.second;
                                         });
        QString nombre = masUsada->first;
        if (nombre == nombre.toLower() || nombre == nombre.toUpper()) {
            nombre = capitalizar(nombre);
        }
        QStringList variantes;
        for (const auto& [forma, veces]: persona.formas) {
            variantes << QString("«%1» (%2)").arg(forma).arg(veces);
        }
        filas.push_back({nombre, variantes, persona});
    }
    std::sort(filas.begin(), filas.end(), [](const Fila& a, const Fila& b) {
        if (a.datos.cantidad != b.datos.cantidad) {
            return a.datos.cantidad > b.datos.cantidad;
        }
        return a.datos.monto > b.datos.monto;
    });
    double maximo = filas.empty() ? 0 : filas.front().datos.cantidad;

    tabla->setRowCount(static_cast<int>(filas.size()));
    for (int i = 0; i < static_cast<int>(filas.size()); ++i) {
        const Fila& fila = filas[static_cast<size_t>(i)];
        int columna = 0;
        auto* puesto = celda(QString("%1º").arg(i + 1), Qt::AlignCenter);
        if (i < 3) {
            QFont negrita = tabla->font();
            negrita.setBold(true);
            puesto->setFont(negrita);
        }
        tabla->setItem(i, columna++, puesto);
        auto* nombre = celda(fila.nombre);
        QStringList ayuda;
        if (fila.datos.compartidos > 0) {
            ayuda << QString("%1 solo/a y %2 compartidos con otros (de esos cuenta su parte).")
                             .arg(fila.datos.solo)
                             .arg(fila.datos.compartidos);
        }
        if (fila.variantes.size() > 1) {
            ayuda << "Escrito como: " + fila.variantes.join(", ");
        }
        nombre->setToolTip(ayuda.join("\n"));
        tabla->setItem(i, columna++, nombre);
        tabla->setItem(i, columna++, celda(cantidadTexto(fila.datos.cantidad), Qt::AlignRight));
        if (!armadores) {
            tabla->setItem(i, columna++,
                           celda(cantidadTexto(fila.datos.totales), Qt::AlignRight));
            tabla->setItem(i, columna++,
                           celda(cantidadTexto(fila.datos.cantidad - fila.datos.totales),
                                 Qt::AlignRight));
        }
        tabla->setItem(i, columna++,
                       celda(porcentaje(100.0 * fila.datos.cantidad / std::max(total, 1.0)),
                             Qt::AlignRight));
        if (armadores) {
            tabla->setItem(i, columna++,
                           celda(fila.datos.conMonto > 0
                                         ? qs(importes::formatear(
                                                   std::llround(fila.datos.monto)))
                                         : QString("sin monto"),
                                 Qt::AlignRight));
        }
        auto* barra = celda("");
        barra->setData(ROL_BARRA, maximo > 0 ? fila.datos.cantidad / maximo : 0.0);
        tabla->setItem(i, columna, barra);
    }

    if (total == 0) {
        resumen->setText(armadores ? "No hay pedidos armados en " + nombreMes(mes) + "."
                                   : "No hay entregas registradas en " + nombreMes(mes) +
                                             ". Se registran al marcar un pedido Entregado o "
                                             "Entregado parcial en la carga.");
        return;
    }
    QString texto = armadores ? QString("<b>Total %1:</b> %2 pedidos armados por %3 personas.")
                                        .arg(nombreMes(mes))
                                        .arg(cantidadTexto(total))
                                        .arg(filas.size())
                              : QString("<b>Total %1:</b> %2 entregas hechas por %3 "
                                        "repartidores.")
                                        .arg(nombreMes(mes))
                                        .arg(cantidadTexto(total))
                                        .arg(filas.size());
    texto += " Lo que hicieron entre varios («Ser y Mica», «Frank - Ser») se reparte en partes "
             "iguales.";
    if (sinFecha > 0) {
        texto += QString(" %1 se completaron antes de que se guardara la fecha de armado: "
                         "cuentan en el mes de la nota.")
                         .arg(cantidadTexto(sinFecha));
    }
    resumen->setText(texto);
}

// ---------------------------------------------------------------- gráfico

GraficoMeses::GraficoMeses(QWidget* parent): QWidget(parent), montos(12, 0) {
    setMinimumHeight(200);
}

QSize GraficoMeses::sizeHint() const { return {800, 240}; }

void GraficoMeses::mostrar(const std::vector<int64_t>& montosPorMes, int destacado) {
    montos = montosPorMes;
    mesDestacado = destacado;
    update();
}

void GraficoMeses::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QPalette& paleta = palette();
    QColor texto = paleta.color(QPalette::WindowText);
    QColor tenue = texto;
    tenue.setAlpha(140);
    QColor linea = texto;
    linea.setAlpha(40);

    const qreal izquierda = 12, derecha = width() - 12, arriba = 28, abajo = height() - 26;
    const qreal ancho = (derecha - izquierda) / 12.0;
    int64_t maximo = *std::max_element(montos.begin(), montos.end());

    p.setPen(linea);
    p.drawLine(QPointF(izquierda, abajo), QPointF(derecha, abajo));

    QFont letra = font();
    letra.setPointSizeF(letra.pointSizeF() * 0.9);
    p.setFont(letra);
    for (int i = 0; i < 12; ++i) {
        qreal x = izquierda + i * ancho;
        qreal alto = maximo > 0 ? (abajo - arriba) * static_cast<double>(montos[i]) /
                                          static_cast<double>(maximo)
                                : 0;
        QRectF barra(x + ancho * 0.18, abajo - alto, ancho * 0.64, alto);
        QColor color = i == mesDestacado ? QColor("#11a9b4") : QColor("#2f6fd0");
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        if (alto > 0) {
            p.drawRoundedRect(barra, 3, 3);
        }
        p.setPen(tenue);
        p.drawText(QRectF(x, abajo + 4, ancho, 20), Qt::AlignHCenter | Qt::AlignTop,
                   MESES_CORTOS[i]);
        if (montos[i] > 0) {
            p.setPen(texto);
            p.drawText(QRectF(x - 6, barra.top() - 20, ancho + 12, 18),
                       Qt::AlignHCenter | Qt::AlignBottom, qs(importes::formatearCorto(montos[i])));
        }
    }
}

// ---------------------------------------------------------------- ventas

PestaniaVentas::PestaniaVentas(QWidget* parent): QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    auto* arriba = new QHBoxLayout();
    arriba->addWidget(new QLabel("<b>Año:</b>"));
    selectorAnio = new QComboBox();
    selectorAnio->setMinimumWidth(100);
    arriba->addWidget(selectorAnio);
    arriba->addSpacing(16);
    resumen = new QLabel();
    arriba->addWidget(resumen, 1);
    layout->addLayout(arriba);

    grafico = new GraficoMeses();
    layout->addWidget(grafico);

    tablaMeses = tablaNueva({"Mes", "Pedidos", "Monto neto", "Promedio", "vs. mes anterior",
                             "Sin monto"});
    tablaAnios = tablaNueva({"Año", "Pedidos", "Monto neto", "Promedio", "vs. año anterior",
                             "Sin monto"});
    for (QTableWidget* tabla: {tablaMeses, tablaAnios}) {
        tabla->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        tabla->horizontalHeader()->setStretchLastSection(true);
    }
    auto* abajo = new QHBoxLayout();
    auto* izquierda = new QVBoxLayout();
    izquierda->addWidget(new QLabel("<b>Por mes</b>"));
    izquierda->addWidget(tablaMeses);
    auto* derecha = new QVBoxLayout();
    derecha->addWidget(new QLabel("<b>Por año</b>"));
    derecha->addWidget(tablaAnios);
    abajo->addLayout(izquierda, 1);
    abajo->addLayout(derecha, 1);
    layout->addLayout(abajo, 1);

    auto* pie = new QHBoxLayout();
    avisoMontos = new QLabel();
    avisoMontos->setWordWrap(true);
    botonCompletar = new QPushButton();
    botonCompletar->setToolTip("Lee el SUBTOTAL de los PDF de las notas guardados en la PC "
                               "principal, para los pedidos que todavía no tienen monto.");
    pie->addWidget(avisoMontos, 1);
    pie->addWidget(botonCompletar);
    layout->addLayout(pie);

    connect(selectorAnio, &QComboBox::currentIndexChanged, this, [this] { llenar(); });
    connect(botonCompletar, &QPushButton::clicked, this, &PestaniaVentas::completarMontos);
}

void PestaniaVentas::actualizar(const std::vector<Pedido>& todos) {
    pedidos = todos;
    std::vector<int> anios{QDate::currentDate().year()};
    for (const Pedido& pedido: pedidos) {
        int anio = mesDe(pedido) / 100;
        if (anio != 0 && std::find(anios.begin(), anios.end(), anio) == anios.end()) {
            anios.push_back(anio);
        }
    }
    std::sort(anios.rbegin(), anios.rend());
    int elegido = selectorAnio->count() > 0 ? selectorAnio->currentData().toInt()
                                            : QDate::currentDate().year();
    selectorAnio->blockSignals(true);
    selectorAnio->clear();
    for (int anio: anios) {
        selectorAnio->addItem(QString::number(anio), anio);
    }
    int posicion = selectorAnio->findData(elegido);
    selectorAnio->setCurrentIndex(posicion >= 0 ? posicion : 0);
    selectorAnio->blockSignals(false);
    llenar();
}

void PestaniaVentas::llenar() {
    const int anio = selectorAnio->currentData().toInt();
    const int hoy = mesActual();
    std::map<int, Acumulado> porMes, porAnio;
    int sinMontoConPdf = 0, sinMontoSinPdf = 0;
    for (const Pedido& pedido: pedidos) {
        int mes = mesDe(pedido);
        if (mes == 0) {
            continue;
        }
        porMes[mes].sumar(pedido);
        porAnio[mes / 100].sumar(pedido);
        if (pedido.montoNeto < 0) {
            (pedido.tieneNota ? sinMontoConPdf : sinMontoSinPdf)++;
        }
    }

    // Gráfico y tabla de los meses del año elegido (hasta el mes actual si es este año).
    std::vector<int64_t> montos(12, 0);
    int ultimoMes = anio == hoy / 100 ? hoy % 100 : 12;
    tablaMeses->setRowCount(ultimoMes);
    for (int m = 1; m <= 12; ++m) {
        montos[static_cast<size_t>(m - 1)] = porMes[anio * 100 + m].monto;
    }
    for (int m = ultimoMes; m >= 1; --m) {  // el más reciente arriba
        int fila = ultimoMes - m;
        const Acumulado& datos = porMes[anio * 100 + m];
        int anterior = m == 1 ? (anio - 1) * 100 + 12 : anio * 100 + m - 1;
        auto itAnterior = porMes.find(anterior);
        int64_t montoAnterior = itAnterior == porMes.end() ? 0 : itAnterior->second.monto;
        tablaMeses->setItem(fila, 0, celda(MESES[m - 1]));
        tablaMeses->setItem(fila, 1, celda(QString::number(datos.pedidos), Qt::AlignRight));
        tablaMeses->setItem(fila, 2, celda(qs(importes::formatear(datos.monto)), Qt::AlignRight));
        tablaMeses->setItem(fila, 3,
                            celda(qs(importes::formatear(datos.promedio())), Qt::AlignRight));
        tablaMeses->setItem(fila, 4, celda(variacion(datos.monto, montoAnterior), Qt::AlignRight));
        tablaMeses->setItem(fila, 5,
                            celda(datos.sinMonto > 0 ? QString::number(datos.sinMonto) : "",
                                  Qt::AlignRight));
    }
    grafico->mostrar(montos, anio == hoy / 100 ? hoy % 100 - 1 : -1);

    // Tabla por año, del más nuevo al más viejo.
    std::vector<int> anios;
    for (const auto& [a, datos]: porAnio) {
        anios.push_back(a);
    }
    std::sort(anios.rbegin(), anios.rend());
    tablaAnios->setRowCount(static_cast<int>(anios.size()));
    for (int fila = 0; fila < static_cast<int>(anios.size()); ++fila) {
        int a = anios[static_cast<size_t>(fila)];
        const Acumulado& datos = porAnio[a];
        // El año en curso se compara con el mismo período del anterior (ene–mes actual).
        const bool enCurso = a == hoy / 100;
        int64_t montoAnterior = 0;
        for (int m = 1; m <= (enCurso ? hoy % 100 : 12); ++m) {
            auto previo = porMes.find((a - 1) * 100 + m);
            montoAnterior += previo == porMes.end() ? 0 : previo->second.monto;
        }
        QString textoAnio = QString::number(a);
        if (enCurso) {
            textoAnio += QString(" (ene–%1)").arg(QString(MESES_CORTOS[hoy % 100 - 1]).toLower());
        }
        tablaAnios->setItem(fila, 0, celda(textoAnio));
        tablaAnios->setItem(fila, 1, celda(QString::number(datos.pedidos), Qt::AlignRight));
        tablaAnios->setItem(fila, 2, celda(qs(importes::formatear(datos.monto)), Qt::AlignRight));
        tablaAnios->setItem(fila, 3,
                            celda(qs(importes::formatear(datos.promedio())), Qt::AlignRight));
        tablaAnios->setItem(fila, 4, celda(variacion(datos.monto, montoAnterior), Qt::AlignRight));
        tablaAnios->setItem(fila, 5,
                            celda(datos.sinMonto > 0 ? QString::number(datos.sinMonto) : "",
                                  Qt::AlignRight));
    }

    // Resumen del año; si es el año en curso, se compara con el mismo período del anterior.
    Acumulado delAnio, comparable;
    for (int m = 1; m <= 12; ++m) {
        auto it = porMes.find(anio * 100 + m);
        if (it != porMes.end()) {
            delAnio.pedidos += it->second.pedidos;
            delAnio.sinMonto += it->second.sinMonto;
            delAnio.monto += it->second.monto;
        }
        auto previo = porMes.find((anio - 1) * 100 + m);
        if (m <= ultimoMes && previo != porMes.end()) {
            comparable.monto += previo->second.monto;
        }
    }
    QString texto = QString("<b>%1:</b> %2 pedidos · <b>%3</b> neto")
                            .arg(anio)
                            .arg(delAnio.pedidos)
                            .arg(qs(importes::formatear(delAnio.monto)));
    if (delAnio.promedio() >= 0) {
        texto += " · promedio " + qs(importes::formatear(delAnio.promedio())) + " por pedido";
    }
    QString cambio = variacion(delAnio.monto, comparable.monto);
    if (!cambio.isEmpty()) {
        texto += QString(" · %1 vs. %2%3")
                         .arg(cambio)
                         .arg(anio - 1)
                         .arg(ultimoMes < 12 ? QString(" (ene–%1)").arg(MESES_CORTOS[ultimoMes - 1])
                                                    .toLower()
                                             : QString());
    }
    resumen->setText(texto);

    // Pedidos sin monto.
    if (sinMontoConPdf + sinMontoSinPdf == 0) {
        avisoMontos->setText("Todos los pedidos tienen el monto neto cargado.");
    } else {
        QString aviso = QString("<span style='color:#d7443e'><b>%1 pedidos sin monto</b></span> "
                                "(cuentan como pedidos, pero no suman).")
                                .arg(sinMontoConPdf + sinMontoSinPdf);
        if (sinMontoSinPdf > 0) {
            aviso += QString(" %1 no tienen el PDF guardado: el monto se carga a mano con "
                             "doble clic en el pedido.")
                             .arg(sinMontoSinPdf);
        }
        avisoMontos->setText(aviso);
    }
    botonCompletar->setText(QString("Leer montos de los PDF guardados (%1)").arg(sinMontoConPdf));
    botonCompletar->setEnabled(sinMontoConPdf > 0);
}

// ================================================================ Tiempo de entrega

namespace {

// Los tiempos de un pedido entregado (en días); -1 si no se sabe.
struct Tiempos {
    int mesEntrega = 0;  // año * 100 + mes
    int total = -1;      // carga -> entrega
    int hastaArmado = -1;
    int desdeArmado = -1;
};

QDate fechaDe(const std::string& ddmmaaaa) {
    return QDate::fromString(QString::fromStdString(ddmmaaaa), "dd/MM/yyyy");
}

// Fecha en que salió entregado del todo: la primera entrega total anotada. Inválida si no
// hay (pedidos entregados antes de que se anotara el repartidor).
QDate fechaEntrega(const Pedido& pedido) {
    QDate primera;
    for (const Reparto& reparto: pedido.repartos) {
        QDate fecha = fechaDe(reparto.fecha);
        if (reparto.total && fecha.isValid() && (!primera.isValid() || fecha < primera)) {
            primera = fecha;
        }
    }
    return primera;
}

Tiempos tiemposDe(const Pedido& pedido) {
    Tiempos t;
    QDate carga = fechaDe(pedido.fechaCarga);
    QDate entrega = fechaEntrega(pedido);
    if (!carga.isValid() || !entrega.isValid() || entrega < carga) {
        return t;
    }
    t.mesEntrega = entrega.year() * 100 + entrega.month();
    t.total = static_cast<int>(carga.daysTo(entrega));
    QDate armado = fechaDe(pedido.fechaArmado);
    if (armado.isValid() && armado >= carga && armado <= entrega) {
        t.hastaArmado = static_cast<int>(carga.daysTo(armado));
        t.desdeArmado = static_cast<int>(armado.daysTo(entrega));
    }
    return t;
}

struct Promedio {
    int cantidad = 0;
    long suma = 0;
    int minimo = -1;
    int maximo = -1;
    int cantidadArmado = 0;
    long sumaHastaArmado = 0;
    long sumaDesdeArmado = 0;

    void sumar(const Tiempos& t) {
        ++cantidad;
        suma += t.total;
        minimo = minimo < 0 ? t.total : std::min(minimo, t.total);
        maximo = std::max(maximo, t.total);
        if (t.hastaArmado >= 0) {
            ++cantidadArmado;
            sumaHastaArmado += t.hastaArmado;
            sumaDesdeArmado += t.desdeArmado;
        }
    }
};

QString dias(double valor) {
    if (valor < 0.05) {
        return "en el día";
    }
    QString numero = QLocale(QLocale::Spanish, QLocale::Argentina).toString(valor, 'f', 1);
    if (numero.endsWith(",0")) {
        numero.chop(2);
    }
    return numero + (numero == "1" ? " día" : " días");
}

QString promedioDe(long suma, int cantidad) {
    return cantidad > 0 ? dias(static_cast<double>(suma) / cantidad) : QString("—");
}

}  // namespace

PestaniaTiempos::PestaniaTiempos(QWidget* parent): QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    auto* arriba = new QHBoxLayout();
    arriba->addWidget(new QLabel("<b>Año:</b>"));
    selectorAnio = new QComboBox();
    selectorAnio->setMinimumWidth(100);
    arriba->addWidget(selectorAnio);
    arriba->addSpacing(16);
    resumen = new QLabel();
    resumen->setWordWrap(true);
    arriba->addWidget(resumen, 1);
    layout->addLayout(arriba);

    auto* explicacion = new QLabel(
            "Días desde la fecha del pedido hasta que sale <b>entregado</b> (la entrega total "
            "anotada con su repartidor), por mes de la entrega. Se separa en lo que tardó en "
            "armarse y lo que tardó en salir una vez armado.");
    explicacion->setWordWrap(true);
    layout->addWidget(explicacion);

    tablaMeses = tablaNueva({"Mes", "Entregados", "Promedio", "Más rápido", "Más lento",
                             "Carga → armado", "Armado → entrega"});
    tablaEnvios = tablaNueva({"Tipo de envío", "Entregados", "Promedio", "Más rápido",
                              "Más lento"});
    for (QTableWidget* tabla: {tablaMeses, tablaEnvios}) {
        tabla->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        tabla->horizontalHeader()->setStretchLastSection(true);
    }
    auto* abajo = new QHBoxLayout();
    auto* izquierda = new QVBoxLayout();
    izquierda->addWidget(new QLabel("<b>Por mes</b>"));
    izquierda->addWidget(tablaMeses);
    auto* derecha = new QVBoxLayout();
    derecha->addWidget(new QLabel("<b>Por tipo de envío (todo el año)</b>"));
    derecha->addWidget(tablaEnvios);
    abajo->addLayout(izquierda, 3);
    abajo->addLayout(derecha, 2);
    layout->addLayout(abajo, 1);

    aviso = new QLabel();
    aviso->setWordWrap(true);
    aviso->setStyleSheet("color: gray;");
    layout->addWidget(aviso);

    connect(selectorAnio, &QComboBox::currentIndexChanged, this, &PestaniaTiempos::llenar);
}

void PestaniaTiempos::actualizar(const std::vector<Pedido>& todos) {
    pedidos = todos;
    std::vector<int> anios{QDate::currentDate().year()};
    for (const Pedido& pedido: pedidos) {
        int anio = tiemposDe(pedido).mesEntrega / 100;
        if (anio != 0 && std::find(anios.begin(), anios.end(), anio) == anios.end()) {
            anios.push_back(anio);
        }
    }
    std::sort(anios.rbegin(), anios.rend());
    int elegido = selectorAnio->count() > 0 ? selectorAnio->currentData().toInt()
                                            : QDate::currentDate().year();
    selectorAnio->blockSignals(true);
    selectorAnio->clear();
    for (int anio: anios) {
        selectorAnio->addItem(QString::number(anio), anio);
    }
    int posicion = selectorAnio->findData(elegido);
    selectorAnio->setCurrentIndex(posicion >= 0 ? posicion : 0);
    selectorAnio->blockSignals(false);
    llenar();
}

void PestaniaTiempos::llenar() {
    const int anio = selectorAnio->currentData().toInt();
    const int hoy = mesActual();
    std::map<int, Promedio> porMes;
    std::map<TipoEnvio, Promedio> porEnvio;
    Promedio delAnio;
    int sinFecha = 0;
    for (const Pedido& pedido: pedidos) {
        Tiempos t = tiemposDe(pedido);
        if (t.total < 0) {
            if (pedido.entrega == EstadoEntrega::Entregado) {
                ++sinFecha;
            }
            continue;
        }
        porMes[t.mesEntrega].sumar(t);
        if (t.mesEntrega / 100 == anio) {
            delAnio.sumar(t);
            porEnvio[pedido.envio].sumar(t);
        }
    }

    int ultimoMes = anio == hoy / 100 ? hoy % 100 : 12;
    tablaMeses->setRowCount(ultimoMes);
    for (int m = ultimoMes; m >= 1; --m) {  // el más reciente arriba
        int fila = ultimoMes - m;
        const Promedio& p = porMes[anio * 100 + m];
        tablaMeses->setItem(fila, 0, celda(MESES[m - 1]));
        tablaMeses->setItem(fila, 1, celda(QString::number(p.cantidad), Qt::AlignRight));
        QTableWidgetItem* promedio = celda(promedioDe(p.suma, p.cantidad), Qt::AlignRight);
        QFont negrita = promedio->font();
        negrita.setBold(true);
        promedio->setFont(negrita);
        tablaMeses->setItem(fila, 2, promedio);
        tablaMeses->setItem(fila, 3, celda(p.minimo < 0 ? "—" : dias(p.minimo), Qt::AlignRight));
        tablaMeses->setItem(fila, 4, celda(p.maximo < 0 ? "—" : dias(p.maximo), Qt::AlignRight));
        tablaMeses->setItem(fila, 5, celda(promedioDe(p.sumaHastaArmado, p.cantidadArmado),
                                           Qt::AlignRight));
        tablaMeses->setItem(fila, 6, celda(promedioDe(p.sumaDesdeArmado, p.cantidadArmado),
                                           Qt::AlignRight));
    }

    const std::pair<TipoEnvio, QString> envios[] = {
            {TipoEnvio::Expreso, "Expreso (EXP)"},
            {TipoEnvio::Retiro, "Retiro (RET)"},
            {TipoEnvio::Entrega, "Entrega (ENT)"},
            {TipoEnvio::SinDefinir, "Sin definir"}};
    tablaEnvios->setRowCount(0);
    for (const auto& [tipo, nombre]: envios) {
        const Promedio& p = porEnvio[tipo];
        if (p.cantidad == 0 && tipo == TipoEnvio::SinDefinir) {
            continue;
        }
        int fila = tablaEnvios->rowCount();
        tablaEnvios->insertRow(fila);
        tablaEnvios->setItem(fila, 0, celda(nombre));
        tablaEnvios->setItem(fila, 1, celda(QString::number(p.cantidad), Qt::AlignRight));
        tablaEnvios->setItem(fila, 2, celda(promedioDe(p.suma, p.cantidad), Qt::AlignRight));
        tablaEnvios->setItem(fila, 3, celda(p.minimo < 0 ? "—" : dias(p.minimo), Qt::AlignRight));
        tablaEnvios->setItem(fila, 4, celda(p.maximo < 0 ? "—" : dias(p.maximo), Qt::AlignRight));
    }

    if (delAnio.cantidad == 0) {
        resumen->setText(QString("Todavía no hay pedidos entregados con fecha en %1.").arg(anio));
    } else {
        const Promedio& esteMes = porMes[hoy];
        QString texto = QString("<b>%1</b>: promedio <b>%2</b> en %3 pedidos entregados")
                                .arg(anio)
                                .arg(promedioDe(delAnio.suma, delAnio.cantidad))
                                .arg(delAnio.cantidad);
        if (anio == hoy / 100 && esteMes.cantidad > 0) {
            texto += QString(" · este mes: <b>%1</b> (%2)")
                             .arg(promedioDe(esteMes.suma, esteMes.cantidad))
                             .arg(esteMes.cantidad);
        }
        resumen->setText(texto);
    }
    aviso->setText(sinFecha == 0
                           ? QString()
                           : QString("%1 pedidos entregados no se cuentan porque no tienen la "
                                     "fecha de entrega anotada (se entregaron antes de que se "
                                     "pidiera el repartidor).")
                                     .arg(sinFecha));
}
