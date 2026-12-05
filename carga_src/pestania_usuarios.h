#ifndef PESTANIA_USUARIOS_H
#define PESTANIA_USUARIOS_H

#include <set>
#include <vector>

#include <QWidget>

#include "../common_src/usuarios.h"

class ClienteServidor;
class QLabel;
class QPushButton;
class QTableWidget;

// Pestaña "Usuarios" del administrador: quiénes hay, con qué permisos, y resetear la contraseña
// de alguien que se la olvidó (vuelve a la inicial y al entrar le pide una nueva).
class PestaniaUsuarios: public QWidget {
    Q_OBJECT

public:
    explicit PestaniaUsuarios(ClienteServidor& cliente, QWidget* parent = nullptr);

protected:
    void showEvent(QShowEvent* evento) override;

private:
    ClienteServidor& cliente;
    QTableWidget* tabla;
    QPushButton* botonResetear;
    QLabel* aviso;
    quint64 pedidoLista = 0;
    std::set<quint64> reseteos;

    void pedir();
    void mostrar(const std::vector<InfoUsuario>& usuarios);
    void resetear();
};

#endif
