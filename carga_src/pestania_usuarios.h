#ifndef PESTANIA_USUARIOS_H
#define PESTANIA_USUARIOS_H

#include <set>
#include <vector>

#include <QString>
#include <QWidget>

#include "../common_src/usuarios.h"

class ClienteServidor;
class QLabel;
class QPushButton;
class QTableWidget;

// Pestaña "Usuarios" del administrador: quiénes hay y con qué permisos. Agregar y quitar
// usuarios, cambiarles el rol y resetear la contraseña de alguien que se la olvidó (con una
// contraseña temporal que, al entrar, le pide cambiar).
class PestaniaUsuarios: public QWidget {
    Q_OBJECT

public:
    explicit PestaniaUsuarios(ClienteServidor& cliente, QWidget* parent = nullptr);

protected:
    void showEvent(QShowEvent* evento) override;

private:
    ClienteServidor& cliente;
    QTableWidget* tabla;
    QLabel* aviso;
    quint64 pedidoLista = 0;
    std::vector<InfoUsuario> usuarios;
    std::set<quint64> operaciones;

    void pedir();
    void mostrar(const std::vector<InfoUsuario>& lista);

    // El usuario elegido en la tabla (avisa y devuelve vacío si no hay ninguno, o si es el
    // propio y `propioPermitido` es false).
    QString elegido(bool propioPermitido = false);

    void agregar();
    void quitar();
    void cambiarRol();
    void resetear();
};

#endif
