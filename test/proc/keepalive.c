/*
 * test/proc/keepalive.c: TCP keepalive timing options (davros eval ask
 * 5).  libxtc's xtc_net_apply_tcp_opts sets SO_KEEPALIVE and the three
 * keepalive timers (and TCP_USER_TIMEOUT) on a socket.  The model has no
 * keepalive probes, so each set succeeds and is ignored, and a get reads
 * back Linux's documented default.  The fixture sets each option to its
 * Linux default and reads it back, so a native run and cmc agree.
 *
 * One node; dials nothing (a lone socket is enough to exercise the
 * options).  Canonical state fd 3 is one record:
 *   [1][set1..4][get1..4][2]
 * set i is 1 if setsockopt of option i succeeded (else 9); get i is the
 * value getsockopt read back, capped at 255; the trailing 2 marks the
 * record done.  The gate runs it natively first and requires cmc to
 * reach the same bytes.
 *
 *   cc -O1 -no-pie -o keepalive test/proc/keepalive.c
 */
#define _GNU_SOURCE
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static void
emit(int n, const unsigned char *v)
{
	unsigned char rec[16] = {(unsigned char) n};

	memcpy(rec + 1, v, (size_t) n);
	(void) !write(3, rec, (size_t) n + 1);
}

/* the four options and the value the fixture sets each to (Linux's
 * default, so a get reads back the same under cmc and natively; the user
 * timeout's default is 0, so a non-zero value tells a real read apart) */
static const int opt[4] = {TCP_KEEPIDLE, TCP_KEEPINTVL, TCP_KEEPCNT, TCP_USER_TIMEOUT};
static const int val[4] = {7200, 75, 9, 0};

int
main(void)
{
	unsigned char rec[10];
	int s = socket(AF_INET, SOCK_STREAM, 0);

	rec[0] = 1;
	for (int i = 0; i < 4; i++)
		rec[1 + i] = (unsigned char) (setsockopt(s, IPPROTO_TCP, opt[i], &val[i], sizeof val[i]) == 0 ? 1 : 9);
	for (int i = 0; i < 4; i++)
	{
		int v = -1, len = (int) sizeof v;

		getsockopt(s, IPPROTO_TCP, opt[i], &v, (socklen_t *) &len);
		rec[5 + i] = (unsigned char) (v > 255 ? 255 : v < 0 ? 254 : v);
	}
	rec[9] = 2;
	emit(10, rec);
	close(s);
	return 0;
}
