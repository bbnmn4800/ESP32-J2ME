
#include <string.h>
#include "ff.h"
#include "flint.h"
#include "flint_common.h"
#include "flint_system_api.h"

using namespace FlintAPI::IO;

static FileResult convertFileResult(FRESULT ret) {
    static const FileResult map[] = {
        [FR_OK] = FILE_RESULT_OK,
        [FR_DISK_ERR] = FILE_RESULT_ERR,
        [FR_INT_ERR] = FILE_RESULT_ERR,
        [FR_NOT_READY] = FILE_RESULT_ERR,
        [FR_NO_FILE] = FILE_RESULT_NO_PATH,
        [FR_NO_PATH] = FILE_RESULT_NO_PATH,
        [FR_INVALID_NAME] = FILE_RESULT_NO_PATH,
        [FR_DENIED] = FILE_RESULT_DENIED,
        [FR_EXIST] = FILE_RESULT_ERR,
        [FR_INVALID_OBJECT] = FILE_RESULT_ERR,
        [FR_WRITE_PROTECTED] = FILE_RESULT_WRITE_PROTECTED,
        [FR_INVALID_DRIVE] = FILE_RESULT_ERR,
        [FR_NOT_ENABLED] = FILE_RESULT_ERR,
        [FR_NO_FILESYSTEM] = FILE_RESULT_ERR,
        [FR_MKFS_ABORTED] = FILE_RESULT_ERR,
        [FR_TIMEOUT] = FILE_RESULT_ERR,
        [FR_LOCKED]= FILE_RESULT_ERR,
        [FR_NOT_ENOUGH_CORE] = FILE_RESULT_ERR,
        [FR_TOO_MANY_OPEN_FILES] = FILE_RESULT_ERR,
        [FR_INVALID_PARAMETER] = FILE_RESULT_ERR,
    };
    return map[ret];
}

FileResult FlintAPI::IO::finfo(const char *fileName, FileInfo *fileInfo) {
    FRESULT ret;
    if(fileInfo != NULL) {
        FILINFO fno;
        ret = f_stat(fileName, &fno);
        if(ret == FR_OK) {
            uint16_t index = 0;
            uint16_t year = (fno.fdate >> 9) + 1980;
            uint8_t month = (fno.fdate >> 5) & 0x0F;
            uint8_t day = fno.fdate & 0x1F;
            uint8_t hour = fno.ftime >> 11;
            uint8_t minute = (fno.ftime >> 5) & 0x3F;
            uint8_t second = (fno.ftime & 0x1F) * 2;

            fileInfo->attribute = fno.fattrib;
            fileInfo->size = (fileInfo->directory) ? 0 : fno.fsize;
            fileInfo->time = UnixTime(year, month, day, hour, minute, second);
            while(fno.fname[index] != 0) {
                if(index < (sizeof(fileInfo->name) - 1)) {
                    fileInfo->name[index] = fno.fname[index];
                    index++;
                }
                else
                    return FILE_RESULT_ERR;
            }
            fileInfo->name[index] = 0;
        }
    }
    else
        ret = f_stat(fileName, NULL);
    return convertFileResult(ret);
}

FileHandle FlintAPI::IO::fopen(const char *fileName, FileMode mode) {
    FIL *fp = (FIL *)FlintAPI::System::malloc(sizeof(FIL));
    if(fp == NULL) return NULL;
    if(f_open(fp, fileName, (BYTE)mode) != FR_OK) { FlintAPI::System::free(fp); return NULL; };
    return fp;
}

/* An SD card transfers many sectors at once only into aligned DMA memory; anything else is done sector
 * by sector, ten times slower. Big reads go through a buffer that qualifies. */
#define BOUNCE_SIZE     (16u * 1024u)
#define BOUNCE_MIN      (8u * 1024u)
#define BOUNCE_ALIGN    4096u           /* of the file position: the biggest sector size */
static uint8_t *bounce;
static FMutex bounceMutex;

FileResult FlintAPI::IO::fread(FileHandle handle, void *buff, uint32_t btr, uint32_t *br) {
    FIL *fp = (FIL *)handle;
    uint8_t *dst = (uint8_t *)buff;
    UINT tmp;
    FRESULT ret = FR_OK;
    uint32_t done = 0;
    if(btr >= BOUNCE_MIN + BOUNCE_ALIGN) {
        bounceMutex.lock();
        if(bounce == NULL) bounce = (uint8_t *)FlintAPI::System::mallocDma(BOUNCE_SIZE);
        if(bounce != NULL) {
            uint32_t head = (uint32_t)(-(int32_t)f_tell(fp)) & (BOUNCE_ALIGN - 1);
            if(head != 0) {
                ret = f_read(fp, dst, head, &tmp);
                done = tmp;
            }
            while(ret == FR_OK && done >= head && btr - done >= BOUNCE_ALIGN) {
                uint32_t n = (btr - done < BOUNCE_SIZE) ? (btr - done) & ~(BOUNCE_ALIGN - 1) : BOUNCE_SIZE;
                ret = f_read(fp, bounce, n, &tmp);
                memcpy(dst + done, bounce, tmp);
                done += tmp;
                if(tmp != n) { head = ~0u; break; }       /* end of file */
            }
        }
        bounceMutex.unlock();
    }
    if(ret == FR_OK && done < btr) {
        ret = f_read(fp, dst + done, btr - done, &tmp);
        done += tmp;
    }
    *br = done;
    return convertFileResult(ret);
}

