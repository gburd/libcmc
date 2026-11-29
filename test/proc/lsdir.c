/*
 * test/proc/lsdir.c: list a modelled directory (davros eval ask 6).
 * davros's disk KV harness lists its store directory with
 * xtc_fs_dir_open/next, which wrap getdents64.  The fixture makes a
 * directory with two files, lists it with raw getdents64, and records
 * each entry's layout so a native run and cmc agree.
 *
 * One node; the mode is argv[1], and argv[2] is the base directory (the
 * modelled /data by default, a temp directory for a native run).
 *
 *   layout   mkdir /data/d, create /data/d/a and /data/d/bb, read the
 *            directory with getdents64 and record, for each entry sorted
 *            by name, its d_reclen, d_type and name length (the fields
 *            davros's reader needs; d_ino and d_off are the kernel's own
 *            and are not compared).  Includes '.' and '..'.
 *   readdir  the same directory, listed with opendir/readdir, recording
 *            the count of entries other than '.' and '..' and the total.
 *   edge     the getdents64 edge cases: a buffer too small for one
 *            record is EINVAL, a full read reaches the entries, and a
 *            second read is 0 (end of directory).
 *
 * Canonical state fd 3 is one record.  layout: [1][n][reclen,type,namelen
 * per entry...].  readdir: [1][nondot][total].  The gate runs layout
 * natively first and requires cmc to reach the same bytes.
 *
 *   cc -O1 -no-pie -o lsdir test/proc/lsdir.c
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

struct d64 {
	unsigned long long d_ino;
	long long d_off;
	unsigned short d_reclen;
	unsigned char d_type;
	char d_name[];
};

static void
emit(int n, const unsigned char *v)
{
	unsigned char rec[64] = {(unsigned char) n};

	memcpy(rec + 1, v, (size_t) n);
	(void) !write(3, rec, (size_t) n + 1);
}

static void
make_dir(const char *base)
{
	char p[128];

	snprintf(p, sizeof p, "%s/d", base);
	mkdir(p, 0755);
	snprintf(p, sizeof p, "%s/d/a", base);
	int fd = open(p, O_CREAT | O_WRONLY, 0644);

	(void) !write(fd, "x", 1);
	close(fd);
	snprintf(p, sizeof p, "%s/d/bb", base);
	fd = open(p, O_CREAT | O_WRONLY, 0644);
	(void) !write(fd, "yy", 2);
	close(fd);
}

/* one record entry: [reclen, d_type, namelen], the layout fields davros
 * reads, with names sorted so a native run (unordered) and cmc (sorted)
 * agree after the fixture sorts them */
typedef struct { int reclen, type, namelen; char name[64]; } Rec;

static int
by_name(const Rec *a, const Rec *b)
{
	return strcmp(a->name, b->name);
}

int
main(int argc, char **argv)
{
	const char *mode = argc > 2 ? argv[2] : "layout";
	const char *base = argc > 3 ? argv[3] : "/data";
	char dir[128];
	unsigned char z[1] = {0};

	emit(1, z);
	make_dir(base);
	snprintf(dir, sizeof dir, "%s/d", base);
	if (!strcmp(mode, "readdir"))
	{
		DIR *d = opendir(dir);
		unsigned char v[3] = {1, 0, 0};

		if (d)
		{
			struct dirent *e;
			int dfd = dirfd(d);
			/* the status flags of a directory fd: O_DIRECTORY reads back,
			 * and a benign F_SETFL is accepted */
			if (fcntl(dfd, F_GETFL) & O_DIRECTORY)
				v[0] = 2;
			(void) fcntl(dfd, F_SETFL, O_RDONLY);

			while ((e = readdir(d)))
			{
				v[2]++;
				if (strcmp(e->d_name, ".") && strcmp(e->d_name, ".."))
					v[1]++;
			}
			closedir(d);
		}
		emit(3, v);
		return 0;
	}
	if (!strcmp(mode, "edge"))
	{
		/* the getdents64 edge cases: a buffer too small for one record is
		 * EINVAL, a full read reaches the entries, and a second read is 0 */
		int fd = open(dir, O_RDONLY | O_DIRECTORY);
		char small[8], big[1024];
		long tiny = syscall(SYS_getdents64, fd, small, sizeof small);
		long full = syscall(SYS_getdents64, fd, big, sizeof big);
		long eof = syscall(SYS_getdents64, fd, big, sizeof big);
		unsigned char v[4] = {1,
			(unsigned char) (tiny < 0 ? 1 : 0),
			(unsigned char) (full > 0 ? 1 : 0),
			(unsigned char) (eof == 0 ? 1 : 0)};

		close(fd);
		emit(4, v);
		return 0;
	}
	int fd = open(dir, O_RDONLY | O_DIRECTORY);
	char buf[1024];
	long n = syscall(SYS_getdents64, fd, buf, sizeof buf);
	Rec r[8];
	int nr = 0;

	for (long o = 0; o < n && nr < 8; )
	{
		struct d64 *e = (struct d64 *) (buf + o);

		r[nr].reclen = e->d_reclen;
		r[nr].type = e->d_type;
		r[nr].namelen = (int) strlen(e->d_name);
		strncpy(r[nr].name, e->d_name, sizeof r[nr].name - 1);
		r[nr].name[sizeof r[nr].name - 1] = 0;
		nr++;
		o += e->d_reclen;
	}
	close(fd);
	for (int i = 0; i < nr; i++)
		for (int j = i + 1; j < nr; j++)
			if (by_name(&r[i], &r[j]) > 0) { Rec t = r[i]; r[i] = r[j]; r[j] = t; }
	unsigned char v[1 + 8 * 3];
	int k = 0;

	v[k++] = (unsigned char) nr;
	for (int i = 0; i < nr; i++)
	{
		v[k++] = (unsigned char) r[i].reclen;
		v[k++] = (unsigned char) r[i].type;
		v[k++] = (unsigned char) r[i].namelen;
	}
	emit(k, v);
	return 0;
}
