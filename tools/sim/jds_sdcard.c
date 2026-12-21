// JDS: a simulated SD card for the PC simulators. The firmware's FatFs calls
// (f_mount, f_open, f_read, ...) work on real files in a folder on the PC,
// tools/sim/sdcard/ by default, so .cal files, antenna profiles and logs can
// be opened and edited there. Types and constants come from the firmware's own
// FatFs/ff.h (the H4's configuration), so code written against this builds for
// the H4 unchanged. Names are matched without regard to case, as FAT does.
//
// Only what the H4's ffconf_303.h turns on is here: no f_gets / f_printf
// (FF_USE_STRFUNC is 0 on the H4), so firmware code must not use them either.
#define DIR HOST_DIR                     // the PC's folder type has FatFs's name: rename it here
#include <dirent.h>
#undef DIR
#ifndef NANOVNA_F303
#define NANOVNA_F303
#endif
#include "../../FatFs/ff.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include <time.h>

static char jds_sd_root[512] = "sdcard";
static int jds_sd_present = 1;          // 0: as if no card is in the slot
static int jds_sd_writes;               // files written (for tests)

void jds_sd_set_root(const char *dir) { snprintf(jds_sd_root, sizeof jds_sd_root, "%s", dir); }
void jds_sd_set_present(int on) { jds_sd_present = on; }

// FatFs path ("0:/DIR/File.cal", "DIR/FILE.CAL") -> host path, each part matched without case
static void jds_sd_path(const TCHAR *p, char *out, size_t n) {
  if (p[0] && p[1] == ':') p += 2;
  while (*p == '/') p++;
  snprintf(out, n, "%s", jds_sd_root);
  while (*p) {
    char part[256]; size_t k = 0;
    while (*p && *p != '/' && k < sizeof part - 1) part[k++] = *p++;
    part[k] = 0;
    while (*p == '/') p++;
    const char *use = part;
    HOST_DIR *d = opendir(out); struct dirent *e; char found[256] = "";
    if (d) {
      while ((e = readdir(d))) if (!strcasecmp(e->d_name, part)) { snprintf(found, sizeof found, "%s", e->d_name); break; }
      closedir(d);
    }
    if (found[0]) use = found;
    size_t l = strlen(out);
    snprintf(out + l, n - l, "/%s", use);
  }
}

// FIL and DIR objects -> host handles
#define JDS_SD_MAX 8
static struct { FIL *fp; FILE *f; } jds_files[JDS_SD_MAX];
static struct { DIR *dp; void *d; } jds_dirs[JDS_SD_MAX];
static FILE **jds_file_of(FIL *fp) {
  for (int i = 0; i < JDS_SD_MAX; i++) if (jds_files[i].fp == fp && jds_files[i].f) return &jds_files[i].f;
  return NULL;
}

FRESULT f_mount(FATFS *fs, const TCHAR *path, BYTE opt) {
  (void)fs; (void)path; (void)opt;
  struct stat st;
  if (!jds_sd_present || stat(jds_sd_root, &st) || !S_ISDIR(st.st_mode)) return FR_NOT_READY;
  return FR_OK;
}

FRESULT f_open(FIL *fp, const TCHAR *path, BYTE mode) {
  if (!jds_sd_present) return FR_NOT_READY;
  char hp[1024]; jds_sd_path(path, hp, sizeof hp);
  struct stat st; int exists = !stat(hp, &st);
  if (exists && S_ISDIR(st.st_mode)) return FR_DENIED;
  if ((mode & FA_CREATE_NEW) && exists) return FR_EXIST;
  if (!exists && !(mode & (FA_CREATE_NEW | FA_CREATE_ALWAYS | FA_OPEN_ALWAYS))) return FR_NO_FILE;
  const char *m = (mode & FA_CREATE_ALWAYS) || !exists ? ((mode & FA_READ) ? "w+b" : "wb")
                : (mode & FA_WRITE) ? "r+b" : "rb";
  FILE *f = fopen(hp, m);
  if (!f) return FR_NO_PATH;
  int slot = -1;
  for (int i = 0; i < JDS_SD_MAX; i++) if (!jds_files[i].f || jds_files[i].fp == fp) { slot = i; break; }
  if (slot < 0) { fclose(f); return FR_TOO_MANY_OPEN_FILES; }
  if (jds_files[slot].f) fclose(jds_files[slot].f);
  jds_files[slot].fp = fp; jds_files[slot].f = f;
  memset(fp, 0, sizeof *fp);
  fseek(f, 0, SEEK_END); fp->obj.objsize = (FSIZE_t)ftell(f);
  if ((mode & FA_OPEN_APPEND) == FA_OPEN_APPEND) fp->fptr = fp->obj.objsize;
  else fseek(f, 0, SEEK_SET);
  fp->flag = mode;
  return FR_OK;
}

FRESULT f_close(FIL *fp) {
  FILE **f = jds_file_of(fp);
  if (!f) return FR_INVALID_OBJECT;
  if (fp->flag & FA_WRITE) jds_sd_writes++;
  fclose(*f); *f = NULL;
  return FR_OK;
}

FRESULT f_read(FIL *fp, void *buff, UINT btr, UINT *br) {
  FILE **f = jds_file_of(fp); *br = 0;
  if (!f) return FR_INVALID_OBJECT;
  if (!(fp->flag & FA_READ)) return FR_DENIED;
  fseek(*f, (long)fp->fptr, SEEK_SET);
  *br = (UINT)fread(buff, 1, btr, *f);
  fp->fptr += *br;
  return FR_OK;
}

