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
#include <stdlib.h>
#include <string.h>
#include "../../utils/src/utils/tads.h"
#include <time.h>

// Códigos de operación según consigna
#define INIT_PROC           5
#define OP_GET_INSTRUCTIONS 11
#define OP_DISPATCH         13
#define OP_IO_REQUEST       20
#define OP_IO_COMPLETE      21
#define OP_GET_FREE_SPACE   12
#define OP_EXIT             22
#define OP_SUSPEND          30 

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


t_list* cola_new;
t_list* cola_ready;
t_list* cola_block;
t_list* cola_susp_blocked;
t_list* cola_susp_ready;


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

t_list* lista_bloqueos; // Lista auxiliar para manejar tiempos de bloqueo

static int pid_buscado;

// Predicado para remover PCB bloqueado por PID
bool pcb_tiene_pid(void* elemento) {
    t_pcb* pcb = (t_pcb*)elemento;
    return pcb->pid == pid_buscado;
}

// Leer tiempo de suspensión desde config (si existe)
    int TIEMPO_SUSPENSION = config_get_int_value(config, "TIEMPO_SUSPENSION"); 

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

// Función para inicializar todos los mutexes
void inicializar_mutexes() {
    pthread_mutex_init(&mutex_cola_new, NULL);
    pthread_mutex_init(&mutex_cola_ready, NULL);
    pthread_mutex_init(&mutex_cola_block, NULL);
    pthread_mutex_init(&mutex_cola_susp_blocked, NULL);
    pthread_mutex_init(&mutex_cola_susp_ready, NULL);
    pthread_mutex_init(&mutex_lista_bloqueos, NULL);
}

