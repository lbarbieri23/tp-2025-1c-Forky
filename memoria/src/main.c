#include <utils/hello.h>
#include "../../utils/src/utils/funcionesComunes.h"
#include <utils/tads.h>
#include <commons/log.h>
#include <commons/config.h>
#include <commons/string.h>
#include <pthread.h>
#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <string.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <time.h>
#include <stdbool.h>

// Códigos de operación según consigna
#define INIT_PROC         5
#define OP_GET_INSTRUCTIONS 11
#define OP_GET_FREE_SPACE   12
#define OP_SUSPENDER_PROCESO 20
#define OP_DESUSPENDER_PROCESO 21
#define OP_FINALIZAR_PROCESO 22
#define OP_MEMORY_DUMP 23
#define OP_READ 24
#define OP_WRITE 25
#define OP_READ_PAGE 26
#define OP_WRITE_PAGE 27
#define OP_DESALOJO 26

pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
t_list* lista_procesos_memoria;
t_list* tabla_swap;
void* memoria_usuario;
int tamanio_pagina;
int cantidad_marcos;

// Variables globales para TLB, Cache y configuración
t_list* tlb;
t_list* cache;
t_config* config_global;
int entradas_tlb;
int entradas_cache;
char* algoritmo_tlb;
char* algoritmo_cache;
int retardo_memoria;
int retardo_swap;
int* tabla_marcos; // Array que indica si un marco está ocupado (PID) o libre (-1)

// Estructuras para TLB
typedef struct {
    int pid;
    int pagina_logica;
    int marco_fisico;
    int timestamp; // Para LRU
    int indice_fifo; // Para FIFO
} t_entrada_tlb;

// Estructuras para Cache
typedef struct {
    int marco;
    void* datos;
    bool bit_referencia; // Para CLOCK-M
    int timestamp; // Para FIFO
    bool valido;
} t_entrada_cache;

// Estructura de tabla de páginas por proceso
typedef struct {
    int pagina_logica;
    int marco_fisico;
    bool presente; // true si está en memoria, false si está en swap
    bool modificado;
} t_entrada_pagina;

// Métricas por proceso
typedef struct {
    int accesos_tabla_paginas;
    int instrucciones_solicitadas;
    int bajadas_swap;
    int subidas_memoria_principal;
    int lecturas_memoria;
    int escrituras_memoria;
} t_metricas_proceso;

// Métricas globales (para compatibilidad)
typedef struct {
    int accesos_tabla_paginas;
    int instrucciones_solicitadas;
    int bajadas_swap;
    int subidas_memoria_principal;
    int lecturas_memoria;
    int escrituras_memoria;
} t_metricas;

t_metricas metricas = {0, 0, 0, 0, 0, 0};

// ======================== FUNCIONES DE TLB ========================

void inicializar_tlb() {
    tlb = list_create();
}

t_entrada_tlb* buscar_en_tlb(int pid, int pagina_logica) {
    for (int i = 0; i < list_size(tlb); i++) {
        t_entrada_tlb* entrada = list_get(tlb, i);
        if (entrada->pid == pid && entrada->pagina_logica == pagina_logica) {
            // Actualizar timestamp para LRU
            entrada->timestamp = time(NULL);
            return entrada;
        }
    }
    return NULL; // TLB fallo
}

void agregar_a_tlb(int pid, int pagina_logica, int marco_fisico) {
    // Si TLB está lleno, aplicar algoritmo de reemplazo
    if (list_size(tlb) >= entradas_tlb) {
        if (strcmp(algoritmo_tlb, "FIFO") == 0) {
            // Encontrar el más antiguo (menor indice_fifo)
            int indice_victima = 0;
            int menor_fifo = ((t_entrada_tlb*)list_get(tlb, 0))->indice_fifo;
            for (int i = 1; i < list_size(tlb); i++) {
                t_entrada_tlb* entrada = list_get(tlb, i);
                if (entrada->indice_fifo < menor_fifo) {
                    menor_fifo = entrada->indice_fifo;
                    indice_victima = i;
                }
            }
            t_entrada_tlb* victima = list_remove(tlb, indice_victima);
            free(victima);
        } else if (strcmp(algoritmo_tlb, "LRU") == 0) {
            // Encontrar el menos recientemente usado
            int indice_victima = 0;
            int menor_timestamp = ((t_entrada_tlb*)list_get(tlb, 0))->timestamp;
            for (int i = 1; i < list_size(tlb); i++) {
                t_entrada_tlb* entrada = list_get(tlb, i);
                if (entrada->timestamp < menor_timestamp) {
                    menor_timestamp = entrada->timestamp;
                    indice_victima = i;
                }
            }
            t_entrada_tlb* victima = list_remove(tlb, indice_victima);
            free(victima);
        }
    }
    
    // Agregar nueva entrada
    t_entrada_tlb* nueva = malloc(sizeof(t_entrada_tlb));
    nueva->pid = pid;
    nueva->pagina_logica = pagina_logica;
    nueva->marco_fisico = marco_fisico;
    nueva->timestamp = time(NULL);
    nueva->indice_fifo = list_size(tlb); // Para FIFO
    list_add(tlb, nueva);
}

// ======================== FUNCIONES DE CACHE ========================

void inicializar_cache() {
    cache = list_create();
}

t_entrada_cache* buscar_en_cache(int marco) {
    for (int i = 0; i < list_size(cache); i++) {
        t_entrada_cache* entrada = list_get(cache, i);
        if (entrada->marco == marco && entrada->valido) {
            entrada->bit_referencia = true; // Para CLOCK-M
            return entrada;
        }
    }
    return NULL; // fallo en cache
}

