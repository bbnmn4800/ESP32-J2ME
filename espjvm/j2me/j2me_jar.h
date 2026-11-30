#pragma once
/*
 * JAR (zip) helpers for the J2ME player.
 *
 * Flint's own class loader only understands STORED (uncompressed) jars and assumes no zip
 * comment, because it loads method bytecode lazily by seeking into the raw file. Real game
 * JARs are deflated, so a game is first repacked into an uncompressed cache jar (once; the
 * original stays untouched) and the VM runs that. These helpers also read single entries
 * (manifest, icon, resources) from any jar, inflating as needed.
 */
#include <stdint.h>
#include <stdbool.h>

#include "flint_jar.h"

/* Inflate into a caller-provided buffer. Returns the number of bytes, or J2ME_INFLATE_FAILED. */
#define J2ME_INFLATE_FAILED ((size_t)-1)
size_t j2me_inflate(void *out, size_t outLen, const void *src, size_t srcLen, bool zlib);

/* Read one entry (e.g. "META-INF/MANIFEST.MF") from any jar. Returns a malloc'd buffer (caller
 * frees) with a trailing NUL not counted in *len, or NULL if absent / unreadable. */
uint8_t *j2me_jar_read_entry(const char *jarPath, const char *name, uint32_t *len);

/* Repack `src` into a stored-only jar at `dst` (written via `dst`.tmp, then renamed).
 * Writes a human-readable reason into err on failure. */
bool j2me_jar_repack(const char *src, const char *dst, char *err, int errLen);

/* Resources of the running program jar (indexed, and kept in RAM if it is small enough: see JarFile). */
typedef struct { JarFile *jar; JarFile::Entry *entry; uint32_t size; } J2meRes;
void j2me_res_set_jar(const char *jarPath);
bool j2me_res_find(const char *name, J2meRes *res);
bool j2me_res_load(const J2meRes *res, void *out);           /* res->size bytes */
