# Tarea 3 - Sistemas Operativos

Simulador en C para ambiente UNIX de los tres mecanismos de asignación de archivos vistos en clases: **contigua**, **enlazada** e **indexada**.

Universidad Diego Portales — Ingeniería Civil en Informática y Telecomunicaciones.

## Integrantes

- _Alan Troncoso_
- _Sebastian Quintero_

## Video de demostración

- Enlace al video (Drive / YouTube):[ _(lINK VIDEO)_](https://drive.google.com/file/d/1369JCediUQ7lPscKt0Tnwn1SR4Rz3-8I/view?usp=sharing)

## Requisitos y compilación

El código fue desarrollado y probado en Linux (ambiente UNIX) usando C17.

Para compilar directamente con el comando pedido en la rúbrica:

```bash
gcc -Wall -Wextra -std=c17 simulito.c -o simulito -lpthread
```

También dejamos un `Makefile` para compilar más rápido:

```bash
make
```

Para ejecutar el simulador:

```bash
./simulito
```

Para borrar el ejecutable generado:

```bash
make clean
```

## Parámetros de entrada

Al iniciar el programa se piden los siguientes datos por teclado (si se ingresa algo fuera de rango o no numérico, vuelve a preguntar):

1. **Tamaño del disco (MB):** entero entre `1` y `1024`.
2. **Tamaño de cada bloque (KB):** entero entre `1` y `1024`. Si los MB del disco no se dividen de forma exacta por el tamaño de bloque, el programa avisa cuántos KB sobran y no se usan.
3. **Mecanismo de asignación:** se puede escribir `contigua`, `enlazada` o `indexada` (sin importar mayúsculas), o bien `1`, `2` o `3`.
4. **Tamaño mínimo de archivo (KB):** entero entre `1` y el tamaño útil del disco.
5. **Tamaño máximo de archivo (KB):** entero entre el mínimo ingresado y el tamaño útil del disco.

## Cómo funciona el programa

Primero se divide el disco lógicamente en `total_bloques = (tam_disco_mb * 1024) / tam_bloque_kb` y se marca todo como libre (`-1`). Después entra en un ciclo donde cada iteración dura 1 segundo real usando `sleep(1)`:

- **Cada 2 segundos (`tiempo % 2 == 0`):** se crea un archivo lógico con un tamaño aleatorio dentro del rango `[min_kb, max_kb]`, se calcula cuántos bloques necesita según el mecanismo elegido y se intenta asignar en el disco. Si cabe, se imprime su ubicación física, el estado del disco y un mapa visual en consola (cuando el disco tiene hasta 256 bloques).
- **Desde los 30 segundos, cada 5 segundos (`tiempo >= 30 && tiempo % 5 == 0`):**
  - Se elige un archivo activo al azar y se elimina, liberando todos sus bloques (de datos y de índice si corresponde).
  - Se elige un archivo activo al azar y una posición lógica aleatoria en bytes; el programa busca el bloque físico correspondiente siguiendo la estructura del mecanismo activo e imprime su ubicación física y la cantidad de accesos a disco que tomó encontrarlo.
- **Término de la simulación:** cuando un archivo nuevo no puede asignarse (porque no quedan suficientes bloques libres, o porque en asignación contigua la fragmentación externa impide encontrar un hueco contiguo del tamaño necesario), la simulación termina y muestra las estadísticas finales: utilización del disco, archivos creados/eliminados/activos, fragmentación externa y promedio de accesos por búsqueda.

### Cálculo de bloques y accesos por mecanismo

- **Contigua:** cada archivo ocupa `ceil(tam_bytes / tam_bloque_bytes)` bloques consecutivos buscados con **First-Fit**. Para acceder a una posición lógica se calcula `bloque_inicio + bloque_logico`, por lo que siempre toma **1 acceso a disco** (acceso directo).
- **Enlazada:** cada bloque reserva `4` bytes para el puntero al siguiente bloque, dejando `tam_bloque_bytes - 4` bytes útiles para datos. Los bloques se toman de cualquier posición libre y se enlazan mediante `siguiente_bloque[]`. Para llegar al bloque lógico `k` hay que recorrer la cadena desde el primer bloque, lo que cuesta **`k + 1` accesos a disco** (`k` saltos entre bloques).
- **Indexada:** cada archivo usa bloques de datos completos y además uno o más bloques índice físicos en el disco. Cada bloque índice guarda punteros de `4` bytes; dejamos `(tam_bloque_bytes / 4) - 1` punteros para datos y reservamos el último puntero por si el archivo necesita encadenar otro bloque índice. Al acceder a un bloque lógico, se cuentan los accesos a los bloques índice recorridos más `1` acceso final al bloque físico de datos (si cabe en un solo bloque índice, siempre son **2 accesos**).

## Funciones implementadas (`simulito.c`)

- `leer_entero`, `leer_mecanismo`, `limpiar_buffer_entrada`: leen y validan los datos que ingresa el usuario por entrada estándar evitando errores con texto inválido, números fuera de rango o líneas largas.
- `aleatorio_hasta`: genera un número aleatorio en `[0, limite - 1]` usando `long long` para poder elegir bytes aleatorios en todo el rango de un archivo aunque sea grande.
- `calcular_bloques`: calcula `bloques_datos` y `bloques_indice` para un archivo considerando los 4 bytes de puntero en enlazada y la capacidad de los bloques índice en indexada.
- `asignar_archivo`: implementa First-Fit para contigua, encadenamiento en `siguiente_bloque[]` para enlazada y creación de bloques índice (`BloqueIndice`) con sus punteros a datos para indexada.
- `liberar_archivo`: marca como libres en `disco[]` los bloques de un archivo eliminado y libera la memoria dinámica de sus bloques índice cuando corresponde.
- `crear_archivo`: crea un nuevo archivo de tamaño aleatorio, intenta asignarlo y, si falla, determina si fue por falta de espacio o por fragmentación externa.
- `elegir_archivo_activo` y `eliminar_archivo_aleatorio`: escogen un archivo activo al azar y liberan su espacio en disco.
- `simular_acceso`: genera una posición lógica aleatoria en bytes, la traduce a bloque lógico y localiza el bloque físico contando los accesos reales según el mecanismo activo.
- `calcular_fragmentacion` y `registrar_fragmentacion`: calculan la cantidad de huecos, el hueco contiguo más grande y el porcentaje de fragmentación externa, acumulando el promedio y el máximo históricos.
- `mostrar_estado_disco`, `mostrar_mapa_disco` y `mostrar_ubicacion_archivo`: muestran por consola el resumen del disco, los bloques asignados a cada archivo y el mapa ASCII de bloques.
- `mostrar_estadisticas`: imprime el resumen final de la simulación al terminar.

## Decisiones de diseño

1. **Un solo ciclo principal con `sleep(1)` en vez de hilos:** aunque el comando de compilación incluye `-lpthread`, decidimos manejar el tiempo con un contador de segundos y `sleep(1)` en un único flujo. Así evitamos tener que sincronizar el disco con mutex, no hay riesgo de condiciones de carrera y la salida por pantalla sale ordenada.
2. **First-Fit para asignación contigua:** al buscar espacio contiguo se elige el primer hueco libre donde quepa el archivo. Es directo de implementar y permite observar bien cómo aparece la fragmentación externa después de empezar a eliminar archivos a los 30 segundos.
3. **Tamaño de puntero de 4 bytes y bloques índice encadenados:** asumimos punteros de 32 bits (4 bytes), que alcanzan de sobra para direccionar todos los bloques del disco. En asignación indexada usamos bloques índice encadenados para que un archivo grande no falle si supera la cantidad de punteros de un solo bloque índice.
4. **Cálculo de fragmentación externa:** la medimos como `100 * (bloques_libres - hueco_mayor) / bloques_libres`. En contigua corresponde directamente a la fragmentación externa y puede detener la simulación aunque sobren bloques libres. En enlazada e indexada se reporta como `0.0%` (porque teóricamente no sufren fragmentación externa), pero igual mostramos la dispersión de huecos libres para poder comparar los mecanismos.
5. **Orden de eventos cuando coinciden en el mismo segundo (`t = 30, 40, ...`):** primero se ejecuta la eliminación y el acceso de los múltiplos de 5 segundos y después la creación del archivo cada 2 segundos, para evitar eliminar un archivo recién creado en el mismo instante y dejar que los huecos liberados se puedan reutilizar.
6. **Límite en el mapa ASCII (`MAX_MAPA = 256`):** el mapa visual de bloques solo se imprime cuando el disco tiene 256 bloques o menos, porque en discos grandes llenaría la terminal y dificultaría leer los eventos. En indexada se usan mayúsculas (`A-Z`) para datos y minúsculas (`a-z`) para bloques índice.

## Ejemplo de prueba

Si se quiere ver rápidamente la creación de archivos, eliminaciones, accesos después de los 30 segundos y fragmentación externa en contigua, una configuración cómoda es:

- Tamaño del disco: `1` MB
- Tamaño de bloque: `8` KB (da 128 bloques, así que se ve el mapa completo)
- Mecanismo: `contigua` (o `enlazada` / `indexada` para comparar)
- Tamaño mínimo de archivo: `32` KB
- Tamaño máximo de archivo: `80` KB
