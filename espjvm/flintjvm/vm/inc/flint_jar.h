
#ifndef __FLINT_JAR_H
#define __FLINT_JAR_H

#include "flint_mutex.h"
#include "flint_system_api.h"

/* A jar whose directory is kept in memory (hashed), and the whole file too when it is small compared to
 * the free memory: classes and resources are then found and read without touching the file again. */
class JarFile {
public:
    struct Entry {
        const char *name;           /* not terminated */
        uint32_t hash;
        uint32_t header;            /* offset of the local header */
        uint32_t packedSize, size;
        uint32_t dataAt;            /* 0: not known yet */
        uint16_t nameLen;
        uint16_t method;            /* 0 = stored, 8 = deflated */
    };
    /* Opened and indexed by the first call, then kept. NULL: cannot be read. */
    static JarFile *get(const char *path);

    Entry *find(const char *name, uint32_t length, const char *suffix = "");
    /* The raw (packed) bytes of an entry: in the memory image, or a copy that the caller owns (*owned). */
    const uint8_t *data(Entry *e, bool *owned);
    bool readData(Entry *e, void *buff);
private:
    const char *path;
    JarFile *next;
    FMutex mutex;
    FlintAPI::IO::FileHandle handle;
    const uint8_t *image;
    uint32_t fileSize;
    uint8_t *directory;
    Entry *entries;
    uint16_t *slots;                /* entry + 1, 0 = free */
    uint32_t count, slotCount;

    bool load(const char *path);
    bool read(uint32_t offset, void *buff, uint32_t size);
    bool locate(Entry *e);
    JarFile(void) : path(NULL), next(NULL), mutex(), handle(NULL), image(NULL), fileSize(0), directory(NULL), entries(NULL), slots(NULL), count(0), slotCount(0) { }
    JarFile(const JarFile &) = delete;
    void operator=(const JarFile &) = delete;
};

#endif /* __FLINT_JAR_H */
