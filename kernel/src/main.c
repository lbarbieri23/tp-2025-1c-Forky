#include <utils/hello.h>
#include "../../utils/src/utils/funcionesComunes.h"
#include <utils/tads.h>
#include <commons/log.h>
#include <commons/config.h>
#include <commons/string.h>
#include <readline/readline.h>
#include <pthread.h>
#include <commons/collections/list.h>
#include <unistd.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <netdb.h>
#include <sys/socket.h>
#include <errno.h>
#include <stdbool.h>

// Códigos de operación
#define INIT_PROC           5
#define OP_GET_INSTRUCTIONS 11
#define OP_DISPATCH         13
#define OP_IO_REQUEST       20
#define OP_IO_COMPLETE      21
#define OP_GET_FREE_SPACE   12
#define OP_EXIT             22
#define OP_SUSPEND          30
#define OP_HANDSHAKE        10
#define OP_IO_GET_WORK      23
#define OP_IO_DISCONNECT    24 
#define OP_DESALOJO         26  // Solicitar desalojo de proceso

#define KERNEL_CONFIG_PATH "kernel.config"

// Estructura para pasar datos a cada hilo de CPU
typedef struct {
    int fd_cpu;
    int id_cpu;
    t_log* logger;
    t_config* config;
    int fd_mem;
} t_datos_hilo_cpu;



// Mutexes para proteger las colas compartidas
pthread_mutex_t mutex_cola_new;
pthread_mutex_t mutex_cola_ready;
pthread_mutex_t mutex_cola_block;
pthread_mutex_t mutex_cola_susp_blocked;
pthread_mutex_t mutex_cola_susp_ready;
pthread_mutex_t mutex_lista_bloqueos;

// Variables globales para acceso desde hilos
t_log* logger_global;
t_config* config_global;
int fd_mem_global;

// Variables de configuración globales para planificación
char* algoritmo_corto_plazo_global;
double alfa_global;
int estimacion_inicial_global;

// Estructura para rastrear procesos en ejecución por CPU
typedef struct {
    int id_cpu;
    uint32_t pid_ejecutando;  // PID del proceso actualmente ejecutando (0 = libre)
    t_pcb* pcb_ejecutando;    // Puntero al PCB ejecutando
    bool cpu_libre;           // Flag para saber si la CPU está libre
} t_cpu_estado;

// Lista de estados de CPUs y su mutex
t_list* estados_cpus;
pthread_mutex_t mutex_estados_cpus;

t_list* cola_new;
t_list* cola_ready;
t_list* cola_block;
t_list* cola_susp_blocked;
t_list* cola_susp_ready;

// Declaraciones para limite de Hilos de CPU simultaneos
static const int MAX_CPUS = 8;
int hilos_cpu_activos = 0;
pthread_mutex_t mutex_hilos_cpu;

//Funcion Handshake para administrar CPUs concurrentes
int id_cpu;
int aceptarClienteConHandshake(int fd_escucha, int* id_cpu) {
    //accept
    int fd_conexion = accept(fd_escucha, NULL, NULL);
    //printf("Conexión establecida en puerto %s\n", puerto);

    //Handshake
    size_t bytes;
    int32_t handshake;
    int32_t resultOk = 0;
    int32_t resultError = -1;

    bytes = recv(fd_conexion, &handshake, sizeof(int32_t), MSG_WAITALL);
    if (bytes == -1) {
        printf("Error al enviar el handshake\n");
        close(fd_conexion);
        return -1;  //Terminar
    }
    if (handshake >= 1 && handshake <= 32) // Imagino que no vamos a usar más de 32 CPUs
    {
        bytes = send(fd_conexion, &resultOk, sizeof(int32_t), 0);
        printf("Conexión exitosa con handshake %d\n", handshake);
        *id_cpu = handshake;
    } else {
        bytes = send(fd_conexion, &resultError, sizeof(int32_t), 0);
        printf("Conexión fallida u.u\n");
    }

    return fd_conexion;
}

// Estructura auxiliar para manejar tiempo de bloqueo
typedef struct {
    t_pcb* pcb;
    time_t tiempo_bloqueo;
} t_bloqueo;

// Estructuras para administración de dispositivos I/O
typedef struct {
    char* nombre_dispositivo;
    t_list* cola_espera;        // Cola de PCBs esperando este dispositivo
    t_list* procesos_en_io;     // PCBs actualmente haciendo I/O en este dispositivo
} t_dispositivo_io;

t_list* lista_bloqueos; // Lista auxiliar para manejar tiempos de bloqueo
t_list* dispositivos_io; // Lista de dispositivos I/O conectados
pthread_mutex_t mutex_dispositivos_io;

static int pid_buscado;

// Predicado para remover PCB bloqueado por PID
bool pcb_tiene_pid(void* elemento) {
    t_pcb* pcb = (t_pcb*)elemento;
    return pcb->pid == pid_buscado;
}

// Leer tiempo de suspensión desde config (si existe)
    int TIEMPO_SUSPENSION;

// Función para suspender procesos bloqueados demasiado tiempo
t_list* mover_a_susp_blocked(t_list* cola_block, t_list* cola_susp_blocked, t_list* lista_bloqueos, t_log* logger) {
    time_t ahora = time(NULL);
    int tiempo_suspension = config_get_int_value(config_global, "TIEMPO_SUSPENSION");
    
    for (int i = 0; i < list_size(lista_bloqueos); i++) {
        t_bloqueo* b = list_get(lista_bloqueos, i);
        if (difftime(ahora, b->tiempo_bloqueo) * 1000 >= tiempo_suspension) {
            // Mover PCB de BLOCKED a SUSP_BLOCKED
            t_pcb* pcb = b->pcb;
            list_remove_by_condition(cola_block, (void*)pcb_tiene_pid);
            list_add(cola_susp_blocked, pcb);
            log_info(logger, "PID %d: BLOCKED -> SUSP_BLOCKED (timeout)", pcb->pid);
            // Notificar a Memoria la suspensión
            t_generico* gen_suspend = crear_generico(pcb->pid, 0, "");
            if (enviar_generico(fd_mem_global, OP_SUSPEND, gen_suspend) < 0) {
                log_error(logger, "Fallo al notificar suspensión a Memoria para PID %d", pcb->pid);
            } else {
                log_info(logger, "Notificada suspensión a Memoria para PID %d", pcb->pid);
            }
            destroy_generico(gen_suspend);
            list_remove(lista_bloqueos, i);
            free(b);
            i--; // Ajustar índice tras eliminar
        }
    }
    return cola_susp_blocked;
}

// ===== FUNCIONES AUXILIARES PARA MANEJO DE HILOS =====

//Funcion Handshake para administrar IOs
int conexionesIO[4];
void* aceptarIOs(void* arg){
    int fd = *(int*)arg;
    int counter = 0;
    while (counter <= 4){
        int fd_conexion = accept(fd, NULL, NULL);
        char handshake[10];
        int32_t resultOk = 0;
        int32_t resultError = -1;
        int bytes = recv(fd_conexion, handshake, sizeof("DISCO"), MSG_WAITALL);

        if (bytes == -1) {
            send(fd_conexion, &resultError, sizeof(int32_t), 0);
            printf("Error al enviar el handshake\n");
            close(fd_conexion);
        }else{
            bytes = send(fd_conexion, &resultOk, sizeof(int32_t), 0);
            pthread_mutex_lock(&mutex_dispositivos_io);
            list_add(dispositivos_io, handshake);
            conexionesIO[counter] = fd_conexion;
            pthread_mutex_unlock(&mutex_dispositivos_io);
        }
        counter++;   
    }
}

