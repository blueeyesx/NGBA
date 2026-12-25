#ifndef NGBA_JIT_THUMB_H
#define NGBA_JIT_THUMB_H
#ifdef __cplusplus
extern "C" {
#endif
typedef void (*JitSync)(void* begin, void* end);   /* sinkronkan cache instruksi */
/* Uji penerjemah di memori kode 'buf' (min. 1 KB). Mengembalikan 0 bila lulus, selain itu nomor tes yang gagal. */
int jit_selftest(unsigned int* buf, JitSync sync, unsigned int* badOp);
void jit_attach(unsigned int* buf, unsigned int bytes, JitSync sync);
void jit_detach(void);
extern unsigned int jit_native_count;
#ifdef __cplusplus
}
#endif
#endif
