#include <utils/hello.h>
#include "../../utils/src/utils/funcionesComunes.h"
#include <utils/tads.h>
#include <commons/log.h>
#include <commons/config.h>
#include <commons/string.h>
#include <pthread.h>

// Códigos de operación según consigna
#define OP_NEW_PCB          5  //INIT_PROC
#define OP_GET_INSTRUCTIONS 11
#define OP_GET_FREE_SPACE   12

t_list* lista_procesos_memoria;
pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;

t_list* crear_lista_instrucciones(char* path) {
    FILE* archivo = fopen(path, "r");
    if (archivo == NULL) {
        printf("Proceso Inválido\n");
        return NULL;
    }
    t_list* instrucciones = list_create();
    char linea[20];
    char palabra1[30], palabra2[30], palabra3[30];

    while (fgets(linea, sizeof(linea), archivo)) {
        t_instruccion* instruccion = malloc(sizeof(t_instruccion));
        sscanf(linea, "%s %u %u", palabra1, &instruccion->parametro1, &instruccion->parametro2);
        if (strcmp(palabra1, "NOOP") == 0) {
            instruccion->operacion = NOOP;
        } else if (strcmp(palabra1, "WRITE") == 0) {
            instruccion->operacion = WRITE;
        } else if (strcmp(palabra1, "READ") == 0) {
            instruccion->operacion = READ;
        } else if (strcmp(palabra1, "GOTO") == 0) {
            instruccion->operacion = GOTO;
        } else if (strcmp(palabra1, "IO") == 0) {
            instruccion->operacion = IO;
        } else if (strcmp(palabra1, "INIT_PROC") == 0) {
            instruccion->operacion = INIT_PROC;
        } else if (strcmp(palabra1, "DUMP_MEMORY") == 0) {
            instruccion->operacion = DUMP_MEMORY;
        } else if (strcmp(palabra1, "EXIT") == 0) {
            instruccion->operacion = EXIT;
            instruccion->parametro1 = 0;
            instruccion->parametro2 = 0;
        } else {
            printf("Operación desconocida: %s\n", palabra1);
            free(instruccion);
        }
        printf("Operación: %s, Parametro1: %d, Parametro2: %d\n", palabra1, instruccion->parametro1, instruccion->parametro2);
        list_add(instrucciones, instruccion);
    }
    
    fclose(archivo);
    return instrucciones;
}

typedef struct {
    int pid;
    t_list* instrucciones;
} t_proceso_memoria;

void* manejarCPU(void* arg) {
    int conexionCPU = *(int*)arg;
    uint8_t codop;
    while (codop!=-1)
    {
        t_pedido_instruccion* recibido = recibir_pedido_instruccion(conexionCPU, &codop);

        for (int i = 0; i < list_size(lista_procesos_memoria); i++)
        {
            t_proceso_memoria* proceso_memoria = list_get(lista_procesos_memoria, i);
            if (proceso_memoria->pid == recibido->pid)
            {
                if (recibido->pc > list_size(proceso_memoria->instrucciones))
                {
                    printf("PC fuera de rango\n");
                    free(recibido);
                    break;
                }else{
                    t_instruccion* instruccion = list_get(proceso_memoria->instrucciones, recibido->pc);
                    
                    enviar_instruccion(conexionCPU, 0, instruccion);
                    free(recibido);
                }
            }
            
        }
    }
    return NULL;
}

void* aceptarCPUs(void* fd_escucha) {
    for (int i = 0; i != 3; i++)
    {
        int conexionCPU = aceptarCliente(*(int*)fd_escucha);
        printf("Conexión establecida con CPU: %d\n", conexionCPU);
        pthread_t hilo;
        pthread_create(&hilo, NULL, manejarCPU, &conexionCPU);
    }
    return NULL;
}

int main(int argc, char* argv[]) {
    saludar("memoria");

    t_config* config;           //Iniciar Configuración
    char* path= getcwd(NULL, 0);    
    string_append(&path, "/memoria.config");
	config = config_create(path);
    free(path);                 
    
    t_log* logger = log_create("memoria.log", "Memoria", 1, LOG_LEVEL_INFO);

    char* puerto2 = malloc(4);     //Iniciar server para CPU
    puerto2 = config_get_string_value(config, "PUERTO2");
    printf("Abriendo puerto %s\n", puerto2);
    int conexionCPU = crearServidor(puerto2);
    free(puerto2);
    pthread_t hilo;
    pthread_create(&hilo, NULL, aceptarCPUs, &conexionCPU);
    
    char* puerto1 = malloc(4);     //Iniciar conexión-server con Kernel
    puerto1 = config_get_string_value(config, "PUERTO1");
    printf("Abriendo puerto %s\n", puerto1);
    int conexionKernel = crearServidor(puerto1);
    log_info(logger, "## Kernel Conectado - FD del socket: %d", conexionKernel);
    conexionKernel = aceptarCliente(conexionKernel);
    
    free(puerto1);

    //Conexiones hechas-------------------------------------------------
    printf("\n\n\n\n\n\n\n\n\n\n\n");


    while (1) {
    int client_fd = aceptarCliente(conexionKernel);
    uint8_t op;
    t_generico* req = recibir_generico(client_fd, &op);
    if (!req) {
        close(client_fd);
        continue;
    }

    if (op == OP_NEW_PCB) {
        // INIT_PROC: devolvemos OK
        t_generico* ok = crear_generico(0, 0, "OK");
        enviar_generico(client_fd, OP_NEW_PCB, ok);
        destroy_generico(ok);
    }
    else if (op == OP_GET_INSTRUCTIONS) {
        // GET_INSTRUCTIONS: devolvemos siempre 3 intrucciones
        const char* instrucciones[] = {"READ","WRITE","IO","HANDSHAKE","FIN"};
    int count = sizeof(instrucciones)/sizeof(instrucciones[0]);
    char lista[1024] = {0};
    for (int i = 0; i < count; i++) {
        strcat(lista, instrucciones[i]);
        if (i < count - 1) strcat(lista, ";");
    }
    t_generico* resp_ins = crear_generico(0, 0, lista);
    enviar_generico(client_fd, OP_GET_INSTRUCTIONS, resp_ins);
    destroy_generico(resp_ins);
    }
    
    ///// AGREGADO NUEVO /////
    else if (op == OP_GET_FREE_SPACE) {
    // Mock: devolvemos un valor fijo de espacio libre, por ejemplo 4096
     t_generico* resp_free = crear_generico(0, 0, "4096");
    enviar_generico(client_fd, OP_GET_FREE_SPACE, resp_free);
    destroy_generico(resp_free);
    }
           
    // Ignorar otras ops…

    destroy_generico(req);
    close(client_fd);
    }

    //pthread_join(hilo, NULL);
    log_destroy(logger);
    return 0;
}