// Función para inicializar todos los mutexes
void inicializar_mutexes() {
    pthread_mutex_init(&mutex_cola_new, NULL);
    pthread_mutex_init(&mutex_cola_ready, NULL);
    pthread_mutex_init(&mutex_cola_block, NULL);
    pthread_mutex_init(&mutex_cola_susp_blocked, NULL);
    pthread_mutex_init(&mutex_cola_susp_ready, NULL);
    pthread_mutex_init(&mutex_lista_bloqueos, NULL);
    pthread_mutex_init(&mutex_dispositivos_io, NULL);
    pthread_mutex_init(&mutex_estados_cpus, NULL);
    pthread_mutex_init(&mutex_hilos_cpu, NULL);
}

// Función para destruir todos los mutexes
void destruir_mutexes() {
    pthread_mutex_destroy(&mutex_cola_new);
    pthread_mutex_destroy(&mutex_cola_ready);
    pthread_mutex_destroy(&mutex_cola_block);
    pthread_mutex_destroy(&mutex_cola_susp_blocked);
    pthread_mutex_destroy(&mutex_cola_susp_ready);
    pthread_mutex_destroy(&mutex_lista_bloqueos);
    pthread_mutex_destroy(&mutex_dispositivos_io);
    pthread_mutex_destroy(&mutex_estados_cpus);
    pthread_mutex_destroy(&mutex_hilos_cpu);
}

// Función para crear la estructura de datos del hilo
t_datos_hilo_cpu* crear_datos_hilo(int fd_cpu, int id_cpu, t_log* logger, t_config* config, int fd_mem) {
    t_datos_hilo_cpu* datos = malloc(sizeof(t_datos_hilo_cpu));
    if (!datos) {
        log_error(logger, "Error al reservar memoria para datos del hilo CPU %d", id_cpu);
        return NULL;
    }
    
    datos->fd_cpu = fd_cpu;
    datos->id_cpu = id_cpu;
    datos->logger = logger;
    datos->config = config;
    datos->fd_mem = fd_mem;
    
    log_info(logger, "Datos del hilo creados para CPU %d (fd: %d)", id_cpu, fd_cpu);
    return datos;
}

// Función para liberar la estructura de datos del hilo
void liberar_datos_hilo(t_datos_hilo_cpu* datos) {
    if (datos) {
        log_info(datos->logger, "Liberando datos del hilo CPU %d", datos->id_cpu);
        free(datos);
    }
}

// ===== FUNCIONES PRINCIPALES DE HILOS =====

// Función worker que maneja cada CPU en su propio hilo
void* atender_cpu(void* arg) {
    t_datos_hilo_cpu* datos = (t_datos_hilo_cpu*)arg;
    
    log_info(datos->logger, "Iniciando hilo para CPU %d (fd: %d)", datos->id_cpu, datos->fd_cpu);
    
    while (1) {
        uint8_t cpu_op;
        t_generico* cpu_gen = recibir_generico(datos->fd_cpu, &cpu_op);
        
        if (!cpu_gen) {
            log_error(datos->logger, "Fallo al recibir datos de CPU %d - Cerrando hilo", datos->id_cpu);
            break;
        }
        
        // LOG: Syscall recibida
        if (cpu_op == OP_IO_REQUEST) {
            log_info(datos->logger, "## (%d) - Solicitó syscall: IO", cpu_gen->data1);
        }
        else if (cpu_op == INIT_PROC) {
            // Inyección de nuevo proceso
            t_pcb* new_pcb = malloc(sizeof(t_pcb));
            if (!new_pcb) {
                log_error(datos->logger, "Fallo al reservar memoria para PCB en CPU %d", datos->id_cpu);
                destroy_generico(cpu_gen);
                continue;
            }
            new_pcb->pid = cpu_gen->data1;
            new_pcb->pc  = cpu_gen->data2;
            
            // Extraer tamaño del string_generico
            new_pcb->tamanio = atoi(cpu_gen->str_generico);
            
            // Inicializar campos de planificación
            inicializar_planificacion_pcb(new_pcb, estimacion_inicial_global);
            
            // LOG: Creación de proceso
            log_info(datos->logger, "## (%d) Se crea el proceso - Estado: NEW", new_pcb->pid);
            // Acceso seguro a cola_new
            pthread_mutex_lock(&mutex_cola_new);
            list_add(cola_new, new_pcb);
            pthread_mutex_unlock(&mutex_cola_new);
            
            log_info(datos->logger, "PID %d: NEW_QUEUE <- NEW (inyección desde CPU %d)", new_pcb->pid, datos->id_cpu);
        }
        else if (cpu_op == OP_DISPATCH) {
            // Despacho de PCB a CPU
            pthread_mutex_lock(&mutex_cola_ready);
            if (!list_is_empty(cola_ready)) {
                // Seleccionar PCB según algoritmo de planificación
                int indice_seleccionado = seleccionar_pcb_por_algoritmo(cola_ready);
                if (indice_seleccionado >= 0) {
                    t_pcb* pcb = list_remove(cola_ready, indice_seleccionado);
                    pthread_mutex_unlock(&mutex_cola_ready);
                    
                    // Marcar tiempo de inicio de ejecución y CPU ocupada
                    pcb->tiempo_inicio_ejecucion = time(NULL);
                    pcb->en_ejecucion = true;
                    marcar_cpu_ocupada(datos->id_cpu, pcb->pid, pcb);
                    
                    t_generico* dispatch_gen = crear_generico(pcb->pid, pcb->pc, "0");
                    if (enviar_generico(datos->fd_cpu, OP_DISPATCH, dispatch_gen) < 0) {
                        log_error(datos->logger, "Fallo al enviar PCB a CPU %d (dispatch) para PID %d", datos->id_cpu, pcb->pid);
                        destroy_generico(dispatch_gen);
                        marcar_cpu_libre(datos->id_cpu);
                        free(pcb);
                        destroy_generico(cpu_gen);
                        continue;
                    }
                    destroy_generico(dispatch_gen);
                    
                    // Logging con información de planificación
                    if (strcmp(algoritmo_corto_plazo_global, "SRT") == 0) {
                        log_info(datos->logger, "PID %d: READY -> EXEC (CPU %d, %s, tiempo restante: %.2f)", 
                                 pcb->pid, datos->id_cpu, algoritmo_corto_plazo_global, pcb->tiempo_restante);
                    } else if (strcmp(algoritmo_corto_plazo_global, "SJF") == 0) {
                        log_info(datos->logger, "PID %d: READY -> EXEC (CPU %d, %s, tiempo estimado: %.2f)", 
                                 pcb->pid, datos->id_cpu, algoritmo_corto_plazo_global, pcb->tiempo_estimado);
                    } else {
                        log_info(datos->logger, "PID %d: READY -> EXEC (CPU %d, %s)", 
                                 pcb->pid, datos->id_cpu, algoritmo_corto_plazo_global);
                    }
                    free(pcb);
                } else {
                    pthread_mutex_unlock(&mutex_cola_ready);
                }
            } else {
                pthread_mutex_unlock(&mutex_cola_ready);
                log_info(datos->logger, "CPU %d solicitó dispatch pero no hay procesos en READY", datos->id_cpu);
            }
        }
        else if (cpu_op == OP_EXIT) {
            // Finalización de proceso
            uint32_t pid_exit = cpu_gen->data1;
            t_pcb* pcb = NULL;
            
            // Marcar CPU como libre
            marcar_cpu_libre(datos->id_cpu);
            
            // Buscar y eliminar el PCB de todas las colas posibles (con acceso sincronizado)
            pid_buscado = pid_exit;
            
            pthread_mutex_lock(&mutex_cola_ready);
            pcb = list_remove_by_condition(cola_ready, pcb_tiene_pid);
            pthread_mutex_unlock(&mutex_cola_ready);
            
            if (!pcb) {
                pthread_mutex_lock(&mutex_cola_block);
                pcb = list_remove_by_condition(cola_block, pcb_tiene_pid);
                pthread_mutex_unlock(&mutex_cola_block);
            }
            if (!pcb) {
                pthread_mutex_lock(&mutex_cola_susp_blocked);
                pcb = list_remove_by_condition(cola_susp_blocked, pcb_tiene_pid);
                pthread_mutex_unlock(&mutex_cola_susp_blocked);
            }
            if (!pcb) {
                pthread_mutex_lock(&mutex_cola_susp_ready);
                pcb = list_remove_by_condition(cola_susp_ready, pcb_tiene_pid);
                pthread_mutex_unlock(&mutex_cola_susp_ready);
            }
            if (!pcb) {
                pthread_mutex_lock(&mutex_cola_new);
                pcb = list_remove_by_condition(cola_new, pcb_tiene_pid);
                pthread_mutex_unlock(&mutex_cola_new);
            }
            
            // Eliminar t_bloqueo asociado si existe
            pthread_mutex_lock(&mutex_lista_bloqueos);
            for (int i = 0; i < list_size(lista_bloqueos); i++) {
                t_bloqueo* b = list_get(lista_bloqueos, i);
                if (b->pcb->pid == pid_exit) {
                    list_remove(lista_bloqueos, i);
                    free(b);
                    break;
                }
            }
            pthread_mutex_unlock(&mutex_lista_bloqueos);
            
            // Notificar a Memoria la finalización del proceso
            t_generico* gen_exit = crear_generico(pid_exit, 0, "");
            if (enviar_generico(datos->fd_mem, OP_EXIT, gen_exit) < 0) {
                log_error(datos->logger, "Fallo al notificar EXIT a Memoria para PID %d desde CPU %d", pid_exit, datos->id_cpu);
            } else {
                log_info(datos->logger, "Notificado EXIT a Memoria para PID %d desde CPU %d", pid_exit, datos->id_cpu);
            }
            destroy_generico(gen_exit);
            
            // Actualizar estimaciones en el PCB antes de liberarlo
            if (pcb) {
                actualizar_tiempo_ejecucion(pcb);
                actualizar_estimacion(pcb, alfa_global);
                log_info(datos->logger, "PID %d: Estimación actualizada - Tiempo real: %d, Nueva estimación: %.2f", 
                         pid_exit, pcb->tiempo_ejecucion_acumulado, pcb->tiempo_estimado);
                
                // LOG: Fin de proceso
                log_info(datos->logger, "## (%d) - Finaliza el proceso", pid_exit);
                // LOG: Métricas de estado (ejemplo, debes adaptar a tu estructura)
                // Supón que tienes funciones get_metric_count(pcb, "NEW") y get_metric_time(pcb, "NEW")
                log_info(datos->logger, "## (%d) - Métricas de estado: NEW (%d) (%d), READY (%d) (%d)",
                    pid_exit,
                    get_metric_count(pcb, "NEW"), get_metric_time(pcb, "NEW"),
                    get_metric_count(pcb, "READY"), get_metric_time(pcb, "READY")
                    // ... otros estados ...
                );
                // Liberar recursos del PCB
                if (pcb->metricas_estado) list_destroy_and_destroy_elements(pcb->metricas_estado, free);
                if (pcb->metricas_tiempo) list_destroy_and_destroy_elements(pcb->metricas_tiempo, free);
                free(pcb);
                log_info(datos->logger, "PID %d: EXEC -> EXIT (finalización desde CPU %d y recursos liberados)", pid_exit, datos->id_cpu);
            } else {
                log_warning(datos->logger, "Se recibió OP_EXIT para PID %d desde CPU %d, pero no se encontró el PCB en ninguna cola", pid_exit, datos->id_cpu);
            }
        }
        
        destroy_generico(cpu_gen);
    }
    
    // Cleanup del hilo
    close(datos->fd_cpu);
    log_info(datos->logger, "Cerrando hilo para CPU %d", datos->id_cpu);
    liberar_datos_hilo(datos);
    pthread_mutex_lock(&mutex_hilos_cpu);
    hilos_cpu_activos--;
    pthread_mutex_unlock(&mutex_hilos_cpu);
    return NULL;
}

