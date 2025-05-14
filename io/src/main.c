#include <utils/hello.h>
#include <utils/funcionesComunes.h>
#include <utils/tads.h>
#include <commons/log.h>
#include <commons/config.h>
#include <commons/string.h>
#include <readline/readline.h>

int main(int argc, char* argv[]) {
    saludar("io");
    
    t_config* config;           //Iniciar Configuración
    char *path= getcwd(NULL, 0);    
    string_append(&path, "/io.config");
	config = config_create(path);
    free(path);

    char* puertoDeKernel = malloc(4);   //Iniciar conexión-cliente con Kernel
    puertoDeKernel = config_get_string_value(config, "PUERTODEKERNEL");
    printf("Abriendo puerto %s\n", puertoDeKernel);
    int conexionKernel = conectarAServidor(puertoDeKernel);
    free(puertoDeKernel);
    printf("ConexiónKernel: %d\n", conexionKernel);
    //Conexiones hechas-------------------------------------------------
    printf("\n\n\n\n\n\n\n\n\n\n\n");

    

    return 0;
}