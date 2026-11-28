/*
 * test/proc/argv.c: per-node argv (davros eval ask 7).  cmc gives each
 * node argv[1] = its id, then the model's args.  [target] args.N gives
 * node N its own args, and [target] pass_id = off leaves the id out of
 * argv[1], which davros needs (it rejects a stray positional).
 *
 * One or two nodes.  The fixture records its own argv as the fd-3 state:
 * [argc-1][each argument's first byte...], so the model can pin what each
 * node was launched with.  argv[0] (the binary path) is skipped.
 *
 *   cc -O1 -no-pie -o argv test/proc/argv.c
 */
#define _GNU_SOURCE
#include <string.h>
#include <unistd.h>

int
main(int argc, char **argv)
{
	unsigned char rec[16];
	int n = argc - 1 > 15 ? 15 : argc - 1;

	rec[0] = (unsigned char) n;
	for (int i = 0; i < n; i++)
		rec[1 + i] = (unsigned char) argv[i + 1][0];
	(void) !write(3, rec, (size_t) n + 1);
	return 0;
}