// Función para crear un hilo de CPU
pthread_t crear_hilo_cpu(int fd_cpu, int id_cpu, t_log* logger, t_config* config, int fd_mem) {
    pthread_t hilo_cpu;
    pthread_mutex_lock(&mutex_hilos_cpu);
    if (hilos_cpu_activos < MAX_CPUS) {
        // Crear datos para el hilo
        t_datos_hilo_cpu* datos = crear_datos_hilo(fd_cpu, id_cpu, logger, config, fd_mem);
        if (!datos) {
            pthread_mutex_unlock(&mutex_hilos_cpu);
            close(fd_cpu);
            return 0;
        }
        
        // Crear el hilo
        int resultado = pthread_create(&hilo_cpu, NULL, atender_cpu, datos);
        if (resultado != 0) {
            liberar_datos_hilo(datos);
            pthread_mutex_unlock(&mutex_hilos_cpu);
            close(fd_cpu);
            return 0;
        }
        
        // Hacer el hilo detached para que se limpie automáticamente
        pthread_detach(hilo_cpu);
        hilos_cpu_activos++;
        pthread_mutex_unlock(&mutex_hilos_cpu);
        log_info(logger, "Hilo creado exitosamente para CPU %d", id_cpu);
        
        return hilo_cpu;
    } else {
        pthread_mutex_unlock(&mutex_hilos_cpu);
        close(fd_cpu);
        return 0;
    }
}

// ===== FUNCIONES AUXILIARES PARA MANEJO DE ESTADOS DE CPU =====

// Crear estado inicial para una CPU
t_cpu_estado* crear_estado_cpu(int id_cpu) {
    t_cpu_estado* estado = malloc(sizeof(t_cpu_estado));
    if (!estado) return NULL;
    
    estado->id_cpu = id_cpu;
    estado->pid_ejecutando = 0;
    estado->pcb_ejecutando = NULL;
    estado->cpu_libre = true;
    
    return estado;
}

// Buscar estado de CPU por ID
t_cpu_estado* buscar_estado_cpu(int id_cpu) {
    pthread_mutex_lock(&mutex_estados_cpus);
    for (int i = 0; i < list_size(estados_cpus); i++) {
        t_cpu_estado* estado = list_get(estados_cpus, i);
        if (estado->id_cpu == id_cpu) {
            pthread_mutex_unlock(&mutex_estados_cpus);
            return estado;
        }
    }
    pthread_mutex_unlock(&mutex_estados_cpus);
    return NULL;
}

// Marcar CPU como ocupada
void marcar_cpu_ocupada(int id_cpu, uint32_t pid, t_pcb* pcb) {
    t_cpu_estado* estado = buscar_estado_cpu(id_cpu);
    if (estado) {
        pthread_mutex_lock(&mutex_estados_cpus);
        estado->pid_ejecutando = pid;
        estado->pcb_ejecutando = pcb;
        estado->cpu_libre = false;
        pthread_mutex_unlock(&mutex_estados_cpus);
        log_info(logger_global, "CPU %d marcada como ocupada por PID %d", id_cpu, pid);
    }
}

// Marcar CPU como libre
void marcar_cpu_libre(int id_cpu) {
    t_cpu_estado* estado = buscar_estado_cpu(id_cpu);
    if (estado) {
        pthread_mutex_lock(&mutex_estados_cpus);
        uint32_t pid_anterior = estado->pid_ejecutando;
        estado->pid_ejecutando = 0;
        estado->pcb_ejecutando = NULL;
        estado->cpu_libre = true;
        pthread_mutex_unlock(&mutex_estados_cpus);
        log_info(logger_global, "CPU %d liberada (anteriormente PID %d)", id_cpu, pid_anterior);
    }
}

