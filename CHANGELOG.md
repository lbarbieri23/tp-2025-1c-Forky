Conexiones entre todos los módulos.

Deben ejecutarse en orden (Memoria -> Kernel -> CPU -> I/O).

Se implmentó el handshake entre los modulos.

Se implementó los log, config (archivos de configuracion) y t_list (solo en el kernel).

Falta definir el protocolo de comunicacio.

Habría que mejorar la sintaxis de los archivos de configuración, y modificar el código para crear varias instancias de CPU e I/O.

Habría que empezar a ponerle fecha a estas entradas...

19/04-	Creación de las primeras estructuras básicas para la serialización.
	Mantendremos la siguiente estructura:
	Header, size(dato1), dato1, size(dato2), dato2...
	Serializar es un quilombo si lo hacemos para muchos TADs. Tenemos que hacer funciones para simplificarlo
