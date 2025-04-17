#include <utils/hello.h>
#include<commons/log.h>
#include<commons/config.h>
#include<unistd.h>

#include<netdb.h>

int crearServidor(char* puerto);

int main(int argc, char* argv[]) {
    saludar("memoria");

    t_log* logger = log_create("memoria.log", "MEMORIA", true, LOG_LEVEL_INFO);

    t_config* config;           //Iniciar Configuración
    char *path= getcwd(NULL, 0);    
    string_append(&path, "/memoria.config");
	config = config_create(path);
    free(path);                 
    
    char* puerto1 = malloc(4);     //Iniciar conexión-server con Kernel
    puerto1 = config_get_string_value(config, "PUERTO1");
    log_info(logger, "Esperando conexión del Kernel en puerto %s", puerto1);
    int conexionKernel = crearServidor(puerto1);
    free(puerto1);
    //Para recibir mensajes (en una variable x inicializada)(del mismo tipo que envía)
    //recv(conexionKernel, &x, sizeof(x), MSG_WAITALL);

    char* puerto2 = malloc(4);     //Iniciar conexión-server con CPU
    puerto2 = config_get_string_value(config, "PUERTO2");
    log_info(logger, "Esperando conexión de CPU en puerto %s", puerto2);
    int conexionCPU = crearServidor(puerto2);
    free(puerto2);
    //Para recibir mensajes (en una variable x inicializada)(del mismo tipo que envía)
    //recv(conexionCPU, &x, sizeof(x), MSG_WAITALL);

    return 0;
}


int crearServidor(char puerto[4]){
    //Crear socket
    int err;
    struct addrinfo hints, *server_info;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;

    err = getaddrinfo(NULL, puerto, &hints, &server_info);

    int fd_escucha = socket(server_info->ai_family, 
                            server_info->ai_socktype,
                            server_info->ai_protocol);

    //bind & listen
    err = setsockopt(fd_escucha, SOL_SOCKET, SO_REUSEPORT, &(int){1}, sizeof(int));
    err = bind(fd_escucha, server_info->ai_addr, server_info->ai_addrlen);
    err = listen(fd_escucha, SOMAXCONN);
    freeaddrinfo(server_info);
    //accept
    int fd_conexion = accept(fd_escucha, NULL, NULL);
    printf("Conexión establecida en puerto %s\n", puerto);

    //Handshake
    size_t bytes;
    int32_t handshake;
    int32_t resultOk = 0;
    int32_t resultError = -1;

    bytes = recv(fd_conexion, &handshake, sizeof(int32_t), MSG_WAITALL);
    if (handshake == 1)
    {
        bytes = send(fd_conexion, &resultOk, sizeof(int32_t), 0);
        printf("Conexión exitosa!\n");
    } else {
        bytes = send(fd_conexion, &resultError, sizeof(int32_t), 0);
        printf("Conexión fallida u.u\n");
    }
    
    return fd_conexion;
}