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
