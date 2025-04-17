#include <utils/hello.h>

#include<stdio.h>
#include<stdlib.h>
#include<commons/log.h>
#include<commons/string.h>
#include<commons/config.h>
#include<commons/collections/list.h>
#include<readline/readline.h>
#include<unistd.h>

#include<netdb.h>

int conectarAServidor(char* puerto);
int crearServidor(char* puerto);

int main(int argc, char* argv[]) {
    saludar("kernel");
    
    t_log* logger = log_create("kernel.log", "KERNEL", true, LOG_LEVEL_INFO);

    t_config* config;           //Iniciar Configuración
    char *path= getcwd(NULL, 0);    
    string_append(&path, "/kernel.config");
	config = config_create(path);
    free(path);

    //Iniciar conexión-cliente con Memoria
    char* puertoDeMemoria = config_get_string_value(config, "PUERTODEMEMORIA");
    log_info(logger, "Conectando a memoria en puerto %s", puertoDeMemoria); 
    int conexionMemoria = conectarAServidor(puertoDeMemoria);

    //Para enviar mensajes (con una variable x inicializada)(del mismo tipo que recibe)
    //send(conexionMemoria, &x, sizeof(x), MSG_WAITALL);

    
    //Iniciar conexión-server con CPU
    char* puertoCPU1 = config_get_string_value(config, "PUERTOCPU1");
    log_info(logger, "Esperando conexión de CPU en puerto %s", puertoCPU1); 
    int conexionCPU1 = crearServidor(puertoCPU1);

    //Para recibir mensajes (en una variable x inicializada)(del mismo tipo que envía)
    //recv(conexionCPU1, &x, sizeof(x), MSG_WAITALL);


    //Iniciar conexión-server con I/O
    char* puertoIO1 = config_get_string_value(config, "PUERTOIO1");
    log_info(logger, "Esperando conexion de IO en puerto %s", puertoIO1); 
    int conexionIO1 = crearServidor(puertoIO1);

    //Para recibir mensajes (en una variable x inicializada)(del mismo tipo que envía)
    //recv(conexionIO1, &x, sizeof(x), MSG_WAITALL);

    t_list* modulos = list_create();
    list_add(modulos, "CPU");
    list_add(modulos, "IO");

    log_info(logger, "Primer modulo en lista: %s", (char*) list_get(modulos, 0));

    list_destroy(modulos);

    config_destroy(config);
    log_destroy(logger);

    return 0;
}


int conectarAServidor(char puerto[4]){
    //Crear socket
    int err;
    struct addrinfo hints, *server_info;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    err = getaddrinfo("127.0.0.1", puerto, &hints, &server_info);

    int fd_conexion = socket(server_info->ai_family, 
                            server_info->ai_socktype,
                            server_info->ai_protocol);

    
    //accept
    err = connect(fd_conexion, server_info->ai_addr, server_info->ai_addrlen);
    freeaddrinfo(server_info);
    printf("Conexión establecida en puerto %s\n", puerto);
    size_t bytes;
    int32_t handshake = 1;
    int32_t result;
    bytes = send(fd_conexion, &handshake, sizeof(int32_t), 0);
    bytes = recv(fd_conexion, &result, sizeof(int32_t), MSG_WAITALL);
    if (result == 0)
    {
        printf("Conexión exitosa!\n");
    }else{
        printf("Conexión fallida :c\n");
    }      
    return fd_conexion;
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
