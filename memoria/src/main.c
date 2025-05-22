#include <utils/hello.h>
#include <utils/funcionesComunes.h>
#include <utils/tads.h>
#include <commons/log.h>
#include <commons/config.h>
#include <commons/string.h>
#include <pthread.h>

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
            continue;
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
    printf("\n\n\n\n\n\nManejando CPU en el hilo: %d\n", conexionCPU);
    uint8_t codop;
    while (codop!=-1)
    {
        t_pedido_instruccion* recibido = recibir_pedido_instruccion(conexionCPU, &codop);
        printf("Pedido de instrucción recibido: PID: %d, PC: %d\n", recibido->pid, recibido->pc);
        printf("List size: %d\n", list_size(lista_procesos_memoria));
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
                    printf("PC dentro de rango\n");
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
    printf("Hola desde el hilo n.n \n");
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
    conexionKernel = aceptarCliente(conexionKernel);
    free(puerto1);

    //Conexiones hechas-------------------------------------------------
    printf("\n\n\n\n\n\n\n\n\n\n\n");

    lista_procesos_memoria = list_create();
    int espacio_total = 4096;
    int espacio_ocupado = 0;
    uint8_t codop = 133;
    
    size_t bytes;
    while (codop != -1)
    {
        // manejar kernel
        t_proceso* proceso = recibir_proceso(conexionKernel, &codop);
        char* path= getcwd(NULL, 0);    
        string_append(&path, "/procesos/");
        string_append(&path, proceso->str_proceso);
	    printf("Abriendo proceso: %s\n", path);
        t_proceso_memoria* proceso_memoria = malloc(sizeof(t_proceso_memoria));
        proceso_memoria->instrucciones = crear_lista_instrucciones(path);
        proceso_memoria->pid = proceso->pid;
        pthread_mutex_lock(&mutex);
        list_add(lista_procesos_memoria, proceso_memoria);
        pthread_mutex_unlock(&mutex);
        free(path);
        free(proceso->str_proceso);
        free(proceso);

        uint8_t ok = 1;
        send(conexionKernel, &ok, sizeof(uint8_t), 0);
        sleep(4);
        printf("A\n");
        

    }

    pthread_join(hilo, NULL);
    return 0;
}

