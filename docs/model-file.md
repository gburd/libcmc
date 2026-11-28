---
title: "The model file"
parent: Reference
nav_order: 5
permalink: /reference/model-file/
lede: >-
  A declarative file that points libcmc at the binary you ship, the environment to explore, and the invariants to check.
---

A model file tells libcmc what to check without reimplementing it.  It
names the program to run and how many nodes, the environment to explore,
and the invariants.  It carries no behaviour: the protocol is the
running program, not anything written here.

```
cmc --model-file FILE [--binary PATH] [--bfs | --simulate [--seed N] [--walks K]
    [--uniform-walk]] [--depth D] [--max-states N] [--time S] [--crashes N]
    [--drops N] [--timeouts N]
```

[cmc(1)]({{ '/reference/man/cmc.1/' | relative_url }}) has the options,
and [cmc(7)]({{ '/reference/man/cmc.7/' | relative_url }}) the model the
checker explores.  The [guide]({{ '/guide/02-first-model/' | relative_url }})
checks a complete example.

## Format

INI-style sections of `key = value`.  A `#` starts a comment.  A value
may be quoted with `"`.  There are three sections, and these are all the
keys:

```
[target]
binary = ./replog          # the program to check; relative to this file
nodes  = 3                 # node processes, 1 to 8 (required)
state  = canon             # the only state: the fd-3 hook (optional)

[environment]
client_write = 5           # a client writes this value (0-255) to node 0
timeouts = 1               # reads the environment may time out
crashes  = 1               # node crashes
drops    = 1               # messages the network may lose
restarts = 1               # a crashed node may be relaunched
short_writes = 1           # sends a full send buffer may cut short
partitions = 1             # directed links the network may cut
drift    = 50              # node clocks may run 50 per thousand apart
depth    = 40              # bound the search to this many actions

[invariants]
no_lost_ack = "all r in replies : r.val in node[0] or r.val in node[1]"
```

An optional `[fields]` section names byte offsets, so an invariant can
say `node[i].epoch` instead of `node[i][7]`:

```
[fields]
epoch = 0                  # node[i].epoch is byte 0 of node i's state
value = 1
```

Any other section or key is an error, and so is a value out of range.
A mistyped `crashs = 1` must not quietly check the model with no
crashes, so the loader refuses it and names the line.

### `[target]`

- `binary`: the program, built `-no-pie`.  `--binary PATH` overrides it,
  so one model file checks every build, planted bugs included.  One of
  the two is required.
- `nodes`: how many copies of the program run.  Node `i` gets `i` as its
  first argument and listens on 127.0.0.1 port 20000 + `i`.
- `args = ...`: extra arguments, space separated, passed to every node
  after the node id (so a target that takes flags needs no wrapper).
- `args.N = ...`: node `N`'s own arguments, used instead of `args` for
  that node (`N` from 0 to `nodes - 1`).  Absent, every node gets `args`.
- `pass_id = on`: whether the node id is the node's first argument
  (`argv[1]`).  The default, `on`, keeps the id there; `off` leaves it
  out, which a program that rejects a stray positional argument needs.
- `max_write = N`: the largest single write a node may make, from 1 to
  4096; the default is 64.  A write longer than this ends the check
  (exit 1).
- `state`: `canon`, the default and the only choice.  (Reading a fixed
  ELF symbol as the state is not implemented.)

### `[environment]`

Each budget counts over the whole run, from 0 (the default) to 255.

- `client_write = V`: a client connects to node 0 and sends the two
  bytes `W V`.  Every write back on that connection that starts with `A`
  is logged in `replies`, with the sender as `.src` and the second byte
  as `.val`.  Absent: no client.
- `timeouts`: a node blocked reading a connection may get the one byte
  `T` instead of a message, and every node's clock advances one second.
  This is how a heartbeat timeout or a lease expiry happens in a program
  that blocks with no timeout of its own.
- `drift = R`: how far, in parts per thousand (0 to 500, default 0),
  the nodes' clocks may run apart.  Each node has its own clock, and a
  finite timeout (`poll`, `epoll_wait`, `nanosleep`, a timed condition
  wait and the rest listed in cmc(7)) is a deadline on it that the
  search fires when it comes due, needing no budget.  When one fires and
  that node's clock moves by D, each other node's clock moves by D, or
  one of them moves by D(1 - R/1000) or D/(1 - R/1000).  Only these
  extreme rates are explored, one node off the common rate at a time;
  rates in between, two nodes off at once, and message delay are not,
  so a bug that needs them can be missed.  `test/proc/leasedrift.c` is a
  lease whose safety depends on this bound.
