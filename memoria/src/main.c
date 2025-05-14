#include <utils/hello.h>
#include <utils/funcionesComunes.h>
#include <utils/tads.h>
#include <commons/log.h>
#include <commons/config.h>
#include <commons/string.h>


int main(int argc, char* argv[]) {
    saludar("memoria");

    t_config* config;           //Iniciar Configuración
    char *path= getcwd(NULL, 0);    
    string_append(&path, "/memoria.config");
	config = config_create(path);
    free(path);                 
    
    char* puerto1 = malloc(4);     //Iniciar conexión-server con Kernel
    puerto1 = config_get_string_value(config, "PUERTO1");
    printf("Abriendo puerto %s\n", puerto1);
    int conexionKernel = crearServidor(puerto1);
    free(puerto1);

    char* puerto2 = malloc(4);     //Iniciar conexión-server con CPU
    puerto2 = config_get_string_value(config, "PUERTO2");
    printf("Abriendo puerto %s\n", puerto2);
    int conexionCPU = crearServidor(puerto2);
    free(puerto2);
    //Conexiones hechas-------------------------------------------------
    printf("\n\n\n\n\n\n\n\n\n\n\n");

    uint8_t codop = 0;
    t_generico* generic = recibir_generico(conexionKernel, &codop);
    // Verificar el código de operación
    printf("Código de operación recibido: %d\n", codop);

    // Verificar los datos deserializados
    printf("Data1 recibido: %d\n", generic->data1);
    printf("Data2 recibido: %d\n", generic->data2);
    printf("Longitud del string recibido: %d\n", generic->string_length);
    printf("String recibido: %s\n", generic->string);

    return 0;
}