void agregar_a_cache(int marco, void* datos) {
    // Si cache está lleno, aplicar algoritmo de reemplazo
    if (list_size(cache) >= entradas_cache) {
        if (strcmp(algoritmo_cache, "FIFO") == 0) {
            // Reemplazar el más antiguo
            t_entrada_cache* victima = list_remove(cache, 0);
            if (victima->datos) free(victima->datos);
            free(victima);
        } else if (strcmp(algoritmo_cache, "CLOCK_M") == 0) {
            // Algoritmo Clock modificado
            static int puntero_clock = 0;
            while (true) {
                t_entrada_cache* entrada = list_get(cache, puntero_clock);
                if (!entrada->bit_referencia) {
                    // Reemplazar esta entrada
                    if (entrada->datos) free(entrada->datos);
                    list_remove(cache, puntero_clock);
                    free(entrada);
                    break;
                } else {
                    entrada->bit_referencia = false;
                    puntero_clock = (puntero_clock + 1) % list_size(cache);
                }
            }
        }
    }
    
    // Agregar nueva entrada
    t_entrada_cache* nueva = malloc(sizeof(t_entrada_cache));
    nueva->marco = marco;
    nueva->datos = malloc(tamanio_pagina);
    memcpy(nueva->datos, datos, tamanio_pagina);
    nueva->bit_referencia = false;
    nueva->timestamp = time(NULL);
    nueva->valido = true;
    list_add(cache, nueva);
}
// ======================== ESTRUCTURAS DE PROCESOS Y SWAP ========================

typedef struct {
    int pid;
    t_list* instrucciones;
    t_list* tabla_paginas; // Lista de t_entrada_pagina
    int cantidad_paginas;
    bool esta_suspendido;
    t_metricas_proceso metricas; // Métricas específicas del proceso
} t_proceso_memoria;

typedef struct {
    int pid;
    int pagina_logica;
    int offset_archivo;
} t_swap_entry;

// ======================== FUNCIONES DE GESTIÓN DE MEMORIA ========================

int asignar_marco_libre() {
    for (int i = 0; i < cantidad_marcos; i++) {
        if (tabla_marcos[i] == -1) {
            return i;
        }
    }
    return -1; // No hay marcos libres
}

// Función para obtener proceso por PID
t_proceso_memoria* obtener_proceso(int pid) {
    for (int i = 0; i < list_size(lista_procesos_memoria); i++) {
        t_proceso_memoria* p = list_get(lista_procesos_memoria, i);
        if (p->pid == pid) {
            return p;
        }
    }
    return NULL;
}

// Función para incrementar métricas de un proceso específico
void incrementar_metrica_proceso(int pid, char* tipo_metrica) {
    t_proceso_memoria* proceso = obtener_proceso(pid);
    if (proceso) {
        if (strcmp(tipo_metrica, "accesos_tabla_paginas") == 0) {
            proceso->metricas.accesos_tabla_paginas++;
        } else if (strcmp(tipo_metrica, "instrucciones_solicitadas") == 0) {
            proceso->metricas.instrucciones_solicitadas++;
        } else if (strcmp(tipo_metrica, "bajadas_swap") == 0) {
            proceso->metricas.bajadas_swap++;
        } else if (strcmp(tipo_metrica, "subidas_memoria_principal") == 0) {
            proceso->metricas.subidas_memoria_principal++;
        } else if (strcmp(tipo_metrica, "lecturas_memoria") == 0) {
            proceso->metricas.lecturas_memoria++;
        } else if (strcmp(tipo_metrica, "escrituras_memoria") == 0) {
            proceso->metricas.escrituras_memoria++;
        }
    }
}

int traducir_direccion(int pid, int direccion_logica) {
    int pagina_logica = direccion_logica / tamanio_pagina;
    int offset = direccion_logica % tamanio_pagina;
    
    // 1. Buscar en TLB primero
    t_entrada_tlb* entrada_tlb = buscar_en_tlb(pid, pagina_logica);
    if (entrada_tlb) {
        printf("PID %d, Página %d -> Marco %d\n", pid, pagina_logica, entrada_tlb->marco_fisico);
        return entrada_tlb->marco_fisico * tamanio_pagina + offset;
    }
    
    printf("PID %d, Página %d\n", pid, pagina_logica);
    
    // 2. Buscar en tabla de páginas del proceso
    t_proceso_memoria* proceso = NULL;
    for (int i = 0; i < list_size(lista_procesos_memoria); i++) {
        t_proceso_memoria* p = list_get(lista_procesos_memoria, i);
        if (p->pid == pid) {
            proceso = p;
            break;
        }
    }
    
    if (!proceso) return -1;
    
    // 3. Buscar la página en la tabla de páginas
    incrementar_metrica_proceso(pid, "accesos_tabla_paginas"); // Incrementar métrica del proceso
    metricas.accesos_tabla_paginas++; // Mantener métrica global
    t_entrada_pagina* entrada_pagina = NULL;
    for (int i = 0; i < list_size(proceso->tabla_paginas); i++) {
        t_entrada_pagina* ep = list_get(proceso->tabla_paginas, i);
        if (ep->pagina_logica == pagina_logica) {
            entrada_pagina = ep;
            break;
        }
    }
    
    if (!entrada_pagina) return -1;
    
    // 4. Si la página no está presente, cargar desde swap
    if (!entrada_pagina->presente) {
        printf("Page Fault: Cargando página %d de PID %d desde SWAP\n", pagina_logica, pid);
        
        // Asignar un marco libre
        int marco = asignar_marco_libre();
        if (marco == -1) {
            // Implementar algoritmo de reemplazo de marcos (aquí simplificado)
            marco = 0; // Por simplicidad, usar el primer marco
        }
        
        // Cargar desde swap
        void* destino = memoria_usuario + (marco * tamanio_pagina);
        leer_de_swap(pid, pagina_logica, destino, config_global);
        
        entrada_pagina->marco_fisico = marco;
        entrada_pagina->presente = true;
        tabla_marcos[marco] = pid;
        
        incrementar_metrica_proceso(pid, "subidas_memoria_principal"); // Métrica del proceso
        metricas.subidas_memoria_principal++; // Mantener métrica global
        
        usleep(retardo_swap); // Simular retardo de swap
    }
    
    // 5. Agregar a TLB
    agregar_a_tlb(pid, pagina_logica, entrada_pagina->marco_fisico);
    
    return entrada_pagina->marco_fisico * tamanio_pagina + offset;
}

