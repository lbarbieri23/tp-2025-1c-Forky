#include <utils/hello.h>
#include<commons/log.h>
#include<commons/config.h>
#include<unistd.h>

#include<netdb.h>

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

int crearServidor(char* puerto);

t_pcb* deserializar_pcb(t_buffer* buffer){
    t_pcb* pcb = malloc(sizeof(t_pcb));
    void* stream = buffer->stream;

    memcpy(&(pcb->pid), stream, sizeof(uint32_t));
    stream += sizeof(uint32_t);
    memcpy(&(pcb->pc), stream, sizeof(uint32_t));
    stream += sizeof(uint32_t);
    memcpy(&(pcb->me), stream, sizeof(uint32_t));
    stream += sizeof(uint32_t);
    memcpy(&(pcb->mt), stream, sizeof(uint32_t));
    return pcb;
}

int main(int argc, char* argv[]) {
    saludar("memoria");

    t_log* logger = log_create("memoria.log", "MEMORIA", true, LOG_LEVEL_INFO);

    t_config* config;           //Iniciar Configuración
    char *path= getcwd(NULL, 0);    
    string_append(&path, "/memoria.config");
	config = config_create(path);
    free(path);                 
    
    //Iniciar conexión-server con Kernel
    char* puerto1 = config_get_string_value(config, "PUERTO1");
    log_info(logger, "Esperando conexión del Kernel en puerto %s", puerto1);
    int conexionKernel = crearServidor(puerto1);
 
    //Para recibir mensajes (en una variable x inicializada)(del mismo tipo que envía)
    //recv(conexionKernel, &x, sizeof(x), MSG_WAITALL);

    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->buffer = malloc(sizeof(t_buffer));

    recv(conexionKernel, &(paquete->cod_op), sizeof(uint8_t), 0);
    recv(conexionKernel, &(paquete->buffer->size), sizeof(uint32_t), 0);
    paquete->buffer->stream = malloc(paquete->buffer->size);
    recv(conexionKernel, paquete->buffer->stream, paquete->buffer->size, 0);

    switch (paquete->cod_op)
    {
    case 9:
        t_pcb* pcb = deserializar_pcb(paquete->buffer);
        printf("llegó \n");
        free(pcb);
        break;
    
    default:
        printf("no llegó :(");
        break;
    }
    free(paquete->buffer->stream);
    free(paquete->buffer);
    free(paquete);
    
    //Iniciar conexión-server con CPU
    char* puerto2 = config_get_string_value(config, "PUERTO2");
    log_info(logger, "Esperando conexión de CPU en puerto %s", puerto2);
    int conexionCPU = crearServidor(puerto2);

    config_destroy(config);
    log_destroy(logger);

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