// Registrar nueva CPU en el sistema
void registrar_cpu(int id_cpu) {
    t_cpu_estado* estado = crear_estado_cpu(id_cpu);
    if (estado) {
        pthread_mutex_lock(&mutex_estados_cpus);
        list_add(estados_cpus, estado);
        pthread_mutex_unlock(&mutex_estados_cpus);
        log_info(logger_global, "CPU %d registrada en el sistema", id_cpu);
    }
}

// ===== FUNCIONES AUXILIARES PARA PLANIFICACIÓN =====

// Inicializar campos de planificación en un PCB
void inicializar_planificacion_pcb(t_pcb* pcb, int estimacion_inicial) {
    pcb->tiempo_estimado = (double)estimacion_inicial;
    pcb->tiempo_restante = (double)estimacion_inicial;
    pcb->tiempo_inicio_ejecucion = 0;
    pcb->tiempo_real_anterior = 0;
    pcb->tiempo_ejecucion_acumulado = 0;
    pcb->en_ejecucion = false;
}

// Buscar PCB por PID en todas las colas (función auxiliar)
t_pcb* buscar_pcb_por_pid(uint32_t pid) {
    t_pcb* pcb = NULL;
    
    // Buscar en cola_ready
    pthread_mutex_lock(&mutex_cola_ready);
    for (int i = 0; i < list_size(cola_ready); i++) {
        t_pcb* pcb_temp = list_get(cola_ready, i);
        if (pcb_temp->pid == pid) {
            pcb = pcb_temp;
            pthread_mutex_unlock(&mutex_cola_ready);
            return pcb;
        }
    }
    pthread_mutex_unlock(&mutex_cola_ready);
    
    // Buscar en cola_block
    pthread_mutex_lock(&mutex_cola_block);
    for (int i = 0; i < list_size(cola_block); i++) {
        t_pcb* pcb_temp = list_get(cola_block, i);
        if (pcb_temp->pid == pid) {
            pcb = pcb_temp;
            pthread_mutex_unlock(&mutex_cola_block);
            return pcb;
        }
    }
    pthread_mutex_unlock(&mutex_cola_block);
    
    // Buscar en otras colas si es necesario
    // Para I/O, el proceso podría estar en cualquier estado
    return NULL;
}

// Actualizar tiempo de ejecución cuando el proceso deja de ejecutar
void actualizar_tiempo_ejecucion(t_pcb* pcb) {
    if (pcb->en_ejecucion && pcb->tiempo_inicio_ejecucion > 0) {
        time_t tiempo_actual = time(NULL);
        int tiempo_ejecutado = (int)difftime(tiempo_actual, pcb->tiempo_inicio_ejecucion);
        pcb->tiempo_ejecucion_acumulado += tiempo_ejecutado;
        
        // Para SRT, actualizar tiempo restante
        if (strcmp(algoritmo_corto_plazo_global, "SRT") == 0) {
            pcb->tiempo_restante -= tiempo_ejecutado;
            if (pcb->tiempo_restante < 0) pcb->tiempo_restante = 0;
        }
        
        pcb->en_ejecucion = false;
        pcb->tiempo_inicio_ejecucion = 0;
    }
}

// Actualizar estimación usando fórmula exponencial (cuando el proceso termina)
void actualizar_estimacion(t_pcb* pcb, double alfa) {
    if (pcb->tiempo_ejecucion_acumulado > 0) {
        pcb->tiempo_estimado = alfa * pcb->tiempo_ejecucion_acumulado + (1.0 - alfa) * pcb->tiempo_estimado;
        pcb->tiempo_restante = pcb->tiempo_estimado;
        pcb->tiempo_real_anterior = pcb->tiempo_ejecucion_acumulado;
    }
}



// Seleccionar PCB según algoritmo de planificación de corto plazo
int seleccionar_pcb_por_algoritmo(t_list* cola_ready) {
    if (list_is_empty(cola_ready)) return -1;
    
    if (strcmp(algoritmo_corto_plazo_global, "FIFO") == 0) {
        return 0; // Siempre el primero
    }
    else if (strcmp(algoritmo_corto_plazo_global, "SJF") == 0 || 
             strcmp(algoritmo_corto_plazo_global, "SRT") == 0) {
        // Buscar el proceso con menor tiempo estimado (SJF) o tiempo restante (SRT)
        int indice_min = 0;
        double tiempo_min = -1;
        
        for (int i = 0; i < list_size(cola_ready); i++) {
            t_pcb* pcb = list_get(cola_ready, i);
            double tiempo_comparar;
            if (strcmp(algoritmo_corto_plazo_global, "SJF") == 0) {
                tiempo_comparar = pcb->tiempo_estimado;
            } else { // SRT
                tiempo_comparar = pcb->tiempo_restante;
            }
            
            if (tiempo_min < 0 || tiempo_comparar < tiempo_min) {
                tiempo_min = tiempo_comparar;
                indice_min = i;
            }
        }
        return indice_min;
    }
    
    return 0; // Default FIFO
}

// Verificar si hay que hacer preemption (solo para SRT)
void verificar_preemption_srt() {
    if (strcmp(algoritmo_corto_plazo_global, "SRT") != 0) return;
    
    pthread_mutex_lock(&mutex_cola_ready);
    if (list_is_empty(cola_ready)) {
        pthread_mutex_unlock(&mutex_cola_ready);
        return;
    }
    
    // Encontrar el proceso con menor tiempo restante en READY
    t_pcb* mejor_candidato = NULL;
    double menor_tiempo_ready = -1;
    
    for (int i = 0; i < list_size(cola_ready); i++) {
        t_pcb* pcb = list_get(cola_ready, i);
        if (menor_tiempo_ready < 0 || pcb->tiempo_restante < menor_tiempo_ready) {
            menor_tiempo_ready = pcb->tiempo_restante;
            mejor_candidato = pcb;
        }
    }
    pthread_mutex_unlock(&mutex_cola_ready);
    
    if (!mejor_candidato) return;
    
    // Verificar si alguna CPU está ejecutando un proceso con mayor tiempo restante
    pthread_mutex_lock(&mutex_estados_cpus);
    for (int i = 0; i < list_size(estados_cpus); i++) {
        t_cpu_estado* estado = list_get(estados_cpus, i);
        
        if (!estado->cpu_libre && estado->pcb_ejecutando) {
            // Actualizar tiempo restante del proceso ejecutando
            actualizar_tiempo_ejecucion(estado->pcb_ejecutando);
            
            // ¿El proceso en READY tiene menor tiempo restante?
            if (mejor_candidato->tiempo_restante < estado->pcb_ejecutando->tiempo_restante) {
                // ¡PREEMPTION NECESARIA!
                log_info(logger_global, "## (%d) - Desalojado por algoritmo %s", estado->pid_ejecutando, algoritmo_corto_plazo_global);
                log_info(logger_global, "DESALOJO: PID %d (tiempo restante: %.2f) desaloja a PID %d (tiempo restante: %.2f) en CPU %d",
                         mejor_candidato->pid, mejor_candidato->tiempo_restante,
                         estado->pid_ejecutando, estado->pcb_ejecutando->tiempo_restante,
                         estado->id_cpu);
                
                // Enviar solicitud de desalojo a Memoria
                t_generico* preempt_req = crear_generico(estado->pid_ejecutando, 0, "DESALOJO");
                if (enviar_generico(fd_mem_global, OP_DESALOJO, preempt_req) >= 0) {
                    log_info(logger_global, "Solicitud de desalojo enviada a Memoria para PID %d", estado->pid_ejecutando);
                    
                    // Mover el proceso desalojado de vuelta a READY
                    pthread_mutex_lock(&mutex_cola_ready);
                    list_add(cola_ready, estado->pcb_ejecutando);
                    pthread_mutex_unlock(&mutex_cola_ready);
                    
                    // Marcar CPU como libre
                    marcar_cpu_libre(estado->id_cpu);
                    
                } else {
                    log_error(logger_global, "Error al enviar solicitud de desalojo a Memoria para PID %d", estado->pid_ejecutando);
                }
                destroy_generico(preempt_req);
            }
        }
    }
    pthread_mutex_unlock(&mutex_estados_cpus);
}

