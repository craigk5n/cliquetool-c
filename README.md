# About Cliquetool

Multi-purpose tool written in C for finding cliques within a graph, building
dense groups from the cliques, and generating reports on the results.

This is a port of the [Rust version](https://github.com/craigk5n/cliquetool-rust),
which is itself a rewrite of the
[Go version](https://github.com/craigk5n/cliquetool). It was written from the
source code of those two only. Its purpose is to compare the performance of the
three languages, so it follows the Rust version as closely as C allows. The
options are the same, and so is the output, byte for byte.

## Usage

This needs GCC, GNU Make and Linux. There are no other dependencies, but the
tests need Python 3.

```
make build
build/release/cliquetool -help
```

Options are carried out **in the order given**, so a setting such as `-minsize`
affects only what comes after it. For example, this finds all cliques of 5 or
more football teams, builds them into dense groups, and saves the groups of 8 or
more:

```
build/release/cliquetool -i testdata/2002_NCAAF.csv -minsize 5 -find -sort -rename \
  -writecsv 2002_NCAAF-cliques.csv -param testdata/2002_NCAAF-params.txt \
  -build -mergeparams 0.7 -merge -prune -prefix NCAAF_Conf_ \
  -sort -rename \
  -minsize 8 -writecsv 2002_NCAAF-build-groups.csv
```

`make` builds the program and makes the reports in [doc](doc/). See the README
of the Rust version for more about the options and the algorithms.

## Performance

The co-author data ([dblp_systems.csv](testdata/dblp_systems.csv)) links people who
wrote a paper together at one of eight computer systems conferences. It has 25,228
people, who are numbered rather than named, and 139,818 links. The README of the
Rust version describes
[how it was made](https://github.com/craigk5n/cliquetool-rust#computer-systems-co-authors).

Time to find its cliques of 5 or more:

| Version | 1 thread | 2 threads | 4 threads | Most memory |
| --- | ---: | ---: | ---: | ---: |
| C | 15.8 s | 10.2 s | 8.9 s | 24 MB |
| C with `HASH=fast` | 13.6 s | 8.7 s | 7.5 s | 24 MB |
| Rust | 13.9 s | 9.5 s | 7.9 s | 19 MB |
| Go | 29.8 s | 25.8 s | 23.8 s | 24 MB |

With `-exact`, which uses a different algorithm that the Go version does not have:

| Version | 1 thread | 4 threads |
| --- | ---: | ---: |
| C | 0.32 s | 0.21 s |
| C with `HASH=fast` | 0.27 s | 0.20 s |
| Rust | 0.31 s | 0.18 s |

These are medians of three runs, or five with `-exact`, but only one for Go. They
include loading the data and writing the results. The computer was a laptop
processor with 2 cores and 4 hardware threads (Intel i5-7260U) that was also
running a virtual machine, so treat small differences as noise, especially with 4
threads. The compiler was GCC 11.4. The Go version was commit `cb4b8eb`, and the
Rust version was commit `3b3ad43`.

To repeat this, build the other versions and run:

```
make build && make build HASH=fast
python3 tests/benchmark.py 3 c=build/release/cliquetool c-fast=build/fast/cliquetool \
  rust=PATH go=PATH
```

### Optimized build

`make build OPTIMIZED=1` makes `build/optimized/cliquetool`, which finds the same
cliques in the same order, and writes the same output, but much faster. It grows
the same clique from each link, and only works out each step differently:

- To check whether a clique is part of one already found, it looks only at the
  groups that include one of its nodes, using an index, rather than at every
  group.
- To choose which node to add next, it stores the links between the neighbors of
  a node as bits, and narrows down the candidates as a clique grows, rather than
  counting links again at each step.

| Data (minimum size) | Default | Optimized |
| --- | ---: | ---: |
| Co-authors (5), 1 thread | 15.8 s | 0.25 s |
| Co-authors (5), 4 threads | 8.9 s | 0.22 s |
| Subcommittees (5), `-passes 0`, 1 thread | 3.3 s | 0.15 s |
| Random graph of 400 nodes with 30% of links (5), 1 thread | 5.6 s | 0.16 s |

Most of what remains for the co-authors is not the search: loading the file takes
about 0.1 s.

The Rust and Go versions have since been changed in the same way. All three now
take, for the co-author data:

| Version | 1 thread | 2 threads | 4 threads | Most memory |
| --- | ---: | ---: | ---: | ---: |
| C with `OPTIMIZED=1` | 0.26 s | 0.24 s | 0.26 s | 26 MB |
| Rust | 0.24 s | 0.22 s | 0.24 s | 19 MB |
| Go | 0.58 s | 0.57 s | 0.58 s | 26 MB |

These are medians of seven runs. The default build is only comparable with the
commits of the other versions listed above, from before those changes. Use the
optimized build to compare with newer ones.

### Harder graphs

The co-author data is now too easy to tell the versions apart. These take longer.
All but the last are from the DIMACS challenge for finding the largest clique:

| Graph | Nodes | Links | Threads | C with `OPTIMIZED=1` | Rust | Go |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| brock800_4 | 800 | 207,643 | 1 | 7.3 s | 6.1 s | 8.8 s |
| | | | 4 | 3.9 s | 3.7 s | 5.8 s |
| p_hat1500-1 | 1,500 | 284,923 | 1 | 6.1 s | 4.9 s | 8.2 s |
| | | | 4 | 3.4 s | 2.5 s | 5.7 s |
| keller5 | 776 | 225,990 | 1 | 9.4 s | 9.3 s | 12.1 s |
| | | | 4 | 7.9 s | 8.4 s | 7.7 s |
| soc-Epinions1 | 75,879 | 405,740 | 1 | 2.0 s | 1.8 s | 4.0 s |
| | | | 4 | 1.5 s | 1.4 s | 3.5 s |

These are medians of three runs with a minimum size of 5, using Go commit `14ab7c9`
and Rust commit `e65a840`, on the same computer as above. C and Rust write the
same output for brock800_4, keller5 and soc-Epinions1, and Go finds the same
cliques.

For something slower still, Rust takes 26 s for hamming10-4 and 41 s for C1000.9
with 4 threads.

`-find` is not designed to find the largest clique, but it can be compared with the
largest known:

| Graph | Largest found | Largest known |
| --- | ---: | ---: |
| keller5 | 27 | 27 |
| p_hat1500-1 | 12 | 12 |
| brock800_4 | 20 | 26 |
| hamming10-4 | 36 | 40 |
| C1000.9 | 64 | 68 |

`make dimacs` downloads the DIMACS graphs from
[Carnegie Mellon University](https://mat.tepper.cmu.edu/COLOR04/clq.html). The
sizes of the largest known cliques are from
[NPBench](https://dynaroars.github.io/npbench/clique.html).
[soc-Epinions1](https://snap.stanford.edu/data/soc-Epinions1.html) has to be
converted to CSV. To time one of them:

```
DATA=build/dimacs/keller5.clq THREADS=1,4 python3 tests/benchmark.py 3 \
  c=build/optimized/cliquetool rust=PATH go=PATH
```

### The largest clique

`-maxclique` finds just one of the largest cliques, and proves that there is none
larger. See the README of the Rust version for how, and for harder graphs. All
three versions do the same search and find the same clique. These times are with 4
threads:

| Graph | Largest clique | C with `OPTIMIZED=1` | Rust | Go |
| --- | ---: | ---: | ---: | ---: |
| soc-Epinions1 | 23 | 0.45 s | 0.39 s | 1.3 s |
| DSJC500.5 | 13 | 0.42 s | 0.48 s | 0.60 s |
| MANN_a27 | 126 | 0.58 s | 0.62 s | 0.86 s |
| p_hat1500-1 | 12 | 0.61 s | 0.68 s | 1.3 s |
| brock400_4 | 33 | 21 s | 29 s | 32 s |

These are medians of three runs, or one for brock400_4, from before the first step
was made faster for dense graphs. They include loading the data. Another program
was running at a low priority, so small differences mean little.

`-huntclique SECONDS` spends that long looking for as large a clique as possible,
without trying to prove anything. This can find larger ones in graphs that are too
hard to search in full. Each run is different, in every version.

### What is the same as in Rust

This is about the default build and the Rust commit it is compared with.

- The algorithms, including how work is divided between threads. Results do not
  depend on the number of threads.
- The data structures: lists and hash sets of 64-bit node ids.
- When memory is allocated while finding cliques, even where C could avoid it.
- The hash function, SipHash-1-3, which is the default in Rust's standard
  library. `make build HASH=fast` uses a much cheaper one for node ids, to show
  how much that choice matters.
- Searching a list for an id compares 8 at a time using vector instructions.
  LLVM does this by itself for Rust, but GCC 11 had to be told to.
- Both are built with full optimization and link-time optimization, for any
  64-bit x86 processor.

### What is different

- Hash tables use linear probing. Rust's standard tables use a different design
  that checks several slots at once.
- Threads wait for work using a condition variable. Rust's rayon library uses
  work stealing, and spins for a while before sleeping.
- Reports are written directly, rather than by building a document first, so
  `-verify` should not be used to compare speed.

The Go version at that commit is less comparable. It stores links in lists that
are searched in full rather than in hash sets, divides work between threads
differently, and has
[problems that were fixed in the Rust version](https://github.com/craigk5n/cliquetool-rust#differences-from-the-go-version).
It also finds slightly different cliques.

## Tests

- `make test` runs the unit tests and command line tests.
- `make compare` runs this and the Rust version over 3,500 times, on the sample
  data, random graphs and malformed input, and checks that everything they
  write is the same. Set `RUST_CLIQUETOOL` to the path of the Rust version.
- `make -j2 sanitize` repeats the tests with checks for memory errors and races.
- `make coverage` shows how much of each file the tests cover.

Add `OPTIMIZED=1` to any of these to test the optimized build.

## Data and license

The code is released under the [Apache License 2.0](LICENSE). That license does
not cover the sample data in [testdata](testdata/), which is copied from the Rust
version. Its README describes where each file came from.

- The co-author, soccer, World Cup and Congress data come from sources released
  under CC0 1.0.
- The 2018-19 basketball schedule comes from
  [hoopR-mbb-data](https://github.com/sportsdataverse/hoopR-mbb-data) by
  SportsDataverse, released under
  [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Only the names of the
  teams that played each other were kept, with repeat games removed.
- No license was found for the football schedule, and the source of the 2017-18
  basketball schedule is unknown. Both list only which teams played each other.