int leer_memoria_mejorado(int pid, int direccion_logica) {
    // 1. Traducir dirección lógica a física
    int direccion_fisica = traducir_direccion(pid, direccion_logica);
    if (direccion_fisica == -1) return -1;
    
    int marco = direccion_fisica / tamanio_pagina;
    
    // 2. Buscar en cache
    t_entrada_cache* cache_entry = buscar_en_cache(marco);
    if (cache_entry) {
        printf("Cache acierto: Marco %d\n", marco);
        int offset = direccion_fisica % tamanio_pagina;
        int* datos = (int*)cache_entry->datos;
        return datos[offset / sizeof(int)];
    }
    
    printf("Cache fallo: Marco %d - Acceso a memoria principal\n", marco);
    
    // 3. Leer de memoria principal
    usleep(retardo_memoria); // Simular retardo de memoria
    
    void* datos_marco = memoria_usuario + (marco * tamanio_pagina);
    agregar_a_cache(marco, datos_marco);
    
    int offset = direccion_fisica % tamanio_pagina;
    int* mem = (int*)datos_marco;
    incrementar_metrica_proceso(pid, "lecturas_memoria"); // Métrica del proceso
    metricas.lecturas_memoria++; // Mantener métrica global
    
    return mem[offset / sizeof(int)];
}

void escribir_memoria_mejorado(int pid, int direccion_logica, int valor) {
    // 1. Traducir dirección lógica a física
    int direccion_fisica = traducir_direccion(pid, direccion_logica);
    if (direccion_fisica == -1) return;
    
    int marco = direccion_fisica / tamanio_pagina;
    
    // 2. Invalidar cache para este marco (write-through simplificado)
    for (int i = 0; i < list_size(cache); i++) {
        t_entrada_cache* entrada = list_get(cache, i);
        if (entrada->marco == marco) {
            entrada->valido = false;
            break;
        }
    }
    
    // 3. Escribir en memoria principal
    usleep(retardo_memoria); // Simular retardo de memoria
    
    int offset = direccion_fisica % tamanio_pagina;
    int* mem = (int*)(memoria_usuario + (marco * tamanio_pagina));
    mem[offset / sizeof(int)] = valor;
    incrementar_metrica_proceso(pid, "escrituras_memoria"); // Métrica del proceso
    metricas.escrituras_memoria++; // Mantener métrica global
    
    printf("Escritura: PID %d, Dir. Lógica %d -> Dir. Física %d, Valor %d\n", 
           pid, direccion_logica, direccion_fisica, valor);
}

t_list* crear_lista_instrucciones(char* path) {
    FILE* archivo = fopen(path, "r");
    if (!archivo) return NULL;
    t_list* instrucciones = list_create();
    char linea[100], palabra1[30];
    while (fgets(linea, sizeof(linea), archivo)) {
        t_instruccion* inst = malloc(sizeof(t_instruccion));
        sscanf(linea, "%s %u %u", palabra1, &inst->parametro1, &inst->parametro2);
        if (strcmp(palabra1, "NOOP") == 0) inst->operacion = NOOP;
        else if (strcmp(palabra1, "WRITE") == 0) inst->operacion = WRITE;
        else if (strcmp(palabra1, "READ") == 0) inst->operacion = READ;
        else if (strcmp(palabra1, "GOTO") == 0) inst->operacion = GOTO;
        else if (strcmp(palabra1, "IO") == 0) inst->operacion = IO;
        else if (strcmp(palabra1, "INIT_PROC") == 0) inst->operacion = INIT_PROC;
        else if (strcmp(palabra1, "DUMP_MEMORY") == 0) inst->operacion = DUMP_MEMORY;
        else if (strcmp(palabra1, "EXIT") == 0) inst->operacion = EXIT;
        else { free(inst); continue; }
        list_add(instrucciones, inst);
    }
    fclose(archivo);
    return instrucciones;
}

void* manejarCPU(void* arg) {
    int conexionCPU = *(int*)arg;
    uint8_t codop;

    while (codop != -1) {
        t_pedido_instruccion* recibido = recibir_pedido_instruccion(conexionCPU, &codop);
        if (!recibido) break;

        incrementar_metrica_proceso(recibido->pid, "instrucciones_solicitadas"); // Métrica del proceso
        metricas.instrucciones_solicitadas++; // Mantener métrica global

        pthread_mutex_lock(&mutex);
        for (int i = 0; i < list_size(lista_procesos_memoria); i++) {
            t_proceso_memoria* proceso_memoria = list_get(lista_procesos_memoria, i);
            if (proceso_memoria->pid == recibido->pid) {
                if (recibido->pc >= list_size(proceso_memoria->instrucciones)) {
                    printf("PC fuera de rango\n");
                    break;
                } else {
                    t_instruccion* instruccion = list_get(proceso_memoria->instrucciones, recibido->pc);
                    
                    // Log obligatorio para obtener instrucción
                    char* nombre_op = "";
                    switch(instruccion->operacion) {
                        case NOOP: nombre_op = "NOOP"; break;
                        case WRITE: nombre_op = "WRITE"; break;
                        case READ: nombre_op = "READ"; break;
                        case GOTO: nombre_op = "GOTO"; break;
                        case IO: nombre_op = "IO"; break;
                        case INIT_PROC: nombre_op = "INIT_PROC"; break;
                        case DUMP_MEMORY: nombre_op = "DUMP_MEMORY"; break;
                        case EXIT: nombre_op = "EXIT"; break;
                        default: nombre_op = "UNKNOWN"; break;
                    }
                    
                    // Log con logger global (necesitamos pasarlo como parámetro)
                    printf("## PID: %d - Obtener instrucción: %d - Instrucción: %s %u %u\n", 
                           recibido->pid, recibido->pc, nombre_op, instruccion->parametro1, instruccion->parametro2);
                    
                    enviar_instruccion(conexionCPU, instruccion->operacion, instruccion);
                }
                break;
            }
        }
        pthread_mutex_unlock(&mutex);
        free(recibido);
    }

    close(conexionCPU);
    return NULL;
}

