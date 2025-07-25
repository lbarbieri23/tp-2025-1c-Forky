#include <utils/tads.h>
//-------------------------------------t_proceso-------------------------------------//

t_proceso* crear_proceso(uint32_t pid, uint32_t tamanio, const char* str_proceso) {
    t_proceso* proceso = malloc(sizeof(t_proceso));
    proceso->pid = pid;
    proceso->tamanio = tamanio;
    string_a_proceso(proceso, str_proceso);
    return proceso;
}   

void destroy_proceso(t_proceso* proceso) {
    free(proceso->str_proceso);
    free(proceso);
}

void string_a_proceso(t_proceso* proceso, const char* str_proceso) {
    proceso->string_length = strlen(str_proceso) + 1; // +1 para el '\0'
    proceso->str_proceso = malloc(proceso->string_length);
    strcpy(proceso->str_proceso, str_proceso);
}

t_buffer *serializar_proceso(t_proceso *proceso) {
    t_buffer *buffer = buffer_create(
        sizeof(uint32_t) + // Tamaño de dato 1
        sizeof(uint32_t) + // Tamaño de dato 2 
        sizeof(uint32_t) + // Tamaño de string_length
        proceso->string_length //Tamaño del str_proceso
    );
    buffer_add_uint32(buffer, proceso->pid); //Añadir pid
    buffer_add_uint32(buffer, proceso->tamanio); //Añadir tamanio
    buffer_add_uint32(buffer, proceso->string_length); //Añadir string_length
    buffer_add(buffer, proceso->str_proceso, proceso->string_length); //Añadir string
    return buffer;
}

t_proceso* deserializar_proceso(t_buffer *buffer) {
    t_proceso *proceso = malloc(sizeof(t_proceso));
    //pasamos el stream de datos: {pid + tamanio + string_length + str_proceso}
    //a la estructura proceso

    proceso->pid = buffer_read_uint32(buffer);       //sacamos pid, queda {tamanio + string_length + str_proceso}
    proceso->tamanio = buffer_read_uint32(buffer);       //sacamos tamanio, queda {string_length + str_proceso}
    proceso->string_length = buffer_read_uint32(buffer);//sacamo string_length, queda {str_proceso}

    proceso->str_proceso = malloc(proceso->string_length); //asignamos memoria para el str_proceso
    buffer_read(buffer, proceso->str_proceso, proceso->string_length);//leemos el buffer. Guardamos en str_proceso la cantidad de bytes de string_length

    return proceso;
}