- `crashes`: a node dies at any quiescent point.  Its state becomes what
  it last reported on descriptor 193 (durable); what it reported on
  descriptor 3 is lost.  A crashed host sends no FIN, so a peer reading
  a connection to it may notice the loss (it reads EOF) once the
  connection is drained, or keep waiting.
- `drops`: a drop resets a connection.  TCP never loses one byte from a
  live stream, so a drop does not vanish a message from the middle of a
  connection; it fails the connection.  Every queued message on it, in
  both directions, is discarded, and each end's next read or write
  fails with `ECONNRESET` (or `EPIPE`, if the end had been sent a FIN);
  after that reads return 0 and writes fail with `EPIPE` (and
  `SIGPIPE`), as Linux does.  This models a network
  partition or a reset peer, the failures a TCP program must survive.
- `short_writes`: a send on a non-blocking connection may find the
  send buffer full.  While the budget lasts, at each such send whose
  connection still has bytes on their way to the peer, the search may
  carry the send out whole, or make it return `EAGAIN`, or send only 1,
  half, or all but one of its bytes and return that count.  Either way
  the buffer is then full: further sends get `EAGAIN` and `poll` does
  not report `POLLOUT` until the peer reads, as Linux does.  This is an
  over-approximation in one direction: Linux fills a buffer only after
  megabytes, so a buffer full after a few bytes can find a bug no real
  load reaches, but never hides one.  Only those four counts are
  offered, not every count.  A blocking send is never cut short (Linux
  blocks it instead).