void* aceptarCPUs(void* fd_escucha) {
    for (int i = 0; i < 3; i++) {
        int conexionCPU = aceptarCliente(*(int*)fd_escucha);
        printf("Conexión establecida con CPU: %d\n", conexionCPU);
        pthread_t hilo;
        int* fd = malloc(sizeof(int));
        *fd = conexionCPU;
        pthread_create(&hilo, NULL, manejarCPU, fd);
        pthread_detach(hilo);
    }
    return NULL;
}

void inicializar_swap(t_config* config) {
    char* path = config_get_string_value(config, "PATH_SWAP");
    int tam = config_get_int_value(config, "TAM_MEMORIA");
    
    // Crear directorio si no existe
    char dir[256]; 
    strcpy(dir, path);
    char* last = strrchr(dir, '/'); 
    if (last) { 
        *last = 0; 
        char cmd[300]; 
        snprintf(cmd, 300, "mkdir -p %s", dir); 
        system(cmd); 
    }
    
    // Crear archivo de swap
    int fd = open(path, O_CREAT | O_RDWR, 0666);
    if (fd < 0) {
        perror("Error creando swapfile.bin");
        exit(1);
    }
    
    if (ftruncate(fd, tam) != 0) {
        perror("Error estableciendo tamaño de swapfile.bin");
        close(fd);
        exit(1);
    }
    
    close(fd);
    printf("Swap inicializado: %s (%d bytes)\n", path, tam);
}

void escribir_en_swap(int pid, int pag, void* contenido, t_config* cfg) {
    printf("escribir_en_swap\n");
    char* path = config_get_string_value(cfg, "PATH_SWAP");
    int offset = list_size(tabla_swap) * tamanio_pagina;
    FILE* f = fopen(path, "r+b"); fseek(f, offset, SEEK_SET);
    fwrite(contenido, tamanio_pagina, 1, f); fclose(f);
    t_swap_entry* e = malloc(sizeof(t_swap_entry));
    e->pid = pid; e->pagina_logica = pag; e->offset_archivo = offset;
    printf("escribir_en_swap - list_add - PID: %d, Pagina: %d, Offset: %d\n", e->pid, e->pagina_logica, e->offset_archivo);
    list_add(tabla_swap, e);
    incrementar_metrica_proceso(pid, "bajadas_swap"); // Métrica del proceso
    metricas.bajadas_swap++; // Mantener métrica global
    printf("Página %d de PID %d guardada en SWAP (offset %d)\n", pag, pid, offset);
}

void leer_de_swap(int pid, int pag, void* destino, t_config* cfg) {
    char* path = config_get_string_value(cfg, "PATH_SWAP");
    int offset = -1;
    for (int i = 0; i < list_size(tabla_swap); i++) {
        t_swap_entry* e = list_get(tabla_swap, i);
        if (e->pid == pid && e->pagina_logica == pag) offset = e->offset_archivo;
    }
    if (offset == -1) return;
    FILE* f = fopen(path, "rb");
    fseek(f, offset, SEEK_SET);
    fread(destino, tamanio_pagina, 1, f);
    fclose(f);
    printf("Página %d de PID %d leída desde SWAP (offset %d)\n", pag, pid, offset);
}

void suspender_proceso(int pid, t_config* config) {
    pthread_mutex_lock(&mutex);
    for (int i = 0; i < list_size(lista_procesos_memoria); i++) {
        t_proceso_memoria* p = list_get(lista_procesos_memoria, i);
        if (p->pid == pid && !p->esta_suspendido) {
            // Guardar páginas en swap usando la tabla de páginas
            for (int j = 0; j < list_size(p->tabla_paginas); j++) {
                t_entrada_pagina* entrada = list_get(p->tabla_paginas, j);
                if (entrada->presente && entrada->marco_fisico != -1) {
                    void* origen = memoria_usuario + (entrada->marco_fisico * tamanio_pagina);
                    escribir_en_swap(pid, entrada->pagina_logica, origen, config);
                    
                    // Marcar el marco como libre y la página como no presente
                    tabla_marcos[entrada->marco_fisico] = -1;
                    entrada->presente = false;
                    entrada->marco_fisico = -1;
                }
            }
            p->esta_suspendido = true;
            printf("Proceso %d suspendido\n", pid);
            break;
        }
    }
    pthread_mutex_unlock(&mutex);
}

void desuspender_proceso(int pid, t_config* config) {
    pthread_mutex_lock(&mutex);
    for (int i = 0; i < list_size(lista_procesos_memoria); i++) {
        t_proceso_memoria* p = list_get(lista_procesos_memoria, i);
        if (p->pid == pid && p->esta_suspendido) {
            // Restaurar páginas desde swap a memoria
            for (int j = 0; j < list_size(p->tabla_paginas); j++) {
                t_entrada_pagina* entrada = list_get(p->tabla_paginas, j);
                
                // Asignar un nuevo marco libre
                int marco = asignar_marco_libre();
                if (marco != -1) {
                    void* destino = memoria_usuario + (marco * tamanio_pagina);
                    leer_de_swap(pid, entrada->pagina_logica, destino, config);
                    
                    entrada->marco_fisico = marco;
                    entrada->presente = true;
                    tabla_marcos[marco] = pid;
                }
            }
            p->esta_suspendido = false;
            printf("Proceso %d desuspendido\n", pid);
            break;
        }
    }
    pthread_mutex_unlock(&mutex);
}

