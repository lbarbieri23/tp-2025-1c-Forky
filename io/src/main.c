#include <utils/hello.h>
#include <utils/funcionesComunes.h>
#include <utils/tads.h>
#include <commons/log.h>
#include <commons/config.h>
#include <commons/string.h>
#include <readline/readline.h>

#define IO_CONFIG_PATH "io.config"

int main(int argc, char* argv[]) {
    saludar("io");
    t_config* config;           //Iniciar Configuración
    char *path= getcwd(NULL, 0);    
    string_append(&path, "/io.config");
	config = config_create(path);
    free(path);

    char* puertoDeKernel = malloc(5);   //Iniciar conexión-cliente con Kernel
    puertoDeKernel = config_get_string_value(config, "PUERTODEKERNEL");
    printf("Abriendo puerto %s\n", puertoDeKernel);
    int conexionKernel = conectarAServidor(puertoDeKernel);

    free(puertoDeKernel);

    if (conexionKernel < 0) {
        log_error(logger, "IO: no se pudo conectar al Kernel");
        return EXIT_FAILURE;
    }
    log_info(logger, "IO: conexión establecida, socket %d", conexionKernel);



    //Bucle de atención a peticiones I/O
    while (1) {
        uint8_t codop;
        // recibir_generico encapsula recibir operacion + buffer + deserializar en t_generico
        t_generico* gen = recibir_generico(conexionKernel, &codop);

        if (codop == OP_IO_REQUEST) {  //OP_IO_REQUEST DEBE SER CONFIGURADO EN EL KERNEL
            int pid    = gen->data1;   //
            int rafaga = atoi(gen->string);

            log_info(logger, "PID %d: inicio I/O %d ms", pid, rafaga);
            usleep(rafaga * 1000);
            log_info(logger, "PID %d: fin I/O", pid);

            // Enviar respuesta de completado
            t_generico* resp = crear_generico(pid);
            enviar_generico(conexionKernel, OP_IO_COMPLETE, resp); //OP_IO_COMPLETE DEBE SER CONFIGURADO EN EL KERNEL
            destroy_generico(resp);
        }

        // Liberar estructura recibida
        destroy_generico(gen);
    }

    //Cierre (no alcanzado)
    log_destroy(logger);
    close(conexionKernel);
    return EXIT_SUCCESS;
}