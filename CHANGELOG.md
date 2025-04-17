Conexiones entre todos los módulos.

Deben ejecutarse en orden (Memoria -> Kernel -> CPU -> I/O).

Se implmento el handshake entre los modulos.

Se implemento los log, config (archivos de configuracion) y t_list (solo en el kernel).

Falta definir el protocolo de comunicacion (ProtocoloComunicacion.md).

Habría que mejorar la sintaxis de los archivos de configuración, y modificar el código para crear varias instancias de CPU e I/O.

Por ultimo, cuando este todo finalizado y verificado - Crear un tag en el repo y pushear

```bash
git tag -a checkpoint-{número} -m "Checkpoint {número}"
git push origin checkpoint-{número}
```
