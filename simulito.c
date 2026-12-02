/*
 * Tarea 3 - Sistemas Operativos
 * Universidad Diego Portales - Escuela de Informatica y Telecomunicaciones
 *
 * Simulador de asignacion de archivos en almacenamiento secundario:
 * mecanismos de asignacion contigua, enlazada e indexada.
 *
 * Compilacion:
 *   gcc -Wall -Wextra -std=c17 simulador.c -o simulador -lpthread
 * Ejecucion:
 *   ./simulador
 */

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* Estructuras de datos que se ocuparan en el codigo */

/* Bloque indice usado en asignacion indexada (encadenable si el archivo es grande) */
typedef struct BloqueIndice {
    int bloque_fisico;              /* Numero de bloque fisico en el disco */
    int *punteros;                  /* Arreglo con bloques fisicos de datos */
    int usados;                     /* Cantidad de punteros ocupados en este bloque */
    struct BloqueIndice *siguiente; /* Siguiente bloque indice si no alcanza con uno */
} BloqueIndice;

/* Estructura que representa un archivo logico en la simulacion */
typedef struct {
    int id;
    int tam_kb;
    long long tam_bytes;
    int bloques_datos;
    int bloques_indice;             /* Solo se usa en asignacion indexada */
    int bloque_inicio;              /* Primer bloque fisico (contigua y enlazada) */
    BloqueIndice *indice_inicial;   /* Primer bloque indice (indexada) */
    int activo;                     /* 1 si sigue en disco, 0 si fue eliminado */
} Archivo;
