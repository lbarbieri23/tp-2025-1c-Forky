#include <utils/hello.h>
#include <utils/funcionesComunes.h>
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

// Códigos de operación según consigna
#define OP_NEW_PCB          10
#define OP_GET_INSTRUCTIONS 11
#define OP_DISPATCH         12
#define OP_IO_REQUEST       20
#define OP_IO_COMPLETE      21

#define KERNEL_CONFIG_PATH "kernel.config"

t_list* cola_new;
t_list* cola_ready;
t_list* cola_block;

// Predicado para remover PCB bloqueado por PID
bool pcb_tiene_pid(void* elemento, void* pid_ptr) {
    pcb_t* pcb = (pcb_t*)elemento;
    int pid = *(int*)pid_ptr;
    return pcb->pid == pid;
}

int main(int argc, char* argv[]) {
    // 1. Saludo y lectura de configuración
    saludar("kernel");
    char* cwd = getcwd(NULL, 0);
    string_append(&cwd, "/");
    string_append(&cwd, KERNEL_CONFIG_PATH);
    t_config* config = config_create(cwd);
    free(cwd);

    // 2. Inicializar logger
    t_log* logger = log_create("kernel.log", "KERNEL", true, LOG_LEVEL_INFO);
    log_info(logger, "Kernel iniciado");

    // 3. Crear colas FIFO
    cola_new   = list_create();
    cola_ready = list_create();
    cola_block = list_create();

    // 4. Conexiones iniciales
    char* ip = config_get_string_value(config, "IP");

    // Cliente a Memoria
    int puerto_mem = config_get_int_value(config, "PUERTODEMEMORIA");
    printf("Abriendo puerto %s\n", puertoDeMemoria);
    int fd_mem = conectarAServidor(puerto_mem);
    log_info(logger, "Conectado a Memoria en %s:%d (fd %d)",puerto_mem, fd_mem);

    // Servidor para CPU (dispatch)
    int puerto_cpu = config_get_int_value(config, "PUERTOCPU1");
    printf("Abriendo puerto %s\n", puertoCPU);
    char* cpu_port_str = string_itoa(puerto_cpu);
    int server_cpu = crearServidor(cpu_port_str);
    log_info(logger, "Servidor Dispatch en puerto %d (fd %d)", puerto_cpu, server_cpu);
    free(cpu_port_str);

    // Servidor para I/O
    int puerto_io1 = config_get_int_value(config, "PUERTOIO1");
    char* io1_port_str = string_itoa(puerto_io1);
    int server_io = crearServidor(io1_port_str);
    log_info(logger, "Servidor I/O en puerto %d (fd %d)", puerto_io1, server_io);
    free(io1_port_str);

    free(ip);

    // 5. Bucle principal: planificación y atención de eventos
    while (1) {
        // 5a. Planificación de largo plazo: NEW -> READY
        if (!list_is_empty(cola_new)) {
            pcb_t* pcb = list_remove(cola_new, 0);
            t_generico* req = crear_generico(pcb->pid, pcb->pc, "0");
            enviar_generico(fd_mem, OP_GET_INSTRUCTIONS, req);
            destroy_generico(req);

            uint8_t op_code;
            t_generico* res = recibir_generico(fd_mem, &op_code);
            // Aquí se podría parsear res->string a instrucciones
            destroy_generico(res);

            list_add(cola_ready, pcb);
            log_info(logger, "PID %d: NEW -> READY", pcb->pid);
        }

        // 5b. Planificación de corto plazo y manejo de llegada de nuevos PCBs
        // Se acepta conexión en dispatch (CPU o inyección de PCB)
        int sock_cpu = esperar_cliente(server_cpu);
        uint8_t cpu_op;
        t_generico* cpu_gen = recibir_generico(sock_cpu, &cpu_op);
        if (cpu_op == OP_NEW_PCB) {
            // Inyección de nuevo proceso
            pcb_t* new_pcb = malloc(sizeof(pcb_t));
            new_pcb->pid = cpu_gen->data1;
            new_pcb->pc  = cpu_gen->data2;
            list_add(cola_new, new_pcb);
            log_info(logger, "PID %d: NEW_QUEUE <- NEW (inyección)", new_pcb->pid);
        }
        else if (cpu_op == OP_DISPATCH) {
            // Despacho de PCB a CPU
            if (!list_is_empty(cola_ready)) {
                pcb_t* pcb = list_remove(cola_ready, 0);
                t_generico* dispatch_gen = crear_generico(pcb->pid, pcb->pc, "0");
                enviar_generico(sock_cpu, OP_DISPATCH, dispatch_gen);
                destroy_generico(dispatch_gen);
                log_info(logger, "PID %d: READY -> EXEC", pcb->pid);
            }
        }
        destroy_generico(cpu_gen);
        close(sock_cpu);
        }

        // 5c. Administración de I/O y fin de quantum
        int sock_io = esperar_cliente(server_io);
        uint8_t op_code;
        t_generico* io_gen = recibir_generico(sock_io, &op_code);

        if (op_code == OP_IO_REQUEST) {
            pcb_t* pcb = malloc(sizeof(pcb_t));
            pcb->pid = io_gen->data1;
            pcb->pc  = io_gen->data2;
            list_add(cola_block, pcb);
            log_info(logger, "PID %d: EXEC -> BLOCK (I/O)", pcb->pid);

            // reenviar petición a módulo I/O 2
            char* ip_io = config_get_string_value(config, "IP");
            int puerto_io2 = config_get_int_value(config, "PUERTOIO2");
            int fd_io = conectarAServidor(ip_io, puerto_io2);
            enviar_generico(fd_io, OP_IO_REQUEST, io_gen);
            close(fd_io);
            free(ip_io);
        }
        else if (op_code == OP_IO_COMPLETE) {
            int pid = io_gen->data1;
            pcb_t* pcb = list_remove_by_condition(cola_block, pcb_tiene_pid, &pid);
            list_add(cola_ready, pcb);
            log_info(logger, "PID %d: BLOCK -> READY (I/O fin)", pid);
        }

        destroy_generico(io_gen);
        close(sock_io);
    }

    // 6. Limpieza (no se alcanza)
    list_destroy_and_destroy_elements(cola_new, free);
    list_destroy_and_destroy_elements(cola_ready, free);
    list_destroy_and_destroy_elements(cola_block, free);
    log_destroy(logger);
    config_destroy(config);
    return EXIT_SUCCESS;
}