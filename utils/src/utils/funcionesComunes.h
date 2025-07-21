#ifndef UTILS_FUNCIONESCOMUNES_H_
#define UTILS_FUNCIONESCOMUNES_H_

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <netdb.h>
#include <unistd.h>

/**
* @brief Imprime un mensaje personalizado
* @return No devuelve nada
*/
void miFuncion();


/**
 * @brief Crea un servidor que escucha en el puerto especificado.
 * @param puerto El puerto en el que el servidor escuchará (string de 4 caracteres).
 * @return El file descriptor del socket bindeado.
 */
int crearServidor(char puerto[4]);

/**
 * @brief Acepta un cliente intentándose conectar.
 * @param fd_escucha El puerto previamente bindeado donde se conecta un cliente.
 * @return El file descriptor de la conexión.
 */
int aceptarCliente(int fd_escucha);

/**
 * @brief Conecta con un servidor en el puerto especificado.
 * @param puerto El puerto al que conectarse (string de 4 caracteres).
 * @return El file descriptor del socket conectado.
 */
int conectarAServidor(char puerto[4], char* ip);
typedef struct {
    uint32_t data1;
    uint32_t data2;
    char*    str_generico;
    uint32_t string_length;
} t_generico;

t_generico* crear_generico(uint32_t param1, uint32_t param2, const char* str);

int enviar_generico(int socket, uint8_t op_code, t_generico* gen);

t_generico* recibir_generico(int socket, uint8_t* op_code);

void string_a_generico(t_generico* generico, const char* str_generico);

void destroy_generico(t_generico* gen);
typedef struct {
    uint32_t size; // Tamaño del payload
    uint32_t offset; // Desplazamiento dentro del payload
    void* stream; // Payload
} t_buffer;

t_buffer *serializar_generico(t_generico *generico); 

t_generico* deserializar_generico(t_buffer *buffer);

void* empaquetar_generico(uint8_t codigo_operacion, t_generico* generico, uint32_t* tamanio_total);

/**
 * @brief Autoexplicativo je
 * @param size El tamaño del stream.
 */
t_buffer* buffer_create(uint32_t size);

/**
 * @brief Libera la memoria del buffer.
 */
void buffer_destroy(t_buffer* buffer);

/**
 * @brief Carga dato al stream del buffer.
 * @param data Dirección de memoria donde se guardan los datos que se desean ingresar.
 * @param size Tamaño del dato ingresado.
 */
void buffer_add(t_buffer* buffer, void* data, uint32_t size);

//@brief añade dato del tipo uin32_t al buffer
void buffer_add_uint32(t_buffer *buffer, uint32_t data);

//@brief añade dato del tipo uin8_t al buffer
void buffer_add_uint8(t_buffer *buffer, uint8_t data);

/**
 * @brief Carga el tamaño del string en el buffer y luego carga el string.
 * @param length Tamaño del string (acordate del '\n').
 * @param string String.
 */
void buffer_add_string(t_buffer *buffer, uint32_t length, char *string);

/**
 * @brief Saca del buffer una cantidad de bits y los coloca en una dirección de memoria.
 * @param data Lugar de memoria a donde se van los datos del buffer.
 * @param size Tamaño del dato que se espera sacar. Cantidad de bytes que se sacan del buffer.
 */
void buffer_read(t_buffer* buffer, void* data, uint32_t size);

//@brief Lee el buffer y devuelve 4 bytes, el tamaño de un int32_t. 
uint32_t buffer_read_uint32(t_buffer *buffer);

//@brief Lee el buffer y devuelve 1 byte, el tamaño de un int8_t. 
uint8_t buffer_read_uint8(t_buffer *buffer);

#endif