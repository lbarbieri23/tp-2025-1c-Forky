#include <utils/hello.h>
#include <utils/funcionesComunes.h>
#include <utils/tads.h>
#include <commons/log.h>
#include <commons/config.h>
#include <commons/string.h>

#define INIT_PROC          5   // Inicializar un nuevo proceso
#define GET_INSTRUCTIONS   11  // Obtener instrucciones de un proceso
#define GET_FREE_SPACE     12  // Consultar espacio libre en memoria
#define SUSPENDER_PROCESO  20  // Suspender un proceso (enviarlo a swap)
#define DESUSPENDER_PROCESO 21 // Desuspender un proceso (traerlo de swap)
#define FINALIZAR_PROCESO  22  // Finalizar y liberar un proceso
#define MEMORY_DUMP        23  // Generar volcado de memoria
#define READ               24  // Leer datos de memoria
#define WRITE              25  // Escribir datos en memoria

typedef struct {
    uint32_t nroPagina;
    uint32_t frame;
    bool bitUso;
    bool bitModificado;
    char* contenido;
} entrada_cache;

typedef struct {
    int pid;
    int nroPagina;
    int frame;
    bool valida;
    bool bitUso;
    int contadorLRU;
} entrada_tlb;

// Reiniciar contador LRU al agregar una nueva entrada
// Prototipos de funciones
int conectarAServidorConHandshake(char puerto[6], char* ip, int32_t id_modulo);
void asignarTamanoYNiveles(int conexionMemoria);

t_instruccion fetch(int pid, int pc, int conexionMemoria);
t_instruccion decode(t_instruccion instr);
void execute(t_instruccion instr);
void check_interrupt(int kernel_interrupt);

uint32_t mmu(uint32_t pid, uint32_t direccion_logica);

int pagina_en_cache(uint32_t nro_pagina);
int obtener_frame_cache(uint32_t nro_pagina);
void actualizar_cache(uint32_t pid, uint32_t nro_pagina, uint32_t frame);
void clock_m(uint32_t nro_pagina, uint32_t frame);
void clock_n(uint32_t nro_pagina, uint32_t frame);  //Clock_normal

int pagina_en_tlb(uint32_t pid, uint32_t nro_pagina);
int obtener_frame_tlb(uint32_t nro_pagina);
void actualizar_tlb(uint32_t pid, uint32_t nro_pagina, uint32_t frame);
void actualizar_contadores_lru(int entrada_usada);

void flush_pagina_a_memoria(uint32_t pid, uint32_t nro_pagina, uint32_t frame);
int obtener_frame_memoria(uint32_t pid, uint32_t direccion_logica);

bool escribir_en_cache(uint32_t direccion_fisica, const char* valor, uint32_t longitud);
// Fin de prototipos

int ENTRADAS_TLB;
char* REEMPLAZO_TLB;
int ENTRADAS_CACHE;
char* REEMPLAZO_CACHE;
int RETARDO_CACHE;
char* LOG_LEVEL;

int TAM_PAGINA;
int CANT_NIVELES;
int ENTRADAS_POR_TABLA;

t_log* logger;
entrada_cache* array_cache_paginas; //No puedo asignarle un tamaño a priori
entrada_tlb* array_tlb;             //debo conocer ENTRADAS_CACHE y ENTRADAS_TLB

int process_id;     //Global, así todas las funciones pueden acceder
int program_counter;
int conexionMemoria;
int kernel_dispatch;
bool ejecutarCicloDeInstruccion = true;

