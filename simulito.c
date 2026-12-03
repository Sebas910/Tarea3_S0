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

/* Variables globales del disco */
int *disco = NULL;              /* -1 si esta libre, o el id del archivo dueno */
int *siguiente_bloque = NULL;   /* Para enlazada: bloque fisico siguiente (-1 si es el ultimo) */
int *tipo_bloque = NULL;        /* 0 = libre o datos, 1 = bloque indice */
int total_bloques = 0;
int tam_bloque_bytes = 0;
int bloques_libres = 0;
int mecanismo = 0;

/* Registro dinamico de archivos */
Archivo *archivos = NULL;
int cant_archivos = 0;
int capacidad_archivos = 0;

/* Contadores y estadisticas de la simulacion */
int total_creados = 0;
int total_eliminados = 0;
long long suma_accesos = 0;
int cant_accesos = 0;
double suma_fragmentacion = 0.0;
double max_fragmentacion = 0.0;
int muestras_fragmentacion = 0;

/* Descarta caracteres sobrantes en stdin cuando el usuario escribe una linea muy larga */
void limpiar_buffer_entrada(const char *linea) {
    if (strchr(linea, '\n') == NULL) {
        int c = getchar();
        while (c != '\n' && c != EOF) {
            c = getchar();
        }
    }
}

/* Lee un entero valido dentro del rango [min, max] */
int leer_entero(const char *mensaje, int min, int max) {
    char linea[100];

    while (1) {
        printf("%s", mensaje);
        if (fgets(linea, sizeof(linea), stdin) == NULL) {
            printf("\nEntrada cerrada. Terminando programa.\n");
            exit(1);
        }
        limpiar_buffer_entrada(linea);

        errno = 0;
        char *fin = NULL;
        long valor = strtol(linea, &fin, 10);

        if (fin != linea && errno == 0) {
            while (*fin == ' ' || *fin == '\t' || *fin == '\r' || *fin == '\n') {
                fin++;
            }
            if (*fin == '\0' && valor >= min && valor <= max) {
                return (int)valor;
            }
        }
        printf("  Entrada invalida. Ingrese un numero entero entre %d y %d.\n", min, max);
    }
}

/* Lee el mecanismo de asignacion aceptando nombre o numero (1, 2 o 3) */
int leer_mecanismo(void) {
    char linea[100];
    char opcion[32];
    char extra;

    while (1) {
        printf("Mecanismo de asignacion (1: contigua, 2: enlazada, 3: indexada): ");
        if (fgets(linea, sizeof(linea), stdin) == NULL) {
            printf("\nEntrada cerrada. Terminando programa.\n");
            exit(1);
        }
        limpiar_buffer_entrada(linea);

        if (sscanf(linea, "%31s %c", opcion, &extra) == 1) {
            for (int i = 0; opcion[i] != '\0'; i++) {
                opcion[i] = (char)tolower((unsigned char)opcion[i]);
            }

            if (strcmp(opcion, "contigua") == 0 || strcmp(opcion, "1") == 0) {
                return CONTIGUA;
            }
            if (strcmp(opcion, "enlazada") == 0 || strcmp(opcion, "2") == 0) {
                return ENLAZADA;
            }
            if (strcmp(opcion, "indexada") == 0 || strcmp(opcion, "3") == 0) {
                return INDEXADA;
            }
        }
        printf("  Opcion invalida. Escriba contigua, enlazada, indexada (o 1, 2, 3).\n");
    }
}

/* Calcula cuantos bloques de datos y de indice requiere un archivo segun el mecanismo */
void calcular_bloques(Archivo *f) {
    long long B = tam_bloque_bytes;

    if (mecanismo == CONTIGUA) {
        f->bloques_datos = (int)((f->tam_bytes + B - 1) / B);
        f->bloques_indice = 0;
    } else if (mecanismo == ENLAZADA) {
        /* Cada bloque ocupa TAM_PUNTERO bytes para enlazar al siguiente bloque */
        long long bytes_utiles = B - TAM_PUNTERO;
        f->bloques_datos = (int)((f->tam_bytes + bytes_utiles - 1) / bytes_utiles);
        f->bloques_indice = 0;
    } else {
        /* En indexada los bloques de datos guardan datos completos y los punteros van en bloques indice.
         * Reservamos 1 puntero por bloque indice para encadenar otro bloque indice si el archivo es grande. */
        int punteros_por_indice = (tam_bloque_bytes / TAM_PUNTERO) - 1;
        f->bloques_datos = (int)((f->tam_bytes + B - 1) / B);
        f->bloques_indice = (f->bloques_datos + punteros_por_indice - 1) / punteros_por_indice;
    }
}