FRESULT f_write(FIL *fp, const void *buff, UINT btw, UINT *bw) {
  FILE **f = jds_file_of(fp); *bw = 0;
  if (!f) return FR_INVALID_OBJECT;
  if (!(fp->flag & FA_WRITE)) return FR_DENIED;
  fseek(*f, (long)fp->fptr, SEEK_SET);
  *bw = (UINT)fwrite(buff, 1, btw, *f);
  fp->fptr += *bw;
  if (fp->fptr > fp->obj.objsize) fp->obj.objsize = fp->fptr;
  return *bw == btw ? FR_OK : FR_DISK_ERR;
}

FRESULT f_lseek(FIL *fp, FSIZE_t ofs) {
  FILE **f = jds_file_of(fp);
  if (!f) return FR_INVALID_OBJECT;
  if (ofs > fp->obj.objsize && !(fp->flag & FA_WRITE)) ofs = fp->obj.objsize;
  fp->fptr = ofs;
  return FR_OK;
}

FRESULT f_sync(FIL *fp) { FILE **f = jds_file_of(fp); if (!f) return FR_INVALID_OBJECT; fflush(*f); return FR_OK; }

FRESULT f_mkdir(const TCHAR *path) {
  if (!jds_sd_present) return FR_NOT_READY;
  char hp[1024]; jds_sd_path(path, hp, sizeof hp);
  struct stat st;
  if (!stat(hp, &st)) return FR_EXIST;
  return mkdir(hp, 0777) ? FR_NO_PATH : FR_OK;
}

FRESULT f_unlink(const TCHAR *path) {
  if (!jds_sd_present) return FR_NOT_READY;
  char hp[1024]; jds_sd_path(path, hp, sizeof hp);
  struct stat st;
  if (stat(hp, &st)) return FR_NO_FILE;
  return (S_ISDIR(st.st_mode) ? rmdir(hp) : unlink(hp)) ? FR_DENIED : FR_OK;
}

FRESULT f_rename(const TCHAR *old, const TCHAR *nw) {
  if (!jds_sd_present) return FR_NOT_READY;
  char a[1024], b[1024]; jds_sd_path(old, a, sizeof a); jds_sd_path(nw, b, sizeof b);
  struct stat st;
  if (stat(a, &st)) return FR_NO_FILE;
  if (!stat(b, &st)) return FR_EXIST;
  return rename(a, b) ? FR_DENIED : FR_OK;
}

static void jds_fill_info(const char *dir, const char *name, FILINFO *fno) {
  char hp[1280]; snprintf(hp, sizeof hp, "%s/%s", dir, name);
  struct stat st; memset(fno, 0, sizeof *fno);
  if (stat(hp, &st)) return;
  snprintf(fno->fname, sizeof fno->fname, "%s", name);
  fno->fsize = S_ISDIR(st.st_mode) ? 0 : (FSIZE_t)st.st_size;
  fno->fattrib = S_ISDIR(st.st_mode) ? AM_DIR : AM_ARC;
  struct tm *t = localtime(&st.st_mtime);
  fno->fdate = (WORD)(((t->tm_year - 80) << 9) | ((t->tm_mon + 1) << 5) | t->tm_mday);
  fno->ftime = (WORD)((t->tm_hour << 11) | (t->tm_min << 5) | (t->tm_sec / 2));
}

FRESULT f_stat(const TCHAR *path, FILINFO *fno) {
  if (!jds_sd_present) return FR_NOT_READY;
  char hp[1024]; jds_sd_path(path, hp, sizeof hp);
  struct stat st;
  if (stat(hp, &st)) return FR_NO_FILE;
  char *slash = strrchr(hp, '/');
  *slash = 0; jds_fill_info(hp, slash + 1, fno);
  return FR_OK;
}

static char jds_dir_path[JDS_SD_MAX][1024];
FRESULT f_opendir(DIR *dp, const TCHAR *path) {
  if (!jds_sd_present) return FR_NOT_READY;
  int slot = -1;
  for (int i = 0; i < JDS_SD_MAX; i++) if (!jds_dirs[i].d || jds_dirs[i].dp == dp) { slot = i; break; }
  if (slot < 0) return FR_TOO_MANY_OPEN_FILES;
  if (jds_dirs[slot].d) closedir(jds_dirs[slot].d);
  jds_sd_path(path, jds_dir_path[slot], sizeof jds_dir_path[slot]);
  jds_dirs[slot].d = opendir(jds_dir_path[slot]);
  jds_dirs[slot].dp = dp;
  return jds_dirs[slot].d ? FR_OK : FR_NO_PATH;
}

FRESULT f_readdir(DIR *dp, FILINFO *fno) {
  for (int i = 0; i < JDS_SD_MAX; i++)
    if (jds_dirs[i].dp == dp && jds_dirs[i].d) {
      struct dirent *e;
      while ((e = readdir(jds_dirs[i].d)))
        if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..") && strlen(e->d_name) <= FF_LFN_BUF) {   // longer: as the H4 would not show it
          jds_fill_info(jds_dir_path[i], e->d_name, fno);
          return FR_OK;
        }
      fno->fname[0] = 0;                              // end of the folder, as FatFs says it
      return FR_OK;
    }
  return FR_INVALID_OBJECT;
}

FRESULT f_closedir(DIR *dp) {
  for (int i = 0; i < JDS_SD_MAX; i++)
    if (jds_dirs[i].dp == dp && jds_dirs[i].d) { closedir(jds_dirs[i].d); jds_dirs[i].d = NULL; return FR_OK; }
  return FR_INVALID_OBJECT;
}
