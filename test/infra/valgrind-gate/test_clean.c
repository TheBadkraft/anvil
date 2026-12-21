/* Valgrind-gate self-test: allocates, uses and frees. Under valgrind this must exit 0. */
#include <stdlib.h>
#include <string.h>

int main(void) {
	char *p = malloc(64);
	if (!p) return 1;
	memset(p, 'x', 64);
	int rc = p[10] == 'x' ? 0 : 1;
	free(p);
	return rc;
}
