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



t_list* cola_new;
t_list* cola_ready;
t_list* cola_block;
t_list* cola_susp_blocked;
t_list* cola_susp_ready;


//Nueva Funcion para administrar varios CPU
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
    extern int fd_mem; // Usar el fd_mem global (debe estar declarado arriba de main)
    time_t ahora = time(NULL);
    for (int i = 0; i < list_size(lista_bloqueos); i++) {
        t_bloqueo* b = list_get(lista_bloqueos, i);
        if (difftime(ahora, b->tiempo_bloqueo) * 1000 >= TIEMPO_SUSPENSION) {
            // Mover PCB de BLOCKED a SUSP_BLOCKED
            t_pcb* pcb = b->pcb;
            list_remove_by_condition(cola_block, (void*)pcb_tiene_pid);
            list_add(cola_susp_blocked, pcb);
            log_info(logger, "PID %d: BLOCKED -> SUSP_BLOCKED (timeout)", pcb->pid);
            // Notificar a Memoria la suspensión
            t_generico* gen_suspend = crear_generico(pcb->pid, 0, "");
            if (enviar_generico(fd_mem, OP_SUSPEND, gen_suspend) < 0) {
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

    // 3. Crear colas de planificación y log_error en caso de fallo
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

    // 4. Conexiones iniciales
    char* ip = config_get_string_value(config, "IP");

    // Cliente a Memoria
    int puerto_mem = config_get_int_value(config, "PUERTODEMEMORIA");
    char* puerto_mem_str = string_itoa(puerto_mem);
    log_info(logger, "Abriendo conexión a Memoria en puerto %s", puerto_mem_str);
    int fd_mem = conectarAServidor(puerto_mem_str);
    if (fd_mem < 0) {
        log_error(logger, "No se pudo conectar a Memoria en puerto %d", puerto_mem); //log_error de conexión a Memoria
        free(puerto_mem_str);
        log_destroy(logger);
        config_destroy(config);
        exit(EXIT_FAILURE);
    }
    log_info(logger, "Conectado a Memoria en %s (fd %d)", puerto_mem_str, fd_mem);
    free(puerto_mem_str);

    // Servidor para CPU (dispatch)
    int puerto_cpu = config_get_int_value(config, "PUERTOCPU1");
    printf("Abriendo puerto %d\n", puerto_cpu);
    char* cpu_port_str = string_itoa(puerto_cpu);
    int server_cpu = crearServidor(cpu_port_str);
    if (server_cpu < 0) {
        log_error(logger, "No se pudo abrir el servidor de CPU en puerto %d", puerto_cpu); //log_error de abrir servidor CPU
        free(cpu_port_str);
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
        log_error(logger, "No se pudo abrir el servidor de I/O en puerto %d", puerto_io1); //log_error de abrir servidor I/O
        free(io1_port_str);
        log_destroy(logger);
        config_destroy(config);
        exit(EXIT_FAILURE);
    }
    log_info(logger, "Servidor I/O en puerto %d (fd %d)", puerto_io1, server_io);
    free(io1_port_str);

    free(ip);

    // 5. Bucle principal: planificación y atención de eventos
    while (1) {
        // 5a. Planificación de largo plazo: SUSP_READY -> READY (prioridad) y luego NEW -> READY (proceso más chico primero)
        // Si hay procesos en SUSP_READY, siempre priorizarlos para pasar a READY
        if (!list_is_empty(cola_susp_ready)) {
            t_pcb* pcb = list_remove(cola_susp_ready, 0);
            list_add(cola_ready, pcb);
            log_info(logger, "PID %d: SUSP_READY -> READY (prioridad)", pcb->pid);
        } else if (!list_is_empty(cola_new)) {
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
            if (enviar_generico(fd_mem, OP_GET_INSTRUCTIONS, req) < 0) {
                log_error(logger, "Fallo al enviar solicitud de instrucciones a Memoria para PID %d", pcb_min->pid);
                destroy_generico(req);
                continue;
            }
            destroy_generico(req);

            uint8_t op_code;
            t_generico* res = recibir_generico(fd_mem, &op_code);
            if (!res) {
                log_error(logger, "Fallo al recibir instrucciones de Memoria para PID %d", pcb_min->pid);
                continue;
            }

            // Pedir a Memoria el espacio libre disponible
            t_generico* req_free = crear_generico(0, 0, NULL);
            if (enviar_generico(fd_mem, OP_GET_FREE_SPACE, req_free) < 0) {
                log_error(logger, "Fallo al enviar solicitud de espacio libre a Memoria");
                destroy_generico(req_free);
                destroy_generico(res);
                continue;
            }
            destroy_generico(req_free);

            uint8_t op_free;
            t_generico* res_free = recibir_generico(fd_mem, &op_free);
            if (!res_free) {
                log_error(logger, "Fallo al recibir espacio libre de Memoria");
                destroy_generico(res);
                continue;
            }
            int espacio_libre = atoi(res_free->str_generico); // Convertir respuesta a entero
            destroy_generico(res_free);
            // fin lineas nuevas //

            // Si hay suficiente espacio, mover el proceso más chico de NEW a READY
            if (pcb_min->tamanio <= espacio_libre) {
                list_remove(cola_new, idx_min);
                destroy_generico(res);
                list_add(cola_ready, pcb_min);
                log_info(logger, "PID %d: NEW -> READY (proceso más chico)", pcb_min->pid);
            } else {
                // No hay espacio suficiente: el proceso queda en NEW
                destroy_generico(res);
                // No se mueve ningún proceso
            }
        }

        // 5b. Planificación de corto plazo y manejo de llegada de nuevos PCBs
        // Se acepta conexión en dispatch (CPU o inyección de PCB)
        int sock_cpu = aceptarClienteConHandshake(server_cpu, &id_cpu);
        if (sock_cpu < 0) {
            log_error(logger, "Fallo al aceptar conexión de CPU"); //log_error de aceptar conexión
            continue;
        }
        uint8_t cpu_op;
        t_generico* cpu_gen = recibir_generico(sock_cpu, &cpu_op);
        if (!cpu_gen) {
            log_error(logger, "Fallo al recibir datos de CPU"); //log_error de recibir datos
            close(sock_cpu);
            continue;
        }
        if (cpu_op == INIT_PROC) {
            // Inyección de nuevo proceso
            t_pcb* new_pcb = malloc(sizeof(t_pcb));
            if (!new_pcb) {
                log_error(logger, "Fallo al reservar memoria para PCB"); //log_error de reserva de memoria
                destroy_generico(cpu_gen);
                close(sock_cpu);
                continue;
            }
            new_pcb->pid = cpu_gen->data1;
            new_pcb->pc  = cpu_gen->data2;
            list_add(cola_new, new_pcb);
            log_info(logger, "PID %d: NEW_QUEUE <- NEW (inyección)", new_pcb->pid);
        }
        else if (cpu_op == OP_DISPATCH) {
            // Despacho de PCB a CPU
            if (!list_is_empty(cola_ready)) {
                t_pcb* pcb = list_remove(cola_ready, 0);
                t_generico* dispatch_gen = crear_generico(pcb->pid, pcb->pc, "0");
                if (enviar_generico(sock_cpu, OP_DISPATCH, dispatch_gen) < 0) {
                    log_error(logger, "Fallo al enviar PCB a CPU (dispatch) para PID %d", pcb->pid);
                    destroy_generico(dispatch_gen);
                    free(pcb);
                    close(sock_cpu);
                    destroy_generico(cpu_gen);
                    continue;
                }
                destroy_generico(dispatch_gen);
                log_info(logger, "PID %d: READY -> EXEC", pcb->pid);
                free(pcb);
            }
        }
        else if (cpu_op == OP_EXIT) {
            // Finalización de proceso
            uint32_t pid_exit = cpu_gen->data1;
            t_pcb* pcb = NULL;
            // Buscar y eliminar el PCB de todas las colas posibles
            pid_buscado = pid_exit;
            pcb = list_remove_by_condition(cola_ready, pcb_tiene_pid);
            if (!pcb) pcb = list_remove_by_condition(cola_block, pcb_tiene_pid);
            if (!pcb) pcb = list_remove_by_condition(cola_susp_blocked, pcb_tiene_pid);
            if (!pcb) pcb = list_remove_by_condition(cola_susp_ready, pcb_tiene_pid);
            if (!pcb) pcb = list_remove_by_condition(cola_new, pcb_tiene_pid);
            // Eliminar t_bloqueo asociado si existe
            for (int i = 0; i < list_size(lista_bloqueos); i++) {
                t_bloqueo* b = list_get(lista_bloqueos, i);
                if (b->pcb->pid == pid_exit) {
                    list_remove(lista_bloqueos, i);
                    free(b);
                    break;
                }
            }
            // Notificar a Memoria la finalización del proceso
            t_generico* gen_exit = crear_generico(pid_exit, 0, "");
            if (enviar_generico(fd_mem, OP_EXIT, gen_exit) < 0) {
                log_error(logger, "Fallo al notificar EXIT a Memoria para PID %d", pid_exit);
            } else {
                log_info(logger, "Notificado EXIT a Memoria para PID %d", pid_exit);
            }
            destroy_generico(gen_exit);
            // Liberar recursos del PCB
            if (pcb) {
                // Si el PCB tiene listas dinámicas, destruirlas correctamente
                if (pcb->metricas_estado) list_destroy_and_destroy_elements(pcb->metricas_estado, free);
                if (pcb->metricas_tiempo) list_destroy_and_destroy_elements(pcb->metricas_tiempo, free);
                free(pcb);
                log_info(logger, "PID %d: EXEC -> EXIT (finalización y recursos liberados)", pid_exit);
            } else {
                log_warning(logger, "Se recibió OP_EXIT para PID %d, pero no se encontró el PCB en ninguna cola", pid_exit);
            }
        }
        destroy_generico(cpu_gen);
        close(sock_cpu);
        }

        // 5c. Administración de I/O
        int sock_io = aceptarCliente(server_io);
        if (sock_io < 0) {
            log_error(logger, "Fallo al aceptar conexión de I/O");
            continue;
        }
        uint8_t op_code;
        t_generico* io_gen = recibir_generico(sock_io, &op_code);
        if (!io_gen) {
            log_error(logger, "Fallo al recibir datos de I/O");
            close(sock_io);
            continue;
        }

        if (op_code == OP_IO_REQUEST) {
            t_pcb* pcb = malloc(sizeof(t_pcb));
            if (!pcb) {
                log_error(logger, "Fallo al reservar memoria para PCB (I/O)");
                destroy_generico(io_gen);
                close(sock_io);
                continue;
            }
            pcb->pid = io_gen->data1;
            pcb->pc  = io_gen->data2;
            list_add(cola_block, pcb);
            // Registrar tiempo de entrada a BLOCKED
            t_bloqueo* b = malloc(sizeof(t_bloqueo));
            if (!b) {
                log_error(logger, "Fallo al reservar memoria para t_bloqueo");
                // Si no hay memoria, el proceso queda en BLOCKED pero sin control de suspensión
            } else {
                b->pcb = pcb;
                b->tiempo_bloqueo = time(NULL);
                list_add(lista_bloqueos, b);
            }
            log_info(logger, "PID %d: EXEC -> BLOCK (I/O)", pcb->pid);

            // reenviar petición a módulo I/O 2
            char* ip_io = config_get_string_value(config, "IP");
            int puerto_io2 = config_get_int_value(config, "PUERTOIO2");
            char* puerto_io2_str = string_itoa(puerto_io2);
            int fd_io = conectarAServidor(puerto_io2_str);
            if (fd_io < 0) {
                log_error(logger, "No se pudo conectar a IO2 en puerto %d", puerto_io2);
                free(puerto_io2_str);
                free(ip_io);
                destroy_generico(io_gen);
                close(sock_io);
                continue;
            }
            if (enviar_generico(fd_io, OP_IO_REQUEST, io_gen) < 0) {
                log_error(logger, "Fallo al reenviar petición de I/O a IO2 para PID %d", pcb->pid);
                close(fd_io);
                free(puerto_io2_str);
                free(ip_io);
                destroy_generico(io_gen);
                close(sock_io);
                continue;
            }
            close(fd_io);
            free(puerto_io2_str);
            free(ip_io);
        }
        else if (op_code == OP_IO_COMPLETE) {
            pid_buscado = io_gen->data1;
            t_pcb* pcb = list_remove_by_condition(cola_block, pcb_tiene_pid);
            if (pcb == NULL) {
                // Buscar en SUSP_BLOCKED
                pcb = list_remove_by_condition(cola_susp_blocked, pcb_tiene_pid);
                if (pcb != NULL) {
                    // Eliminar t_bloqueo correspondiente
                    for (int i = 0; i < list_size(lista_bloqueos); i++) {
                        t_bloqueo* b = list_get(lista_bloqueos, i);
                        if (b->pcb->pid == pid_buscado) {
                            list_remove(lista_bloqueos, i);
                            free(b);
                            break;
                        }
                    }
                    list_add(cola_susp_ready, pcb);
                    log_info(logger, "PID %d: SUSP_BLOCKED -> SUSP_READY (I/O fin)", pid_buscado);
                }
            } else {
                // Eliminar t_bloqueo correspondiente
                for (int i = 0; i < list_size(lista_bloqueos); i++) {
                    t_bloqueo* b = list_get(lista_bloqueos, i);
                    if (b->pcb->pid == pid_buscado) {
                        list_remove(lista_bloqueos, i);
                        free(b);
                        break;
                    }
                }
                list_add(cola_ready, pcb);
                log_info(logger, "PID %d: BLOCK -> READY (I/O fin)", pid_buscado);
            }
        }
        destroy_generico(io_gen);
        close(sock_io);

        // Suspensión de procesos bloqueados
        mover_a_susp_blocked(cola_block, cola_susp_blocked, lista_bloqueos, logger);
    }

    // 6. Limpieza
    list_destroy_and_destroy_elements(cola_new, free);
    list_destroy_and_destroy_elements(cola_ready, free);
    list_destroy_and_destroy_elements(cola_block, free);
    list_destroy_and_destroy_elements(cola_susp_blocked, free);
    list_destroy_and_destroy_elements(cola_susp_ready, free);
    list_destroy_and_destroy_elements(lista_bloqueos, free);
    log_destroy(logger);
    config_destroy(config);
    return EXIT_SUCCESS;
}