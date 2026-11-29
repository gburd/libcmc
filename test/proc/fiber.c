/*
 * test/proc/fiber.c: the TSan fiber API of libcmc-race.a, as a
 * cooperative-coroutine library (libxtc) uses it.  Two fibers run on
 * one OS thread; a real second OS thread may share a buffer with them.
 * Only the clocks matter to the detector, so a fiber "runs" by its
 * code running inline after __tsan_switch_to_fiber, with no stack
 * switch (a real coroutine switches the stack with assembly and tells
 * the detector through the same calls).  The mode, from the target
 * args:
 *
 *   sync    fiber A writes the buffer, switches (synchronising) to B,
 *           B reads it.  Two fibers of one OS thread never run at once,
 *           so this is no race whatever the switch did.  No race.
 *   handoff fiber A writes the buffer, switches (synchronising) to B,
 *           B unlocks a mutex a real thread locks and reads the buffer
 *           under.  The synchronising switch carries A's write to B, and
 *           the mutex carries it to the real thread.  No race.
 *   nosync  the same as handoff, but A switches to B with the no_sync
 *           flag: B does not inherit A's write, so the value B hands the
 *           real thread through the mutex is a write with no edge to the
 *           real thread's read.  A data race.
 *   race    a fiber reads a word a real thread writes with no
 *           synchronisation at all.  A data race.
 *
 * Canonical state fd 3: [phase][value], phase 2 once the reader has read.
 * value stays 1 on the no-race paths (B sees A's 1); the racing paths
 * are reported before any value reaches the state.
 *
 *   cc -O1 -fno-pie -fsanitize=thread -c test/proc/fiber.c
 *   cc -no-pie -o fiber fiber.o libcmc-race.a -lpthread
 */
#define _GNU_SOURCE
#include <pthread.h>
#include <string.h>
#include <unistd.h>

/* the fiber API: declared here, defined in libcmc-race.a */
void	   *__tsan_get_current_fiber(void);
void	   *__tsan_create_fiber(unsigned flags);
void		__tsan_destroy_fiber(void *fiber);
void		__tsan_switch_to_fiber(void *fiber, unsigned flags);
#define NO_SYNC 1u

static int	buf;				/* handed between fibers, and to the real thread */
static volatile int sink;		/* keeps the racing read live */
static pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;
static const char *mode = "sync";

static void
emit(int phase, int value)
{
	unsigned char rec[3] = {2, (unsigned char) phase, (unsigned char) value};

	(void) !write(3, rec, sizeof rec);
}

/* the real second OS thread: lock the mutex the loop thread's fiber
 * released, then read the buffer (handoff and nosync), or race on it
 * with no lock at all (race) */
static void *
other(void *arg)
{
	if (strcmp(mode, "race") == 0)
	{
		buf = 2;				/* unsynchronised write, racing the fiber read */
		return arg;
	}
	pthread_mutex_lock(&mtx);
	sink = buf;
	pthread_mutex_unlock(&mtx);
	return arg;
}

int
main(int argc, char **argv)
{
	void	   *fa,
			   *fb;
	pthread_t	th;
	unsigned	sw;

	if (argc > 2)
		mode = argv[2];
	emit(0, 0);

	if (strcmp(mode, "overflow") == 0)
	{
		/* more fibers than the runtime's pool: the 65th is refused */
		for (int i = 0; i < 65; i++)
			(void) __tsan_create_fiber(0);
		emit(2, 2);
		return 0;
	}

	if (strcmp(mode, "race") == 0)
	{
		fa = __tsan_create_fiber(0);
		pthread_create(&th, NULL, other, NULL);
		__tsan_switch_to_fiber(fa, 0);
		sink = buf;				/* fiber read, racing other()'s write */
		pthread_join(th, NULL);
		emit(2, 1);
		__tsan_destroy_fiber(fa);
		return 0;
	}

	/* handoff and nosync hold the mutex until the switch chain is done,
	 * so the real thread takes it after, and the only edge to it is the
	 * mutex */
	pthread_mutex_lock(&mtx);
	pthread_create(&th, NULL, other, NULL);

	fa = __tsan_create_fiber(0);
	fb = __tsan_create_fiber(0);
	__tsan_switch_to_fiber(fa, 0);	/* run on fiber A */
	buf = 1;
	sw = strcmp(mode, "nosync") == 0 ? NO_SYNC : 0;
	__tsan_switch_to_fiber(fb, sw); /* A -> B */
	if (strcmp(mode, "sync") == 0)
		sink = buf;				/* B reads A's write: no race */
	pthread_mutex_unlock(&mtx);		/* hand to the real thread */

	pthread_join(th, NULL);
	emit(2, 1);
	__tsan_destroy_fiber(fa);
	__tsan_destroy_fiber(fb);
	return 0;
}
