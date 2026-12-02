# Tarea 3 - Sistemas Operativos

Simulador en C para ambiente UNIX de los tres mecanismos de asignación de archivos vistos en clases: **contigua**, **enlazada** e **indexada**.

Universidad Diego Portales — Ingeniería Civil en Informática y Telecomunicaciones.

## Integrantes

- _Alan Troncoso_
- _Sebastian Quintero_

## Video de demostración

- Enlace al video (Drive / YouTube): _(en proceso mi wachito lindo)_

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