FileResult FlintAPI::IO::fwrite(FileHandle handle, void *buff, uint32_t btw, uint32_t *bw) {
    FIL *fp = (FIL *)handle;
    const uint8_t *src = (const uint8_t *)buff;
    UINT tmp;
    FRESULT ret = FR_OK;
    uint32_t done = 0;
    if(btw >= BOUNCE_MIN + BOUNCE_ALIGN) {
        bounceMutex.lock();
        if(bounce == NULL) bounce = (uint8_t *)FlintAPI::System::mallocDma(BOUNCE_SIZE);
        if(bounce != NULL) {
            uint32_t head = (uint32_t)(-(int32_t)f_tell(fp)) & (BOUNCE_ALIGN - 1);
            if(head != 0) {
                ret = f_write(fp, src, head, &tmp);
                done = tmp;
            }
            while(ret == FR_OK && done >= head && btw - done >= BOUNCE_ALIGN) {
                uint32_t n = (btw - done < BOUNCE_SIZE) ? (btw - done) & ~(BOUNCE_ALIGN - 1) : BOUNCE_SIZE;
                memcpy(bounce, src + done, n);
                ret = f_write(fp, bounce, n, &tmp);
                done += tmp;
                if(tmp != n) break;                     /* card full */
            }
        }
        bounceMutex.unlock();
    }
    if(ret == FR_OK && done < btw) {
        ret = f_write(fp, src + done, btw - done, &tmp);
        done += tmp;
    }
    *bw = done;
    return convertFileResult(ret);
}

uint32_t FlintAPI::IO::fsize(FileHandle handle) {
    return f_size((FIL *)handle);
}

uint32_t FlintAPI::IO::ftell(FileHandle handle) {
    return f_tell((FIL *)handle);
}

FileResult FlintAPI::IO::fseek(FileHandle handle, uint32_t offset) {
    return convertFileResult(f_lseek((FIL *)handle, offset));
}

FileResult FlintAPI::IO::fclose(FileHandle handle) {
    if(handle != NULL) {
        FileResult ret = convertFileResult(f_close((FIL *)handle));
        FlintAPI::System::free(handle);
        return ret;
    }
    return FILE_RESULT_OK;
}

FileResult FlintAPI::IO::fremove(const char *fileName) {
    return convertFileResult(f_unlink(fileName));
}

FileResult FlintAPI::IO::frename(const char *oldName, const char *newName) {
    return convertFileResult(f_rename(oldName, newName));
}

DirHandle FlintAPI::IO::opendir(const char *dirName) {
    FF_DIR *dir = (FF_DIR *)FlintAPI::System::malloc(sizeof(FF_DIR));
    FRESULT ret = f_opendir(dir, dirName);
    if(ret == FR_OK)
        return (void *)dir;
    else {
        FlintAPI::System::free(dir);
        return NULL;
    }
}

FileResult FlintAPI::IO::readdir(DirHandle handle, FileInfo *fileInfo) {
    FILINFO fno;
    FRESULT ret = f_readdir((FF_DIR *)handle, &fno);
    if(ret == FR_OK) {
        uint16_t index = 0;
        uint16_t year = (fno.fdate >> 9) + 1980;
        uint8_t month = (fno.fdate >> 5) & 0x0F;
        uint8_t day = fno.fdate & 0x1F;
        uint8_t hour = fno.ftime >> 11;
        uint8_t minute = (fno.ftime >> 5) & 0x3F;
        uint8_t second = (fno.ftime & 0x1F) * 2;

        fileInfo->attribute = fno.fattrib;
        fileInfo->size = (fileInfo->directory) ? 0 : fno.fsize;
        fileInfo->time = UnixTime(year, month, day, hour, minute, second);
        while(fno.fname[index] != 0) {
            if(index < (sizeof(fileInfo->name) - 1)) {
                fileInfo->name[index] = fno.fname[index];
                index++;
            }
            else
                return FILE_RESULT_ERR;
        }
        fileInfo->name[index] = 0;
    }
    return convertFileResult(ret);
}

FileResult FlintAPI::IO::closedir(DirHandle handle) {
    FRESULT ret = f_closedir((FF_DIR *)handle);
    FlintAPI::System::free(handle);
    return convertFileResult(ret);
}

FileResult FlintAPI::IO::mkdir(const char *path) {
    return convertFileResult(f_mkdir(path));
}
