#include <utils/hello.h>
#include<commons/log.h>
#include<commons/config.h>
#include<unistd.h>

#include<netdb.h>
#include<stdio.h>
#include<stdlib.h>

int conectarAServidor(char* puerto);

int main(int argc, char* argv[]) {
    saludar("cpu");

    t_log* logger = log_create("cpu.log", "CPU", true, LOG_LEVEL_INFO);

    t_config* config;           //Iniciar Configuración
    char *path= getcwd(NULL, 0);    
    string_append(&path, "/cpu.config");
	config = config_create(path);
    free(path);

    char* puertoDeMemoria = malloc(4);   //Iniciar conexión-cliente con Memoria
    puertoDeMemoria = config_get_string_value(config, "PUERTODEMEMORIA");
    log_info(logger, "Conectando a Memoria en puerto %s", puertoDeMemoria);
    int conexionMemoria = conectarAServidor(puertoDeMemoria);
    free(puertoDeMemoria);
    //Para enviar mensajes (con una variable x inicializada)(del mismo tipo que recibe)
    //send(conexionMemoria, &x, sizeof(x), MSG_WAITALL);

 
    char* puertoDeKernel = malloc(4);   //Iniciar conexión-cliente con Kernel
    puertoDeKernel = config_get_string_value(config, "PUERTODEKERNEL");
    log_info(logger, "Conectando a Kernel en puerto %s", puertoDeKernel);
    int conexionKernel = conectarAServidor(puertoDeKernel);
    free(puertoDeKernel);
    //Para enviar mensajes (con una variable x inicializada)(del mismo tipo que recibe)
    //send(conexionKernel, &x, sizeof(x), MSG_WAITALL);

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
    bytes = send(fd_conexion, &handshake, sizeof(int32_t), MSG_NOSIGNAL);
    bytes = recv(fd_conexion, &result, sizeof(int32_t), MSG_WAITALL);
    if (result == 0)
    {
        printf("Conexión exitosa!\n");
    }else{
        printf("Conexión fallida T-T\n");
    }      
    return fd_conexion;
}