int main(int argc, char* argv[]) {
    t_config* config;           //Iniciar Configuración
    char *path= getcwd(NULL, 0);    
    //string_append(&path, "/cpu.config");
    string_append(&path, "/");
    string_append(&path, argv[1]);
    log_info(logger, "archivo configuracion: %s", path);

	config = config_create(path);
    free(path);
    

    //Cargar configuraciones. ENTRADAS_TLB hasta LOG_LEVEL
    ENTRADAS_TLB = config_get_int_value(config, "ENTRADAS_TLB");
    //Ahora que tengo ENTRADAS_CACHE, sí puedo asignar array_cache_paginas.
    array_tlb = malloc(sizeof(entrada_tlb) * ENTRADAS_TLB);
    for (int i = 0; i < ENTRADAS_TLB; i++) {    //Llenar array_tlb con entradas vacías
        array_tlb[i].pid = 0;
        array_tlb[i].nroPagina = 0;
        array_tlb[i].frame = 0;
        array_tlb[i].valida = false;
        array_tlb[i].bitUso = false;
        array_tlb[i].contadorLRU = 0;
    }
    REEMPLAZO_TLB = config_get_string_value(config, "REEMPLAZO_TLB");
    
    ENTRADAS_CACHE = config_get_int_value(config, "ENTRADAS_CACHE");
    //Ahora que tengo ENTRADAS_CACHE, sí puedo asignar array_cache_paginas.
    array_cache_paginas = malloc(sizeof(entrada_cache) * ENTRADAS_CACHE);
    for (int i = 0; i < ENTRADAS_CACHE; i++)    //Llenar array_cache_paginas con entradas vacías
    {
        array_cache_paginas[i].nroPagina = __UINT32_MAX__; //Consideramos el valor máximo de uint32_t como "vacío"
        array_cache_paginas[i].frame = 0;
        array_cache_paginas[i].bitUso = false;
        array_cache_paginas[i].bitModificado = false;
        array_cache_paginas[i].contenido = malloc(TAM_PAGINA);
        memset(array_cache_paginas[i].contenido, 0, TAM_PAGINA);

    }
    
    
    REEMPLAZO_CACHE = config_get_string_value(config, "REEMPLAZO_CACHE");
    RETARDO_CACHE = config_get_int_value(config, "RETARDO_CACHE");

    LOG_LEVEL = config_get_string_value(config, "LOG_LEVEL");
    logger = log_create("cpu.log", "CPU", 1, log_level_from_string(LOG_LEVEL));
    
    // argv[] es el array de argumentos ingresados por la línea de comandos al ejecutar el programa
    // argv[0] es el nombre del programa, argv[1] es el primer argumento
    uint32_t identificadorCPU;
    if (argc < 2) {
        log_error(logger, "Falta el identificador de CPU como argumento.");
        identificadorCPU = 1;
    }else{
        identificadorCPU = atoi(argv[1]);
    }

    log_info(logger, "INICIANDO CPU...");
    //Cargar configuraciones. Puertos
    char* ip_mem = config_get_string_value(config, "IP_MEMORIA");
    char* puertoDeMemoria = config_get_string_value(config, "PUERTO_MEMORIA");
    //printf("Mensaje 3\n");
    conexionMemoria = conectarAServidor(puertoDeMemoria, ip_mem);
    printf("Mensaje 4\n");

    //asignarTamanoYNiveles(conexionMemoria); //Ya conectado con Memoria, puedo pedirle el tamaño de página y cantidad de niveles

    char* ip_ker = config_get_string_value(config, "IP_KERNEL");
    char* puerto_kernel_dispatch = config_get_string_value(config, "PUERTO_KERNEL_DISPATCH");
    kernel_dispatch = conectarAServidorConHandshake(puerto_kernel_dispatch, ip_ker, identificadorCPU); //COMO PARTE DEL HANDSHAKE, ENVIAR MI IDENTIFICADOR DE CPU
    char* puerto_kernel_interrupt = config_get_string_value(config, "PUERTO_KERNEL_INTERRUPT");
    int kernel_interrupt = conectarAServidorConHandshake(puerto_kernel_interrupt, ip_ker,identificadorCPU); //COMO PARTE DEL HANDSHAKE, ENVIAR MI IDENTIFICADOR DE CPU
    config_destroy(config);
    //Fin de configuraciones

    uint8_t codop;

    t_instruccion* instruction = NULL;

    while (true) {
        // Recibir el PID y PC del Kernel
        if (process_id == 0){
            t_generico* gen_k = recibir_generico(kernel_dispatch, &codop);  //Supongo que recibo un t_generico con el pid y pc de Kernel
            process_id = gen_k->data1;  //PID
            program_counter = gen_k->data2;  //PC
            destroy_generico(gen_k);
            ejecutarCicloDeInstruccion = true;
        }
        
        if (process_id < 0) {
            printf("PID negativo, cerrar CPU");
            ejecutarCicloDeInstruccion=false;
            break;
        }

        while (ejecutarCicloDeInstruccion)
        {
            t_instruccion instr;
            
            instr = fetch(process_id, program_counter, conexionMemoria);
            
            instr = decode(instr);

            execute(instr);

            check_interrupt(kernel_interrupt);
        }
        log_info(logger, "FIN DE CICLO DE EJECUCIÓN PARA PID");;
        process_id = 0;
    }

    for (int i = 0; i < ENTRADAS_CACHE; i++) {
        free(array_cache_paginas[i].contenido);
    }

}
    
    



