#ifndef TEMA_H
#define TEMA_H

/*
 * Tema claro / oscuro de las ventanas de carga, depósito y facturación. Se usa el estilo
 * Fusion con una paleta propia, así se ve igual en todas las PCs sin depender del tema de
 * Windows. Cada PC recuerda el último que eligió.
 * */
namespace tema {

// Lo que eligió esta PC la última vez (por defecto, claro).
bool oscuroGuardado();

// Aplica el tema a toda la aplicación y lo guarda.
void aplicar(bool oscuro);

// El tema que está aplicado ahora.
bool esOscuro();

}  // namespace tema

#endif
