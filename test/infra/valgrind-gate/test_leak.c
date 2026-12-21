/* Valgrind-gate self-test: a definite leak (the pointer is overwritten, then the block is lost). The
 * program itself exits 0, so only valgrind's exit status can fail the gate. */
#include <stdlib.h>
#include <string.h>

static char *volatile sink;

int main(void) {
	sink = malloc(128);
	if (!sink) return 1;
	memset(sink, 'x', 128);
	sink = NULL; /* the only reference is gone: definitely lost */
	return 0;
}
