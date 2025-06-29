#ifndef MEMORIA_STRUCTS_H
#define MEMORIA_STRUCTS_H

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <commons/collections/list.h>
#include "../../utils/src/utils/tads.h"



// Una entrada de tabla de página
typedef struct {
    int marco;
    bool presente;
    bool modificada;
} EntradaTablaPagina;

// Una tabla de páginas
typedef struct {
    EntradaTablaPagina* entradas;
} TablaPagina;

// Proceso en memoria (extendido para tablas)
typedef struct {
    int pid;
    t_list* instrucciones;
    TablaPagina** tablas_niveles;
    int tamanio_proceso;
} t_proceso_memoria;

// Declaraciones de funciones
TablaPagina* crear_tabla(int cant_entradas);
void liberar_tabla(TablaPagina* tabla);

uint32_t traducir_direccion(uint32_t dir_logica, t_proceso_memoria* proceso);


#endif
