/*
 * test/proc/stpipe.c: a single-threaded node that drives a pipe end to
 * end, with no second thread.  It makes a pipe, fills the buffer to its
 * modelled capacity with a non-blocking write end and sees the next
 * write get EAGAIN, drains it, then writes three bytes, reads them back
 * one at a time, closes the write end and reads once more to see EOF.  A
 * non-blocking read of the empty-but-open pipe returns EAGAIN; once the
 * write end is closed the read returns 0.  -DBUG makes the consumer stop
 * one byte early, so the recorded sum is wrong.
 *
 * This fixture pins the pipe model in a node with one thread: the byte
 * buffer carries the data, a full buffer gives EAGAIN (non-blocking),
 * and a drained pipe gives EAGAIN while its write end is open and EOF
 * once it is closed.
 *
 * Canonical state fd 3: [sum][eof], sum = the bytes read added up, eof =
 * 1 once a read returned 0 after the write end closed.
 *
 *   cc -O1 -no-pie -o stpipe test/proc/stpipe.c
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

#define CAP 16

static unsigned char st[3] = {2, 0, 0};

static void
emit(void)
{
	(void) !write(3, st, sizeof st);
}

int
main(void)
{
	int			p[2];
	unsigned char c;
	unsigned char buf[CAP + 1] = {0};

	if (pipe(p) != 0)
		return 1;
	fcntl(p[0], F_SETFL, O_NONBLOCK);
	fcntl(p[1], F_SETFL, O_NONBLOCK);
	fcntl(p[1], F_SETFD, FD_CLOEXEC);
	/* the flags read back: O_NONBLOCK set, FD_CLOEXEC set */
	st[1] = (unsigned char) (((fcntl(p[1], F_GETFL) & O_NONBLOCK) ? 1 : 0)
						   | ((fcntl(p[1], F_GETFD) & FD_CLOEXEC) ? 2 : 0));
	emit();
	st[1] = 0;
	/* fill the buffer, then one more write finds it full: EAGAIN */
	(void) !write(p[1], buf, CAP);
	{
		/* a full write end polls not-writable; a read end with the bytes
		 * polls readable */
		struct pollfd po = {p[1], POLLOUT, 0};
		struct pollfd pi = {p[0], POLLIN, 0};
		poll(&po, 1, 0);
		poll(&pi, 1, 0);
		if (!(po.revents & POLLOUT) && (pi.revents & POLLIN))
			st[1] |= 1;			/* full: write end not writable, read end readable */
		emit();
		st[1] = 0;
	}
	if (write(p[1], buf, 1) < 0 && errno == EAGAIN)
	{
		/* drain it so the rest of the fixture starts from empty */
		while (read(p[0], buf, CAP) > 0)
			;
		/* now the write end has room: it polls writable again */
		struct pollfd po = {p[1], POLLOUT, 0};
		poll(&po, 1, 0);
		if (po.revents & POLLOUT)
			st[1] |= 2;
		emit();
		st[1] = 0;
	}
	(void) !write(p[1], "\1\2\3", 3);
#ifdef BUG
	int			n = 2;
#else
	int			n = 3;
#endif
	for (int i = 0; i < n; i++)
		if (read(p[0], &c, 1) == 1)
		{
			st[1] = (unsigned char) (st[1] + c);
			emit();
		}
	/* the pipe is empty but the write end is open: EAGAIN, no EOF */
	if (read(p[0], &c, 1) < 0 && errno == EAGAIN)
	{
		close(p[1]);
		/* now the write end is closed: a read returns EOF (0) */
		if (read(p[0], &c, 1) == 0)
		{
			st[2] = 1;
			emit();
		}
	}
	close(p[0]);
	return 0;
}