/* Asigna bloques en el disco al archivo f. Retorna 1 si tuvo exito o 0 si no se pudo. */
int asignar_archivo(Archivo *f) {
    int requeridos = f->bloques_datos + f->bloques_indice;
    if (requeridos > bloques_libres) {
        return 0;
    }

    if (mecanismo == CONTIGUA) {
        /* Busqueda First-Fit: primer hueco contiguo donde quepa el archivo */
        int seguidos = 0;
        int inicio = -1;

        for (int i = 0; i < total_bloques; i++) {
            if (disco[i] == -1) {
                if (seguidos == 0) {
                    inicio = i;
                }
                seguidos++;
                if (seguidos == f->bloques_datos) {
                    break;
                }
            } else {
                seguidos = 0;
            }
        }

        if (seguidos < f->bloques_datos) {
            /* Hay bloques libres suficientes, pero estan fragmentados */
            return 0;
        }

        f->bloque_inicio = inicio;
        for (int k = 0; k < f->bloques_datos; k++) {
            disco[inicio + k] = f->id;
            tipo_bloque[inicio + k] = 0;
        }
    } else if (mecanismo == ENLAZADA) {
        /* Se toman los bloques libres disponibles y se enlazan en siguiente_bloque[] */
        int asignados = 0;
        int anterior = -1;
        f->bloque_inicio = -1;

        for (int i = 0; i < total_bloques && asignados < f->bloques_datos; i++) {
            if (disco[i] == -1) {
                disco[i] = f->id;
                tipo_bloque[i] = 0;
                siguiente_bloque[i] = -1;

                if (anterior == -1) {
                    f->bloque_inicio = i;
                } else {
                    siguiente_bloque[anterior] = i;
                }
                anterior = i;
                asignados++;
            }
        }
    } else {
        /* Asignacion indexada: primero se reservan los bloques indice y luego los de datos */
        int punteros_por_indice = (tam_bloque_bytes / TAM_PUNTERO) - 1;
        int pos = 0;
        BloqueIndice *primero = NULL;
        BloqueIndice *ultimo = NULL;

        for (int idx = 0; idx < f->bloques_indice; idx++) {
            while (pos < total_bloques && disco[pos] != -1) {
                pos++;
            }

            disco[pos] = f->id;
            tipo_bloque[pos] = 1;

            BloqueIndice *nuevo = malloc(sizeof(BloqueIndice));
            if (nuevo == NULL) {
                perror("malloc");
                exit(1);
            }
            nuevo->punteros = malloc(sizeof(int) * (size_t)punteros_por_indice);
            if (nuevo->punteros == NULL) {
                perror("malloc");
                exit(1);
            }
            nuevo->bloque_fisico = pos;
            nuevo->usados = 0;
            nuevo->siguiente = NULL;

            if (primero == NULL) {
                primero = nuevo;
            } else {
                ultimo->siguiente = nuevo;
            }
            ultimo = nuevo;
            pos++;
        }

        /* Ahora asignamos los bloques de datos y guardamos sus direcciones en los bloques indice */
        BloqueIndice *actual = primero;
        int datos_asignados = 0;

        for (int i = 0; i < total_bloques && datos_asignados < f->bloques_datos; i++) {
            if (disco[i] == -1) {
                disco[i] = f->id;
                tipo_bloque[i] = 0;

                if (actual->usados == punteros_por_indice) {
                    actual = actual->siguiente;
                }
                actual->punteros[actual->usados] = i;
                actual->usados++;
                datos_asignados++;
            }
        }
        f->indice_inicial = primero;
    }

    bloques_libres -= requeridos;
    return 1;
}

/* Libera los bloques de disco y la memoria asociada a un archivo */
void liberar_archivo(Archivo *f) {
    if (mecanismo == CONTIGUA) {
        for (int k = 0; k < f->bloques_datos; k++) {
            disco[f->bloque_inicio + k] = -1;
            tipo_bloque[f->bloque_inicio + k] = 0;
        }
    } else if (mecanismo == ENLAZADA) {
        int b = f->bloque_inicio;
        while (b != -1) {
            int sig = siguiente_bloque[b];
            disco[b] = -1;
            siguiente_bloque[b] = -1;
            tipo_bloque[b] = 0;
            b = sig;
        }
    } else {
        BloqueIndice *bi = f->indice_inicial;
        while (bi != NULL) {
            for (int k = 0; k < bi->usados; k++) {
                int bloque_dato = bi->punteros[k];
                disco[bloque_dato] = -1;
                tipo_bloque[bloque_dato] = 0;
            }
            disco[bi->bloque_fisico] = -1;
            tipo_bloque[bi->bloque_fisico] = 0;

            BloqueIndice *sig = bi->siguiente;
            free(bi->punteros);
            free(bi);
            bi = sig;
        }
        f->indice_inicial = NULL;
    }

    bloques_libres += (f->bloques_datos + f->bloques_indice);
    f->activo = 0;
}

