#include <utils/hello.h>
#include <utils/funcionesComunes.h>
#include <utils/tads.h>
#include <commons/log.h>
#include <commons/config.h>
#include <commons/string.h>
#include <readline/readline.h>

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

    
    char* puertoCPU1 = malloc(4);     //Iniciar conexión-server con CPU
    puertoCPU1 = config_get_string_value(config, "PUERTOCPU1");
    printf("Abriendo puerto %s\n", puertoCPU1);
    int conexionCPU1 = crearServidor(puertoCPU1);
    free(puertoCPU1);
    

    char* puertoIO1 = malloc(4);     //Iniciar conexión-server con I/O
    puertoIO1 = config_get_string_value(config, "PUERTOIO1");
    printf("Abriendo puerto %s\n", puertoIO1);
    int conexionIO1 = crearServidor(puertoIO1);
    free(puertoIO1);
    //Conexiones hechas-------------------------------------------------
    

    //  Crear y enviar t_generico a memoria
    t_generico* generic = crear_generico(444, 12345, "Hola");
    char* delay = readline("enter para enviar paquete a memoria>");
    //uint8_t codigo_operacion = 1;
    enviar_generico(conexionMemoria, 250, generic);
    destroy_generico(generic);
    

    return 0;
}