// libera memoria de un proceso suspendido por IO por ej., y guarda su data en swap
void liberar_memoria_guardar_swap(int pid, t_config* config){
    pthread_mutex_lock(&mutex);

    // 1ero, guardo en swap
    for (int i = 0; i < list_size(lista_procesos_memoria); i++) {
        t_proceso_memoria* p = list_get(lista_procesos_memoria, i);
        if (p->pid == pid && !p->esta_suspendido) {
            for (int j = 0; j < p->cantidad_paginas; j++) {
                void* origen = memoria_usuario + (j * tamanio_pagina);
                escribir_en_swap(pid, j, origen, config);
            }
            p->esta_suspendido = true;
            metricas.procesos_suspendidos++;
            printf("Proceso %d suspendido\n", pid);
            break;
        }
    }
    
    // 2ndo, libero memoria


    pthread_mutex_unlock(&mutex);
}

void imprimir_metricas_proceso(int pid, t_log* logger) {
    t_proceso_memoria* proceso = obtener_proceso(pid);
    if (proceso) {
        // Log obligatorio de destrucción con métricas específicas del proceso
        log_info(logger, "## PID: %d - Proceso Destruido - Métricas - Acc.T.Pag: %d; Inst.Sol.: %d; SWAP: %d; Mem.Prin.: %d; Lec.Mem.: %d; Esc.Mem.: %d", 
                 pid, 
                 proceso->metricas.accesos_tabla_paginas,
                 proceso->metricas.instrucciones_solicitadas, 
                 proceso->metricas.bajadas_swap,
                 proceso->metricas.subidas_memoria_principal,
                 proceso->metricas.lecturas_memoria,
                 proceso->metricas.escrituras_memoria);
    }
}

void finalizar_proceso(int pid, t_log* logger) {
    pthread_mutex_lock(&mutex);
    
    // Imprimir métricas antes de finalizar el proceso
    imprimir_metricas_proceso(pid, logger);
    
    for (int i = 0; i < list_size(lista_procesos_memoria); i++) {
        t_proceso_memoria* proc = list_get(lista_procesos_memoria, i);
        if (proc->pid == pid) {
            // Liberar marcos ocupados por el proceso
            for (int j = 0; j < list_size(proc->tabla_paginas); j++) {
                t_entrada_pagina* entrada = list_get(proc->tabla_paginas, j);
                if (entrada->presente && entrada->marco_fisico != -1) {
                    tabla_marcos[entrada->marco_fisico] = -1; // Marcar como libre
                    log_info(logger, "Marco %d liberado del proceso %d", entrada->marco_fisico, pid);
                }
            }
            
            // Limpiar entradas de TLB del proceso
            int tlb_entries_removed = 0;
            for (int j = list_size(tlb) - 1; j >= 0; j--) {
                t_entrada_tlb* entrada_tlb = list_get(tlb, j);
                if (entrada_tlb->pid == pid) {
                    list_remove_and_destroy_element(tlb, j, free);
                    tlb_entries_removed++;
                }
            }
            log_info(logger, "%d entradas de TLB removidas para proceso %d", tlb_entries_removed, pid);
            
            // Liberar páginas en swap y marcar como libres
            int swap_entries_removed = 0;
            for (int j = list_size(tabla_swap) - 1; j >= 0; j--) {
                t_swap_entry* e = list_get(tabla_swap, j);
                if (e->pid == pid) {
                    log_info(logger, "Página %d del proceso %d liberada de SWAP (offset %d)", 
                            e->pagina_logica, pid, e->offset_archivo);
                    list_remove_and_destroy_element(tabla_swap, j, free);
                    swap_entries_removed++;
                }
            }
            log_info(logger, "%d entradas de SWAP liberadas para proceso %d", swap_entries_removed, pid);
            
            list_destroy_and_destroy_elements(proc->instrucciones, free);
            list_destroy_and_destroy_elements(proc->tabla_paginas, free);
            list_remove(lista_procesos_memoria, i);
            free(proc);
            
            log_info(logger, "Proceso %d finalizado y completamente liberado", pid);
            printf("Proceso %d finalizado y liberado\n", pid);
            break;
        }
    }
    pthread_mutex_unlock(&mutex);
}