/* Calcula la dispersion de huecos libres: % de bloques libres fuera del hueco contiguo mas grande.
 * En asignacion contigua este porcentaje corresponde directamente a la fragmentacion externa. */
double calcular_fragmentacion(int *cant_huecos, int *hueco_mayor) {
    int huecos = 0;
    int seguidos = 0;
    int mayor = 0;

    for (int i = 0; i < total_bloques; i++) {
        if (disco[i] == -1) {
            if (seguidos == 0) {
                huecos++;
            }
            seguidos++;
            if (seguidos > mayor) {
                mayor = seguidos;
            }
        } else {
            seguidos = 0;
        }
    }

    *cant_huecos = huecos;
    *hueco_mayor = mayor;

    if (bloques_libres == 0) {
        return 0.0;
    }
    return 100.0 * (double)(bloques_libres - mayor) / (double)bloques_libres;
}

/* Guarda una muestra actual de fragmentacion externa para las estadisticas */
void registrar_fragmentacion(void) {
    int huecos = 0;
    int mayor = 0;
    double valor = calcular_fragmentacion(&huecos, &mayor);

    if (mecanismo != CONTIGUA) {
        /* En enlazada e indexada no hay fragmentacion externa porque cualquier bloque libre sirve */
        valor = 0.0;
    }

    suma_fragmentacion += valor;
    if (valor > max_fragmentacion) {
        max_fragmentacion = valor;
    }
    muestras_fragmentacion++;
}

/* Muestra un resumen rapido del estado actual del disco */
void mostrar_estado_disco(void) {
    int huecos = 0;
    int mayor = 0;
    double disp = calcular_fragmentacion(&huecos, &mayor);

    if (mecanismo == CONTIGUA) {
        printf("   [Disco] libres: %d/%d | huecos: %d | hueco mayor: %d | frag. externa: %.1f%%\n",
               bloques_libres, total_bloques, huecos, mayor, disp);
    } else {
        printf("   [Disco] libres: %d/%d | huecos: %d | hueco mayor: %d | frag. externa: 0.0%% (dispersion huecos: %.1f%%)\n",
               bloques_libres, total_bloques, huecos, mayor, disp);
    }
}

/* Imprime el mapa visual de bloques en consola cuando el disco no es demasiado grande */
void mostrar_mapa_disco(void) {
    if (total_bloques > MAX_MAPA) {
        return;
    }

    if (mecanismo == INDEXADA) {
        printf("   Mapa (. libre, A-Z datos, a-z indice): ");
    } else {
        printf("   Mapa (. libre, A-Z archivo): ");
    }

    for (int i = 0; i < total_bloques; i++) {
        if (disco[i] == -1) {
            putchar('.');
        } else {
            char letra_base = 'A';
            if (tipo_bloque[i] == 1) {
                letra_base = 'a';
            }
            putchar(letra_base + ((disco[i] - 1) % 26));
        }
    }
    printf("\n");
}

/* Muestra en que bloques fisicos quedo guardado un archivo */
void mostrar_ubicacion_archivo(Archivo *f) {
    if (mecanismo == CONTIGUA) {
        printf("   Ubicacion Archivo %d: bloques %d..%d (contiguos)\n",
               f->id, f->bloque_inicio, f->bloque_inicio + f->bloques_datos - 1);
    } else if (mecanismo == ENLAZADA) {
        printf("   Ubicacion Archivo %d (cadena):", f->id);
        int b = f->bloque_inicio;
        int mostrados = 0;
        while (b != -1 && mostrados < 12) {
            if (mostrados == 0) {
                printf(" %d", b);
            } else {
                printf(" -> %d", b);
            }
            b = siguiente_bloque[b];
            mostrados++;
        }
        if (b != -1) {
            printf(" -> ...");
        }
        printf("\n");
    } else {
        printf("   Ubicacion Archivo %d: indices =", f->id);
        BloqueIndice *bi = f->indice_inicial;
        while (bi != NULL) {
            printf(" %d", bi->bloque_fisico);
            bi = bi->siguiente;
        }
        printf(" | datos =");
        bi = f->indice_inicial;
        int mostrados = 0;
        while (bi != NULL && mostrados < 12) {
            for (int k = 0; k < bi->usados && mostrados < 12; k++) {
                printf(" %d", bi->punteros[k]);
                mostrados++;
            }
            bi = bi->siguiente;
        }
        if (f->bloques_datos > 12) {
            printf(" ...");
        }
        printf("\n");
    }
}
