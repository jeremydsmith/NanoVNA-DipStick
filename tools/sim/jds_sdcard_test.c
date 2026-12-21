// JDS: tests for the simulated SD card (jds_sdcard.c). Run from tools/sim:
//   gcc -O1 -g -w -fsanitize=address,undefined -o /tmp/jds_sdcard_test jds_sdcard_test.c jds_sdcard.c && /tmp/jds_sdcard_test
#define DIR HOST_DIR
#include <dirent.h>
#undef DIR
#define NANOVNA_F303
#include "../../FatFs/ff.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

void jds_sd_set_root(const char *dir);
void jds_sd_set_present(int on);
static int fails;
static void expect(const char *what, int ok) { printf("  %s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) fails++; }

int main(void) {
  char root[] = "/tmp/jds_sd_XXXXXX";
  if (!mkdtemp(root)) return 1;
  jds_sd_set_root(root);
  FATFS fs; FIL f; DIR d; FILINFO fi; UINT n; char buf[64];
  printf("Simulated SD card\n");
  expect("mount: card in", f_mount(&fs, "", 1) == FR_OK);
  expect("mkdir CAL", f_mkdir("CAL") == FR_OK);
  expect("mkdir again: FR_EXIST", f_mkdir("CAL") == FR_EXIST);
  expect("create 20M_RG8X50.cal", f_open(&f, "CAL/20M_RG8X50.cal", FA_CREATE_ALWAYS | FA_WRITE) == FR_OK);
  expect("write 11 bytes", f_write(&f, "hello world", 11, &n) == FR_OK && n == 11 && f_size(&f) == 11);
  expect("close", f_close(&f) == FR_OK);
  expect("open with other case (FAT ignores case)", f_open(&f, "cal/20m_rg8x50.CAL", FA_READ) == FR_OK);
  memset(buf, 0, sizeof buf);
  expect("size and contents", f_size(&f) == 11 && f_read(&f, buf, sizeof buf, &n) == FR_OK && n == 11 && !strcmp(buf, "hello world"));
  expect("seek and read", f_lseek(&f, 6) == FR_OK && f_read(&f, buf, 5, &n) == FR_OK && n == 5 && !memcmp(buf, "world", 5));
  expect("write to a read-only file is refused", f_write(&f, "x", 1, &n) == FR_DENIED);
  f_close(&f);
  expect("append", f_open(&f, "CAL/20M_RG8X50.cal", FA_OPEN_APPEND | FA_WRITE) == FR_OK &&
                   f_write(&f, "!", 1, &n) == FR_OK && f_size(&f) == 12 && f_close(&f) == FR_OK);
  expect("missing file: FR_NO_FILE", f_open(&f, "CAL/NONE.cal", FA_READ) == FR_NO_FILE);
  int seen = 0;
  expect("list the folder", f_opendir(&d, "CAL") == FR_OK);
  while (f_readdir(&d, &fi) == FR_OK && fi.fname[0]) if (!strcmp(fi.fname, "20M_RG8X50.cal") && fi.fsize == 12 && !(fi.fattrib & AM_DIR)) seen++;
  f_closedir(&d);
  expect("the file is listed once, with its size", seen == 1);
  expect("stat", f_stat("CAL/20M_RG8X50.cal", &fi) == FR_OK && fi.fsize == 12);
  expect("rename", f_rename("CAL/20M_RG8X50.cal", "CAL/20M_PORT.cal") == FR_OK && f_stat("CAL/20M_PORT.cal", &fi) == FR_OK);
  expect("unlink", f_unlink("CAL/20M_PORT.cal") == FR_OK && f_stat("CAL/20M_PORT.cal", &fi) == FR_NO_FILE);
  jds_sd_set_present(0);
  expect("no card: mount fails", f_mount(&fs, "", 1) != FR_OK);
  expect("no card: open fails", f_open(&f, "CAL/x", FA_CREATE_ALWAYS | FA_WRITE) != FR_OK);
  jds_sd_set_present(1);
  f_unlink("CAL"); rmdir(root);
  printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "ALL PASSED", fails);
  return fails != 0;
}