void asignarTamanoYNiveles(int conexionMemoria){
    uint8_t codop;
    t_generico* tamanoYNiveles = recibir_generico(conexionMemoria, &codop);
    ENTRADAS_POR_TABLA = codop;
    TAM_PAGINA = tamanoYNiveles->data1;
    CANT_NIVELES = tamanoYNiveles->data2;
    destroy_generico(tamanoYNiveles);
}

int conectarAServidorConHandshake(char puerto[6], char* ip, int32_t id_modulo){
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
    int32_t handshake = id_modulo;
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


t_instruccion fetch(int pid, int pc, int conexionMemoria) {
    log_info(logger, "## PID: <%d> - Program Counter: <%d>", pid, pc);
    
    // Enviar petición a Memoria para obtener instrucciones
    t_pedido_instruccion* pedido = crear_pedido_instruccion(pid, pc);
    enviar_pedido_instruccion(conexionMemoria, GET_INSTRUCTIONS, pedido);
    destroy_generico(pedido);
    
    // Recibir respuesta de Memoria
    uint8_t op_mem;
    t_instruccion* resp_mem = recibir_instruccion(conexionMemoria, &op_mem);
    t_instruccion instr = *resp_mem;
    destroy_instruccion(resp_mem);
    
    return instr;
}

t_instruccion decode(t_instruccion instr){  //Retorna la instrucción con la dirección decodificada si hace falta
    if (instr.operacion == READ || instr.operacion == WRITE)
    {
        instr.parametro1 = mmu(process_id, instr.parametro1);   //Pararametro 1 guarda la dirección
    }
    return instr;
}

void execute(t_instruccion instr) {
    switch (instr.operacion) {
        case NOOP:
            log_info(logger, "## PID: <%d> - Ejecutando: <%s>", process_id, "NOOP");
            break;
        case WRITE:
            log_info(logger, "## PID: <%d> - Ejecutando: <%s> - Dirección: <%d> - Datos <%s>", process_id, "WRITE", instr.parametro1, instr.parametro2);
            char* c = malloc(4);
            int len_c = 3;
            escribir_en_cache(instr.parametro1, c, len_c);
            break;
        case READ:
            log_info(logger, "## PID: <%d> - Ejecutando: <%s> - Dirección: <%d> - Tamaño: <%d>", process_id, "READ", instr.parametro1, instr.parametro2);
            
            uint32_t nro_pagina = instr.parametro1 / TAM_PAGINA;
            uint32_t offset = instr.parametro1 % TAM_PAGINA;
            int idx = pagina_en_cache(nro_pagina);

            char* r = malloc(instr.parametro2 + 1);
            memcpy(r, array_cache_paginas[idx].contenido + offset, instr.parametro2);
            r[instr.parametro2] = '\0';

            log_info(logger, "PID: %d - Lectura en caché: %s", process_id, r);
            // 
            break;
        case GOTO:
            log_info(logger, "## PID: <%d> - Ejecutando: <%s> - Valor: <%d>", process_id, "GOTO", instr.parametro1);
            program_counter = instr.parametro1 - 1;  // -1 porque al final del ciclo se incrementa el PC
            break;
        case IO:
            log_info(logger, "## PID: <%d> - Ejecutando: <%s> - Dispositivo: <%s> - Tiempo: <%d>", process_id, "IO", instr.parametro1, instr.parametro2);
            t_generico* gen_k = crear_generico(instr.parametro1, 0, "");
            enviar_generico(kernel_dispatch, IO, gen_k);
            destroy_generico(gen_k);
            break;
        case INIT_PROC:
            log_info(logger, "## PID: <%d> - Ejecutando: <%s> - Archivo: <%s> - Tamaño: <%d>", process_id, "INIT_PROC", instr.parametro1, instr.parametro2);
            // Crear t_generico para enviar a Kernel
            // codop = 5 (INIT_PROC) - El string que sea el nombre del archivo y el uint el tamaño
            t_generico* gen_aviso = crear_generico(instr.parametro1, instr.parametro2, ""); 
            enviar_generico(kernel_dispatch, INIT_PROC, gen_aviso);
            destroy_generico(gen_aviso);
            break;
        case DUMP_MEMORY:
            log_info(logger, "## PID: <%d> - Ejecutando: <%s>", process_id, "DUMP_MEMORY");
            t_generico* gen_dump = crear_generico(0, 0, "");
            enviar_generico(kernel_dispatch, MEMORY_DUMP, gen_dump);
            destroy_generico(gen_dump);
            break;
        case EXIT:
            log_info(logger, "## PID: <%d> - Ejecutando: <EXIT>", process_id);
            t_generico* gen_exit = crear_generico(process_id, program_counter, ""); 
            enviar_generico(kernel_dispatch, EXIT, gen_exit);
            destroy_generico(gen_exit);
            process_id = 0;
            program_counter = 0;
            ejecutarCicloDeInstruccion=false;
            break;
        
        default:

        
    }
    program_counter++;
}

void check_interrupt(int kernel_interrupt) {
    uint8_t codop;
    t_generico* gen_interrupt = recibir_generico(kernel_interrupt, &codop); //!
    if (codop == 40 && gen_interrupt->data1 == process_id) {  // DEFINE 40 INTERRUPT
        log_info(logger, "## Llega interrupción al puerto Interrupt");
        flush_pagina_a_memoria(process_id, gen_interrupt->data1, gen_interrupt->data2);
    }
    
    destroy_generico(gen_interrupt);
}


uint32_t mmu(uint32_t pid, uint32_t direccion_logica) {
    uint32_t nro_pagina = direccion_logica / TAM_PAGINA;
    uint32_t desplazamiento = direccion_logica % TAM_PAGINA;
    uint32_t frame = 0;

    // Consultar caché de páginas
    if (pagina_en_cache(nro_pagina) >= 0) {
        log_info(logger, "PID: %d - Cache Hit - Pagina: %d", pid, nro_pagina);
        frame = obtener_frame_cache(nro_pagina);

    } else {
        log_info(logger, "PID: %d - Cache Miss - Pagina: %d", pid, nro_pagina);
        // Consultar TLB
        if (pagina_en_tlb(pid, nro_pagina)>= 0) {
            log_info(logger, "PID: %d - TLB HIT - Pagina: %d", pid, nro_pagina);
            frame = obtener_frame_tlb(nro_pagina);

        } else {
            log_info(logger, "PID: %d - TLB MISS - Pagina: %d", pid, nro_pagina);

            uint32_t entradas[CANT_NIVELES];
            int divisor = 1;
            // Calcular divisor inicial (ENTRADAS_POR_TABLA^(CANT_NIVELES - 1))
            for (int i = 1; i < CANT_NIVELES; i++) {
                divisor *= ENTRADAS_POR_TABLA;
            }
            // Extraer cada entrada de nivel
            for (int nivel = 0; nivel < CANT_NIVELES; nivel++) {
                entradas[nivel] = (nro_pagina / divisor) % ENTRADAS_POR_TABLA;
                divisor /= ENTRADAS_POR_TABLA;
            }

            frame = obtener_frame_memoria(pid, direccion_logica);

            // Actualizar estructuras si corresponde
            actualizar_tlb(pid, nro_pagina, frame);
        }
        frame = obtener_frame_memoria(pid, direccion_logica);
        actualizar_cache(pid, nro_pagina, frame);
    }

    // Devolver dirección física
    int direccion_fisica = frame * TAM_PAGINA + desplazamiento;
    return direccion_fisica;
}


int pagina_en_cache(uint32_t nro_pagina) {  // Retorna índice de la entrada
    usleep(RETARDO_CACHE);
    for (int i = 0; i < ENTRADAS_CACHE; i++) {
        if (array_cache_paginas[i].nroPagina == nro_pagina) {
            return i;
        }
    }
    return -1;
}

int obtener_frame_cache(uint32_t nro_pagina) {
    usleep(RETARDO_CACHE);
    for (int i = 0; i < ENTRADAS_CACHE; i++) {
        if (array_cache_paginas[i].nroPagina == nro_pagina) {
            return array_cache_paginas[i].frame;
        }
    }
    return 0;
}

int puntero_clock_cache = 0;

void actualizar_cache(uint32_t pid, uint32_t nro_pagina, uint32_t frame) {
    usleep(RETARDO_CACHE);
    for (int i = 0; i < ENTRADAS_CACHE; i++) {    // Si hay espacio, agregarla
        if (array_cache_paginas[i].nroPagina == __UINT32_MAX__) { //Entrada vacía

            array_cache_paginas[i].nroPagina = nro_pagina;
            array_cache_paginas[i].frame = frame;
            array_cache_paginas[i].bitUso = true;
            array_cache_paginas[i].bitModificado = false;
            return;
        }
    }
    if (strcmp(REEMPLAZO_CACHE, "CLOCK-M"))
    {
        clock_m(nro_pagina, frame);
    }else{
        clock_n(nro_pagina, frame);
    }   
}

void clock_m(uint32_t nro_pagina, uint32_t frame) {
    int vueltas = 0;
    bool reemplazo_realizado = false;

    while (!reemplazo_realizado && vueltas < 2) {
        for (int i = 0; i < ENTRADAS_CACHE; i++) {
            int idx = (puntero_clock_cache + i) % ENTRADAS_CACHE;

            if (array_cache_paginas[idx].bitUso == 0 && array_cache_paginas[idx].bitModificado == 0) {
                // Reemplazo ideal
                array_cache_paginas[idx].nroPagina = nro_pagina;
                array_cache_paginas[idx].frame = frame;
                array_cache_paginas[idx].bitUso = 1;
                array_cache_paginas[idx].bitModificado = 0;

                puntero_clock_cache = (idx + 1) % ENTRADAS_CACHE;
                reemplazo_realizado = true;
                break;
            }
        }

        vueltas++;
    }

    if (!reemplazo_realizado) {
        // Segunda pasada: aceptar M == 1
        for (int i = 0; i < ENTRADAS_CACHE; i++) {
            int idx = (puntero_clock_cache + i) % ENTRADAS_CACHE;

            if (array_cache_paginas[idx].bitUso == 0 && array_cache_paginas[idx].bitModificado == 1) {
                
                flush_pagina_a_memoria(process_id, array_cache_paginas[idx].nroPagina, array_cache_paginas[idx].frame);

                array_cache_paginas[idx].nroPagina = nro_pagina;
                array_cache_paginas[idx].frame = frame;
                array_cache_paginas[idx].bitUso = 1;
                array_cache_paginas[idx].bitModificado = 0;

                puntero_clock_cache = (idx + 1) % ENTRADAS_CACHE;
                reemplazo_realizado = true;
                break;
            }
        }
    }

    if (!reemplazo_realizado) {
        for (int i = 0; i < ENTRADAS_CACHE; i++) {
            int idx = (puntero_clock_cache + i) % ENTRADAS_CACHE;
            array_cache_paginas[idx].bitUso = 0;
        }

        // Recursivamente intentar de nuevo
        clock_m(nro_pagina, frame);
    }
}

void clock_n(uint32_t nro_pagina, uint32_t frame) {
    while (1) {

        if (array_cache_paginas[puntero_clock_cache].bitUso == 0) {
            // Reemplazo la entrada actual
            if (array_cache_paginas[puntero_clock_cache].bitModificado) {
                flush_pagina_a_memoria(process_id, array_cache_paginas[puntero_clock_cache].nroPagina, array_cache_paginas[puntero_clock_cache].frame);
            }
            array_cache_paginas[puntero_clock_cache].nroPagina = nro_pagina;
            array_cache_paginas[puntero_clock_cache].frame = frame;
            array_cache_paginas[puntero_clock_cache].bitUso = 1;
            array_cache_paginas[puntero_clock_cache].bitModificado = 0;

            if (puntero_clock_cache + 1 >= ENTRADAS_CACHE)
                puntero_clock_cache = 0;
            else
                puntero_clock_cache++;
            return;
        }

        // Segunda oportunidad: poner bit de uso en 0
        array_cache_paginas[puntero_clock_cache].bitUso = 0;

        // Avanzar el puntero
        if (puntero_clock_cache + 1 >= ENTRADAS_CACHE)
            puntero_clock_cache = 0;
        else
            puntero_clock_cache++;
    }
}


int pagina_en_tlb(uint32_t pid, uint32_t nro_pagina) {  // Retorna índice de la entrada
    for (int i = 0; i < ENTRADAS_TLB; i++)
    {
        if (array_tlb[i].pid == pid && array_tlb[i].nroPagina == nro_pagina && array_tlb[i].valida) {
            return i;
        }
    }
    return -1;
}

int obtener_frame_tlb(uint32_t nro_pagina) {
    for (int i = 0; i < ENTRADAS_TLB; i++)
    {
        if (array_tlb[i].pid == process_id && array_tlb[i].nroPagina == nro_pagina && array_tlb[i].valida) {
            array_tlb[i].bitUso = true;
            actualizar_tlb(process_id, nro_pagina, array_tlb[i].frame);
            return array_tlb[i].frame;
        }
    }
    return 0;
}

int indice_fifo_tlb = 0;

void actualizar_contadores_lru(int entrada_usada) {// Reinicia el contador y suma para las demás entradas
    for (int i = 0; i < ENTRADAS_TLB; i++) {
        if (!array_tlb[i].valida) continue;
        if (i == entrada_usada)  
            array_tlb[i].contadorLRU = 0;
        else
            array_tlb[i].contadorLRU++;
    }
}

void actualizar_tlb(uint32_t pid, uint32_t nro_pagina, uint32_t frame) {
    
    for (int i = 0; i < ENTRADAS_TLB; i++) {    // Si hay espacio, agregarla
        if (!array_tlb[i].valida) {

            entrada_tlb nueva_entrada;
            nueva_entrada.pid = pid;
            nueva_entrada.nroPagina = nro_pagina;
            nueva_entrada.frame = frame;
            nueva_entrada.valida = true;
            nueva_entrada.bitUso = true;
            nueva_entrada.contadorLRU = 0;  // Reiniciar contador LRU al agregar una nueva entrada
            array_tlb[indice_fifo_tlb] = nueva_entrada;
            return;
        }
    }


    if (strcmp(REEMPLAZO_TLB, "FIFO"))  //Si no hay espacio, reemplazar la entrada más antigua
    {
        entrada_tlb nueva_entrada;
        nueva_entrada.pid = pid;
        nueva_entrada.nroPagina = nro_pagina;
        nueva_entrada.frame = frame;
        nueva_entrada.valida = true;
        nueva_entrada.bitUso = true;

        array_tlb[indice_fifo_tlb] = nueva_entrada;

        if (indice_fifo_tlb >= ENTRADAS_TLB) {
            indice_fifo_tlb = 0;
        }

    }else{
        //Si no es FIFO, debe ser LRU
        int victima = -1;
        uint32_t mayorLRU = 0;  

        for (int i = 0; i < ENTRADAS_TLB; i++) {
            if (array_tlb[i].valida && array_tlb[i].contadorLRU >= mayorLRU) {
                mayorLRU = array_tlb[i].contadorLRU;
                victima = i;
            }
        }

        entrada_tlb nueva_entrada;
        nueva_entrada.pid = pid;
        nueva_entrada.nroPagina = nro_pagina;
        nueva_entrada.frame = frame;
        nueva_entrada.valida = true;
        nueva_entrada.bitUso = true;
        nueva_entrada.contadorLRU = 0;
        
        array_tlb[victima] = nueva_entrada;
        actualizar_contadores_lru(victima);
    }
}


void flush_pagina_a_memoria(uint32_t pid, uint32_t nro_pagina, uint32_t frame){
    uint8_t op = 33; //ESCRIBIR FRAME
    send(conexionMemoria, &op, sizeof(uint8_t), 0);
    send(conexionMemoria, &nro_pagina, sizeof(uint32_t), 0);
    send(conexionMemoria, &frame, sizeof(uint32_t), 0);
    log_info(logger, "PID: <%d> - Memory Update - Pagina: <%d> - Frame: <%d>", pid, nro_pagina, frame);
    return;
}

int obtener_frame_memoria(uint32_t pid, uint32_t direccion_logica){
    uint8_t codop = 32; // LEER FRAME
    t_generico* pedido_frame = crear_generico(pid, direccion_logica, "");
    enviar_generico(conexionMemoria, codop, pedido_frame);
    //Recibir frames, ver cómo lo implementa memoria
    int recibido;
    return recibido;
}

bool escribir_en_cache(uint32_t direccion_fisica, const char* valor, uint32_t longitud) {
    uint32_t nro_pagina = direccion_fisica / TAM_PAGINA;
    uint32_t offset = direccion_fisica % TAM_PAGINA;

    // Verificar que el valor quepa en la página desde ese offset
    if (offset + longitud > TAM_PAGINA) {
        log_error(logger, "Escritura fuera de los límites de página: offset %d + len %d > %d", offset, longitud, TAM_PAGINA);
        return false;
    }

    // Buscar la página en la caché
    int idx = pagina_en_cache(nro_pagina);
    if (idx < 0) {
        log_error(logger, "No se puede escribir: página %d no está en caché", nro_pagina);
        return false;
    }

    // Hacer la copia de los datos al contenido de la página
    memcpy(array_cache_paginas[idx].contenido + offset, valor, longitud);
    array_cache_paginas[idx].bitModificado = true;

    return true;
}





