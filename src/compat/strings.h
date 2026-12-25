/* NGBA: strings.h minimal; strcasecmp/strncasecmp diimplementasikan di src/ngba_compat.c */
#ifndef NGBA_COMPAT_STRINGS_H
#define NGBA_COMPAT_STRINGS_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
int ngba_strcasecmp(const char* a, const char* b);
int ngba_strncasecmp(const char* a, const char* b, size_t n);
#ifdef __cplusplus
}
#endif
#define strcasecmp  ngba_strcasecmp
#define strncasecmp ngba_strncasecmp
#endif
