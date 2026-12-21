/* Valgrind-gate self-test: a memory error with no leak (a one-byte heap overflow read). The program
 * itself exits 0, so only valgrind's exit status can fail the gate. */
#include <stdlib.h>

int main(void) {
	char *volatile p = malloc(8);
	if (!p) return 1;
	volatile char c = p[8]; /* invalid read of size 1 */
	(void)c;
	free(p);
	return 0;
}