void generar_memory_dump(int pid, t_config* config) {
    system("mkdir -p dump");
    time_t now = time(NULL);
    char filename[100];
    snprintf(filename, sizeof(filename), "dump/%d-%ld.dmp", pid, now);
    
    FILE* dump = fopen(filename, "w");
    if (dump != NULL) {
        fprintf(dump, "=== MEMORY DUMP PID %d ===\n", pid);
        fprintf(dump, "Timestamp: %ld\n", now);
        fprintf(dump, "Tamaño página: %d bytes\n", tamanio_pagina);
        
        pthread_mutex_lock(&mutex);
        for (int i = 0; i < list_size(lista_procesos_memoria); i++) {
            t_proceso_memoria* p = list_get(lista_procesos_memoria, i);
            if (p->pid == pid) {
                fprintf(dump, "Estado: %s\n", p->esta_suspendido ? "SUSPENDIDO" : "ACTIVO");
                fprintf(dump, "Páginas: %d\n", p->cantidad_paginas);
                fprintf(dump, "Instrucciones: %d\n", list_size(p->instrucciones));
                
                if (!p->esta_suspendido) {
                    fprintf(dump, "\n--- TABLA DE PÁGINAS ---\n");
                    for (int j = 0; j < list_size(p->tabla_paginas); j++) {
                        t_entrada_pagina* entrada = list_get(p->tabla_paginas, j);
                        fprintf(dump, "Página lógica %d -> Marco físico %d (Presente: %s)\n", 
                               entrada->pagina_logica, entrada->marco_fisico, 
                               entrada->presente ? "Sí" : "No");
                    }
                } else {
                    fprintf(dump, "\n--- PÁGINAS EN SWAP ---\n");
                    for (int j = 0; j < list_size(tabla_swap); j++) {
                        t_swap_entry* e = list_get(tabla_swap, j);
                        if (e->pid == pid) {
                            fprintf(dump, "Página %d: offset %d\n", e->pagina_logica, e->offset_archivo);
                        }
                    }
                }
                
                // Información de TLB
                fprintf(dump, "\n--- TLB ENTRIES ---\n");
                for (int j = 0; j < list_size(tlb); j++) {
                    t_entrada_tlb* entrada_tlb = list_get(tlb, j);
                    if (entrada_tlb->pid == pid) {
                        fprintf(dump, "PID %d, Página %d -> Marco %d\n", 
                               entrada_tlb->pid, entrada_tlb->pagina_logica, entrada_tlb->marco_fisico);
                    }
                }
                
                // Información de Cache
                fprintf(dump, "\n--- CACHE ENTRIES ---\n");
                for (int j = 0; j < list_size(cache); j++) {
                    t_entrada_cache* entrada_cache = list_get(cache, j);
                    if (entrada_cache->valido) {
                        fprintf(dump, "Marco %d en caché (Válido: %s)\n", 
                               entrada_cache->marco, entrada_cache->valido ? "Sí" : "No");
                    }
                }
                
                fprintf(dump, "\n--- MÉTRICAS DEL PROCESO ---\n");
                fprintf(dump, "Accesos a Tablas de Páginas: %d\n", p->metricas.accesos_tabla_paginas);
                fprintf(dump, "Instrucciones solicitadas: %d\n", p->metricas.instrucciones_solicitadas);
                fprintf(dump, "Bajadas a SWAP: %d\n", p->metricas.bajadas_swap);
                fprintf(dump, "Subidas a Memoria Principal: %d\n", p->metricas.subidas_memoria_principal);
                fprintf(dump, "Lecturas memoria: %d\n", p->metricas.lecturas_memoria);
                fprintf(dump, "Escrituras memoria: %d\n", p->metricas.escrituras_memoria);
                break;
            }
        }
        pthread_mutex_unlock(&mutex);
        
        fprintf(dump, "\n--- MÉTRICAS ---\n");
        fprintf(dump, "Accesos a Tablas de Páginas: %d\n", metricas.accesos_tabla_paginas);
        fprintf(dump, "Instrucciones solicitadas: %d\n", metricas.instrucciones_solicitadas);
        fprintf(dump, "Bajadas a SWAP: %d\n", metricas.bajadas_swap);
        fprintf(dump, "Subidas a Memoria Principal: %d\n", metricas.subidas_memoria_principal);
        fprintf(dump, "Lecturas memoria: %d\n", metricas.lecturas_memoria);
        fprintf(dump, "Escrituras memoria: %d\n", metricas.escrituras_memoria);
        
        fclose(dump);
        printf("Dump generado: %s\n", filename);
    }
}

int leer_memoria(int direccion_fisica) {
    if (direccion_fisica >= 0 && direccion_fisica < (cantidad_marcos * tamanio_pagina)) {
        int* mem = (int*)memoria_usuario;
        metricas.lecturas_memoria++;
        return mem[direccion_fisica / sizeof(int)];
    }
    return -1; // Error
}

void escribir_memoria(int direccion_fisica, int valor) {
    if (direccion_fisica >= 0 && direccion_fisica < (cantidad_marcos * tamanio_pagina)) {
        int* mem = (int*)memoria_usuario;
        mem[direccion_fisica / sizeof(int)] = valor;
        metricas.escrituras_memoria++;
    }
}

// Función para leer página completa
void* leer_pagina_completa(int direccion_fisica) {
    if (direccion_fisica >= 0 && direccion_fisica < (cantidad_marcos * tamanio_pagina)) {
        // La dirección debe ser el byte 0 de una página
        int marco = direccion_fisica / tamanio_pagina;
        int offset_en_marco = direccion_fisica % tamanio_pagina;
        
        if (offset_en_marco != 0) {
            printf("Error: La dirección física debe ser el byte 0 de una página\n");
            return NULL;
        }
        
        void* datos_pagina = malloc(tamanio_pagina);
        memcpy(datos_pagina, memoria_usuario + direccion_fisica, tamanio_pagina);
        return datos_pagina;
    }
    return NULL;
}

// Función para escribir página completa
bool escribir_pagina_completa(int direccion_fisica, void* datos) {
    if (direccion_fisica >= 0 && direccion_fisica < (cantidad_marcos * tamanio_pagina)) {
        // La dirección debe ser el byte 0 de una página
        int marco = direccion_fisica / tamanio_pagina;
        int offset_en_marco = direccion_fisica % tamanio_pagina;
        
        if (offset_en_marco != 0) {
            printf("Error: La dirección física debe ser el byte 0 de una página\n");
            return false;
        }
        
        memcpy(memoria_usuario + direccion_fisica, datos, tamanio_pagina);
        return true;
    }
    return false;
}