// Función para destruir todos los mutexes
void destruir_mutexes() {
    pthread_mutex_destroy(&mutex_cola_new);
    pthread_mutex_destroy(&mutex_cola_ready);
    pthread_mutex_destroy(&mutex_cola_block);
    pthread_mutex_destroy(&mutex_cola_susp_blocked);
    pthread_mutex_destroy(&mutex_cola_susp_ready);
    pthread_mutex_destroy(&mutex_lista_bloqueos);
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
        
        if (cpu_op == INIT_PROC) {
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
                t_pcb* pcb = list_remove(cola_ready, 0);
                pthread_mutex_unlock(&mutex_cola_ready);
                
                t_generico* dispatch_gen = crear_generico(pcb->pid, pcb->pc, "0");
                if (enviar_generico(datos->fd_cpu, OP_DISPATCH, dispatch_gen) < 0) {
                    log_error(datos->logger, "Fallo al enviar PCB a CPU %d (dispatch) para PID %d", datos->id_cpu, pcb->pid);
                    destroy_generico(dispatch_gen);
                    free(pcb);
                    destroy_generico(cpu_gen);
                    continue;
                }
                destroy_generico(dispatch_gen);
                log_info(datos->logger, "PID %d: READY -> EXEC (CPU %d)", pcb->pid, datos->id_cpu);
                free(pcb);
            } else {
                pthread_mutex_unlock(&mutex_cola_ready);
                log_info(datos->logger, "CPU %d solicitó dispatch pero no hay procesos en READY", datos->id_cpu);
            }
        }
        else if (cpu_op == OP_EXIT) {
            // Finalización de proceso
            uint32_t pid_exit = cpu_gen->data1;
            t_pcb* pcb = NULL;
            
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
            
            // Liberar recursos del PCB
            if (pcb) {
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
    return NULL;
}

// Función para crear un hilo de CPU
pthread_t crear_hilo_cpu(int fd_cpu, int id_cpu, t_log* logger, t_config* config, int fd_mem) {
    pthread_t hilo_cpu;
    
    // Crear datos para el hilo
    t_datos_hilo_cpu* datos = crear_datos_hilo(fd_cpu, id_cpu, logger, config, fd_mem);
    if (!datos) {
        log_error(logger, "No se pudo crear los datos para el hilo CPU %d", id_cpu);
        close(fd_cpu);
        return 0;
    }
    
    // Crear el hilo
    int resultado = pthread_create(&hilo_cpu, NULL, atender_cpu, datos);
    if (resultado != 0) {
        log_error(logger, "Error al crear hilo para CPU %d: %s", id_cpu, strerror(resultado));
        liberar_datos_hilo(datos);
        close(fd_cpu);
        return 0;
    }
    
    // Hacer el hilo detached para que se limpie automáticamente
    pthread_detach(hilo_cpu);
    log_info(logger, "Hilo creado exitosamente para CPU %d", id_cpu);
    
    return hilo_cpu;
}

int main(int argc, char* argv[]) {
    // 1. Saludo y lectura de configuración
    saludar("kernel");
    char* cwd = getcwd(NULL, 0);
    string_append(&cwd, "/");
    string_append(&cwd, KERNEL_CONFIG_PATH);
    t_config* config = config_create(cwd);
    free(cwd);  

// Leer algoritmos de planificador
    char* algoritmo_corto   = config_get_string_value(config, "ALGORITMO_CORTO_PLAZO");
    char* algoritmo_ingreso = config_get_string_value(config, "ALGORITMO_INGRESO_A_READY");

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

// 5. Conexiones iniciales
    char* ip = config_get_string_value(config, "IP");

    // Cliente a Memoria
    int puerto_mem = config_get_int_value(config, "PUERTODEMEMORIA");
    char* puerto_mem_str = string_itoa(puerto_mem);
    log_info(logger, "Abriendo conexión a Memoria en puerto %s", puerto_mem_str);
    int fd_mem = conectarAServidor(puerto_mem_str);
    if (fd_mem < 0) {
        log_error(logger, "No se pudo conectar a Memoria en puerto %d", puerto_mem);
        free(puerto_mem_str);
        destruir_mutexes();
        log_destroy(logger);
        config_destroy(config);
        exit(EXIT_FAILURE);
    }
    log_info(logger, "Conectado a Memoria en %s (fd %d)", puerto_mem_str, fd_mem);
    free(puerto_mem_str);

    // Asignar variables globales para acceso desde hilos
    logger_global = logger;
    config_global = config;
    fd_mem_global = fd_mem;

    // Servidor para CPU (dispatch)
    int puerto_cpu = config_get_int_value(config, "PUERTOCPU1");
    printf("Abriendo puerto %d\n", puerto_cpu);
    char* cpu_port_str = string_itoa(puerto_cpu);
    int server_cpu = crearServidor(cpu_port_str);
    if (server_cpu < 0) {
        log_error(logger, "No se pudo abrir el servidor de CPU en puerto %d", puerto_cpu);
        free(cpu_port_str);
        destruir_mutexes();
        log_destroy(logger);
        config_destroy(config);
        exit(EXIT_FAILURE);
    }
    log_info(logger, "Servidor Dispatch en puerto %d (fd %d)", puerto_cpu, server_cpu);
    free(cpu_port_str);

    // Servidor para I/O
    int puerto_io1 = config_get_int_value(config, "PUERTOIO1");
    char* io1_port_str = string_itoa(puerto_io1);
    int server_io = crearServidor(io1_port_str);
    if (server_io < 0) {
        log_error(logger, "No se pudo abrir el servidor de I/O en puerto %d", puerto_io1);
        free(io1_port_str);
        destruir_mutexes();
        log_destroy(logger);
        config_destroy(config);
        exit(EXIT_FAILURE);
    }
    log_info(logger, "Servidor I/O en puerto %d (fd %d)", puerto_io1, server_io);
    free(io1_port_str);

    free(ip);

// 6. Bucle principal: planificación y atención de eventos
    while (1) {
        // 6a. Planificación de largo plazo: SUSP_READY -> READY (prioridad) y luego NEW -> READY (proceso más chico primero)
        // Si hay procesos en SUSP_READY, siempre priorizarlos para pasar a READY
        pthread_mutex_lock(&mutex_cola_susp_ready);
        pthread_mutex_lock(&mutex_cola_ready);
        if (!list_is_empty(cola_susp_ready)) {
            t_pcb* pcb = list_remove(cola_susp_ready, 0);
            list_add(cola_ready, pcb);
            log_info(logger, "PID %d: SUSP_READY -> READY (prioridad)", pcb->pid);
        }
        pthread_mutex_unlock(&mutex_cola_ready);
        pthread_mutex_unlock(&mutex_cola_susp_ready);
        
        // Si no hay procesos en SUSP_READY, verificar NEW
        pthread_mutex_lock(&mutex_cola_new);
        if (!list_is_empty(cola_new)) {
            // Buscar el proceso más chico en NEW (menor tamaño de memoria)
            int idx_min = 0;
            t_pcb* pcb_min = list_get(cola_new, 0);
            for (int i = 1; i < list_size(cola_new); i++) {
                t_pcb* pcb_tmp = list_get(cola_new, i);
                if (pcb_tmp->tamanio < pcb_min->tamanio) {
                    pcb_min = pcb_tmp;
                    idx_min = i;
                }
            }
            
            // Consultar a Memoria si hay espacio para el proceso más chico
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

                            // Si hay suficiente espacio, mover el proceso más chico de NEW a READY
                            if (pcb_min->tamanio <= espacio_libre) {
                                list_remove(cola_new, idx_min);
                                pthread_mutex_lock(&mutex_cola_ready);
                                list_add(cola_ready, pcb_min);
                                pthread_mutex_unlock(&mutex_cola_ready);
                                log_info(logger, "PID %d: NEW -> READY (proceso más chico)", pcb_min->pid);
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

        // 6b. Aceptar conexiones de CPU y crear hilos
        int sock_cpu = aceptarClienteConHandshake(server_cpu, &id_cpu);
        if (sock_cpu >= 0) {
            // Crear hilo para manejar esta CPU
            pthread_t hilo_cpu = crear_hilo_cpu(sock_cpu, id_cpu, logger, config, fd_mem);
            if (hilo_cpu == 0) {
                log_error(logger, "No se pudo crear hilo para CPU %d", id_cpu);
                close(sock_cpu);
            }
        }

        // 6c. Administración de I/O (mantener funcionalidad original)
        int sock_io = aceptarCliente(server_io);
        if (sock_io >= 0) {
            uint8_t op_code;
            t_generico* io_gen = recibir_generico(sock_io, &op_code);
            if (io_gen) {
                if (op_code == OP_IO_REQUEST) {
                    t_pcb* pcb = malloc(sizeof(t_pcb));
                    if (pcb) {
                        pcb->pid = io_gen->data1;
                        pcb->pc  = io_gen->data2;
                        
                        pthread_mutex_lock(&mutex_cola_block);
                        list_add(cola_block, pcb);
                        pthread_mutex_unlock(&mutex_cola_block);
                        
                        // Registrar tiempo de entrada a BLOCKED
                        t_bloqueo* b = malloc(sizeof(t_bloqueo));
                        if (b) {
                            b->pcb = pcb;
                            b->tiempo_bloqueo = time(NULL);
                            pthread_mutex_lock(&mutex_lista_bloqueos);
                            list_add(lista_bloqueos, b);
                            pthread_mutex_unlock(&mutex_lista_bloqueos);
                        }
                        log_info(logger, "PID %d: EXEC -> BLOCK (I/O)", pcb->pid);

                        // Reenviar petición a módulo I/O 2
                        char* ip_io = config_get_string_value(config, "IP");
                        int puerto_io2 = config_get_int_value(config, "PUERTOIO2");
                        char* puerto_io2_str = string_itoa(puerto_io2);
                        int fd_io = conectarAServidor(puerto_io2_str);
                        if (fd_io >= 0) {
                            if (enviar_generico(fd_io, OP_IO_REQUEST, io_gen) < 0) {
                                log_error(logger, "Fallo al reenviar petición de I/O a IO2 para PID %d", pcb->pid);
                            }
                            close(fd_io);
                        }
                        free(puerto_io2_str);
                        free(ip_io);
                    }
                }
                else if (op_code == OP_IO_COMPLETE) {
                    pid_buscado = io_gen->data1;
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
                                if (b->pcb->pid == pid_buscado) {
                                    list_remove(lista_bloqueos, i);
                                    free(b);
                                    break;
                                }
                            }
                            pthread_mutex_unlock(&mutex_lista_bloqueos);
                            
                            pthread_mutex_lock(&mutex_cola_susp_ready);
                            list_add(cola_susp_ready, pcb);
                            pthread_mutex_unlock(&mutex_cola_susp_ready);
                            log_info(logger, "PID %d: SUSP_BLOCKED -> SUSP_READY (I/O fin)", pid_buscado);
                        }
                    } else {
                        // Eliminar t_bloqueo correspondiente
                        pthread_mutex_lock(&mutex_lista_bloqueos);
                        for (int i = 0; i < list_size(lista_bloqueos); i++) {
                            t_bloqueo* b = list_get(lista_bloqueos, i);
                            if (b->pcb->pid == pid_buscado) {
                                list_remove(lista_bloqueos, i);
                                free(b);
                                break;
                            }
                        }
                        pthread_mutex_unlock(&mutex_lista_bloqueos);
                        
                        pthread_mutex_lock(&mutex_cola_ready);
                        list_add(cola_ready, pcb);
                        pthread_mutex_unlock(&mutex_cola_ready);
                        log_info(logger, "PID %d: BLOCK -> READY (I/O fin)", pid_buscado);
                    }
                }
                destroy_generico(io_gen);
            }
            close(sock_io);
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
    destruir_mutexes();
    log_destroy(logger);
    config_destroy(config);
    return EXIT_SUCCESS;
}