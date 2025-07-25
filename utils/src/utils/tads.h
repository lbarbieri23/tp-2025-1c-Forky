#ifndef UTILS_TADS_H_
#define UTILS_TADS_H_

#include <utils/funcionesComunes.h>
#include <commons/collections/list.h>
#include <time.h>
#include <stdbool.h>


typedef struct {
    uint32_t pid;
    uint32_t tamanio;
    char* str_proceso;
    uint32_t string_length;
} t_proceso;

/**
 * @brief Crea una estructura proceso y asigna los valores a sus campos.
 * @param string nombre del archivo de pseudocódigo del proceso (ver /memoria/procesos).
 */
t_proceso* crear_proceso(uint32_t pid, uint32_t tamanio, const char* string);

//@brief boom!
void destroy_proceso(t_proceso* proceso);

/**
 * @brief Asigna un string a la estructura proceso
 * @param proceso Puntero a la estructura t_proceso que se desea modificar.
 * @param string String que se desea asignar al campo string de la estructura.
 * @note Requiere free();
 */
void string_a_proceso(t_proceso* proceso, const char* string);

//@brief serializa la estructura proceso y devuelve un puntero a un buffer
t_buffer* serializar_proceso(t_proceso *proceso);

//@brief deserializa el buffer y devuelve un puntero a la estructura proceso
t_proceso* deserializar_proceso(t_buffer *buffer);

/**
 * @brief empaqueta la estructura proceso con un código de operación y devuelve un puntero a un stream.
 * @param tamanio_total deja en esa variable el tamaño del paquete, útil para después.
 */
void* empaquetar_proceso(uint8_t codigo_operacion, t_proceso* proceso, uint32_t* tamanio_total);

//@brief envía a la conexión del socket un t_proceso con un código de operación.
int enviar_proceso(int socket, uint8_t codigo_operacion, t_proceso *proceso);

/**
 * @brief Genera y devuelve un t_proceso a partir de un paquete de datos (stream). 
 * @param codop Variable en la que guarda el código de operación del paquete.
 */
t_proceso* recibir_proceso(int socket, uint8_t* codop);

typedef enum {
    NOOP = 0,
    WRITE = 1,
    READ = 2,
    GOTO = 3,
    IO = 4,
    INIT_PROC = 5,
    DUMP_MEMORY	= 6,
    EXIT = 7
} t_operacion;

typedef struct {
    t_operacion operacion;    // Operación (por ejemplo, "READ", "WRITE")
    uint32_t parametro1;
    uint32_t parametro2;
} t_instruccion;

t_instruccion* crear_instruccion(t_operacion operacion, uint32_t parametro1, uint32_t parametro2);

void destroy_instruccion(t_instruccion*);

t_instruccion* crear_instruccion(t_operacion operacion, uint32_t parametro1, uint32_t parametro2);

void destroy_instruccion(t_instruccion* instruccion);

//@brief serializa la estructura instruccion y devuelve un puntero a un buffer
t_buffer* serializar_instruccion(t_instruccion *instruccion);

//@brief deserializa el buffer y devuelve un puntero a la estructura instruccion
t_instruccion* deserializar_instruccion(t_buffer *buffer);

/**
 * @brief empaqueta la estructura instruccion con un código de operación y devuelve un puntero a un stream.
 * @param tamanio_total deja en esa variable el tamaño del paquete, útil para después.
 */
void* empaquetar_instruccion(uint8_t codigo_operacion, t_instruccion* instruccion, uint32_t* tamanio_total);

//@brief envía a la conexión del socket un t_instruccion con un código de operación.
int enviar_instruccion(int socket, uint8_t codigo_operacion, t_instruccion *instruccion);

/**
 * @brief Genera y devuelve un t_instruccion a partir de un paquete de datos (stream). 
 * @param codop Variable en la que guarda el código de operación del paquete.
 */
t_instruccion* recibir_instruccion(int socket, uint8_t* codop);


