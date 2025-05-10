#include <utils/hello.h>
#include<commons/log.h>
#include<commons/config.h>
#include<unistd.h>

#include<netdb.h>
typedef struct {
    uint32_t size; // Tamaño del payload
    uint32_t offset; // Desplazamiento dentro del payload
    void* stream; // Payload
} t_buffer;

//@brief autoexplicativo je
t_buffer* buffer_create(uint32_t size) {    //size = sizeof(struct)
    t_buffer* buffer = malloc(sizeof(t_buffer));
    buffer->size = size;
    buffer->offset = 0;
    buffer->stream = malloc(buffer->size);
    memset(buffer->stream, 0, size); // Inicializa el stream con ceros
    return buffer;
}
//@brief Libera memoria del buffer
void buffer_destroy(t_buffer* buffer) {
    if (buffer != NULL) {
        free(buffer->stream);
        free(buffer);    
    }else{
        printf("Error: buffer es NULL\n");
    }
}
//@brief carga el dato del stream al buffer. size = sizeof(tipo del dato)
void buffer_add(t_buffer* buffer, void* data, uint32_t size) {  
    memcpy(buffer->stream + buffer->offset, data, size);
    buffer->offset += size;
}
//@brief añade dato del tipo uin32_t al buffer
void buffer_add_uint32(t_buffer *buffer, uint32_t data) {
    buffer_add(buffer, &data, sizeof(uint32_t));
}
//@brief añade dato del tipo uin8_t al buffer
void buffer_add_uint8(t_buffer *buffer, uint8_t data) {
    buffer_add(buffer, &data, sizeof(uint8_t));
}
//@brief añade longitud del string al buffer, luego añade el string
void buffer_add_string(t_buffer *buffer, uint32_t length, char *string) {
    buffer_add(buffer, &length, sizeof(uint32_t));
    buffer_add(buffer, string, length);
}
//@brief carga el dato del buffer al stream y avanza el offset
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

typedef struct {
    uint8_t codigo_operacion;
    t_buffer* buffer;
} t_paquete;

typedef struct {
    uint32_t data1;
    uint32_t data2;
    char* string;
    uint32_t string_length;
} t_generico;

//@brief serializa la estructura generico y devuelve un puntero a un buffer
t_buffer *serializar_generico(t_generico *generico) {
    t_buffer *buffer = buffer_create(
        sizeof(uint32_t) + // Tamaño de dato 1
        sizeof(uint32_t) + // Tamaño de dato 2 
        sizeof(uint32_t) + // Tamaño de string_length
        generico->string_length //Tamaño del string
    );
    buffer_add_uint32(buffer, generico->data1); //Añadir data1
    buffer_add_uint32(buffer, generico->data2); //Añadir data2
    buffer_add_uint32(buffer, generico->string_length); //Añadir string_length
    buffer_add(buffer, generico->string, generico->string_length); //Añadir string
    return buffer;
}

//@brief deserializa el buffer y devuelve un puntero a la estructura generico
t_generico* deserializar_generico(t_buffer *buffer) {
    t_generico *generico = malloc(sizeof(t_generico));
    //pasamos el stream de datos: {data1 + data2 + string_length + string}
    //a la estructura generico

    generico->data1 = buffer_read_uint32(buffer);       //sacamos data1, queda {data2 + string_length + string}
    generico->data2 = buffer_read_uint32(buffer);       //sacamos data2, queda {string_length + string}
    generico->string_length = buffer_read_uint32(buffer);//sacamo string_length, queda {string}

    generico->string = malloc(generico->string_length); //asignamos memoria para el string
    buffer_read(buffer, generico->string, generico->string_length);//leemos el buffer. Guardamos en string la cantidad de bytes de string_length

    return generico;
}

//@brief empaqueta la estructura generico con un código de operación y devuelve un puntero a un stream
//@brief deja en el int* que le pases el tamaño del paquete, útil para después
void* empaquetar_generico(uint8_t codigo_operacion, t_generico* generic, uint32_t* tamanio_total) {

    t_buffer* buffer = serializar_generico(generic);

    *tamanio_total =   (sizeof(uint8_t) + //tamaño de codigo_operacion
                        sizeof(uint32_t)+ //tamaño del buffer->size
                        buffer->size);    //tamaño del buffer->stream
    printf("emtamaño total: %d\n", *tamanio_total);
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

int enviar_generico(int socket, uint8_t codigo_operacion, t_generico *generic) {
    int tamano_total;   //variable para dejar el tamaño de lo que se envía, dado por empaquetar_generico()
    
    void *generico_empaquetado = empaquetar_generico(codigo_operacion, generic, &tamano_total);
    printf("tamaño total: %d\n", tamano_total);
    send(socket, generico_empaquetado, tamano_total, 0);
    free(generico_empaquetado);
    return 0; // Éxito
}

//@brief genera un t_generico a partir de un paquete de datos (stream). Devuelve el código de operación en el segundo argumento
t_generico* recibir_generico(int socket, uint32_t* codop) {
    
    //paquete entero= {codigo_operacion + tamaño_del_buffer + data1 + data2 + string_length + string}
    recv(socket, codop, sizeof(uint8_t), 0);   //sacamos codigo_operacion
    //queda  paquete= {tamaño_del_buffer + data1 + data2 + string_length + string}
    
    uint32_t tamanio=0; 
    recv(socket, &tamanio, sizeof(uint32_t), 0);    //sacamos tamaño_del_buffer
    //queda  paquete= {data1 + data2 + string_length + string}

    t_buffer* buffer = buffer_create(tamanio);    //creamos un buffer del tamaño y...
    recv(socket, buffer->stream, buffer->size, 0);//guardamos ahí el resto de los datos

    t_generico* generico = deserializar_generico(buffer);
    buffer_destroy(buffer);
    return generico;
}



int main(int argc, char* argv[]) {
    saludar("memoria");

    t_config* config;           //Iniciar Configuración
    char *path= getcwd(NULL, 0);    
    string_append(&path, "/memoria.config");
	config = config_create(path);
    free(path);                 
    
    char* puerto1 = malloc(4);     //Iniciar conexión-server con Kernel
    puerto1 = config_get_string_value(config, "PUERTO1");
    printf("Abriendo puerto %s\n", puerto1);
    int conexionKernel = crearServidor(puerto1);
    free(puerto1);

    char* puerto2 = malloc(4);     //Iniciar conexión-server con CPU
    puerto2 = config_get_string_value(config, "PUERTO2");
    printf("Abriendo puerto %s\n", puerto2);
    int conexionCPU = crearServidor(puerto2);
    free(puerto2);
    //Conexiones hechas-------------------------------------------------
    printf("\n\n\n\n\n\n\n\n\n\n\n");

    uint8_t codop = 0;
    t_generico* generic = recibir_generico(conexionKernel, &codop);
    // Verificar el código de operación
    printf("Código de operación recibido: %d\n", codop);

    // Verificar los datos deserializados
    printf("Data1 recibido: %d\n", generic->data1);
    printf("Data2 recibido: %d\n", generic->data2);
    printf("Longitud del string recibido: %d\n", generic->string_length);
    printf("String recibido: %s\n", generic->string);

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



