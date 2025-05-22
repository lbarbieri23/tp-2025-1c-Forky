#include <utils/hello.h>
#include <utils/funcionesComunes.h>
#include <utils/tads.h>
#include <commons/log.h>
#include <commons/config.h>
#include <commons/string.h>
#include <readline/readline.h>
#include <pthread.h>

void* aceptarCPUs(void* fd_escucha) {
    printf("Hola desde el hilo n.n \n");
    for (int i = 0; i != 3; i++)
    {
        int conexionCPU = aceptarCliente(*(int*)fd_escucha);
        printf("Conexión establecida con CPU: %d\n", conexionCPU);
    }
    return NULL;
}

int main(int argc, char* argv[]) {
    saludar("kernel");
    
    t_config* config;           //Iniciar Configuración
    char *path= getcwd(NULL, 0);    
    string_append(&path, "/kernel.config");
	config = config_create(path);
    free(path);

    
    char* puertoDeMemoria = malloc(4);   //Iniciar conexión-cliente con Memoria
    puertoDeMemoria = config_get_string_value(config, "PUERTODEMEMORIA");
    printf("Abriendo puerto %s\n", puertoDeMemoria);
    int conexionMemoria = conectarAServidor(puertoDeMemoria);
    free(puertoDeMemoria);

    
    char* puertoCPU = malloc(4);     //Iniciar conexión-server con CPU
    puertoCPU = config_get_string_value(config, "PUERTOCPU1");
    printf("Abriendo puerto %s\n", puertoCPU);
    int conexionCPU = crearServidor(puertoCPU);
    free(puertoCPU);
    pthread_t hilo;
    pthread_create(&hilo, NULL, aceptarCPUs, &conexionCPU);
    
    /*
    char* puertoIO1 = malloc(4);     //Iniciar conexión-server con I/O
    puertoIO1 = config_get_string_value(config, "PUERTOIO1");
    printf("Abriendo puerto %s\n", puertoIO1);
    int conexionIO1 = crearServidor(puertoIO1);
    free(puertoIO1);
    */
    //Conexiones hechas-------------------------------------------------
    
    
    
    /*
    char* input = readline("Hola, Enter para comenzar> ");
    //uint8_t codigo_operacion = 1;
    t_proceso* proceso = crear_proceso(0, 0, "0");
    int pid;
    int tam;
    while (strcmp("exit", input)!=0)
    {
        input = readline("seleccione opción\n(crear, enviar, exit)> ");
        printf("%s\n", input);
        if (strcmp("hola", input)==0){
            printf("hola :D\n");
        }else if (strcmp("crear", input)==0)
        {
            input = readline("PID> ");
            pid = atoi(input);
            input = readline("Tamaño> ");
            tam = atoi(input);
            input = readline("Nombre de archivo pseudocódigo> ");
            destroy_proceso(proceso);
            proceso = crear_proceso(pid, tam, input);

        }else if (strcmp("enviar", input)==0)
        {
            printf("A sus órdenes o7...");
            enviar_proceso(conexionMemoria, 1, proceso);
            printf(" Enviado \n");
            int ok;
            recv(conexionMemoria, &ok, sizeof(uint8_t), 0);
            if (ok == 1)
            {
                printf("OK\n");
            }else
            {
                printf("Error\n");
            }
        }else if (strcmp("exe", input)==0)
        {
            enviar_proceso
        }
        
        
    }
    free(input);
    */    
    
    
    //pthread_join(hilo, NULL);
    return 0;
}