//@brief serializa la estructura pedido_instruccion y devuelve un puntero a un buffer
t_buffer* serializar_instruccion(t_instruccion *pedido);

//@brief deserializa el buffer y devuelve un puntero a la estructura instruccion
t_instruccion* deserializar_instruccion(t_buffer *buffer);

/**
 * @brief empaqueta la estructura instruccion con un código de operación y devuelve un puntero a un stream.
 * @param tamanio_total deja en esa variable el tamaño del paquete, útil para después.
 */
void* empaquetar_instruccion(uint8_t codigo_operacion, t_instruccion* instruccion, uint32_t* tamanio_total);

//@brief envía a la conexión del socket un t_pedido_instruccion con un código de operación.
int enviar_instruccion(int socket, uint8_t codigo_operacion, t_instruccion* instruccion);

/**
 * @brief Genera y devuelve un t_instruccion a partir de un paquete de datos (stream). 
 * @param codop Variable en la que guarda el código de operación del paquete.
 */
t_instruccion* recibir_instruccion(int socket, uint8_t* codop);

typedef struct {    //Faltan funciones asociadas
    uint32_t pid;
    uint32_t pc;
    uint32_t tamanio;
    t_list* metricas_estado;
    t_list* metricas_tiempo;
    
    // Campos para planificación de corto plazo (no se serializan)
    double tiempo_estimado;
    double tiempo_restante;
    time_t tiempo_inicio_ejecucion;
    int tiempo_real_anterior;
    int tiempo_ejecucion_acumulado;
    bool en_ejecucion;
} t_pcb;

t_pcb* crear_pcb(uint32_t pid, uint32_t pc);

void destroy_pcb(t_pcb* pcb);

t_buffer* serializar_pcb(t_pcb *pcb);

t_pcb* deserializar_pcb(t_buffer *buffer);

void* empaquetar_pcb(uint8_t codigo_operacion, t_pcb* pcb, uint32_t* tamanio_total);

int enviar_pcb(int socket, uint8_t codigo_operacion, t_pcb *pcb);

t_pcb* recibir_pcb(int socket, uint8_t* codop);

typedef struct {
    uint32_t pid;
    uint32_t pc;
} t_pedido_instruccion;

t_pedido_instruccion* crear_pedido_instruccion(uint32_t pid, uint32_t pc);

void destroy_pedido_instruccion(t_pedido_instruccion* pedido);

//@brief serializa la estructura pedido_instruccion y devuelve un puntero a un buffer
t_buffer* serializar_pedido_instruccion(t_pedido_instruccion *pedido);

//@brief deserializa el buffer y devuelve un puntero a la estructura pedido_instruccion
t_pedido_instruccion* deserializar_pedido_instruccion(t_buffer *buffer);

/**
 * @brief empaqueta la estructura pedido_instruccion con un código de operación y devuelve un puntero a un stream.
 * @param tamanio_total deja en esa variable el tamaño del paquete, útil para después.
 */
void* empaquetar_pedido_instruccion(uint8_t codigo_operacion, t_pedido_instruccion* pedido, uint32_t* tamanio_total);

//@brief envía a la conexión del socket un t_pedido_instruccion con un código de operación.
int enviar_pedido_instruccion(int socket, uint8_t codigo_operacion, t_pedido_instruccion *pedido);

/**
 * @brief Genera y devuelve un t_pedido_instruccion a partir de un paquete de datos (stream). 
 * @param codop Variable en la que guarda el código de operación del paquete.
 */
t_pedido_instruccion* recibir_pedido_instruccion(int socket, uint8_t* codop);

typedef enum {
    ESTADO_NEW,
    ESTADO_READY,
    ESTADO_EXEC,
    ESTADO_BLOCKED,
    ESTADO_SUSP_BLOCKED,
    ESTADO_SUSP_READY,
    ESTADO_EXIT
} estado_proceso_t;



#endif

