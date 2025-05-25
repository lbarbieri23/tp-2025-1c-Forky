#include <utils/hello.h>
#include <utils/funcionesComunes.h>
#include <utils/tads.h>
#include <commons/log.h>
#include <commons/config.h>
#include <commons/string.h>


#define OP_NEW_PCB          10  // código que usa CPU→Kernel para inyectar
#define OP_DISPATCH         12  // código que usa Kernel→CPU para despachar
#define OP_IO_REQUEST       20  // CPU→Kernel: solicita I/O
#define OP_IO_COMPLETE      21  // Kernel→CPU: I/O terminado 

#define OP_GET_INSTRUCTIONS 11  // CPU→Memoria pidiendo instrucciones


//comentario para commit

int main(int argc, char* argv[]) {
    saludar("cpu");
    
    t_config* config;           //Iniciar Configuración
    char *path= getcwd(NULL, 0);    
    string_append(&path, "/cpu.config");
	config = config_create(path);
    free(path);
    t_log* logger = log_create("cpu.log", "CPU", 1, LOG_LEVEL_INFO);

    char* puertoDeMemoria = malloc(4);   //Iniciar conexión-cliente con Memoria
    puertoDeMemoria = config_get_string_value(config, "PUERTODEMEMORIA");
    printf("Abriendo puerto %s\n", puertoDeMemoria);
    int conexionMemoria = conectarAServidor(puertoDeMemoria);
    free(puertoDeMemoria);
    printf("ConexiónMemoria: %d\n", conexionMemoria);
     
    char* puertoDeKernel = malloc(4);   //Iniciar conexión-cliente con Kernel
    puertoDeKernel = config_get_string_value(config, "PUERTODEKERNEL");
    printf("Abriendo puerto %s\n", puertoDeKernel);
    int conexionKernel = conectarAServidor(puertoDeKernel);
    free(puertoDeKernel);
    printf("ConexiónKernel: %d\n", conexionKernel);
    //Conexiones hechas-------------------------------------------------
    printf("\n\n\n\n\n\n\n\n\n\n\n");

    uint8_t codop = 0;
    while (true)
    {
        // 1) Recibo el PCB del Kernel
        // t_pcb* contexto = recibir_pcb(conexionKernel, &codop);
        t_generico* gen_k = recibir_generico(conexionKernel, &codop);
        t_pcb*      contexto = malloc(sizeof(t_pcb));
        contexto->pid = gen_k->data1;
        contexto->pc  = gen_k->data2;
        destroy_generico(gen_k);
        //fetch
        log_info(logger, "## PID: %d - FETCH - Program Counter: %d", contexto->pid, contexto->pc);
        
        /*t_pedido_instruccion* pedido = crear_pedido_instruccion(contexto->pid, contexto->pc);
        enviar_pedido_instruccion(conexionMemoria, 0, pedido);
        t_instruccion* instruccion = recibir_instruccion(conexionMemoria, &codop);*/

       // 2) Le pido instrucciones a Memoria usando t_generico
        t_generico* req_mem = crear_generico(contexto->pid, contexto->pc, "");
        enviar_generico(conexionMemoria, OP_GET_INSTRUCTIONS, req_mem);
        destroy_generico(req_mem);
    
        // 3) Recibo la respuesta genérica de Memoria
        uint8_t op_mem;
        t_generico* resp_mem = recibir_generico(conexionMemoria, &op_mem);
        if (op_mem != OP_GET_INSTRUCTIONS) {
            log_error(logger, "Memoria respondió con op inesperado %d", op_mem);
        }
    
        // 4) Parseo el string "NOOP;NOOP;EXIT" en una instrucción
        t_instruccion instruccion = { .operacion = NOOP, .parametro1 = 0, .parametro2 = 0 };
        char* token = strtok(resp_mem->str_generico, ";");
        if (token) {
            if (strcmp(token, "NOOP") == 0) {
                instruccion.operacion = NOOP;
            } else if (strcmp(token, "EXIT") == 0) {
                instruccion.operacion = EXIT;
            }
        }

        destroy_generico(resp_mem);
        printf("operacion: %d\n", instruccion.operacion);
        printf("parametro1: %d\n", instruccion.parametro1);
        printf("parametro2: %d\n", instruccion.parametro2);

        
        //decode & execute
        if (instruccion.operacion == NOOP) {
            log_info(logger, "## PID: %d - Ejecutando: NOOP", contexto->pid);
        } else if (instruccion.operacion == WRITE) {
            log_info(logger, "## PID: %d - Ejecutando: WRITE - Dir: %d - Dato: %d", contexto->pid, instruccion.parametro1, instruccion.parametro2);
            log_info(logger, "PID: %d - Acción: ESCRIBIR - Dirección Física: %d - Valor: %d", contexto->pid, instruccion.parametro1, instruccion.parametro2);
            //
        } else if (instruccion.operacion == READ) {
            log_info(logger, "## PID: %d - Ejecutando: READ - Dir: %d - Tamaño: %d", contexto->pid, instruccion.parametro1, instruccion.parametro2);
            log_info(logger, "PID: %d - Acción: LEER - Dirección Física: %d - Valor: %d", contexto->pid, instruccion.parametro1, instruccion.parametro2);
        } else if (instruccion.operacion == GOTO) {
            contexto->pc = instruccion.parametro1;
            contexto->pc--; //Para compensar la suma del PC
        } else if (instruccion.operacion == IO) {
            log_info(logger, "## PID: %d - Ejecutando: IO - Dispositivo: %d - Tiempo: %d", contexto->pid, instruccion.parametro1, instruccion.parametro2);
            codop=4;//Proceso requiere IO
        } else if (instruccion.operacion == INIT_PROC) {
            log_info(logger, "## PID: %d - Ejecutando: INIT_PROC - Archivo: %s - Tamaño: %d", contexto->pid, instruccion.parametro1, instruccion.parametro2);
            codop=5;//Proceso Crear nuevo Proceso
        } else if (instruccion.operacion == DUMP_MEMORY) {
            log_info(logger, "## PID: %d - Ejecutando: DUMP_MEMORY", contexto->pid);
            codop=6;//Proceso requiere Memory Dump
        } else if (instruccion.operacion == EXIT) {
            log_info(logger, "## PID: %d - Ejecutando: EXIT\n", contexto->pid);
            codop=7;//Exit
        } else {
            printf("Operación desconocida");
        }
        contexto->pc++;
        /*enviar_pcb(conexionKernel, codop, contexto);*/
        t_generico* resp_k = crear_generico(contexto->pid, contexto->pc, "");
        enviar_generico(conexionKernel, OP_DISPATCH, resp_k);
        destroy_generico(resp_k);
        free(contexto);
            }

    log_destroy(logger);
    return 0;
}



