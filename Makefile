# Builds cliquetool, then uses it on the sample data to create reports.
#
#   make HASH=fast   use a cheaper hash than Rust does (built separately)
#   make OPTIMIZED=1 use faster ways to do the same search (built separately)
#   make compare     check that the output is the same as the Rust version's
#   make dimacs      download harder graphs to test the speed with

CC = gcc
CFLAGS = -O3 -flto=auto
WARNINGS = -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wstrict-prototypes -Wvla
RUST_CLIQUETOOL = ../cliquetool-rust/target/release/cliquetool
PYTHON = python3

HASH = sip
ifeq ($(HASH),fast)
BUILD = build/fast
HASH_FLAGS = -DFAST_HASH
else ifeq ($(HASH),sip)
BUILD = build/release
HASH_FLAGS =
else
$(error HASH must be sip or fast)
endif

# Compare this with Rust and Go versions that have the same improvements. The
# default is for comparing with those from before that.
ifeq ($(OPTIMIZED),1)
BUILD = build/optimized
HASH_FLAGS = -DFAST_HASH -DOPTIMIZED
UNUSED_SOURCES = src/grow.c
SUFFIX = -optimized
else
UNUSED_SOURCES = src/grow_optimized.c
endif

ALL_CFLAGS = -std=c11 -D_GNU_SOURCE -pthread $(WARNINGS) $(HASH_FLAGS) $(CFLAGS)
LDLIBS = -lm

SOURCES = $(filter-out $(UNUSED_SOURCES),$(wildcard src/*.c src/maximum/*.c src/report/*.c))
OBJECTS = $(SOURCES:src/%.c=$(BUILD)/%.o)
LIBRARY_OBJECTS = $(filter-out $(BUILD)/main.o,$(OBJECTS))
CLIQUETOOL = $(BUILD)/cliquetool
UNIT_TESTS = $(BUILD)/unit_tests $(BUILD)/maximum_tests

.PHONY: all build test unit-test cli-test sanitize sanitize-memory sanitize-threads coverage compare dimacs reports clean

all: build reports

build: $(CLIQUETOOL)

$(CLIQUETOOL): $(OBJECTS)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(UNIT_TESTS): %: %.o $(LIBRARY_OBJECTS)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(BUILD)/%.o: src/%.c Makefile
	@mkdir -p $(@D)
	$(CC) $(ALL_CFLAGS) -MMD -MP -c -o $@ $<

$(UNIT_TESTS:=.o): $(BUILD)/%.o: tests/%.c Makefile
	@mkdir -p $(@D)
	$(CC) $(ALL_CFLAGS) -Isrc -MMD -MP -c -o $@ $<

test: unit-test cli-test

unit-test: $(UNIT_TESTS)
	$(BUILD)/unit_tests
	$(BUILD)/maximum_tests

cli-test: $(CLIQUETOOL)
	CLIQUETOOL=$(CLIQUETOOL) $(PYTHON) tests/test_cli.py

# Run the tests with checks for memory errors, then for races between threads.
sanitize: sanitize-memory sanitize-threads

sanitize-memory:
	$(MAKE) test BUILD=build/asan$(SUFFIX) CFLAGS="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all"

sanitize-threads:
	$(MAKE) test BUILD=build/tsan$(SUFFIX) CFLAGS="-O1 -g -fsanitize=thread"

coverage:
	rm -rf build/coverage$(SUFFIX)
	$(MAKE) test BUILD=build/coverage$(SUFFIX) CFLAGS="-O1 --coverage"
	cd build/coverage$(SUFFIX) && gcov -r -s ../../src *.gcda maximum/*.gcda report/*.gcda | grep -A1 "^File" | grep -v "^--"

compare: $(CLIQUETOOL)
	$(PYTHON) tests/compare.py $(CLIQUETOOL) $(RUST_CLIQUETOOL)

# Download graphs that take longer, for use with tests/benchmark.py. They are not
# included because they do not come with a license.
DIMACS = build/dimacs
DIMACS_URL = https://mat.tepper.cmu.edu/COLOR04/INSTANCES
DIMACS_FILES = $(shell cut -c67- tests/dimacs.sha256)

dimacs: $(DIMACS_FILES:%=$(DIMACS)/%)
	cd $(DIMACS) && sha256sum --check ../../tests/dimacs.sha256

$(DIMACS)/%.clq:
	@mkdir -p $(@D)
	curl -fsSL -o $@.part $(DIMACS_URL)/$*.clq
	mv $@.part $@

reports: doc/2018_NCAAB_report.md doc/2002_NCAAF_report.md

# Find all cliques in the 2018 college basketball schedule data.
doc/2018_NCAAB_report.md: $(CLIQUETOOL) testdata/2018_NCAAB.csv
	$(CLIQUETOOL) -infile testdata/2018_NCAAB.csv \
		-passes 1 -minsize 8 -find -sort -rename \
		-writecsv 2018_NCAAB-cliques.csv
	$(CLIQUETOOL) -infile testdata/2018_NCAAB.csv \
		-loadgroupcsv 2018_NCAAB-cliques.csv -verify $@

# Find all cliques in the 2002 college football schedule data, use them to
# build dense groups, and report on those of size 8 or larger.
doc/2002_NCAAF_report.md: $(CLIQUETOOL) testdata/2002_NCAAF.csv testdata/2002_NCAAF-params.txt
	$(CLIQUETOOL) -i testdata/2002_NCAAF.csv -minsize 5 -find -sort -rename \
		-writecsv 2002_NCAAF-cliques.csv -param testdata/2002_NCAAF-params.txt \
		-build -mergeparams 0.7 -merge -prune -prefix NCAAF_Conf_ \
		-sort -rename \
		-minsize 8 -writecsv 2002_NCAAF-build-groups.csv
	$(CLIQUETOOL) -i testdata/2002_NCAAF.csv \
		-loadgroupcsv 2002_NCAAF-build-groups.csv -verify $@

clean:
	rm -rf build
	rm -f 2018_NCAAB-cliques.csv 2002_NCAAF-cliques.csv 2002_NCAAF-build-groups.csv

-include $(OBJECTS:.o=.d) $(UNIT_TESTS:=.d)
