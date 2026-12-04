/*
 * Tarea 3 - Sistemas Operativos
 * Universidad Diego Portales - Escuela de Informatica y Telecomunicaciones
 *
 * Simulador de asignacion de archivos en almacenamiento secundario:
 * mecanismos de asignacion contigua, enlazada e indexada.
 *
 * Compilacion:
 *   gcc -Wall -Wextra -std=c17 simulito.c -o simulito -lpthread
 * Ejecucion:
 *   ./simulito
 */

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define TAM_PUNTERO 4      /* Tamano de un puntero a bloque en bytes (32 bits) */
#define MAX_MAPA 256       /* Limite de bloques para imprimir el mapa visual */

#define CONTIGUA 1
#define ENLAZADA 2
#define INDEXADA 3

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

/* Genera un entero aleatorio en [0, limite - 1] incluso si el archivo es grande */
long long aleatorio_hasta(long long limite) {
    unsigned long long r = (unsigned long long)rand() * ((unsigned long long)RAND_MAX + 1ULL)
                         + (unsigned long long)rand();
    return (long long)(r % (unsigned long long)limite);
}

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
        f->bloques_datos = (int)((f->tam_bytes + B - 1) / B); // sirve para poder asignar un bloque mas si el archivo no es multiplo de B en su tamanio
        f->bloques_indice = 0;
    } else if (mecanismo == ENLAZADA) {
        /* Cada bloque ocupa TAM_PUNTERO bytes para enlazar al siguiente bloque */
        long long bytes_utiles = B - TAM_PUNTERO;
        f->bloques_datos = (int)((f->tam_bytes + bytes_utiles - 1) / bytes_utiles); //para saber caunto bloques ocupar 
        f->bloques_indice = 0;
    } else {
        /* En indexada los bloques de datos guardan datos completos y los punteros van en bloques indice.
         * Reservamos 1 puntero por bloque indice para encadenar otro bloque indice si el archivo es grande. */
        int punteros_por_indice = (tam_bloque_bytes / TAM_PUNTERO) - 1; // ese 1 que restamos es el puntero reservado a otro bloque indice
        f->bloques_datos = (int)((f->tam_bytes + B - 1) / B);
        f->bloques_indice = (f->bloques_datos + punteros_por_indice - 1) / punteros_por_indice; //se calcula de la misma manera que la cantidad de bloques necesarios para un archivo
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
            if (disco[i] == -1) { // quiere decir bloque libre 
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
                    siguiente_bloque[anterior] = i; // en la posicion del bloque anterior, asigno el valor del siguiente salto que debe hacer
                }
                anterior = i;
                asignados++;
            }
        }
    } else {
        /* Asignacion indexada: primero se reservan los bloques indice y luego los de datos */
        int punteros_por_indice = (tam_bloque_bytes / TAM_PUNTERO) - 1; //el 1 que restamos es el puntero al siguiente bloque indice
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
                actual->punteros[actual->usados] = i; //asignamos al arreglo de punteros el bloque de datos al que apunta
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
    *hueco_mayor = mayor; //mayor representa la mayor cantidad de bloques continuos (no fragmentados)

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

/* Escoge al azar el indice de un archivo activo en el arreglo archivos[]; retorna -1 si no hay */
int elegir_archivo_activo(void) {
    int total_activos = 0;
    for (int i = 0; i < cant_archivos; i++) {
        if (archivos[i].activo) {
            total_activos++;
        }
    }
    if (total_activos == 0) {
        return -1;
    }

    int elegido = rand() % total_activos; //aqui elegimos exactamente el archivo que vamos a eliminar
    int contador = 0;
    for (int i = 0; i < cant_archivos; i++) {
        if (archivos[i].activo) {
            if (contador == elegido) {
                return i;
            }
            contador++;
        }
    }
    return -1;
}

/* Crea un archivo de tamano aleatorio y lo asigna en el disco. Retorna 1 si pudo, 0 si fallo. */
int crear_archivo(int tiempo, int min_kb, int max_kb, int *sig_id, char *motivo_fin) {
    if (cant_archivos == capacidad_archivos) {
        if (capacidad_archivos == 0) {
            capacidad_archivos = 64;
        } else {
            capacidad_archivos *= 2;
        }
        Archivo *nuevo_arreglo = realloc(archivos, sizeof(Archivo) * (size_t)capacidad_archivos); //permite modificar el tamanio en tiempo de ejecucion
        if (nuevo_arreglo == NULL) {
            perror("realloc");
            exit(1);
        }
        archivos = nuevo_arreglo;
    }

    Archivo *f = &archivos[cant_archivos];
    memset(f, 0, sizeof(Archivo));
    f->id = *sig_id;
    f->tam_kb = min_kb + (int)aleatorio_hasta((long long)(max_kb - min_kb + 1));
    f->tam_bytes = (long long)f->tam_kb * 1024LL;
    calcular_bloques(f);

    if (!asignar_archivo(f)) {
        printf("[t=%ds] No se pudo crear Archivo %d (%d KB, requiere %d bloques)\n",
               tiempo, f->id, f->tam_kb, f->bloques_datos + f->bloques_indice);
        mostrar_estado_disco();
        if (f->bloques_datos + f->bloques_indice > bloques_libres) {
            strcpy(motivo_fin, "no existe espacio suficiente en el disco");
        } else {
            strcpy(motivo_fin, "la fragmentacion externa impidio la asignacion contigua");
        }
        return 0;
    }

    f->activo = 1;
    cant_archivos++;
    (*sig_id)++;
    total_creados++;
    registrar_fragmentacion();

    if (mecanismo == CONTIGUA) {
        printf("[t=%ds] [CREAR] Archivo %d (%d KB): %d bloques de datos\n",
               tiempo, f->id, f->tam_kb, f->bloques_datos);
    } else if (mecanismo == ENLAZADA) {
        printf("[t=%ds] [CREAR] Archivo %d (%d KB): %d bloques (%d bytes/bloque para puntero)\n",
               tiempo, f->id, f->tam_kb, f->bloques_datos, TAM_PUNTERO);
    } else {
        printf("[t=%ds] [CREAR] Archivo %d (%d KB): %d bloques de datos + %d bloques indice\n",
               tiempo, f->id, f->tam_kb, f->bloques_datos, f->bloques_indice);
    }

    mostrar_ubicacion_archivo(f);
    mostrar_estado_disco();
    mostrar_mapa_disco();
    return 1;
}

/* Elimina un archivo activo al azar liberando sus bloques */
void eliminar_archivo_aleatorio(void) {
    int idx = elegir_archivo_activo();
    if (idx < 0) {
        printf("[ELIMINAR] No hay archivos activos para eliminar.\n");
        return;
    }

    Archivo *f = &archivos[idx];
    printf("[ELIMINAR] Archivo %d (%d KB): libera %d bloques\n",
           f->id, f->tam_kb, f->bloques_datos + f->bloques_indice);
    liberar_archivo(f);
    total_eliminados++;
    registrar_fragmentacion();
}

/* Simula el acceso a una posicion logica (en bytes) de un archivo aleatorio,
 * localizando el bloque fisico real y contando los accesos a disco segun el mecanismo */
void simular_acceso(void) {
    int idx = elegir_archivo_activo();
    if (idx < 0) {
        printf("[ACCESO] No hay archivos activos para consultar.\n");
        return;
    }

    Archivo *f = &archivos[idx];
    long long pos_logica = aleatorio_hasta(f->tam_bytes);
    long long bytes_utiles = tam_bloque_bytes;
    if (mecanismo == ENLAZADA) {
        bytes_utiles = tam_bloque_bytes - TAM_PUNTERO;
    }

    int bloque_logico = (int)(pos_logica / bytes_utiles);
    long long desplazamiento = pos_logica % bytes_utiles;
    int bloque_fisico = -1;
    int accesos = 0;

    if (mecanismo == CONTIGUA) {
        /* Acceso directo: solo se calcula inicio + bloque_logico y se lee 1 bloque en disco */
        bloque_fisico = f->bloque_inicio + bloque_logico;
        accesos = 1;

        printf("[ACCESO] Archivo %d (%d KB): pos. logica %lld bytes (bloque logico %d, desp. %lld) "
               "-> bloque fisico %d | accesos: %d (directo)\n",
               f->id, f->tam_kb, pos_logica, bloque_logico, desplazamiento, bloque_fisico, accesos);
    } else if (mecanismo == ENLAZADA) {
        /* Se debe recorrer la cadena desde el primer bloque siguiendo los punteros */
        int actual = f->bloque_inicio;
        int saltos = 0;
        accesos = 1; /* lectura del primer bloque */

        for (int paso = 0; paso < bloque_logico; paso++) {
            if (actual == -1) {
                break;
            }
            actual = siguiente_bloque[actual];
            saltos++;
            accesos++; /* cada salto lee el siguiente bloque de la cadena */
        }
        bloque_fisico = actual;

        printf("[ACCESO] Archivo %d (%d KB): pos. logica %lld bytes (bloque logico %d, desp. %lld) "
               "-> bloque fisico %d | accesos: %d (%d saltos en cadena)\n",
               f->id, f->tam_kb, pos_logica, bloque_logico, desplazamiento, bloque_fisico, accesos, saltos);
    } else {
        /* Se leen los bloques indice necesarios hasta encontrar el puntero y luego el bloque de datos */
        BloqueIndice *bi = f->indice_inicial;
        int restante = bloque_logico;
        int indices_leidos = 0;

        while (bi != NULL) {
            accesos++;
            indices_leidos++;
            if (restante < bi->usados) {
                bloque_fisico = bi->punteros[restante];
                accesos++; /* acceso final al bloque fisico de datos */
                break;
            }
            restante -= bi->usados;
            bi = bi->siguiente;
        }

        printf("[ACCESO] Archivo %d (%d KB): pos. logica %lld bytes (bloque logico %d, desp. %lld) "
               "-> bloque fisico %d | accesos: %d (%d indice(s) + 1 datos)\n",
               f->id, f->tam_kb, pos_logica, bloque_logico, desplazamiento,
               bloque_fisico, accesos, indices_leidos);
    }

    suma_accesos += accesos;
    cant_accesos++;
}

/* Imprime las estadisticas finales al terminar la simulacion */
void mostrar_estadisticas(const char *motivo_fin) {
    int huecos = 0;
    int mayor = 0;
    int bloques_datos_usados = 0;
    int bloques_indice_usados = 0;
    int activos = 0;

    for (int i = 0; i < cant_archivos; i++) {
        if (archivos[i].activo) {
            activos++;
            bloques_datos_usados += archivos[i].bloques_datos;
            bloques_indice_usados += archivos[i].bloques_indice;
        }
    }

    int usados = total_bloques - bloques_libres;
    double porcentaje_uso = 100.0 * (double)usados / (double)total_bloques;
    double disp_final = calcular_fragmentacion(&huecos, &mayor);
    double frag_promedio = 0.0;
    if (muestras_fragmentacion > 0) {
        frag_promedio = suma_fragmentacion / muestras_fragmentacion;
    }

    printf("\n================ ESTADISTICAS FINALES ================\n");
    printf("Motivo de termino: %s\n", motivo_fin);
    printf("Utilizacion del disco: %d/%d bloques (%.1f%%)\n",
           usados, total_bloques, porcentaje_uso);
    printf("  - Bloques de datos ocupados: %d\n", bloques_datos_usados);
    if (mecanismo == INDEXADA) {
        printf("  - Bloques indice ocupados:   %d\n", bloques_indice_usados);
    }
    if (mecanismo == ENLAZADA) {
        printf("  - Espacio en punteros:       %lld bytes (%d bloques x %d bytes)\n",
               (long long)usados * TAM_PUNTERO, usados, TAM_PUNTERO);
    }
    printf("Archivos creados: %d | eliminados: %d | activos al final: %d\n",
           total_creados, total_eliminados, activos);

    if (mecanismo == CONTIGUA) {
        printf("Fragmentacion externa final: %.1f%% (%d huecos, hueco mayor = %d bloques, %d libres)\n",
               disp_final, huecos, mayor, bloques_libres);
        printf("Fragmentacion externa historica: promedio = %.1f%%, maxima = %.1f%%\n",
               frag_promedio, max_fragmentacion);
    } else {
        printf("Fragmentacion externa: 0.0%% (no aplica en este mecanismo)\n");
        printf("  - Dispersion de huecos libres al final: %.1f%% (%d huecos, hueco mayor = %d, %d libres)\n",
               disp_final, huecos, mayor, bloques_libres);
    }

    if (cant_accesos > 0) {
        printf("Accesos simulados: %d | promedio de accesos por busqueda: %.2f\n",
               cant_accesos, (double)suma_accesos / cant_accesos);
    } else {
        printf("No se alcanzaron a realizar accesos (la simulacion termino antes de los 30s).\n");
    }
    printf("======================================================\n");
}








int main(void) {
    const char *nombre_mecanismo[] = {"", "contigua", "enlazada", "indexada"};

    srand((unsigned int)time(NULL)); //inicializa la semilla para generar numeros aleatorios

    printf("=== Simulador de Asignacion de Archivos (SO - UDP) ===\n\n");

    /* usamos las funciones que definimos arriba para leer la entrada de consola */
    int tam_disco_mb = leer_entero("Tamano del disco (MB, 1 a 1024): ", 1, 1024);
    int tam_bloque_kb = leer_entero("Tamano de cada bloque (KB, 1 a 1024): ", 1, 1024);
    mecanismo = leer_mecanismo();

    tam_bloque_bytes = tam_bloque_kb * 1024;
    total_bloques = (tam_disco_mb * 1024) / tam_bloque_kb;
    int sobrante_kb = (tam_disco_mb * 1024) % tam_bloque_kb;
    int disco_util_kb = total_bloques * tam_bloque_kb;

    if (sobrante_kb > 0) {
        printf("  Aviso: %d KB sobrantes no completan un bloque de %d KB y no se utilizaran.\n",
               sobrante_kb, tam_bloque_kb);
    }

    int min_kb = leer_entero("Tamano minimo de archivo (KB): ", 1, disco_util_kb);
    int max_kb = leer_entero("Tamano maximo de archivo (KB): ", min_kb, disco_util_kb);

    /* Inicializar estructuras del disco */
    disco = malloc(sizeof(int) * (size_t)total_bloques);
    siguiente_bloque = malloc(sizeof(int) * (size_t)total_bloques);
    tipo_bloque = malloc(sizeof(int) * (size_t)total_bloques);
    if (disco == NULL || siguiente_bloque == NULL || tipo_bloque == NULL) {
        perror("malloc");
        exit(1);
    }

    for (int i = 0; i < total_bloques; i++) {
        disco[i] = -1;
        siguiente_bloque[i] = -1;
        tipo_bloque[i] = 0;
    }
    bloques_libres = total_bloques;

    printf("\nDisco inicializado: %d MB -> %d bloques de %d KB (%d KB utiles).\n",
           tam_disco_mb, total_bloques, tam_bloque_kb, disco_util_kb);
    printf("Mecanismo seleccionado: %s | Rango de archivos: %d a %d KB.\n\n",
           nombre_mecanismo[mecanismo], min_kb, max_kb);

    int sig_id = 1;
    char motivo_fin[128] = "";

    /* Ciclo principal: avanza 1 segundo real por iteracion, con esto simulamos el paso del time */
    for (int tiempo = 1; ; tiempo++) {
        sleep(1);

        /* Desde los 30 segundos, cada 5 segundos: eliminar un archivo y simular un acceso */
        if (tiempo >= 30 && tiempo % 5 == 0) {
            printf("[t=%ds]\n", tiempo);
            eliminar_archivo_aleatorio();
            simular_acceso();
            mostrar_estado_disco();
            mostrar_mapa_disco();
            fflush(stdout);
        }

        /* Cada 2 segundos: crear un archivo nuevo */
        if (tiempo % 2 == 0) {
            if (!crear_archivo(tiempo, min_kb, max_kb, &sig_id, motivo_fin)) {
                fflush(stdout);
                break;
            }
            fflush(stdout);
        }
    }

    mostrar_estadisticas(motivo_fin);

    /* Liberar toda la memoria antes de salir */
    for (int i = 0; i < cant_archivos; i++) {
        if (archivos[i].activo) {
            liberar_archivo(&archivos[i]);
        }
    }
    free(archivos);
    free(disco);
    free(siguiente_bloque);
    free(tipo_bloque);

    return 0;
}