- `partitions`: the network may cut a directed link from one node to
  another, once per unit of budget, and may heal any cut link at any
  later point (healing is not budgeted).  A cut link holds back every
  segment from the first node to the second: bytes and FINs queued
  toward the second node are not delivered, a connection either node
  dialled across it is not accepted, and a non-blocking connect across
  it does not complete, until the link heals.  Nothing is lost: TCP
  retransmits, so the bytes wait, in order.  A cut from a to b with b
  to a up is an asymmetric partition.  One thing a cut would hold back
  is not modelled and ends the check (exit 3): an RST that would cross
  a cut link (a close with bytes unread, a write to a closed peer, an
  exited listener's backlog, a restart).  A blocking connect across a
  cut link waits: it goes through once the link heals, or fails with
  ETIMEDOUT when its deadline (127 s on the node's clock, Linux's six
  SYN retries) fires first.  The client is never cut off.  Note that
  the search already delays any delivery for as long as it likes, and
  the clock moves only by budgeted timeouts and deadlines, so a cut adds
  little on its own; it shows its effect with deadlines (a node that
  times out while the bytes wait, a dial that fails) and in a
  counterexample that reads the way the failure happens.
- `restarts`: a crashed node is relaunched as a fresh process.  The
  surviving durable record (what it last reported on descriptor 193) is
  handed back to it: the new process's first read of descriptor 193
  returns that record, framed as it was written, so a server that reads
  its own log on startup recovers; a fresh process that has never
  crashed reads EOF there.  The restarted process starts with no
  connections and re-dials and re-listens as its code does; a peer that
  still held a connection to the crashed process keeps its descriptor,
  and its next call on it fails with `ECONNRESET`.  A
  restart is offered only for a node that has crashed, and only while
  the budget is left.  With no restart budget a crash is final (the node
  does not come back), exactly as before this key existed.
- `depth`: a search that reaches this many actions stops and is
  reported as incomplete (exit 2), never as a pass.  `--depth`
  overrides it.  Absent: unbounded.

`--crashes`, `--drops` and `--timeouts` override the budgets.

### `[files]`

Optional.  It gives each node a file system that the checker models,
in the same way it owns the node's sockets.  Paths outside the
directory work as they do without this section: a node can only read
them.

- `dir = /data`: the modelled directory.  It starts empty on every
  node and does not exist on the host, because the checker answers
  every call on a path under it and every call on a descriptor it
  opened there.  The calls it answers are `open`, `openat` and `creat`
  (with `O_CREAT`, `O_EXCL`, `O_TRUNC`, `O_APPEND`, any access mode,
  and `O_DIRECTORY` for a directory, with or without `O_NONBLOCK` and
  `O_CLOEXEC`, as `opendir` opens one); `read`, `pread64`,
  `write`, `pwrite64`, `lseek`, `ftruncate`, `fsync`, `fdatasync` and
  `close`; `getdents64` on a directory (so `opendir`/`readdir` work),
  returning the directory's entries, `.` and `..` first and then the
  rest sorted by name, in Linux's `struct linux_dirent64` layout;
  `flock` (any lock a node takes on a file it reads changes nothing
  another node sees, so it succeeds and is ignored; a lock contended
  between two nodes is not modelled); `fcntl` `F_GETFD`, `F_SETFD`,
  `F_GETFL` and `F_SETFL`; `fstat`, `stat`, `lstat`, `newfstatat`,
  `statx`, `access` and `faccessat`; `mkdir`; `unlink`; and `rename` or
  `renameat` within one directory.  Anything else under the directory
  ends the check (exit 3).  That includes `O_DIRECT`, `O_SYNC`, `mmap`
  of a modelled file, links, xattrs, `rmdir`, `chdir`, and a rename
  between directories.  A node with more than one thread that uses the
  files also ends the check.
- `eio = N`: the budget of failures.  A write or `ftruncate` may fail
  with `EIO`, and its change is undone.  An `fsync` may also fail, and
  then it forgets the file's unsynced writes, as Linux does after a
  writeback error.  A read still returns those writes, but a crash
  loses them, and a later `fsync` succeeds without saving them.
- `enospc = N`: the same for `ENOSPC`, on a write or `ftruncate`.
- `bytes = N`: the most each node's files may hold, from 1 to 4096,
  counting each file's contents now, its contents on disk and its
  unsynced writes.  The default is 1024.  A node whose files grow past
  it ends the check (exit 3).

A crash keeps, for each file and each directory, what its last `fsync`
saved plus a prefix of the changes made since then, and the search tries
every prefix.  A create, an unlink or a rename changes the directory,
so it survives a crash only after an `fsync` of that directory.  The
files outlive a crash and a restart: a restarted node reads what the
crash kept.  Every change to a modelled file is a point where a crash
can fall, and so is every `fsync`.  A path with a `..` part ends the
check while the section is present, and so does a crash that could
leave one node's files in more than 256 ways (sync more often).

## The state hook

The checker reads a node's state from what the node reports.  After
each change the program writes a record, a length byte and then that
many bytes, to descriptor 3; what it has made durable (its `fsync`
point) it writes the same way to descriptor 193.  The checker keeps the
last record of each, up to 64 bytes; a longer record, or one the node
has not finished writing when it next blocks, ends the check with an
error rather than a truncated state.  About eight lines:

```c
static void
report(int fd, const unsigned char *state, unsigned char n)
{
    unsigned char rec[256];

    rec[0] = n;
    memcpy(rec + 1, state, n);
    (void) !write(fd, rec, n + 1u);
}
```

### Guarding the hook in a production build

Descriptors 3 and 193 are the checker's; in production they are whatever
the program happens to have open there.  A build that keeps the hook so
the same binary can be checked must therefore emit **only under the
checker**.  The checker sets `CMC_STATE_FD` for every node (its value is
the volatile fd, 3; the durable fd is in `CMC_DURABLE_FD`, 193), so the
hook guards on it:

```c
const char *sf = getenv("CMC_STATE_FD");
if (sf)
    report(atoi(sf), state, n);          /* volatile, fd 3 */
const char *df = getenv("CMC_DURABLE_FD");
if (df)
    report(atoi(df), durable, dn);       /* durable, fd 193 */
```

Outside a check `CMC_STATE_FD` is unset and the hook writes nothing, so
the binary is safe to ship.  A fixture built only for checking may skip
the guard and write fd 3 directly.

### Determinism: the preload

Every node runs under `cmc-preload.so`, which makes its run a pure
function of the actions the checker chose.  `malloc` and the aligned
allocators (`posix_memalign`, `aligned_alloc`, `memalign`) carve from a
fixed-address arena, so an allocation lands at the same address every
run; `clock_gettime`, `gettimeofday` and `time` read the node's logical
clock (it advances only when a timeout or a deadline fires); `getrandom`
returns a fixed pattern.  A target that reads the wall clock or an ASLR'd heap address
would break replay; routed through the preload, it does not.  The arena
is 64 MiB by default; set `CMC_ARENA_MB` to the size in MiB a larger
target needs.

The encoding must be **canonical**, the same logical state always
producing the same bytes (sort sets, leave out addresses), and
**complete**: every byte the node's future depends on, its position in
its own code included.  Anything left out can let the checker merge two
states that differ and miss a bug.  Completeness is the one property you
are trusted to get right; treat it like the durable/volatile split in
the protocol.

## Invariant language

A small expression language over each node's reported state and the
reply log.  It is deliberately not Turing-complete.  It is a **safety**
language: an invariant is checked in every reachable state.  (There is
no temporal operator and no liveness; see
[eventually](#eventually-a-bounded-reachability-check) for the one
reachability check it does offer.)

- `node[i]`: node `i`'s state, a byte array (`0 <= i < nodes`); after a
  crash, its durable state.  `i` may be a literal or an index variable
  bound by `all i in nodes` / `some i in nodes`.
- `node[i][k]`: byte `k` of it, or -1 when the node has reported fewer
  bytes (a crashed node that made nothing durable, for one).
- `node[i].name`: the same byte, named by a `[fields]` offset.  An
  unknown name is a parse error.
- `replies`: the reply log; each entry `r` has `r.src` and `r.val`.
- integers, with arithmetic `A + B`, `A - B`, `A * B`, `A mod B` (usual
  precedence; parenthesise to group).
- `count V in SET : PRED`: how many elements of SET satisfy PRED -- a
  cardinality.  SET is `node[i]`, `replies` or `nodes`, and V binds as
  in a quantifier.

```
all V in SET : EXPR        some V in SET : EXPR
    SET is node[i] (its bytes), replies (the log), or nodes (the
    indices 0..nodes-1, binding V as an index for node[V])
count V in SET : EXPR      how many V in SET make EXPR true
A + B   A - B   A * B   A mod B        (arithmetic over integers)
EXPR and EXPR    EXPR or EXPR    not EXPR    ( EXPR )
A == B   A != B   A < B   A <= B   A > B   A >= B   A in node[i]
```

Counting and arithmetic are how a quorum property reads.  "A committed
value is held by a majority of the three workers":

```
quorum = "node[0].value == 0 or
          (count w in nodes : w != 0 and node[w].value == node[0].value) * 2 > 3"
```

(all on one line in the file).  Everything stays bounded integers and
finite counting -- the SMT-encodable fragment -- so the proof bridge
(planned) can hand these to a solver.

Quantifying over `nodes` is how an invariant reads like its TLA+
mirror.  Agreement over all pairs, for instance:

```
agreement = "all i in nodes : all j in nodes :
             node[i].decided <= 0 or node[j].decided <= 0
             or node[i].decided == node[j].decided"
```

(all on one line in the file).  `and` and `or` may not be mixed at one
level without parentheses: `a or b and c` is a parse error, and
`a or (b and c)` says which is meant.  Every invariant is parsed when
the file is loaded, and a parse error, an unknown field, text after a
complete expression, or an unclosed parenthesis is an error, even in a
part no state reaches.

An invariant holds in a state when its expression is true there.  A
violation prints the shortest sequence of actions that reaches the
failing state, by name, and each node's state there.

### `eventually`: a bounded reachability check

An invariant prefixed `eventually` is satisfied if **some** reached
state satisfies its expression; it is reported, as a violation, only at
the end of an **exhaustive** search that reached no such state.  A
bounded search (a depth, state or time limit, or `--simulate`) does not
report it, since "not seen yet" there is not a real failure.

This is reachability, not fairness-based liveness.  It answers "can the
system reach a good state at all" (a leader is elected, a value is
chosen), which catches a protocol that can *never* make progress.  It
does not answer "does every execution eventually make progress" -- that
is a temporal property over infinite fair runs, which the process front
end does not check (it cannot restore a world to close a cycle).  The
in-process calibration engine does have fair-schedule bounded liveness
(`CMC_EVENTUALLY_PROP`); see [Design]({{ '/reference/design/' | relative_url }}).

```
elected = "eventually some i in nodes : node[i].role == 2"
```

## Exit status

0: no violation, and the search was complete.  1: a violation, or an
engine rule was broken (a cap, a write longer than `[target] max_write`
(64 bytes by default, up to 4096), a node silent in a call the checker
does not model).  2: incomplete; a depth, state or time bound stopped
the search, or `--simulate` found nothing.  3: a usage, model-file or
setup error.

## Not yet

A C predicate for a property the invariant language cannot express,
replay files for a process run, and duplication.  Each is an error
today, not ignored.