int main(int argc, char* argv[]) {
    saludar("memoria");
    t_log* logger = log_create("memoria.log", "Memoria", 1, LOG_LEVEL_INFO);
    if (argc < 2) {
        log_error(logger, "falta parametro para el archivo configuracion");
        return EXIT_FAILURE;
    }


    log_info(logger, "arg configuracion: %s", argv[1]);
    lista_procesos_memoria = list_create();
    tabla_swap = list_create();

    t_config* config;
    char* path = getcwd(NULL, 0);
    string_append(&path, "/");
    string_append(&path, argv[1]);
    log_info(logger, "archivo configuracion: %s", path);
    config = config_create(path);
    config_global = config; // Asignar config global
    
    tamanio_pagina = config_get_int_value(config, "TAM_PAGINA");
    cantidad_marcos = config_get_int_value(config, "CANTIDAD_MARCOS");
    memoria_usuario = malloc(tamanio_pagina * cantidad_marcos);
    
    // Inicializar nuevas estructuras
    entradas_tlb = config_get_int_value(config, "ENTRADAS_TLB");
    entradas_cache = config_get_int_value(config, "ENTRADAS_CACHE");
    algoritmo_tlb = config_get_string_value(config, "ALGORITMO_TLB");
    algoritmo_cache = config_get_string_value(config, "ALGORITMO_CACHE");
    retardo_memoria = config_get_int_value(config, "RETARDO_MEMORIA");
    retardo_swap = config_get_int_value(config, "RETARDO_SWAP");

    // Inicializar tabla de marcos (todos libres inicialmente)
    tabla_marcos = malloc(cantidad_marcos * sizeof(int));
    for (int i = 0; i < cantidad_marcos; i++) {
        tabla_marcos[i] = -1; // -1 significa marco libre
    }
    
    inicializar_tlb();
    inicializar_cache();
    inicializar_swap(config);
    free(path);
    

    // CPU
    char* puerto2 = config_get_string_value(config, "PUERTO2");
    printf("Abriendo puerto CPU: %s\n", puerto2);
    int conexionCPU = crearServidor(puerto2);
    pthread_t hiloCPU;
    pthread_create(&hiloCPU, NULL, aceptarCPUs, &conexionCPU);

    // KERNEL
    char* puerto1 = config_get_string_value(config, "PUERTO1");
    printf("Abriendo puerto Kernel: %s\n", puerto1);
    int conexionKernel = crearServidor(puerto1);
    conexionKernel = aceptarCliente(conexionKernel);
    log_info(logger, "## Kernel Conectado - FD: %d", conexionKernel);

    while (1) {
        int client_fd = conexionKernel;
        uint8_t op;
        recv(client_fd, &op, sizeof(uint8_t), 0);

        // --- INICIAR PROCESO: el Kernel envía PID y ruta del archivo de pseudocódigo ---
        if (op == INIT_PROC) {
            log_info(logger, "INIT_PROC: %d", op);
            int pid;
            recv(client_fd, &pid, sizeof(int), 0);

            uint32_t path_len;
            recv(client_fd, &path_len, sizeof(uint32_t), 0);
            char* path = malloc(path_len);
            recv(client_fd, path, path_len, 0);

            t_list* instrucciones = crear_lista_instrucciones(path);
            free(path);

            pthread_mutex_lock(&mutex);
            t_proceso_memoria* nuevo = malloc(sizeof(t_proceso_memoria));
            nuevo->pid = pid;
            nuevo->instrucciones = instrucciones;
            nuevo->tabla_paginas = list_create();
            nuevo->cantidad_paginas = 4; // Simulación
            nuevo->esta_suspendido = false;
            
            // Inicializar métricas del proceso
            nuevo->metricas.accesos_tabla_paginas = 0;
            nuevo->metricas.instrucciones_solicitadas = 0;
            nuevo->metricas.bajadas_swap = 0;
            nuevo->metricas.subidas_memoria_principal = 0;
            nuevo->metricas.lecturas_memoria = 0;
            nuevo->metricas.escrituras_memoria = 0;
            
            // Crear tabla de páginas inicial
            for (int i = 0; i < nuevo->cantidad_paginas; i++) {
                t_entrada_pagina* entrada = malloc(sizeof(t_entrada_pagina));
                entrada->pagina_logica = i;
                entrada->marco_fisico = asignar_marco_libre();
                entrada->presente = true;
                entrada->modificado = false;
                
                if (entrada->marco_fisico != -1) {
                    tabla_marcos[entrada->marco_fisico] = pid;
                }
                
                list_add(nuevo->tabla_paginas, entrada);
            }
            list_add(lista_procesos_memoria, nuevo);
            pthread_mutex_unlock(&mutex);

            // Log obligatorio de creación de proceso
            int tamanio_proceso = nuevo->cantidad_paginas * tamanio_pagina;
            log_info(logger, "## PID: %d - Proceso Creado - Tamaño: %d", pid, tamanio_proceso);

            t_generico* ok = crear_generico(0, 0, "OK");
            enviar_generico(client_fd, INIT_PROC, ok);
            destroy_generico(ok);
        }

        // --- SUSPENDER PROCESO: guarda páginas en swap ---
        else if (op == OP_SUSPENDER_PROCESO) {
            log_info(logger, "OP_SUSPENDER_PROCESO: %d", op);
            int pid;
            recv(client_fd, &pid, sizeof(int), 0);
            
            suspender_proceso(pid, config);

            t_generico* ok = crear_generico(0, 0, "OK");
            enviar_generico(client_fd, OP_SUSPENDER_PROCESO, ok);
            destroy_generico(ok);
        }

        // --- DESUSPENDER PROCESO: restaura páginas desde swap ---
        else if (op == OP_DESUSPENDER_PROCESO) {
            log_info(logger, "OP_DESUSPENDER_PROCESO: %d", op);
            int pid;
            recv(client_fd, &pid, sizeof(int), 0);
            
            desuspender_proceso(pid, config);

            t_generico* ok = crear_generico(0, 0, "OK");
            enviar_generico(client_fd, OP_DESUSPENDER_PROCESO, ok);
            destroy_generico(ok);
        }

        // --- FINALIZAR PROCESO: libera completamente el proceso ---
        else if (op == OP_FINALIZAR_PROCESO) {
            log_info(logger, "OP_FINALIZAR_PROCESO: %d", op);
            int pid;
            recv(client_fd, &pid, sizeof(int), 0);

            finalizar_proceso(pid, logger);

            t_generico* ok = crear_generico(0, 0, "OK");
            enviar_generico(client_fd, OP_FINALIZAR_PROCESO, ok);
            destroy_generico(ok);
        }

        // --- MEMORY DUMP: genera archivo con estado completo ---
        else if (op == OP_MEMORY_DUMP) {
            log_info(logger, "OP_MEMORY_DUMP: %d", op);
            int pid;
            recv(client_fd, &pid, sizeof(int), 0);

            // Log obligatorio para Memory Dump
            log_info(logger, "## PID: %d - Memory Dump solicitado", pid);

            generar_memory_dump(pid, config);

            t_generico* ok = crear_generico(0, 0, "Dump OK");
            enviar_generico(client_fd, OP_MEMORY_DUMP, ok);
            destroy_generico(ok);
        }

        // --- READ: CPU lee de memoria ---
        else if (op == OP_READ) {
            log_info(logger, "OP_READ: %d", op);
            int pid, direccion_logica;
            recv(client_fd, &pid, sizeof(int), 0);
            recv(client_fd, &direccion_logica, sizeof(int), 0);
            
            int valor = leer_memoria_mejorado(pid, direccion_logica);
            
            // Log obligatorio para lectura
            int direccion_fisica = traducir_direccion(pid, direccion_logica);
            printf("## PID: %d - Lectura - Dir. Física: %d - Tamaño: %d\n", pid, direccion_fisica, sizeof(int));
            
            t_generico* resp = crear_generico(valor, 0, "");
            enviar_generico(client_fd, OP_READ, resp);
            destroy_generico(resp);
        }

        // --- WRITE: CPU escribe en memoria ---
        else if (op == OP_WRITE) {
            log_info(logger, "OP_WRITE: %d", op);
            int pid, direccion_logica, valor;
            recv(client_fd, &pid, sizeof(int), 0);
            recv(client_fd, &direccion_logica, sizeof(int), 0);
            recv(client_fd, &valor, sizeof(int), 0);
            
            escribir_memoria_mejorado(pid, direccion_logica, valor);
            
            // Log obligatorio para escritura
            int direccion_fisica = traducir_direccion(pid, direccion_logica);
            printf("## PID: %d - Escritura - Dir. Física: %d - Tamaño: %d\n", pid, direccion_fisica, sizeof(int));
            
            t_generico* ok = crear_generico(0, 0, "OK");
            enviar_generico(client_fd, OP_WRITE, ok);
            destroy_generico(ok);
        }

        // --- READ PAGE: Leer página completa ---
        else if (op == OP_READ_PAGE) {
            int direccion_fisica;
            recv(client_fd, &direccion_fisica, sizeof(int), 0);
            
            void* datos_pagina = leer_pagina_completa(direccion_fisica);
            if (datos_pagina) {
                send(client_fd, datos_pagina, tamanio_pagina, 0);
                free(datos_pagina);
            } else {
                // Enviar página vacía en caso de error
                void* pagina_vacia = calloc(1, tamanio_pagina);
                send(client_fd, pagina_vacia, tamanio_pagina, 0);
                free(pagina_vacia);
            }
        }

        // --- WRITE PAGE: Escribir página completa ---
        else if (op == OP_WRITE_PAGE) {
            int direccion_fisica;
            recv(client_fd, &direccion_fisica, sizeof(int), 0);
            
            void* datos_pagina = malloc(tamanio_pagina);
            recv(client_fd, datos_pagina, tamanio_pagina, 0);
            
            bool resultado = escribir_pagina_completa(direccion_fisica, datos_pagina);
            free(datos_pagina);
            
            t_generico* resp = crear_generico(resultado ? 0 : -1, 0, resultado ? "OK" : "ERROR");
            enviar_generico(client_fd, OP_WRITE_PAGE, resp);
            destroy_generico(resp);
        }

        else if (op == OP_GET_INSTRUCTIONS) {
            log_info(logger, "OP_GET_INSTRUCTIONS: %d", op);
            const char* instrucciones[] = {"read", "WRITE", "IO", "HANDSHAKE", "FIN"};
            int count = sizeof(instrucciones) / sizeof(instrucciones[0]);
            char lista[1024] = {0};
            for (int i = 0; i < count; i++) {
                strcat(lista, instrucciones[i]);
                if (i < count - 1) strcat(lista, ";");
            }
            t_generico* resp_ins = crear_generico(0, 0, lista);
            enviar_generico(client_fd, OP_GET_INSTRUCTIONS, resp_ins);
            destroy_generico(resp_ins);
        }

        else if (op == OP_GET_FREE_SPACE) {
            log_info(logger, "OP_GET_FREE_SPACE: %d", op);
            char espacio_libre[50];
            snprintf(espacio_libre, 50, "%d", cantidad_marcos * tamanio_pagina - (metricas.lecturas_memoria + metricas.escrituras_memoria) * sizeof(int));
            t_generico* resp_free = crear_generico(0, 0, espacio_libre);
            enviar_generico(client_fd, OP_GET_FREE_SPACE, resp_free);
            destroy_generico(resp_free);
        }

        // Plan. a corto plazo. 
        // Se va de memoria y pasa a swap
        else if (op == OP_DESALOJO){
            log_info(logger, "OP_DESALOJO: %d", op);

            int pid;
            recv(client_fd, &pid, sizeof(int), 0);
            liberar_memoria_guardar_swap(pid, config);

            t_generico* ok = crear_generico(0, 0, "OK");
            enviar_generico(client_fd, OP_DESALOJO, ok);
            destroy_generico(ok);
        }

        destroy_generico(recibir_generico(client_fd, &op));
        close(client_fd);
    }

    // Cleanup
    free(memoria_usuario);
    free(tabla_marcos);
    list_destroy_and_destroy_elements(lista_procesos_memoria, free);
    list_destroy_and_destroy_elements(tabla_swap, free);
    list_destroy_and_destroy_elements(tlb, free);
    
    // Limpiar cache con sus datos
    for (int i = 0; i < list_size(cache); i++) {
        t_entrada_cache* entrada = list_get(cache, i);
        if (entrada->datos) free(entrada->datos);
        free(entrada);
    }
    list_destroy(cache);
    
    config_destroy(config);
    log_destroy(logger);
    return 0;
}