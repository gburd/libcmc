/*
 * test/proc/flock.c: flock on a file a node holds (davros eval ask 4).
 * davros's mapped_file.c takes a shared flock on the model file it maps.
 * A node is a lone process, so a lock it takes changes nothing another
 * node sees in this one-program model: a valid operation succeeds and is
 * ignored, an unknown operation is Linux's EINVAL.
 *
 * One node; the mode is its first [target] arg.
 *
 *   kernel   flock a read-only kernel file (the binary, opened O_RDONLY):
 *            LOCK_SH, LOCK_EX, LOCK_UN, LOCK_SH|LOCK_NB each succeed, a
 *            bad operation is EINVAL.
 *   modelled flock a checker-owned [files] file ([files] dir): the same.
 *
 * Canonical state fd 3: [phase][sh][ex][un][shnb][bad], one digit per
 * flock (1 success, else 10+errno%%200).  The gate runs each mode
 * natively first and requires cmc to reach the same digits.
 *
 *   cc -O1 -no-pie -o flock test/proc/flock.c
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/file.h>
#include <unistd.h>

static void
emit(int n, const unsigned char *v)
{
	unsigned char rec[16] = {(unsigned char) n};

	memcpy(rec + 1, v, (size_t) n);
	(void) !write(3, rec, (size_t) n + 1);
}

/* 1 on success, else 10 + errno (mod 200), matching syscorner's code() */
static unsigned char
code(int r)
{
	return (unsigned char) (r == 0 ? 1 : 10 + errno % 200);
}

/* every flock operation the fixture probes, on fd */
static void
probe(int fd)
{
	unsigned char v[6];

	v[0] = 1;
	v[1] = code(flock(fd, LOCK_SH));
	v[2] = code(flock(fd, LOCK_EX));
	v[3] = code(flock(fd, LOCK_UN));
	v[4] = code(flock(fd, LOCK_SH | LOCK_NB));
	v[5] = code(flock(fd, LOCK_SH | LOCK_UN));	/* two type bits: Linux EINVAL */
	emit(6, v);
}

int
main(int argc, char **argv)
{
	const char *mode = argc > 1 ? argv[1] : "";
	unsigned char z[1] = {0};

	emit(1, z);
	if (!strcmp(mode, "modelled"))
	{
		int fd = open("/data/f", O_CREAT | O_RDWR, 0644);

		(void) !write(fd, "x", 1);
		probe(fd);
		close(fd);
		return 0;
	}
	int fd = open(argv[0], O_RDONLY);

	probe(fd);
	close(fd);
	return 0;
}
