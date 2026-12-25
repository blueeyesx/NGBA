/* NGBA: pengganti kecil untuk libretro-common file_stream, di atas stdio. */
#ifndef NGBA_FILE_STREAM_H
#define NGBA_FILE_STREAM_H
#include <stdio.h>
#include <stdint.h>
typedef FILE RFILE;
#undef RETRO_VFS_FILE_ACCESS_READ
#define RETRO_VFS_FILE_ACCESS_READ 1
#undef RETRO_VFS_FILE_ACCESS_HINT_NONE
#define RETRO_VFS_FILE_ACCESS_HINT_NONE 0
#define filestream_open(path, mode, hint) fopen((path), "rb")
#define filestream_close(f) fclose(f)
#define filestream_seek(f, off, whence) fseek((f), (long)(off), (whence))
#define filestream_read(f, buf, len) ((long)fread((buf), 1, (size_t)(len), (f)))
static __inline__ long filestream_get_size(FILE* f) {
  long cur = ftell(f), end;
  fseek(f, 0, SEEK_END); end = ftell(f); fseek(f, cur, SEEK_SET);
  return end;
}
#endif
