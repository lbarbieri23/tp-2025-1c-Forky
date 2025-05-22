#include <utils/hello.h>
#include <utils/funcionesComunes.h>
#include <utils/tads.h>
#include <commons/log.h>
#include <commons/config.h>
#include <commons/string.h>


int main(int argc, char* argv[]) {
    saludar("cpu");
    
    t_config* config;           //Iniciar Configuración
    char *path= getcwd(NULL, 0);    
    string_append(&path, "/cpu.config");
	config = config_create(path);
    free(path);

    char* puertoDeMemoria = malloc(4);   //Iniciar conexión-cliente con Memoria
    puertoDeMemoria = config_get_string_value(config, "PUERTODEMEMORIA");
    printf("Abriendo puerto %s\n", puertoDeMemoria);
    int conexionMemoria = conectarAServidor(puertoDeMemoria);
    free(puertoDeMemoria);
    printf("ConexiónMemoria: %d\n", conexionMemoria);
     
    char* puertoDeKernel = malloc(4);   //Iniciar conexión-cliente con Kernel
    puertoDeKernel = config_get_string_value(config, "PUERTODEKERNEL");
    printf("Abriendo puerto %s\n", puertoDeKernel);
    int conexionKernel = conectarAServidor(puertoDeKernel);
    free(puertoDeKernel);
    printf("ConexiónKernel: %d\n", conexionKernel);
    //Conexiones hechas-------------------------------------------------
    printf("\n\n\n\n\n\n\n\n\n\n\n");


    //uint8_t codop = 0;
    //while (true)
    //{
        //fetch
        //t_pedido_instruccion* pedido = crear_pedido_instruccion(proceso->pid, 1);
        //enviar_pedido_instruccion(conexionMemoria, 0, pedido);
        //t_instruccion* instruccion = recibir_instruccion(conexionMemoria, &codop);

        //decode
        //printf("Nose veamos %d\n", instruccion->operacion);
    //}
    
    
    return 0;
}



