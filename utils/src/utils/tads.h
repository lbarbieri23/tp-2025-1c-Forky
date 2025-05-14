#ifndef UTILS_TADS_H_
#define UTILS_TADS_H_

#include <utils/funcionesComunes.h>

typedef struct {
    uint32_t data1;
    uint32_t data2;
    char* string;
    uint32_t string_length;
} t_generico;

/**
 * @brief Crea una estructura generico y asigna los valores a sus campos.
 * @return Puntero a la estructura generico creada.
 */
t_generico* crear_generico(uint32_t data1, uint32_t data2, const char* string);

//@brief boom!
void destroy_generico(t_generico* generico);

/**
 * @brief Asigna un string a la estructura generico
 * @param generico Puntero a la estructura t_generico que se desea modificar.
 * @param string String que se desea asignar al campo string de la estructura.
 * @note Requiere free();
 */
void string_a_generico(t_generico* generico, const char* string);

//@brief serializa la estructura generico y devuelve un puntero a un buffer
t_buffer* serializar_generico(t_generico *generico);

//@brief deserializa el buffer y devuelve un puntero a la estructura generico
t_generico* deserializar_generico(t_buffer *buffer);

/**
 * @brief empaqueta la estructura generico con un código de operación y devuelve un puntero a un stream.
 * @param tamanio_total deja en esa variable el tamaño del paquete, útil para después.
 */
void* empaquetar_generico(uint8_t codigo_operacion, t_generico* generic, uint32_t* tamanio_total);

//@brief envía a la conexión del socket un t_generico con un código de operación.
int enviar_generico(int socket, uint8_t codigo_operacion, t_generico *generic);

/**
 * @brief Genera y devuelve un t_generico a partir de un paquete de datos (stream). 
 * @param codop Variable en la que guarda el código de operación del paquete.
 */
t_generico* recibir_generico(int socket, uint8_t* codop);

#endif