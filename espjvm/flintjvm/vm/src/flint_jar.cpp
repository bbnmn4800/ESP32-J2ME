
#include <new>
#include <string.h>
#include "flint_jar.h"
#include "flint_safe_region.h"

using namespace FlintAPI;

#define MAX_IMAGE       (6u * 1024u * 1024u)

static JarFile *jars;
static FMutex jarsMutex;

static uint32_t rd16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static uint32_t nameHash(const char *s, uint32_t n, uint32_t h = 2166136261u) {
    while(n--) h = (h ^ (uint8_t)*s++) * 16777619u;
    return h;
}

JarFile *JarFile::get(const char *path) {
    jarsMutex.lock();
    for(JarFile *j = jars; j != NULL; j = j->next)
        if(strcmp(j->path, path) == 0) { jarsMutex.unlock(); return (j->entries != NULL) ? j : NULL; }
    JarFile *j = (JarFile *)System::malloc(sizeof(JarFile) + strlen(path) + 1);
    if(j == NULL) { jarsMutex.unlock(); return NULL; }
    new (j)JarFile();
    strcpy((char *)(j + 1), path);
    j->path = (const char *)(j + 1);
    {
        SafeRegion safe;
        if(!j->load(path) && j->handle != NULL) { IO::fclose(j->handle); j->handle = NULL; }
    }
    if(j->entries != NULL) { j->next = jars; jars = j; }
    else { System::free(j); j = NULL; }
    jarsMutex.unlock();
    return j;
}

bool JarFile::read(uint32_t offset, void *buff, uint32_t size) {
    if(offset > fileSize || size > fileSize - offset) return false;
    if(image != NULL) { memcpy(buff, image + offset, size); return true; }
    SafeRegion safe;
    mutex.lock();
    uint32_t br = 0;
    bool ok = IO::fseek(handle, offset) == IO::FILE_RESULT_OK && IO::fread(handle, buff, size, &br) == IO::FILE_RESULT_OK && br == size;
    mutex.unlock();
    return ok;
}

bool JarFile::load(const char *path) {
    handle = IO::fopen(path, IO::FILE_MODE_READ);
    if(handle == NULL) return false;
    fileSize = IO::fsize(handle);
    if(fileSize < 22) return false;

    uint32_t total, free;
    System::memoryInfo(&total, &free);
    if(fileSize <= MAX_IMAGE && fileSize <= free / 8) {
        uint8_t *mem = (uint8_t *)System::malloc(fileSize);
        if(mem != NULL) {
            if(read(0, mem, fileSize)) image = mem;
            else System::free(mem);
        }
        if(image != NULL) { IO::fclose(handle); handle = NULL; }
    }

    /* end of central directory: in the last 22 bytes, or in front of a comment of up to 64 KB */
    uint8_t end[22];
    uint32_t at = fileSize - 22;
    if(!read(at, end, 22)) return false;
    if(rd32(end) != 0x06054B50) {
        uint32_t tail = (fileSize < 22 + 65535) ? fileSize : 22 + 65535;
        uint8_t *t = (uint8_t *)System::malloc(tail);
        bool found = false;
        if(t != NULL && read(fileSize - tail, t, tail))
            for(int32_t i = (int32_t)tail - 22; i >= 0 && !found; i--)
                if(rd32(t + i) == 0x06054B50) { memcpy(end, t + i, 22); found = true; }
        System::free(t);
        if(!found) return false;
    }
    uint32_t n = rd16(end + 10), dirSize = rd32(end + 12), dirAt = rd32(end + 16);
    if(n == 0 || dirSize > fileSize) return false;
    const uint8_t *dir;
    if(image != NULL && dirAt <= fileSize - dirSize) dir = image + dirAt;
    else {
        directory = (uint8_t *)System::malloc(dirSize);
        if(directory == NULL || !read(dirAt, directory, dirSize)) return false;
        dir = directory;
    }

    slotCount = 64;
    while(slotCount < n * 2) slotCount *= 2;
    uint8_t *mem = (uint8_t *)System::malloc(n * sizeof(Entry) + slotCount * sizeof(uint16_t));
    if(mem == NULL) return false;
    memset(mem, 0, n * sizeof(Entry) + slotCount * sizeof(uint16_t));
    Entry *list = (Entry *)mem;
    slots = (uint16_t *)(mem + n * sizeof(Entry));
    for(uint32_t pos = 0; count < n && pos + 46 <= dirSize; ) {
        const uint8_t *p = dir + pos;
        if(rd32(p) != 0x02014B50) break;
        Entry *e = &list[count];
        e->method = (uint16_t)rd16(p + 10);
        e->packedSize = rd32(p + 20);
        e->size = rd32(p + 24);
        e->nameLen = (uint16_t)rd16(p + 28);
        e->header = rd32(p + 42);
        e->name = (const char *)p + 46;
        if(pos + 46 + e->nameLen > dirSize) break;
        e->hash = nameHash(e->name, e->nameLen);
        uint32_t s = e->hash & (slotCount - 1);
        while(slots[s] != 0) s = (s + 1) & (slotCount - 1);
        slots[s] = (uint16_t)++count;
        pos += 46 + e->nameLen + rd16(p + 30) + rd16(p + 32);
    }
    entries = list;
    return true;
}

JarFile::Entry *JarFile::find(const char *name, uint32_t length, const char *suffix) {
    uint32_t sufLen = (uint32_t)strlen(suffix);
    uint32_t hash = nameHash(suffix, sufLen, nameHash(name, length));
    for(uint32_t s = hash & (slotCount - 1); slots[s] != 0; s = (s + 1) & (slotCount - 1)) {
        Entry *e = &entries[slots[s] - 1];
        if(e->hash == hash && e->nameLen == length + sufLen && memcmp(e->name, name, length) == 0 && memcmp(e->name + length, suffix, sufLen) == 0) return e;
    }
    return NULL;
}

bool JarFile::locate(Entry *e) {
    if(e->dataAt != 0) return true;
    uint8_t lh[30];
    if(!read(e->header, lh, 30) || rd32(lh) != 0x04034B50) return false;
    uint32_t at = e->header + 30 + rd16(lh + 26) + rd16(lh + 28);
    if(at > fileSize || e->packedSize > fileSize - at) return false;
    e->dataAt = at;
    return true;
}

const uint8_t *JarFile::data(Entry *e, bool *owned) {
    *owned = false;
    if(!locate(e)) return NULL;
    if(image != NULL) return image + e->dataAt;
    uint8_t *mem = (uint8_t *)System::malloc(e->packedSize + 1);
    if(mem == NULL) return NULL;
    if(!read(e->dataAt, mem, e->packedSize)) { System::free(mem); return NULL; }
    *owned = true;
    return mem;
}

bool JarFile::readData(Entry *e, void *buff) {
    return locate(e) && read(e->dataAt, buff, e->packedSize);
}
