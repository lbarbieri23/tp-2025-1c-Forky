#include <utils/tads.h>

t_generico* crear_generico(uint32_t data1, uint32_t data2, const char* string) {
    t_generico* generico = malloc(sizeof(t_generico));
    generico->data1 = data1;
    generico->data2 = data2;
    string_a_generico(generico, string);
    return generico;
}   

void destroy_generico(t_generico* generico) {
    free(generico->string);
    free(generico);
}

void string_a_generico(t_generico* generico, const char* string) {
    generico->string_length = strlen(string) + 1; // +1 para el '\0'
    generico->string = malloc(generico->string_length);
    strcpy(generico->string, string);
}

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

void* empaquetar_generico(uint8_t codigo_operacion, t_generico* generic, uint32_t* tamanio_total) {

    t_buffer* buffer = serializar_generico(generic);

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

int enviar_generico(int socket, uint8_t codigo_operacion, t_generico *generic) {
    uint32_t tamano_total;   //variable para dejar el tamaño de lo que se envía, dado por empaquetar_generico()
    
    void *generico_empaquetado = empaquetar_generico(codigo_operacion, generic, &tamano_total);
    send(socket, generico_empaquetado, tamano_total, 0);
    free(generico_empaquetado);
    return 0; // Éxito
}

t_generico* recibir_generico(int socket, uint8_t* codop) {
    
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