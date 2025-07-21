#include <utils/funcionesComunes.h>

//-------------------------------------t_generico-------------------------------------//

t_generico* crear_generico(uint32_t data1, uint32_t data2, const char* str_generico) {
    t_generico* generico = malloc(sizeof(t_generico));
    generico->data1 = data1;
    generico->data2 = data2;
    string_a_generico(generico, str_generico);
    return generico;
}   

void string_a_generico(t_generico* generico, const char* str_generico) {
    generico->string_length = strlen(str_generico) + 1; // +1 para el '\0'
    generico->str_generico = malloc(generico->string_length);
    strcpy(generico->str_generico, str_generico);
}

void destroy_generico(t_generico* generico) {
    free(generico->str_generico);
    free(generico);
}

int enviar_generico(int socket, uint8_t codigo_operacion, t_generico *generico) {
    uint32_t tamano_total;
    tamano_total = sizeof(uint32_t);   //variable para dejar el tamaño de lo que se envía, dado por empaquetar_generico()
    void *generico_empaquetado = empaquetar_generico(codigo_operacion, generico, &tamano_total);
    send(socket, generico_empaquetado, tamano_total, 0);
    free(generico_empaquetado);
    return 0; // Éxito
}


t_generico* recibir_generico(int socket, uint8_t* codop) {
    
    //paquete entero= {codigo_operacion + tamaño_del_buffer + pid + tamanio + string_length + str_generico}
    recv(socket, codop, sizeof(uint8_t), 0);   //sacamos codigo_operacion
    //queda  paquete= {tamaño_del_buffer + pid + tamanio + string_length + str_generico}
    
    uint32_t tamanio=0; 
    recv(socket, &tamanio, sizeof(uint32_t), 0);    //sacamos tamaño_del_buffer
    //queda  paquete= {pid + tamanio + string_length + str_generico}

    t_buffer* buffer = buffer_create(tamanio);    //creamos un buffer del tamaño y...
    recv(socket, buffer->stream, buffer->size, 0);//guardamos ahí el resto de los datos

    t_generico* generico = deserializar_generico(buffer);
    buffer_destroy(buffer);
    return generico;
}

t_buffer *serializar_generico(t_generico *generico) {
    t_buffer *buffer = buffer_create(
        sizeof(uint32_t) + // Tamaño de dato 1
        sizeof(uint32_t) + // Tamaño de dato 2 
        sizeof(uint32_t) + // Tamaño de string_length
        generico->string_length //Tamaño del str_generico
    );
    buffer_add_uint32(buffer, generico->data1); //Añadir data1
    buffer_add_uint32(buffer, generico->data2); //Añadir dato2
    buffer_add_uint32(buffer, generico->string_length); //Añadir string_length
    buffer_add(buffer, generico->str_generico, generico->string_length); //Añadir string
    return buffer;
}

t_generico* deserializar_generico(t_buffer *buffer) {
    t_generico *generico = malloc(sizeof(t_generico));
    //pasamos el stream de datos: {data1 + data2 + string_length + str_generico}
    //a la estructura generico

    generico->data1 = buffer_read_uint32(buffer);       //sacamos data1, queda {tamanio + string_length + str_generico}
    generico->data2 = buffer_read_uint32(buffer);       //sacamos data2, queda {string_length + str_generico}
    generico->string_length = buffer_read_uint32(buffer);//sacamo string_length, queda {str_generico}

    generico->str_generico = malloc(generico->string_length); //asignamos memoria para el str_generico
    buffer_read(buffer, generico->str_generico, generico->string_length);//leemos el buffer. Guardamos en str_generico la cantidad de bytes de string_length

    return generico;
}

void* empaquetar_generico(uint8_t codigo_operacion, t_generico* generico, uint32_t* tamanio_total) {

    t_buffer* buffer = serializar_generico(generico);

    *tamanio_total =   (sizeof(uint8_t) + //tamaño de codigo_operacion
                        sizeof(uint32_t)+ //tamaño del buffer->size
                        buffer->size);    //tamaño del buffer->stream

    void* stream = malloc(*tamanio_total);
    int offset = 0;
    memcpy(stream + offset, &codigo_operacion, sizeof(uint8_t)); // stream = {codop}
    offset += sizeof(uint8_t);  //desplazar el offset
    memcpy(stream + offset, &(buffer->size), sizeof(uint32_t));    // stream = {codop + buffer->size}
    offset += sizeof(uint32_t); //desplazar el offset
    memcpy(stream + offset, (buffer->stream), buffer->size); // stream = {codop + buffer->size + buffer->stream}
    buffer_destroy(buffer); // Liberar el buffer

    return stream;
}

//-------------------------------------FIN t_generico-------------------------------------//

int crearServidor(char puerto[6]){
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

    return fd_escucha;
}

int aceptarCliente(int fd_escucha) {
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

int conectarAServidor(char puerto[4], char* ip){
    //Crear socket
    int err;
    struct addrinfo hints, *server_info;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    err = getaddrinfo(ip, puerto, &hints, &server_info);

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