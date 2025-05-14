#include <utils/funcionesComunes.h>

void miFuncion() {
    printf("Esta es mi función personalizada!\n");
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
    if (err == -1) {
        printf("Error al hacer bind\n");
        close(fd_escucha);
        return -1;  //Terminar
    }

    //accept
    int fd_conexion = accept(fd_escucha, NULL, NULL);
    //printf("Conexión establecida en puerto %s\n", puerto);

    //Handshake
    size_t bytes;
    int32_t handshake;
    int32_t resultOk = 0;
    int32_t resultError = -1;

    bytes = recv(fd_conexion, &handshake, sizeof(int32_t), MSG_WAITALL);
    if (bytes == -1) {
        printf("Error al enviar el handshake\n");
        close(fd_conexion);
        return -1;  //Terminar
    }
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
    if (err == -1) {
        printf("Error al conectar con %s\n", puerto);
        close(fd_conexion);
        return -1;  //Terminar
    }
    printf("Conexión establecida en puerto %s\n", puerto);
    size_t bytes;
    int32_t handshake = 1;
    int32_t result;

    bytes = send(fd_conexion, &handshake, sizeof(int32_t), 0);
    bytes = recv(fd_conexion, &result, sizeof(int32_t), MSG_WAITALL);
    if (bytes == -1) {
        printf("Error al enviar el handshake\n");
        close(fd_conexion);
        return -1;  //Terminar
    }

    if (result == 0)
    {
        printf("Conexión exitosa!\n");
    }else{
        printf("Conexión fallida T-T\n");
    }      
    return fd_conexion;
}

t_buffer* buffer_create(uint32_t size) {    //size = sizeof(struct)
    t_buffer* buffer = malloc(sizeof(t_buffer));
    buffer->size = size;
    buffer->offset = 0;
    buffer->stream = malloc(buffer->size);
    memset(buffer->stream, 0, size); // Inicializa el stream con ceros
    return buffer;
}

void buffer_destroy(t_buffer* buffer) {
    if (buffer != NULL) {
        free(buffer->stream);
        free(buffer);    
    }else{
        printf("Error: buffer es NULL\n");
    }
}

void buffer_add(t_buffer* buffer, void* data, uint32_t size) {  
    memcpy(buffer->stream + buffer->offset, data, size);
    buffer->offset += size;
}

void buffer_add_uint32(t_buffer *buffer, uint32_t data) {
    buffer_add(buffer, &data, sizeof(uint32_t));
}

void buffer_add_uint8(t_buffer *buffer, uint8_t data) {
    buffer_add(buffer, &data, sizeof(uint8_t));
}

void buffer_add_string(t_buffer *buffer, uint32_t length, char *string) {
    buffer_add(buffer, &length, sizeof(uint32_t));
    buffer_add(buffer, string, length);
}

void buffer_read(t_buffer* buffer, void* data, uint32_t size) {
    memcpy(data, buffer->stream + buffer->offset, size);
    buffer->offset += size;
}

uint32_t buffer_read_uint32(t_buffer *buffer) {
    uint32_t data;
    buffer_read(buffer, &data, sizeof(uint32_t));
    return data;
}

uint8_t buffer_read_uint8(t_buffer *buffer) {
    uint8_t data;
    buffer_read(buffer, &data, sizeof(uint8_t));
    return data;
}