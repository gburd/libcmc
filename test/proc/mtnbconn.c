/*
 * test/proc/mtnbconn.c: a non-blocking connect from a thread of a
 * multi-threaded node, done the way a reconnect loop does it (davros's
 * timed dial).  Node 1 holds a second thread live, then dials node 0
 * non-blocking: socket, O_NONBLOCK, connect (EINPROGRESS), poll for
 * POLLOUT, getsockopt(SO_ERROR) to read the outcome, then it is
 * connected.  Node 0 listens and accepts.  Modelled for a single thread
 * since 2.2; this exercises it from a thread of a node with two.
 *
 * The search completes the handshake (A_CONNECT) into node 0's backlog,
 * so POLLOUT fires and SO_ERROR reads 0; node 1 records connected.
 *
 * Canonical state fd 3: [stage], 0 at start, 1 dialled (EINPROGRESS), 2
 * connected (SO_ERROR == 0), 4 on an unexpected error.
 *
 *   cc -O1 -fsanitize=thread -o mtnbconn test/proc/mtnbconn.c libcmc-race.a -lpthread
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <unistd.h>

static void
emit(unsigned char v)
{
	unsigned char rec[2] = {1, v};

	(void) !write(3, rec, sizeof rec);
}

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;

/* holds node 1 at two live threads until main has finished dialling */
static void *
idle(void *x)
{
	pthread_mutex_lock(&mu);
	pthread_mutex_unlock(&mu);
	return x;
}

int
main(int argc, char **argv)
{
	int			id = atoi(argv[1]);

	emit(0);
	if (id == 0)
	{
		struct sockaddr_in a = {0};
		int			ls, x;
		char		b;

		a.sin_family = AF_INET;
		a.sin_port = htons(20000);
		a.sin_addr.s_addr = htonl(0x7f000001);
		ls = socket(AF_INET, SOCK_STREAM, 0);
		bind(ls, (struct sockaddr *) &a, sizeof a);
		listen(ls, 4);
		while ((x = accept(ls, NULL, NULL)) >= 0)
			(void) !read(x, &b, 1);
		return 0;
	}

	pthread_t	t;
	struct sockaddr_in a = {0};
	int			fd, fl, err;
	socklen_t	el = sizeof err;
	struct pollfd pf;

	pthread_mutex_lock(&mu);
	pthread_create(&t, NULL, idle, NULL);
	a.sin_family = AF_INET;
	a.sin_port = htons(20000);
	a.sin_addr.s_addr = htonl(0x7f000001);
	fd = socket(AF_INET, SOCK_STREAM, 0);
	fl = fcntl(fd, F_GETFL);
	fcntl(fd, F_SETFL, fl | O_NONBLOCK);
	if (connect(fd, (struct sockaddr *) &a, sizeof a) == 0)
	{
		emit(2);				/* connected at once (not expected on EINPROGRESS) */
	}
	else if (errno == EINPROGRESS)
	{
		emit(1);
		pf.fd = fd;
		pf.events = POLLOUT;
		pf.revents = 0;
		while (poll(&pf, 1, -1) <= 0)
			;
		if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &el) == 0 && err == 0)
			emit(2);
		else
			emit(4);
	}
	else
		emit(4);
	char c = 'x';
	(void) !write(fd, &c, 1);
	pthread_mutex_unlock(&mu);
	pthread_join(t, NULL);
	return 0;
}
