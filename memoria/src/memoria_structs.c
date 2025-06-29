#include "memoria_structs.h"
#include <stdio.h>

TablaPagina* crear_tabla(int cant_entradas) {
    TablaPagina* tabla = malloc(sizeof(TablaPagina));
    tabla->entradas = malloc(sizeof(EntradaTablaPagina) * cant_entradas);

    for (int i = 0; i < cant_entradas; i++) {
        tabla->entradas[i].presente = false;
        tabla->entradas[i].modificada = false;
        tabla->entradas[i].marco = -1;
    }

    printf("Tabla creada con %d entradas\n", cant_entradas);
    return tabla;
}

void liberar_tabla(TablaPagina* tabla) {
    free(tabla->entradas);
    free(tabla);
    printf("Tabla liberada\n");
}

uint32_t traducir_direccion(uint32_t dir_logica, t_proceso_memoria* proceso) {
    // Dummy: devuelve la misma dirección lógica
    return dir_logica;
}
