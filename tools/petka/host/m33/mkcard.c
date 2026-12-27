/* A card's image (FAT32) with folders of files, by the board's own FatFs.
 *   mkcard IMAGE MB CARD_DIR=FOLDER...
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
#include "ff.h"
#include "diskio.h"
static int fd; static LBA_t total;
DSTATUS disk_initialize(BYTE d) { return 0; }
DSTATUS disk_status(BYTE d) { return 0; }
DRESULT disk_read(BYTE d, BYTE *b, LBA_t s, UINT n) { return pread(fd, b, n * 512, s * 512) == n * 512 ? RES_OK : RES_ERROR; }
DRESULT disk_write(BYTE d, const BYTE *b, LBA_t s, UINT n) { return pwrite(fd, b, n * 512, s * 512) == n * 512 ? RES_OK : RES_ERROR; }
DRESULT disk_ioctl(BYTE d, BYTE c, void *p) {
	if (c == GET_SECTOR_COUNT) *(LBA_t *)p = total;
	if (c == GET_SECTOR_SIZE) *(WORD *)p = 512;
	if (c == GET_BLOCK_SIZE) *(DWORD *)p = 8192;
	return RES_OK;
}
DWORD get_fattime(void) { return (DWORD)(46 << 25 | 12 << 21 | 25 << 16); }
void sdcard_led_set_active() {} void sdcard_led_tag() {} void sdcard_led_untag() {}
static void die(const char *w, int r) { fprintf(stderr, "mkcard: %s: %d\n", w, r); exit(1); }
int main(int c, char **v) {
	static BYTE buf[1 << 20]; static FATFS fs; static FIL f;
	if (c < 4) die("mkcard IMAGE MB CARD_DIR=FOLDER...", c);
	total = (LBA_t)atoi(v[2]) * 2048;
	fd = open(v[1], O_RDWR | O_CREAT | O_TRUNC, 0644);
	if (fd < 0 || ftruncate(fd, total * 512)) die(v[1], fd);
	MKFS_PARM o = {FM_FAT32, 0, 0, 0, 16384};
	int r = f_mkfs("0:", &o, buf, sizeof buf); if (r) die("mkfs", r);
	if ((r = f_mount(&fs, "0:", 1))) die("mount", r);
	for (int i = 3; i < c; i++) {
		char *from = strchr(v[i], '='); *from++ = 0;
		char p[600], q[1200]; snprintf(p, sizeof p, "0:%s", v[i]);
		for (char *s = p + 3; *s; s++) if (*s == '/') { *s = 0; f_mkdir(p); *s = '/'; }
		f_mkdir(p);
		DIR *d = opendir(from); struct dirent *e; if (!d) die(from, 0);
		while ((e = readdir(d))) {
			struct stat st; snprintf(q, sizeof q, "%s/%s", from, e->d_name);
			if (stat(q, &st) || !S_ISREG(st.st_mode)) continue;
			char t[1200]; snprintf(t, sizeof t, "%s/%s", p, e->d_name);
			FILE *in = fopen(q, "rb"); if ((r = f_open(&f, t, FA_WRITE | FA_CREATE_ALWAYS))) die(t, r);
			size_t n; UINT w; while ((n = fread(buf, 1, sizeof buf, in))) if ((r = f_write(&f, buf, n, &w)) || w != n) die(t, r);
			fclose(in); f_close(&f);
		}
		closedir(d);
	}
	f_mount(0, "0:", 0); close(fd); return 0;
}