void* empaquetar_proceso(uint8_t codigo_operacion, t_proceso* proceso, uint32_t* tamanio_total) {

    t_buffer* buffer = serializar_proceso(proceso);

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

int enviar_proceso(int socket, uint8_t codigo_operacion, t_proceso *proceso) {
    uint32_t tamano_total;   //variable para dejar el tamaño de lo que se envía, dado por empaquetar_proceso()
    
    void *proceso_empaquetado = empaquetar_proceso(codigo_operacion, proceso, &tamano_total);
    send(socket, proceso_empaquetado, tamano_total, 0);
    free(proceso_empaquetado);
    return 0; // Éxito
}

t_proceso* recibir_proceso(int socket, uint8_t* codop) {
    
    //paquete entero= {codigo_operacion + tamaño_del_buffer + pid + tamanio + string_length + str_proceso}
    recv(socket, codop, sizeof(uint8_t), 0);   //sacamos codigo_operacion
    //queda  paquete= {tamaño_del_buffer + pid + tamanio + string_length + str_proceso}
    
    uint32_t tamanio=0; 
    recv(socket, &tamanio, sizeof(uint32_t), 0);    //sacamos tamaño_del_buffer
    //queda  paquete= {pid + tamanio + string_length + str_proceso}

    t_buffer* buffer = buffer_create(tamanio);    //creamos un buffer del tamaño y...
    recv(socket, buffer->stream, buffer->size, 0);//guardamos ahí el resto de los datos

    t_proceso* proceso = deserializar_proceso(buffer);
    buffer_destroy(buffer);
    return proceso;
}

//-------------------------------------Fin proceso-------------------------------------//
//-------------------------------------t_instruccion-------------------------------------//

t_instruccion* crear_instruccion(t_operacion operacion, uint32_t parametro1, uint32_t parametro2) {
    t_instruccion* instruccion = malloc(sizeof(t_instruccion));
    instruccion->operacion = operacion;
    instruccion->parametro1 = parametro1;
    instruccion->parametro2 = parametro2;
    return instruccion;
}

void destroy_instruccion(t_instruccion* instruccion) {
    free(instruccion);
}

t_buffer* serializar_instruccion(t_instruccion *instruccion){
    t_buffer *buffer = buffer_create(
        sizeof(t_operacion) + // Tamaño de operacion
        sizeof(uint32_t) + // Tamaño de parametro 1
        sizeof(uint32_t) // Tamaño de parametro 2
    );
    buffer_add(buffer, &instruccion->operacion, sizeof(t_operacion)); //Añadir operacion
    buffer_add_uint32(buffer, instruccion->parametro1); //Añadir parametro1
    buffer_add_uint32(buffer, instruccion->parametro2); //Añadir parametro2
    return buffer;
}

t_instruccion* deserializar_instruccion(t_buffer *buffer){
    t_instruccion *instruccion = malloc(sizeof(t_instruccion));
    //pasamos el stream de datos: {operacion + parametro1 + parametro2} a t_instruccion

    buffer_read(buffer, &instruccion->operacion, sizeof(t_operacion));       //sacamos operacion, queda {parametro1 + parametro2}
    instruccion->parametro1 = buffer_read_uint32(buffer);       //sacamos parametro1, queda {parametro2}
    instruccion->parametro2 = buffer_read_uint32(buffer);       //sacamo parametro2, queda {}

    return instruccion;
}

void* empaquetar_instruccion(uint8_t codigo_operacion, t_instruccion* instruccion, uint32_t* tamanio_total){
    t_buffer* buffer = serializar_instruccion(instruccion);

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

int enviar_instruccion(int socket, uint8_t codigo_operacion, t_instruccion *instruccion){
    uint32_t tamano_total;   //variable para dejar el tamaño de lo que se envía, dado por empaquetar_proceso()
    
    void *instruccion_empaquetada = empaquetar_instruccion(codigo_operacion, instruccion, &tamano_total);
    send(socket, instruccion_empaquetada, tamano_total, 0);
    free(instruccion_empaquetada);
    return 0; // Éxito
}

t_instruccion* recibir_instruccion(int socket, uint8_t* codop){
    //paquete entero= {codigo_operacion + tamaño_del_buffer + operacion + parametro1 + parametro2}
    recv(socket, codop, sizeof(uint8_t), 0);   //sacamos codigo_operacion
    //queda  paquete= {tamaño_del_buffer + operacion + parametro1 + parametro2}
    
    uint32_t tamanio=0;
    recv(socket, &tamanio, sizeof(uint32_t), 0);    //sacamos tamaño_del_buffer
    //queda  paquete= {operacion + parametro1 + parametro2}

    t_buffer* buffer = buffer_create(tamanio);    //creamos un buffer del tamaño y...
    recv(socket, buffer->stream, buffer->size, 0);//guardamos ahí el resto de los datos

    t_instruccion* instruccion = deserializar_instruccion(buffer);
    buffer_destroy(buffer);
    return instruccion;
}

//-------------------------------------Fin t_instruccion-------------------------------------//
//-------------------------------------t_pedido_instruccion-------------------------------------//

t_pedido_instruccion* crear_pedido_instruccion(uint32_t pid, uint32_t pc){
    t_pedido_instruccion* pedido = malloc(sizeof(t_pedido_instruccion));
    pedido->pid = pid;
    pedido->pc = pc;
    return pedido;
}

void destroy_pedido_instruccion(t_pedido_instruccion* pedido){
    free(pedido);
}

t_buffer* serializar_pedido_instruccion(t_pedido_instruccion *pedido){
    t_buffer *buffer = buffer_create(
        sizeof(uint32_t) + // Tamaño de pid
        sizeof(uint32_t) // Tamaño de pc
    );
    buffer_add_uint32(buffer, pedido->pid); //Añadir pid
    buffer_add_uint32(buffer, pedido->pc); //Añadir pc
    return buffer;
}

t_pedido_instruccion* deserializar_pedido_instruccion(t_buffer *buffer){
    t_pedido_instruccion *pedido = malloc(sizeof(t_pedido_instruccion));
    //pasamos el stream de datos: {pid + pc} a t_pedido_instruccion

    pedido->pid = buffer_read_uint32(buffer);       //sacamos pid, queda {pc}
    pedido->pc = buffer_read_uint32(buffer);       //sacamo pc, queda {}

    return pedido;
}

void* empaquetar_pedido_instruccion(uint8_t codigo_operacion, t_pedido_instruccion* pedido, uint32_t* tamanio_total){
    t_buffer* buffer = serializar_pedido_instruccion(pedido);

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

int enviar_pedido_instruccion(int socket, uint8_t codigo_operacion, t_pedido_instruccion *pedido){
    uint32_t tamano_total;   //variable para dejar el tamaño de lo que se envía, dado por empaquetar_proceso()
    
    void *pedido_empaquetado = empaquetar_pedido_instruccion(codigo_operacion, pedido, &tamano_total);
    send(socket, pedido_empaquetado, tamano_total, 0);
    free(pedido_empaquetado);
    return 0; // Éxito
}

t_pedido_instruccion* recibir_pedido_instruccion(int socket, uint8_t* codop){
    //paquete entero= {codigo_operacion + tamaño_del_buffer + pid + pc}
    recv(socket, codop, sizeof(uint8_t), 0);   //sacamos codigo_operacion
    //queda  paquete= {tamaño_del_buffer + pid + pc}
    
    uint32_t tamanio=0;
    recv(socket, &tamanio, sizeof(uint32_t), 0);    //sacamos tamaño_del_buffer
    //queda  paquete= {pid + pc}

    t_buffer* buffer = buffer_create(tamanio);    //creamos un buffer del tamaño y...
    recv(socket, buffer->stream, buffer->size, 0);//guardamos ahí el resto de los datos

    t_pedido_instruccion* pedido = deserializar_pedido_instruccion(buffer);
    buffer_destroy(buffer);
    return pedido;
}
//-------------------------------------Fin t_pedido_instruccion-------------------------------------//
//-------------------------------------t_pcb-------------------------------------//

t_pcb* crear_pcb(uint32_t pid, uint32_t pc) {
    t_pcb* pcb = malloc(sizeof(t_pcb));
    pcb->pid = pid;
    pcb->pc = pc;
    pcb->tamanio = 0;
    pcb->metricas_estado = list_create();
    pcb->metricas_tiempo = list_create();
    
    // Inicializar campos de planificación
    pcb->tiempo_estimado = 0.0;
    pcb->tiempo_restante = 0.0;
    pcb->tiempo_inicio_ejecucion = 0;
    pcb->tiempo_real_anterior = 0;
    pcb->tiempo_ejecucion_acumulado = 0;
    pcb->en_ejecucion = false;
    
    return pcb;
}

void destroy_pcb(t_pcb* pcb){
    list_destroy_and_destroy_elements(pcb->metricas_estado, free);
    list_destroy_and_destroy_elements(pcb->metricas_tiempo, free);
    free(pcb);
}

t_buffer* serializar_pcb(t_pcb *pcb){
    t_buffer *buffer = buffer_create(
        sizeof(uint32_t) + // Tamaño de pid
        sizeof(uint32_t) + // Tamaño de pc
        sizeof(uint32_t)   // Tamaño de tamanio
           // No hace falta enviar metricas_estado
           // No hace falta enviar metricas_tiempo
    );
    buffer_add_uint32(buffer, pcb->pid); //Añadir pid
    buffer_add_uint32(buffer, pcb->pc); //Añadir pc
    buffer_add_uint32(buffer, pcb->tamanio); //Añadir tamanio
    return buffer;
}

t_pcb* deserializar_pcb(t_buffer *buffer){
    t_pcb *pcb = malloc(sizeof(t_pcb));
    //pasamos el stream de datos: {pid + pc + tamanio} a t_pcb

    pcb->pid = buffer_read_uint32(buffer);       //sacamos pid, queda {pc + tamanio}
    pcb->pc = buffer_read_uint32(buffer);       //sacamo pc, queda {tamanio}
    pcb->tamanio = buffer_read_uint32(buffer);  //sacamo tamanio, queda {}

    return pcb;
}

void* empaquetar_pcb(uint8_t codigo_operacion, t_pcb* pcb, uint32_t* tamanio_total){
    t_buffer* buffer = serializar_pcb(pcb);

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

int enviar_pcb(int socket, uint8_t codigo_operacion, t_pcb *pcb){   
    uint32_t tamano_total;   //variable para dejar el tamaño de lo que se envía, dado por empaquetar_proceso()
    
    void *pcb_empaquetado = empaquetar_pcb(codigo_operacion, pcb, &tamano_total);
    send(socket, pcb_empaquetado, tamano_total, 0);
    free(pcb_empaquetado);
    return 0; // Éxito
}

t_pcb* recibir_pcb(int socket, uint8_t* codop){ 
    //paquete entero= {codigo_operacion + tamaño_del_buffer + pid + pc}
    recv(socket, codop, sizeof(uint8_t), 0);   //sacamos codigo_operacion
    //queda  paquete= {tamaño_del_buffer + pid + pc + tamanio}
    
    uint32_t tamanio=0;
    recv(socket, &tamanio, sizeof(uint32_t), 0);    //sacamos tamaño_del_buffer
    //queda  paquete= {pid + pc + tamanio}

    t_buffer* buffer = buffer_create(tamanio);    //creamos un buffer del tamaño y...
    recv(socket, buffer->stream, buffer->size, 0);//guardamos ahí el resto de los datos

    t_pcb* pcb = deserializar_pcb(buffer);
    buffer_destroy(buffer);
    return pcb;
}