// ===== FUNCIONES AUXILIARES PARA DISPOSITIVOS I/O =====

// Crear un nuevo dispositivo I/O
t_dispositivo_io* crear_dispositivo_io(const char* nombre) {
    t_dispositivo_io* dispositivo = malloc(sizeof(t_dispositivo_io));
    if (!dispositivo) return NULL;
    
    dispositivo->nombre_dispositivo = strdup(nombre);
    dispositivo->cola_espera = list_create();
    dispositivo->procesos_en_io = list_create();
    
    return dispositivo;
}

// Liberar un dispositivo I/O
void liberar_dispositivo_io(t_dispositivo_io* dispositivo) {
    if (dispositivo) {
        free(dispositivo->nombre_dispositivo);
        list_destroy_and_destroy_elements(dispositivo->cola_espera, free);
        list_destroy_and_destroy_elements(dispositivo->procesos_en_io, free);
        free(dispositivo);
    }
}

// Buscar dispositivo I/O por nombre
t_dispositivo_io* buscar_dispositivo_por_nombre(const char* nombre) {
    pthread_mutex_lock(&mutex_dispositivos_io);
    for (int i = 0; i < list_size(dispositivos_io); i++) {
        t_dispositivo_io* dispositivo = list_get(dispositivos_io, i);
        if (strcmp(dispositivo->nombre_dispositivo, nombre) == 0) {
            pthread_mutex_unlock(&mutex_dispositivos_io);
            return dispositivo;
        }
    }
    pthread_mutex_unlock(&mutex_dispositivos_io);
    return NULL;
}



// Remover dispositivo de la lista
void remover_dispositivo_io(t_dispositivo_io* dispositivo_target) {
    pthread_mutex_lock(&mutex_dispositivos_io);
    for (int i = 0; i < list_size(dispositivos_io); i++) {
        t_dispositivo_io* dispositivo = list_get(dispositivos_io, i);
        if (dispositivo == dispositivo_target) {
            list_remove(dispositivos_io, i);
            break;
        }
    }
    pthread_mutex_unlock(&mutex_dispositivos_io);
}

// Estructura y funciones auxiliares para métricas de estado de proceso
typedef struct {
    char estado[32];
    int count;
    int tiempo;
} t_metrica_estado;

int get_metric_count(t_pcb* pcb, const char* estado) {
    for (int i = 0; i < list_size(pcb->metricas_estado); i++) {
        t_metrica_estado* met = list_get(pcb->metricas_estado, i);
        if (strcmp(met->estado, estado) == 0)
            return met->count;
    }
    return 0;
}

int get_metric_time(t_pcb* pcb, const char* estado) {
    for (int i = 0; i < list_size(pcb->metricas_estado); i++) {
        t_metrica_estado* met = list_get(pcb->metricas_estado, i);
        if (strcmp(met->estado, estado) == 0)
            return met->tiempo;
    }
    return 0;
}

void update_metric(t_pcb* pcb, const char* estado, int tiempo_en_estado) {
    for (int i = 0; i < list_size(pcb->metricas_estado); i++) {
        t_metrica_estado* met = list_get(pcb->metricas_estado, i);
        if (strcmp(met->estado, estado) == 0) {
            met->count++;
            met->tiempo += tiempo_en_estado;
            return;
        }
    }
    // Si no existe, crear nueva métrica
    t_metrica_estado* nueva = malloc(sizeof(t_metrica_estado));
    strncpy(nueva->estado, estado, sizeof(nueva->estado)-1);
    nueva->estado[sizeof(nueva->estado)-1] = '\0';
    nueva->count = 1;
    nueva->tiempo = tiempo_en_estado;
    list_add(pcb->metricas_estado, nueva);
}

