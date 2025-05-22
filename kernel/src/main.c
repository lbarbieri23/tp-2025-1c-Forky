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
    
    
    char* puertoIO1 = malloc(4);     //Iniciar conexión-server con I/O
    puertoIO1 = config_get_string_value(config, "PUERTOIO1");
    printf("Abriendo puerto %s\n", puertoIO1);
    int conexionIO1 = crearServidor(puertoIO1);
    free(puertoIO1);
    
    return 0;
}
