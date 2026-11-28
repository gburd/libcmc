/*
 * test/proc/walkbias.c: a bug reachable only after several messages are
 * delivered in a row, to exercise the biased simulation walk (davros
 * eval ask 9).  A uniform walk tends to fire an early EXPIRE or CRASH
 * (both enabled as distractors) and abandon the deep path; the biased
 * walk makes those unlikely until the first DELIVER, so a seed drives
 * the deliveries and reaches the planted bug.
 *
 * Two nodes.  Node 1 dials node 0 and sends DEEP bytes, one per write.
 * Node 0 reads them one at a time and counts; once it has read all DEEP
 * it sets a "deep" flag.  The planted bug is reaching the flag: the
 * invariant is deep != 1, so cmc reports a violation iff the walk drove
 * every delivery before an expire or a crash cut it short.
 *
 * Canonical state fd 3, node 0: [got][deep].  got is how many bytes it
 * has read; deep is 1 once it has read DEEP of them.
 *
 *   cc -O1 -no-pie -o walkbias test/proc/walkbias.c
 */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <unistd.h>

#define BASE 20000
#define DEEP 5

static unsigned char got, deep;

static void
emit(void)
{
	unsigned char rec[3] = {2, got, deep};

	(void) !write(3, rec, sizeof rec);
}

static struct sockaddr_in
addr(int port)
{
	struct sockaddr_in a = {0};

	a.sin_family = AF_INET;
	a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	a.sin_port = htons((unsigned short) port);
	return a;
}

int
main(int argc, char **argv)
{
	int id = argc > 1 ? atoi(argv[1]) : 0;

	emit();
	if (id == 1)
	{
		int s = socket(AF_INET, SOCK_STREAM, 0);
		struct sockaddr_in a = addr(BASE);

		if (connect(s, (struct sockaddr *) &a, sizeof a) == 0)
			for (int i = 0; i < DEEP; i++)
				(void) !write(s, "x", 1);
		return 0;
	}
	int ls = socket(AF_INET, SOCK_STREAM, 0);
	struct sockaddr_in a = addr(BASE);

	bind(ls, (struct sockaddr *) &a, sizeof a);
	listen(ls, 4);
	int c = accept(ls, NULL, NULL);

	for (;;)
	{
		unsigned char b;
		long n = read(c, &b, 1);

		if (n <= 0)
			break;
		got++;
		if (got >= DEEP)
			deep = 1;
		emit();
	}
	return 0;
}
