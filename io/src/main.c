#include <utils/hello.h>
#include "../../utils/src/utils/funcionesComunes.h"
#include <utils/tads.h>
#include <commons/log.h>
#include <commons/config.h>
#include <commons/string.h>
#include <readline/readline.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <netdb.h>
#include <sys/socket.h>

#define IO_CONFIG_PATH "io.config"
#define OP_IO_REQUEST   20
#define OP_IO_COMPLETE  21
#define OP_HANDSHAKE    10
#define OP_IO_GET_WORK  23
#define OP_IO_DISCONNECT 24

int main(int argc, char* argv[]) {
    saludar("io");
    // Validar parámetros de entrada
    char* nombre_interfaz;
    char *path = getcwd(NULL, 0);



    string_append(&path, "/"); 
    if (argc == 2) { // commando y config
        nombre_interfaz = "DISCO";
        printf("Uso: %s [nombre_interfaz]\n", nombre_interfaz);
        //return EXIT_FAILURE;
        string_append(&path, argv[1]);
    } else if (argc == 3) { // commando, nombre_interfaz y config
        nombre_interfaz = argv[1];
        printf("Uso: %s [nombre_interfaz]\n", nombre_interfaz);
        string_append(&path, argv[2]);
    } else {
        printf("IO: incorrecta cantidad de parámetros\n");
        return EXIT_FAILURE;
    }
    //Iniciar Configuración
    t_config* config;   
	config = config_create(path);
    
    t_log_level log_level = log_level_from_string(config_get_string_value(config, "LOG_LEVEL"));
    
    t_log* logger;
    logger = log_create("io.log", "IO", true, log_level);
    log_info(logger, "archivo configuracion: %s", path);
    

    free(path);
    
    log_info(logger, "Iniciando interfaz IO: %s", nombre_interfaz);
    
    char* puertoDeKernel = config_get_string_value(config, "PUERTO_KERNEL");   //Iniciar conexión-cliente con Kernel
    printf("Abriendo puerto %s\n", puertoDeKernel);
    char* ip = config_get_string_value(config, "IP_KERNEL");
    // Crear socket y conectar (sin handshake automático)
    int err;
    struct addrinfo hints, *server_info;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    err = getaddrinfo(ip, puertoDeKernel, &hints, &server_info);

    int conexionKernel = socket(server_info->ai_family, 
                            server_info->ai_socktype,
                            server_info->ai_protocol);

    err = connect(conexionKernel, server_info->ai_addr, server_info->ai_addrlen);
    freeaddrinfo(server_info);
    printf("Conexión Kernel: %d\n err: %d\n", conexionKernel, err);
    printf("ip: %s\n puerto: %s\n", ip, puertoDeKernel);
    if (err == -1) {
        log_error(logger, "IO: no se pudo conectar al Kernel");
        return EXIT_FAILURE;
    }

    // Handshake enviando el nombre de la interfaz
    char handshake[10];
    strcpy(handshake, nombre_interfaz);
    send(conexionKernel, handshake, sizeof("DISCO"), 0);

    log_info(logger, "IO: handshake completado, interfaz '%s' registrada", nombre_interfaz);

    //Bucle de polling para solicitar trabajo del Kernel
    while (1) {
        // 1) Solicitar trabajo al Kernel
        //
        int conexionKernel_work = conectarAServidor(puertoDeKernel, ip);
        if (conexionKernel_work < 0) {
            log_error(logger, "No se pudo conectar al Kernel para solicitar trabajo");
            sleep(1);
            continue;
        }
        //

        t_generico* solicitud = crear_generico(0, 0, nombre_interfaz);
        enviar_generico(conexionKernel_work, OP_IO_GET_WORK, solicitud);
        destroy_generico(solicitud);
        close(conexionKernel_work);
            sleep(1);
        //
        // t_generico* solicitud = crear_generico(0, 0, nombre_interfaz);
        // if (enviar_generico(conexionKernel_work, OP_IO_GET_WORK, solicitud) < 0) {
        //     log_error(logger, "Error al solicitar trabajo al Kernel");
        //     destroy_generico(solicitud);
        //     close(conexionKernel_work);
        //     sleep(1);
        //     continue;
        // }
        destroy_generico(solicitud);
        //
        
        // 2) Recibir respuesta del Kernel
        uint8_t codop;
        t_generico* trabajo = recibir_generico(conexionKernel, &codop);
        
        if (trabajo && codop == OP_IO_REQUEST) {
            // Verificar si hay trabajo real
            if (strcmp(trabajo->str_generico, "NO_WORK") == 0) {
                // No hay trabajo - esperar antes de volver a preguntar
                destroy_generico(trabajo);
                //close(conexionKernel_work);
                sleep(1);
                continue;
            }
            
            int pid = trabajo->data1;
            int tiempo_io = trabajo->data2;
            
            log_info(logger, "## PID: %d - Inicio de IO - Tiempo: %d", pid, tiempo_io);
            usleep(tiempo_io * 1000);
            log_info(logger, "## PID: %d - Fin de IO", pid);
            
            // 3) Notificar  al Kernel
            //
            int conexionKernel_complete = conectarAServidor(puertoDeKernel, ip);
            if (conexionKernel_complete >= 0) {
                t_generico* completado = crear_generico(pid, 0, nombre_interfaz);
                if (enviar_generico(conexionKernel, OP_IO_COMPLETE, completado) < 0) {
                    log_error(logger, "Error al notificar completación al Kernel");
                }
                destroy_generico(completado);
                //close(conexionKernel_complete);
            }
            //
        }
        
        if (trabajo) destroy_generico(trabajo);
        
        // Breve pausa antes de solicitar más trabajo
        usleep(100000); // 100ms
    }

    //Cierre (no alcanzado normalmente)
    // Enviar desconexión si fuera necesario
    int conexionKernel_disconnect = conectarAServidor(puertoDeKernel, ip);
    if (conexionKernel_disconnect >= 0) {
        t_generico* disconnect_msg = crear_generico(0, 0, nombre_interfaz);
        enviar_generico(conexionKernel_disconnect, OP_IO_DISCONNECT, disconnect_msg);
        destroy_generico(disconnect_msg);
        close(conexionKernel_disconnect);
    }
    
    log_destroy(logger);
    config_destroy(config);
    return EXIT_SUCCESS;
}