#include <stdint.h>
#include <macros.h> // HIDDEN

HIDDEN uint64_t __rand48_step(unsigned short *xi, unsigned short *lc);
/* X, A and C of the generator, of the calling program (struct _clib4) */
#define __seed48 (__CLIB4->__rand48_state)
