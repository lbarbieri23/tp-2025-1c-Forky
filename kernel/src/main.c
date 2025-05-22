#include <utils/hello.h>
#include <utils/funcionesComunes.h>
#include <utils/tads.h>
#include <commons/log.h>
#include <commons/config.h>
#include <commons/string.h>
#include <readline/readline.h>
#include <pthread.h>

int conexionesCPU[4];

void* aceptarCPUs(void* fd_escucha) {
    for (int i = 0; i != 3; i++)
    {
        int conexionCPU = aceptarCliente(*(int*)fd_escucha);
        conexionesCPU[i]=conexionCPU;
        i++;
        printf("Conexión establecida con CPU: %d\n", conexionCPU);
    }
    return NULL;
}

int main(int argc, char* argv[]) {
    saludar("kernel");
    
    t_config* config;           //Iniciar Configuración
    char *path= getcwd(NULL, 0);    
    string_append(&path, "/kernel.config");
	config = config_create(path);
    free(path);

    
    char* puertoDeMemoria = malloc(4);   //Iniciar conexión-cliente con Memoria
    puertoDeMemoria = config_get_string_value(config, "PUERTODEMEMORIA");
    printf("Abriendo puerto %s\n", puertoDeMemoria);
    int conexionMemoria = conectarAServidor(puertoDeMemoria);
    free(puertoDeMemoria);

    
    char* puertoCPU = malloc(4);     //Iniciar conexión-server con CPU
    puertoCPU = config_get_string_value(config, "PUERTOCPU1");
    printf("Abriendo puerto %s\n", puertoCPU);
    int conexionCPU = crearServidor(puertoCPU);
    free(puertoCPU);
    pthread_t hilo;
    pthread_create(&hilo, NULL, aceptarCPUs, &conexionCPU);
    
    
    char* puertoIO1 = malloc(4);     //Iniciar conexión-server con I/O
    puertoIO1 = config_get_string_value(config, "PUERTOIO1");
    printf("Abriendo puerto %s\n", puertoIO1);
    int conexionIO1 = crearServidor(puertoIO1);
    free(puertoIO1);
    //Conexiones hechas-------------------------------------------------
    
    
    //Esto es lo que Memoria necesita de Kernel
    /*
    uint8_t codop=0;
    t_proceso* proceso = crear_proceso(4, 4, "proceso4");   //Proceso de ejemplo. Memoria necesita el PID del proceso, el tamaño en bytes, y el nombre
                                                            //del archivo de pseudocódigo con las instrucciones del proceso
    enviar_proceso(conexionMemoria, 0, proceso);            //Por ahora no hace falta un código de operación para inicializar un proceso de memoria
    int ok;
    recv(conexionMemoria, &ok, sizeof(uint8_t), 0);         //Memoria responde "OK" (1) si el proceso fue creado con éxito
    if (ok == 1){
        printf("OK\n");
    }else{
        printf("Error\n");
    }
    */

    //Esto es lo que CPU necesita de Kernel
    /*
    t_pcb* pcb=crear_pcb(4, 1);                 //PCB de ejemplo
    enviar_pcb(conexionesCPU[0], 1, pcb);       //CPU recibe un PCB para ejecutar el proceso con el mismo PID
    pcb = recibir_pcb(conexionesCPU[0], &codop);//CPU le devuelve el PCB con el Program Counter actualizado
    switch (codop)                              //y guarda en codop el OP_DISPATCH_FIN
    {                                           //OP_DISPATCH_FIN indica el resultado de la ejecución del proceso,
    case 4:                                     //indica si el proceso requiere algo del kernel o si se procesó correctamente
        printf("Proceso requiere IO\n");
        break;
    case 5:
        printf("Proceso requiere crear nuevo proceso\n");
        break;
    case 6:
        printf("Proceso requiere Memory Dump\n");
        break;
    case 7:
        printf("Proceso exit\n");
        break;
    default:
        printf("Ejecución realizada\n");
        break;   
    }
    */
    
    pthread_join(hilo, NULL);
    return 0;
}