int main(int argc, char* argv[]) {
    // 1. Saludo y lectura de configuración
    saludar("kernel");
    char* cwd = getcwd(NULL, 0);
    string_append(&cwd, "/");

    //string_append(&cwd, KERNEL_CONFIG_PATH);
    string_append(&cwd, argv[1]);
    log_info(logger, "archivo configuracion: %s", cwd);
    t_config* config = config_create(cwd);
    free(cwd);  
    TIEMPO_SUSPENSION = config_get_int_value(config, "TIEMPO_SUSPENSION"); //edit
// Leer algoritmos de planificador
    char* algoritmo_corto_plazo = config_get_string_value(config, "ALGORITMO_CORTO_PLAZO");
    char algoritmo_largo_plazo[10];// = config_get_string_value(config, "ALGORITMO_LARGO_PLAZO");
    strcpy(algoritmo_largo_plazo, "FIFO");
// Leer parámetros para estimación de tiempos
    double alfa = config_get_double_value(config, "ALFA");
    int estimacion_inicial = config_get_int_value(config, "ESTIMACION_INICIAL");

// 2. Inicializar logger
    t_log* logger = log_create("kernel.log", "KERNEL", true, LOG_LEVEL_INFO);
    log_info(logger, "Kernel iniciado");

// 3. Inicializar mutexes para hilos
    inicializar_mutexes();
    log_info(logger, "Mutexes inicializados");

// 4. Crear colas de planificación y log_error en caso de fallo
    cola_new   = list_create();
    if (!cola_new) { log_error(logger, "Fallo al crear cola_new"); exit(EXIT_FAILURE); }
    cola_ready = list_create();
    if (!cola_ready) { log_error(logger, "Fallo al crear cola_ready"); exit(EXIT_FAILURE); }
    cola_block = list_create();
    if (!cola_block) { log_error(logger, "Fallo al crear cola_block"); exit(EXIT_FAILURE); }
    cola_susp_blocked = list_create();
    if (!cola_susp_blocked) { log_error(logger, "Fallo al crear cola_susp_blocked"); exit(EXIT_FAILURE); }
    cola_susp_ready = list_create();
    if (!cola_susp_ready) { log_error(logger, "Fallo al crear cola_susp_ready"); exit(EXIT_FAILURE); }
    lista_bloqueos = list_create();
    if (!lista_bloqueos) { log_error(logger, "Fallo al crear lista_bloqueos"); exit(EXIT_FAILURE); }
    dispositivos_io = list_create();
    if (!dispositivos_io) { log_error(logger, "Fallo al crear dispositivos_io"); exit(EXIT_FAILURE); }
    estados_cpus = list_create();
    if (!estados_cpus) { log_error(logger, "Fallo al crear estados_cpus"); exit(EXIT_FAILURE); }

// 5. Conexiones iniciales
    char* ip = config_get_string_value(config, "IP_MEMORIA");

    // Cliente a Memoria
    int puerto_mem = config_get_int_value(config, "PUERTO_MEMORIA");
    char* puerto_mem_str = string_itoa(puerto_mem);
    log_info(logger, "Abriendo conexión a Memoria en puerto %s", puerto_mem_str);
    int fd_mem = conectarAServidor(puerto_mem_str, ip);
    if (fd_mem < 0) {
        log_error(logger, "No se pudo conectar a Memoria en puerto %d", puerto_mem);
        // free(puerto_mem_str);
        // destruir_mutexes();
        // config_destroy(config);
        // exit(EXIT_FAILURE);
    }
    log_info(logger, "Conectado a Memoria en %s (fd %d)", puerto_mem_str, fd_mem);
    free(puerto_mem_str);

    // Asignar variables globales para acceso desde hilos
    logger_global = logger;
    config_global = config;
    fd_mem_global = fd_mem;
    algoritmo_corto_plazo_global = algoritmo_corto_plazo;
    alfa_global = alfa;
    estimacion_inicial_global = estimacion_inicial;

    // Servidor para CPU (dispatch)
    int puerto_cpu = config_get_int_value(config, "PUERTO_ESCUCHA_DISPATCH");
    printf("Abriendo puerto %d\n", puerto_cpu);
    char* cpu_port_str = string_itoa(puerto_cpu);
    int server_cpu = crearServidor(cpu_port_str);
    if (server_cpu < 0) {
        log_error(logger, "No se pudo abrir el servidor de CPU en puerto %d", puerto_cpu);
        //free(cpu_port_str);
        //destruir_mutexes();
        //exit(EXIT_FAILURE);
    }
    log_info(logger, "Servidor Dispatch en puerto %d (fd %d)", puerto_cpu, server_cpu);
    free(cpu_port_str);

        // Servidor para CPU (Interrupt)
    char* puerto_cpu_interrupt = config_get_string_value(config, "PUERTA_ESCUCHA_INTERRUPT");
    printf("Abriendo puerto %s\n", puerto_cpu_interrupt);
    int server_cpu_interrupt = crearServidor(puerto_cpu_interrupt);
    if (server_cpu_interrupt < 0) {
        log_error(logger, "No se pudo abrir el servidor de CPU en puerto %s", puerto_cpu_interrupt);
        //free(cpu_port_str);
        //destruir_mutexes();
        //exit(EXIT_FAILURE);
    }
    log_info(logger, "Servidor Dispatch en puerto %s (fd %d)", puerto_cpu_interrupt, server_cpu_interrupt);

    // Servidor para I/O
    int puerto_io1 = config_get_int_value(config, "PUERTO_ESCUCHA_IO");
    char* io1_port_str = string_itoa(puerto_io1);
    int server_io = crearServidor(io1_port_str);
    if (server_io < 0) {
        log_error(logger, "No se pudo abrir el servidor de I/O en puerto %d", puerto_io1);
        //free(io1_port_str);
        //destruir_mutexes();
        //config_destroy(config);
        //exit(EXIT_FAILURE);
    }
    log_info(logger, "Servidor I/O en puerto %d (fd %d)", puerto_io1, server_io);
    pthread_t hiloAceptarIOs;
    pthread_create(&hiloAceptarIOs, NULL, aceptarIOs, &server_io);
    free(io1_port_str);

    free(ip);

// 6. Bucle principal: Planificación y atención de I/O
    while (1) {
        // 6a. Planificación de largo plazo
        // SUSP_READY -> READY (FIFO con prioridad absoluta sobre NEW)
        pthread_mutex_lock(&mutex_cola_susp_ready);
        if (!list_is_empty(cola_susp_ready)) {
            t_pcb* pcb = list_remove(cola_susp_ready, 0);
            pthread_mutex_lock(&mutex_cola_ready);
            list_add(cola_ready, pcb);
            pthread_mutex_unlock(&mutex_cola_ready);
            pthread_mutex_unlock(&mutex_cola_susp_ready);
            log_info(logger, "## (%d) Pasa del estado SUSP_READY al estado READY", pcb->pid);
            log_info(logger, "PID %d: SUSP_READY -> READY", pcb->pid);
        } else {
            pthread_mutex_unlock(&mutex_cola_susp_ready);
            // FIFO - NEW -> READY
            if (strcmp(algoritmo_largo_plazo, "FIFO") == 0) {
                pthread_mutex_lock(&mutex_cola_new);
                if (!list_is_empty(cola_new)) {
                    t_pcb* pcb_candidato = list_get(cola_new, 0);
                    
                    // Consultar a Memoria si hay espacio
                    t_generico* req = crear_generico(pcb_candidato->pid, pcb_candidato->pc, "0");
                    if (enviar_generico(fd_mem, OP_GET_INSTRUCTIONS, req) >= 0) {
                        destroy_generico(req);

                        uint8_t op_code;
                        t_generico* res = recibir_generico(fd_mem, &op_code);
                        if (res) {
                            // Pedir a Memoria el espacio libre disponible
                            t_generico* req_free = crear_generico(0, 0, NULL);
                            if (enviar_generico(fd_mem, OP_GET_FREE_SPACE, req_free) >= 0) {
                                destroy_generico(req_free);

                                uint8_t op_free;
                                t_generico* res_free = recibir_generico(fd_mem, &op_free);
                                if (res_free) {
                                    int espacio_libre = atoi(res_free->str_generico);
                                    destroy_generico(res_free);

                                    // Si hay suficiente espacio, mover el primer proceso de NEW a READY
                                    if (pcb_candidato->tamanio <= espacio_libre) {
                                        t_pcb* pcb = list_remove(cola_new, 0);
                                        pthread_mutex_lock(&mutex_cola_ready);
                                        list_add(cola_ready, pcb);
                                        pthread_mutex_unlock(&mutex_cola_ready);
                                        // LOG: Cambio de estado
                                        log_info(logger, "## (%d) Pasa del estado NEW al estado READY", pcb->pid);
                                        log_info(logger, "PID %d: NEW -> READY (FIFO)", pcb->pid);
                                    }
                                }
                            }
                            destroy_generico(res);
                        }
                    } else {
                        destroy_generico(req);
                    }
                }
                pthread_mutex_unlock(&mutex_cola_new);
            }
            // PMCP - NEW -> READY
            else if (strcmp(algoritmo_largo_plazo, "PMCP") == 0) {
                pthread_mutex_lock(&mutex_cola_new);
                if (!list_is_empty(cola_new)) {
                    // Buscar el proceso más pequeño en NEW
                    int idx_min = 0;
                    t_pcb* pcb_min = list_get(cola_new, 0);
                    for (int i = 1; i < list_size(cola_new); i++) {
                        t_pcb* pcb_tmp = list_get(cola_new, i);
                        if (pcb_tmp->tamanio < pcb_min->tamanio) {
                            pcb_min = pcb_tmp;
                            idx_min = i;
                        }
                    }
                    
                    // Consultar a Memoria si hay espacio para el proceso más pequeño
                    t_generico* req = crear_generico(pcb_min->pid, pcb_min->pc, "0");
                    if (enviar_generico(fd_mem, OP_GET_INSTRUCTIONS, req) >= 0) {
                        destroy_generico(req);

                        uint8_t op_code;
                        t_generico* res = recibir_generico(fd_mem, &op_code);
                        if (res) {
                            // Pedir a Memoria el espacio libre disponible
                            t_generico* req_free = crear_generico(0, 0, NULL);
                            if (enviar_generico(fd_mem, OP_GET_FREE_SPACE, req_free) >= 0) {
                                destroy_generico(req_free);

                                uint8_t op_free;
                                t_generico* res_free = recibir_generico(fd_mem, &op_free);
                                if (res_free) {
                                    int espacio_libre = atoi(res_free->str_generico);
                                    destroy_generico(res_free);

                                    // Si hay suficiente espacio, mover el proceso más pequeño de NEW a READY
                                    if (pcb_min->tamanio <= espacio_libre) {
                                        t_pcb* pcb = list_remove(cola_new, idx_min);
                                        pthread_mutex_lock(&mutex_cola_ready);
                                        list_add(cola_ready, pcb);
                                        pthread_mutex_unlock(&mutex_cola_ready);
                                        log_info(logger, "PID %d: NEW -> READY (PMCP)", pcb->pid);
                                    }
                                }
                            }
                            destroy_generico(res);
                        }
                    } else {
                        destroy_generico(req);
                    }
                }
                pthread_mutex_unlock(&mutex_cola_new);
            }
        }

        // 6a2. Verificar preemption para SRT
        verificar_preemption_srt();

        // 6b. Aceptar conexiones de CPU y crear hilos
        int sock_cpu = aceptarClienteConHandshake(server_cpu, &id_cpu);
        //int sock_cpu = conexionesIO[0];
        if (sock_cpu >= 0) {
            // Registrar CPU en el sistema para tracking
            registrar_cpu(id_cpu);
            
            // Crear hilo para manejar esta CPU
            pthread_t hilo_cpu = crear_hilo_cpu(sock_cpu, id_cpu, logger, config, fd_mem);
            if (hilo_cpu == 0) {
                log_error(logger, "No se pudo crear hilo para CPU %d", id_cpu);
                close(sock_cpu);
            }
        }

        // 6c. Administración de I/O - Manejo de múltiples dispositivos simultáneos
        int sock_io = conexionesIO[0];
        if (sock_io >= 0) {
            uint8_t op_code;
            t_generico* io_gen = recibir_generico(sock_io, &op_code);
            if (io_gen) {
                if (op_code == OP_HANDSHAKE) {
                    // Nuevo dispositivo I/O conectándose - registrar con su nombre
                    char* nombre_dispositivo = io_gen->str_generico;
                    t_dispositivo_io* dispositivo = crear_dispositivo_io(nombre_dispositivo);
                    if (dispositivo) {
                        pthread_mutex_lock(&mutex_dispositivos_io);
                        list_add(dispositivos_io, dispositivo);
                        pthread_mutex_unlock(&mutex_dispositivos_io);
                        log_info(logger, "Dispositivo I/O '%s' registrado exitosamente", nombre_dispositivo);
                    } else {
                        log_error(logger, "Error al registrar dispositivo I/O '%s'", nombre_dispositivo);
                    }
                }
                else if (op_code == OP_IO_REQUEST) {
                    // Solicitud de I/O con formato: PID, sleeptime, nombre_dispositivo
                    uint32_t pid = io_gen->data1;
                    uint32_t sleeptime = io_gen->data2;
                    char* nombre_dispositivo = io_gen->str_generico;
                    
                    // Validar si el dispositivo I/O existe
                    t_dispositivo_io* dispositivo = buscar_dispositivo_por_nombre(nombre_dispositivo);
                    if (!dispositivo) {
                        // Dispositivo no existe -> proceso a EXIT
                        log_error(logger, "PID %d: I/O solicitado a dispositivo inexistente '%s' -> EXIT", pid, nombre_dispositivo);
                        
                        // Buscar PCB en las colas y moverlo a EXIT
                        pid_buscado = pid;
                        t_pcb* pcb = NULL;
                        
                        pthread_mutex_lock(&mutex_cola_ready);
                        pcb = list_remove_by_condition(cola_ready, pcb_tiene_pid);
                        pthread_mutex_unlock(&mutex_cola_ready);
                        
                        if (pcb) {
                            // Notificar EXIT a Memoria
                            t_generico* gen_exit = crear_generico(pid, 0, "");
                            enviar_generico(fd_mem, OP_EXIT, gen_exit);
                            destroy_generico(gen_exit);
                            free(pcb);
                            log_info(logger, "PID %d: READY -> EXIT (dispositivo I/O inexistente)", pid);
                        }
                    } else {
                        // Buscar el PCB que se va a bloquear para actualizar su tiempo
                        t_pcb* pcb_ejecutando = buscar_pcb_por_pid(pid);
                        if (pcb_ejecutando) {
                            actualizar_tiempo_ejecucion(pcb_ejecutando);
                            log_info(logger, "PID %d: Tiempo ejecución actualizado antes de I/O - Acumulado: %d, Restante: %.2f", 
                                     pid, pcb_ejecutando->tiempo_ejecucion_acumulado, pcb_ejecutando->tiempo_restante);
                        }
                        
                        // Dispositivo existe -> agregar proceso a cola de espera del dispositivo
                        t_pcb* pcb = malloc(sizeof(t_pcb));
                        if (pcb) {
                            pcb->pid = pid;
                            pcb->pc = 0; // PC se actualiza según necesidad
                            pcb->tamanio = sleeptime; // Usar tamanio para almacenar sleeptime temporalmente
                            
                            // Agregar a la cola de espera del dispositivo específico
                            list_add(dispositivo->cola_espera, pcb);
                            
                            // También agregar a cola_block general para manejo de suspensión
                            pthread_mutex_lock(&mutex_cola_block);
                            t_pcb* pcb_block = malloc(sizeof(t_pcb));
                            pcb_block->pid = pid;
                            pcb_block->pc = 0;
                            pcb_block->tamanio = sleeptime;
                            list_add(cola_block, pcb_block);
                            pthread_mutex_unlock(&mutex_cola_block);
                            
                            // Registrar tiempo de bloqueo
                            t_bloqueo* b = malloc(sizeof(t_bloqueo));
                            if (b) {
                                b->pcb = pcb_block;
                                b->tiempo_bloqueo = time(NULL);
                                pthread_mutex_lock(&mutex_lista_bloqueos);
                                list_add(lista_bloqueos, b);
                                pthread_mutex_unlock(&mutex_lista_bloqueos);
                            }
                            
                            log_info(logger, "## (%d) - Bloqueado por IO: %s", pcb->pid, nombre_dispositivo);
                            log_info(logger, "PID %d: EXEC -> BLOCK (%s, sleeptime: %d)", pid, nombre_dispositivo, sleeptime);
                            
                            log_info(logger, "PID %d: Agregado a cola de espera para dispositivo '%s' (posición %d)", 
                                     pid, nombre_dispositivo, list_size(dispositivo->cola_espera));
                        }
                    }
                }
                else if (op_code == OP_IO_GET_WORK) {
                    // Dispositivo I/O solicitando trabajo
                    char* nombre_dispositivo = io_gen->str_generico;
                    t_dispositivo_io* dispositivo = buscar_dispositivo_por_nombre(nombre_dispositivo);
                    
                    if (dispositivo && !list_is_empty(dispositivo->cola_espera)) {
                        // Hay trabajo pendiente - enviar siguiente proceso
                        t_pcb* pcb_to_process = list_remove(dispositivo->cola_espera, 0);
                        list_add(dispositivo->procesos_en_io, pcb_to_process);
                        
                        // Enviar petición I/O al dispositivo
                        t_generico* work = crear_generico(pcb_to_process->pid, pcb_to_process->tamanio, "");
                        if (enviar_generico(sock_io, OP_IO_REQUEST, work) >= 0) {
                            log_info(logger, "PID %d: Iniciando I/O en dispositivo '%s'", pcb_to_process->pid, nombre_dispositivo);
                        } else {
                            log_error(logger, "Error al enviar trabajo I/O a dispositivo '%s' para PID %d", nombre_dispositivo, pcb_to_process->pid);
                        }
                        destroy_generico(work);
                    } else {
                        // No hay trabajo pendiente - enviar respuesta vacía
                        t_generico* no_work = crear_generico(0, 0, "NO_WORK");
                        enviar_generico(sock_io, OP_IO_REQUEST, no_work);
                        destroy_generico(no_work);
                        if (dispositivo) {
                            log_info(logger, "Dispositivo '%s': No hay trabajo pendiente", nombre_dispositivo);
                        }
                    }
                }
                else if (op_code == OP_IO_COMPLETE) {
                    // Completación de I/O - identificar dispositivo por nombre en str_generico
                    uint32_t pid_complete = io_gen->data1;
                    char* nombre_dispositivo = io_gen->str_generico;
                    t_dispositivo_io* dispositivo = buscar_dispositivo_por_nombre(nombre_dispositivo);
                    
                    if (dispositivo) {
                        // Remover proceso de procesos_en_io del dispositivo
                        pid_buscado = pid_complete;
                        t_pcb* pcb_io = NULL;
                        for (int i = 0; i < list_size(dispositivo->procesos_en_io); i++) {
                            t_pcb* pcb = list_get(dispositivo->procesos_en_io, i);
                            if (pcb->pid == pid_complete) {
                                pcb_io = list_remove(dispositivo->procesos_en_io, i);
                                break;
                            }
                        }
                        
                        if (pcb_io) {
                            free(pcb_io);
                            log_info(logger, "## (%d) finalizó IO y pasa a READY", pid_complete);
                            log_info(logger, "PID %d: Completó I/O en dispositivo '%s'", pid_complete, dispositivo->nombre_dispositivo);
                        }
                        
                        // Mover proceso completado de BLOCK a READY
                        t_pcb* pcb = NULL;
                        pthread_mutex_lock(&mutex_cola_block);
                        pcb = list_remove_by_condition(cola_block, pcb_tiene_pid);
                        pthread_mutex_unlock(&mutex_cola_block);
                        
                        if (pcb == NULL) {
                            pthread_mutex_lock(&mutex_cola_susp_blocked);
                            pcb = list_remove_by_condition(cola_susp_blocked, pcb_tiene_pid);
                            pthread_mutex_unlock(&mutex_cola_susp_blocked);
                            
                            if (pcb != NULL) {
                                // Eliminar t_bloqueo correspondiente
                                pthread_mutex_lock(&mutex_lista_bloqueos);
                                for (int i = 0; i < list_size(lista_bloqueos); i++) {
                                    t_bloqueo* b = list_get(lista_bloqueos, i);
                                    if (b->pcb->pid == pid_complete) {
                                        list_remove(lista_bloqueos, i);
                                        free(b);
                                        break;
                                    }
                                }
                                pthread_mutex_unlock(&mutex_lista_bloqueos);
                                
                                pthread_mutex_lock(&mutex_cola_susp_ready);
                                list_add(cola_susp_ready, pcb);
                                pthread_mutex_unlock(&mutex_cola_susp_ready);
                                log_info(logger, "PID %d: SUSP_BLOCKED -> SUSP_READY (%s completado)", pid_complete, dispositivo->nombre_dispositivo);
                            }
                        } else {
                            // Eliminar t_bloqueo correspondiente
                            pthread_mutex_lock(&mutex_lista_bloqueos);
                            for (int i = 0; i < list_size(lista_bloqueos); i++) {
                                t_bloqueo* b = list_get(lista_bloqueos, i);
                                if (b->pcb->pid == pid_complete) {
                                    list_remove(lista_bloqueos, i);
                                    free(b);
                                    break;
                                }
                            }
                            pthread_mutex_unlock(&mutex_lista_bloqueos);
                            
                            pthread_mutex_lock(&mutex_cola_ready);
                            list_add(cola_ready, pcb);
                            pthread_mutex_unlock(&mutex_cola_ready);
                            log_info(logger, "PID %d: BLOCK -> READY (%s completado)", pid_complete, dispositivo->nombre_dispositivo);
                        }
                    }
                }
                else if (op_code == OP_IO_DISCONNECT) {
                    // Dispositivo I/O desconectándose
                    char* nombre_dispositivo = io_gen->str_generico;
                    t_dispositivo_io* dispositivo = buscar_dispositivo_por_nombre(nombre_dispositivo);
                    
                    if (dispositivo) {
                        log_warning(logger, "Dispositivo I/O '%s' desconectándose", nombre_dispositivo);
                        
                        // Mover todos los procesos en espera y en I/O de este dispositivo a EXIT
                        while (!list_is_empty(dispositivo->cola_espera)) {
                            t_pcb* pcb = list_remove(dispositivo->cola_espera, 0);
                            
                            // Notificar EXIT a Memoria
                            t_generico* gen_exit = crear_generico(pcb->pid, 0, "");
                            enviar_generico(fd_mem, OP_EXIT, gen_exit);
                            destroy_generico(gen_exit);
                            
                            log_info(logger, "PID %d: -> EXIT (desconexión de dispositivo '%s')", pcb->pid, nombre_dispositivo);
                            free(pcb);
                        }
                        
                        while (!list_is_empty(dispositivo->procesos_en_io)) {
                            t_pcb* pcb = list_remove(dispositivo->procesos_en_io, 0);
                            
                            // Notificar EXIT a Memoria
                            t_generico* gen_exit = crear_generico(pcb->pid, 0, "");
                            enviar_generico(fd_mem, OP_EXIT, gen_exit);
                            destroy_generico(gen_exit);
                            
                            log_info(logger, "PID %d: -> EXIT (desconexión de dispositivo '%s')", pcb->pid, nombre_dispositivo);
                            free(pcb);
                        }
                        
                        // Remover y liberar dispositivo
                        remover_dispositivo_io(dispositivo);
                        liberar_dispositivo_io(dispositivo);
                        log_info(logger, "Dispositivo I/O '%s' removido del sistema", nombre_dispositivo);
                    }
                }
                else if (op_code == OP_DESALOJO) {
                    // Solicitud de desalojo de proceso
                    uint32_t pid_preempt = io_gen->data1;
                    t_pcb* pcb_preempt = buscar_pcb_por_pid(pid_preempt);

                    if (pcb_preempt) {
                        log_info(logger, "PID %d: Solicitud de desalojo recibida", pid_preempt);
                        // Notificar a Memoria que el proceso debe ser desalojado
                        t_generico* preempt_gen = crear_generico(pid_preempt, 0, "");
                        if (enviar_generico(fd_mem, OP_DESALOJO, preempt_gen) < 0) {
                            log_error(logger, "Fallo al notificar desalojo a Memoria para PID %d", pid_preempt);
                        } else {
                            log_info(logger, "Notificado desalojo a Memoria para PID %d", pid_preempt);
                        }
                        destroy_generico(preempt_gen);
                    } else {
                        log_warning(logger, "Solicitud de desalojo para PID %d no encontrada", pid_preempt);
                    }
                }
                destroy_generico(io_gen);
                
                // Solo cerrar socket si no fue un handshake exitoso
                if (op_code != OP_HANDSHAKE) {
                    close(sock_io);
                }
            } else {
                // Conexión cerrada sin mensaje válido
                log_info(logger, "Conexión I/O cerrada sin mensaje válido (fd: %d)", sock_io);
                close(sock_io);
            }
        }

        // Suspensión de procesos bloqueados (con protección de mutex)
        pthread_mutex_lock(&mutex_cola_block);
        pthread_mutex_lock(&mutex_cola_susp_blocked);
        pthread_mutex_lock(&mutex_lista_bloqueos);
        mover_a_susp_blocked(cola_block, cola_susp_blocked, lista_bloqueos, logger);
        pthread_mutex_unlock(&mutex_lista_bloqueos);
        pthread_mutex_unlock(&mutex_cola_susp_blocked);
        pthread_mutex_unlock(&mutex_cola_block);
    }

// 7. Limpieza
    list_destroy_and_destroy_elements(cola_new, free);
    list_destroy_and_destroy_elements(cola_ready, free);
    list_destroy_and_destroy_elements(cola_block, free);
    list_destroy_and_destroy_elements(cola_susp_blocked, free);
    list_destroy_and_destroy_elements(cola_susp_ready, free);
    list_destroy_and_destroy_elements(lista_bloqueos, free);
    
    // Limpiar estados de CPUs
    pthread_mutex_lock(&mutex_estados_cpus);
    while (!list_is_empty(estados_cpus)) {
        t_cpu_estado* estado = list_remove(estados_cpus, 0);
        free(estado);
    }
    list_destroy(estados_cpus);
    pthread_mutex_unlock(&mutex_estados_cpus);
    
    // Limpiar dispositivos I/O
    pthread_mutex_lock(&mutex_dispositivos_io);
    while (!list_is_empty(dispositivos_io)) {
        t_dispositivo_io* dispositivo = list_remove(dispositivos_io, 0);
        liberar_dispositivo_io(dispositivo);
    }
    list_destroy(dispositivos_io);
    pthread_mutex_unlock(&mutex_dispositivos_io);
    
    destruir_mutexes();
    log_destroy(logger);
    config_destroy(config);
    return EXIT_SUCCESS;
}