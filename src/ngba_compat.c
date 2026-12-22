/* Fungsi pengganti untuk libc Symbian lama (dipakai lewat src/compat/strings.h). */
#include <stddef.h>

static int lc(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }

int ngba_strcasecmp(const char* a, const char* b) {
	for (;; ++a, ++b) {
		int ca = lc((unsigned char) *a), cb = lc((unsigned char) *b);
		if (ca != cb) return ca - cb;
		if (!ca) return 0;
	}
}

int ngba_strncasecmp(const char* a, const char* b, size_t n) {
	for (; n; --n, ++a, ++b) {
		int ca = lc((unsigned char) *a), cb = lc((unsigned char) *b);
		if (ca != cb) return ca - cb;
		if (!ca) return 0;
	}
	return 0;
}
