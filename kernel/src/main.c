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

typedef struct{
    uint32_t pid;
    uint32_t pc;
    uint32_t me;
    uint32_t mt;
} t_pcb;

typedef struct{
    uint32_t size;
    uint32_t offset;
    void* stream;
} t_buffer;

typedef struct{
    uint8_t cod_op;
    t_buffer* buffer;
} t_paquete;

t_buffer* serializar_pcb (t_pcb* pcb){
    t_buffer* buffer = malloc(sizeof(t_buffer));

    buffer->size = sizeof(uint32_t) * 4;
    buffer->offset = 0;
    buffer->stream = malloc(buffer->size);

    memcpy(buffer->stream + buffer->offset, &pcb->pid, sizeof(uint32_t));
    buffer->offset += sizeof(uint32_t);
    memcpy(buffer->stream + buffer->offset, &pcb->pc, sizeof(uint32_t));
    buffer->offset += sizeof(uint32_t);
    memcpy(buffer->stream + buffer->offset, &pcb->me, sizeof(uint32_t));
    buffer->offset += sizeof(uint32_t);
    memcpy(buffer->stream + buffer->offset, &pcb->mt, sizeof(uint32_t));
    buffer->offset += sizeof(uint32_t);

    return buffer;
}

void enviar_pcb(int socket, t_pcb* pcb, int cod_op){
    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->cod_op = cod_op;
    paquete->buffer = serializar_pcb(pcb);

    void* a_enviar = malloc(paquete->buffer->size + sizeof(uint8_t) + sizeof(uint32_t));
    int offset = 0;

    memcpy(a_enviar + offset, &(paquete->cod_op), sizeof(uint8_t));
    offset += sizeof(uint8_t);
    memcpy(a_enviar + offset, &(paquete->buffer->size), sizeof(uint32_t));
    offset += sizeof(uint32_t);
    memcpy(a_enviar + offset, &(paquete->buffer->stream), paquete->buffer->size);

    send(socket, a_enviar, paquete->buffer->size + offset, 0);

    free(a_enviar);
    free(paquete->buffer->stream);
    free(paquete->buffer);
    free(paquete);
}

int main(int argc, char* argv[]) {
    saludar("kernel");
    
    t_pcb* pcb = malloc(sizeof(t_pcb));
    pcb->me = 1;
    pcb->mt = 1;
    pcb->pc = 1;
    pcb->pid = 1;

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

    enviar_pcb(conexionMemoria, pcb, 9);

    
    //Iniciar conexión-server con CPU
    char* puertoCPU1 = config_get_string_value(config, "PUERTOCPU1");
    log_info(logger, "Esperando conexión de CPU en puerto %s", puertoCPU1); 
    int conexionCPU1 = crearServidor(puertoCPU1);


    //Iniciar conexión-server con I/O
    char* puertoIO1 = config_get_string_value(config, "PUERTOIO1");
    log_info(logger, "Esperando conexion de IO en puerto %s", puertoIO1); 
    int conexionIO1 = crearServidor(puertoIO1);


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
