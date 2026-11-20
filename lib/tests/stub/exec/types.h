/* host stub of exec/types.h for the hvs.library 3 core tests */
#ifndef EXEC_TYPES_H
#define EXEC_TYPES_H
#include <stdint.h>
typedef uintptr_t ULONG; typedef intptr_t LONG; typedef uint16_t UWORD; typedef int16_t WORD;
typedef uint8_t UBYTE; typedef int8_t BYTE; typedef int16_t BOOL; typedef void *APTR; typedef char *STRPTR;
#ifndef TRUE
#define TRUE 1
#define FALSE 0
#endif
#endif
