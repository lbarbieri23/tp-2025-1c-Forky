#include <utils/hello.h>
#include <utils/funcionesComunes.h>
#include <utils/tads.h>
#include <commons/log.h>
#include <commons/config.h>
#include <commons/string.h>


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
        t_pcb* contexto = recibir_pcb(conexionKernel, &codop);
        //fetch
        log_info(logger, "## PID: %d - FETCH - Program Counter: %d", contexto->pid, contexto->pc);
        t_pedido_instruccion* pedido = crear_pedido_instruccion(contexto->pid, contexto->pc);
        enviar_pedido_instruccion(conexionMemoria, 0, pedido);
        t_instruccion* instruccion = recibir_instruccion(conexionMemoria, &codop);
        printf("operacion: %d\n", instruccion->operacion);
        printf("parametro1: %d\n", instruccion->parametro1);
        printf("parametro2: %d\n", instruccion->parametro2);

        
        //decode & execute
        if (instruccion->operacion == NOOP) {
            log_info(logger, "## PID: %d - Ejecutando: NOOP", contexto->pid);
        } else if (instruccion->operacion == WRITE) {
            log_info(logger, "## PID: %d - Ejecutando: WRITE - Dir: %d - Dato: %d", contexto->pid, instruccion->parametro1, instruccion->parametro2);
            log_info(logger, "PID: %d - Acción: ESCRIBIR - Dirección Física: %d - Valor: %d", contexto->pid, instruccion->parametro1, instruccion->parametro2);
            //
        } else if (instruccion->operacion == READ) {
            log_info(logger, "## PID: %d - Ejecutando: READ - Dir: %d - Tamaño: %d", contexto->pid, instruccion->parametro1, instruccion->parametro2);
            log_info(logger, "PID: %d - Acción: LEER - Dirección Física: %d - Valor: %d", contexto->pid, instruccion->parametro1, instruccion->parametro2);
        } else if (instruccion->operacion == GOTO) {
            contexto->pc = instruccion->parametro1;
            contexto->pc--; //Para compensar la suma del PC
        } else if (instruccion->operacion == IO) {
            log_info(logger, "## PID: %d - Ejecutando: IO - Dispositivo: %d - Tiempo: %d", contexto->pid, instruccion->parametro1, instruccion->parametro2);
            codop=4;//Proceso requiere IO
        } else if (instruccion->operacion == INIT_PROC) {
            log_info(logger, "## PID: %d - Ejecutando: INIT_PROC - Archivo: %s - Tamaño: %d", contexto->pid, instruccion->parametro1, instruccion->parametro2);
            codop=5;//Proceso Crear nuevo Proceso
        } else if (instruccion->operacion == DUMP_MEMORY) {
            log_info(logger, "## PID: %d - Ejecutando: DUMP_MEMORY", contexto->pid);
            codop=6;//Proceso requiere Memory Dump
            nUEVO=6;
        } else if (instruccion->operacion == EXIT) {
            log_info(logger, "## PID: %d - Ejecutando: EXIT\n", contexto->pid);
            codop=7;//Exit
            nUEVO=7;
        } else {
            printf("Operación desconocida");
            free(instruccion);
        }
        contexto->pc++;
        printf("Codop %d\n", codop);
        enviar_pcb(conexionKernel, codop, contexto);
        sleep(10);
    }
    
    
    log_destroy(logger);
    return 0;
}



