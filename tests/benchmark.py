"""Time several programs finding cliques.

Usage: [DATA=FILE] [THREADS=1,2,4] benchmark.py ROUNDS NAME=PROGRAM...

The file is the co-author data by default. It is in DIMACS format if its name
ends with .clq, or CSV otherwise.

Each round runs every program with each number of threads, one at a time,
starting with a different program. Shows the fastest and median time in seconds, and the
most memory used in MB. Run from the top directory, on an otherwise idle
computer.
"""

import collections
import os
import statistics
import sys
import tempfile
import time

DATA = os.environ.get("DATA", "testdata/dblp_systems.csv")
THREADS = [int(count) for count in os.environ.get("THREADS", "1,2,4").split(",")]


def measure(program, options, output):
    """The seconds and MB that one run takes."""
    read = "-dimacsinfile" if DATA.endswith(".clq") else "-i"
    args = [program, read, DATA, "-minsize", "5", *options, "-find", "-writecsv", output]
    quiet = [(os.POSIX_SPAWN_OPEN, fd, os.devnull, os.O_WRONLY, 0) for fd in (1, 2)]
    start = time.monotonic()
    pid = os.posix_spawn(program, args, os.environ, file_actions=quiet)
    _, status, usage = os.wait4(pid, 0)
    seconds = time.monotonic() - start
    if status != 0:
        sys.exit(f"{program} failed")
    return seconds, usage.ru_maxrss / 1024


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    programs = [arg.split("=", 1) for arg in sys.argv[2:]]
    results = collections.defaultdict(list)
    with tempfile.TemporaryDirectory() as directory:
        for i in range(int(sys.argv[1])):
            for threads in THREADS:
                for j in range(len(programs)):
                    name, program = programs[(i + j) % len(programs)]
                    results[name, threads].append(
                        measure(program, ["-t", str(threads)], f"{directory}/out.csv"))
    print("program,threads,fastest,median,MB")
    for (name, threads), runs in sorted(results.items()):
        times = [seconds for seconds, _ in runs]
        print(f"{name},{threads},{min(times):.2f},{statistics.median(times):.2f},"
              f"{max(memory for _, memory in runs):.0f}")


if __name__ == "__main__":
    main()
