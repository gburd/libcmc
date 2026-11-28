/*
 * test/proc/mtpipe.c: libxtc's loop-wakeup shape in a node with two
 * threads.  The main (loop) thread makes a self-pipe, sets the read end
 * non-blocking (as libxtc's io_common.c does), and polls it.  A second
 * thread writes one byte to the write end to wake it.  The loop then
 * reads the byte and records that it woke.  This is the pipe twin of the
 * eventfd self-wakeup (racewake.c) that already passed: a pipe end used
 * by a thread of a multi-threaded node, which a kernel pipe could not be.
 *
 * Without the race runtime the search is INCOMPLETE (the threads' memory
 * accesses are unchecked); built with -fsanitize=thread and libcmc-race.a
 * it passes and reaches [woken].
 *
 * Canonical state fd 3: [woken], 1 once the loop has read the wakeup.
 *
 *   cc -O1 -fsanitize=thread -o mtpipe test/proc/mtpipe.c libcmc-race.a -lpthread
 */
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <unistd.h>

static int	rfd, wfd;

static void
emit(unsigned char v)
{
	unsigned char rec[2] = {1, v};

	(void) !write(3, rec, sizeof rec);
}

static void *
waker(void *x)
{
	(void) !write(wfd, "\1", 1);
	return x;
}

int
main(void)
{
	int			p[2];
	pthread_t	t;
	unsigned char b;

	emit(0);
	if (pipe(p) != 0)
		return 1;
	fcntl(p[0], F_SETFL, O_NONBLOCK);
	rfd = p[0];
	wfd = p[1];
	pthread_create(&t, NULL, waker, NULL);
	struct pollfd pf = {rfd, POLLIN, 0};
	while (poll(&pf, 1, -1) <= 0)
		;
	(void) !read(rfd, &b, 1);
	emit(1);
	pthread_join(t, NULL);
	return 0;
}
