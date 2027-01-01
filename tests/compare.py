"""Check that two versions of cliquetool give exactly the same output.

Usage: compare.py PROGRAM OTHER_PROGRAM

Compares files written, stdout, exit status and messages, using the sample data
and random graphs and input. Run from the top directory.
"""

import concurrent.futures
import random
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

DATA = {
    "2018_NCAAB": 8,
    "2019_NCAAB": 8,
    "2019_soccer": 8,
    "2018_world_cup_qualifiers": 4,
    "us_subcommittees": 5,
    "2002_NCAAF": 5,
}
PARAMS = "testdata/2002_NCAAF-params.txt"
PIECES = [b"a", b"b", b"c", b"d", b"e", b",", b",", b",", b'"', b'"', b"\n", b"\n", b" ",
          b"\t", b"\r", b"\xe9", b"\xa0", b"\xc3\xa9", b"\xc2\xa0", b"\xe2\x80\x83",
          b"\xef\xbb\xbf", b"|", b"<", b"&", b"\x00", b"\xe2\x82", b"\x0b", b"e "]
# How long things took, and progress, vary from run to run.
VARYING = re.compile(rb"^.*(processing time: |% \(\d+ of \d+\)).*\n", re.MULTILINE)


def run(program, args, directory):
    """Run a program from inside `directory`, as random options can make it write
    to any relative path."""
    for old in directory.iterdir():
        if old.name != "testdata":
            old.unlink()
    args = [a.replace("OUT", str(directory)) if isinstance(a, str) else a for a in args]
    result = subprocess.run([program, *args], capture_output=True, cwd=directory)
    files = {path.name: path.read_bytes() for path in sorted(directory.iterdir())
             if path.name != "testdata"}
    # Rust shows arguments that are not UTF-8 in this way too.
    messages = VARYING.sub(b"", result.stderr).decode(errors="replace")
    return result.returncode, result.stdout, messages, files


class Comparison:
    def __init__(self, programs, directory):
        self.programs = programs
        self.output = directory / "output"
        self.output.mkdir()
        testdata = self.output / "testdata"
        shutil.copytree("testdata", testdata)
        for path in testdata.iterdir():
            path.chmod(0o444)
        self.input = directory / "input"
        self.count = 0
        self.differences = 0

    def check(self, *args):
        args = [a if isinstance(a, bytes) else str(a) for a in args]
        results = [run(program, args, self.output) for program in self.programs]
        self.count += 1
        if results[0] != results[1]:
            self.differences += 1
            print("DIFFERENT:", args)
            for name, a, b in zip(["status", "stdout", "stderr", "files"], *results):
                if a != b:
                    print(f"  {name}: {str(a)[:300]}\n  {name}: {str(b)[:300]}")

    def check_input(self, contents, *args):
        self.input.write_bytes(contents)
        self.check(*[self.input if a == "IN" else a for a in args])


def pipeline(data, min_size, threads, passes, ratio):
    return ["-v", "-i", data, "-minsize", min_size, "-t", threads, "-passes", passes, "-find",
            "-writecsv", "OUT/found.csv", "-param", PARAMS, "-build", "-writecsv", "OUT/built.csv",
            "-mergeparam", ratio, "-merge", "-writecsv", "OUT/merged.csv", "-prune",
            "-writecsv", "OUT/pruned.csv", "-sort", "-rename", "-verify", "OUT/report.md",
            "-html", "-reportbyconcern", "-verify", "-"]


def compare_sample_data(comparison, _rng):
    for name, min_size in DATA.items():
        data = f"testdata/{name}.csv"
        for passes in [1, 0]:
            comparison.check("-i", data, "-minsize", min_size, "-passes", passes, "-find",
                             "-writecsv", "OUT/a.csv", "-verify", "OUT/a.md", "-html",
                             "-reportbyconcern", "-verify", "OUT/a.html")
        comparison.check("-i", data, "-minsize", min_size, "-exact", "-find",
                         "-writecsv", "OUT/a.csv")
        comparison.check("-v", "-i", data, "-maxclique", "-writecsv", "OUT/a.csv")
    comparison.check(*pipeline("testdata/2002_NCAAF.csv", 5, 3, 0, 0.7))
    comparison.check("-v", "-v", "-i", "testdata/2002_NCAAF.csv", "-minsize", 8, "-find")
    for find in [["-find"], ["-exact", "-find"]]:
        comparison.check("-i", "testdata/dblp_systems.csv", "-minsize", 5, *find,
                         "-writecsv", "OUT/a.csv")


def compare_random_graphs(comparison, rng):
    for _ in range(150):
        size = rng.randint(3, 45)
        density = rng.choice([0.1, 0.2, 0.3, 0.5])
        links = [f"{a},{b}\n" for a in range(size) for b in range(a) if rng.random() < density]
        rng.shuffle(links)
        comparison.input.write_text("".join(links))
        min_size = rng.randint(0, 5)
        threads = rng.choice([1, 2, 5])
        comparison.check(*pipeline(comparison.input, min_size, threads, rng.randint(0, 3),
                                   rng.choice([0.5, 0.6, 0.75, 1.0])))
        comparison.check("-i", comparison.input, "-minsize", min_size, "-exact", "-t", threads,
                         "-find", "-writecsv", "OUT/a.csv", "-verify", "-")
        comparison.check("-i", comparison.input, "-t", threads, "-maxclique",
                         "-writecsv", "OUT/a.csv")


def compare_dense_graphs(comparison, rng):
    """Nodes with more neighbors than there are bits in a word, or two."""
    for size, density in [(90, 0.7), (130, 0.5), (200, 0.35), (200, 0.6), (300, 0.3)]:
        links = [f"{a},{b}\n" for a in range(size) for b in range(a) if rng.random() < density]
        rng.shuffle(links)
        comparison.input.write_text("".join(links))
        for threads in [1, 3]:
            comparison.check("-i", comparison.input, "-minsize", 5, "-t", threads,
                             "-find", "-writecsv", "OUT/a.csv")
            comparison.check("-i", comparison.input, "-t", threads, "-maxclique")
    comparison.check("-i", "testdata/us_subcommittees.csv", "-minsize", 2, "-passes", 2, "-find",
                     "-writecsv", "OUT/a.csv")


def compare_odd_links(comparison, rng):
    actions = ["-minsize", 0, "-find", "-writecsv", "OUT/a.csv", "-verify", "-", "-html",
               "-verify", "OUT/a.html"]
    for _ in range(1500):
        text = b"".join(rng.choices(PIECES, k=rng.randint(1, 80)))
        comparison.check_input(text, rng.choice(["-i", "-dimacs"]), "IN", *actions)


def compare_odd_groups_and_params(comparison, rng):
    base = "".join(f"{a},{b}\n" for a in "abcde" for b in "abcde" if a < b).encode()
    graph = comparison.input.with_name("graph")
    graph.write_bytes(base + 'é,a\n"a,b",a\n'.encode())
    for _ in range(500):
        text = b"".join(rng.choices(PIECES, k=rng.randint(1, 80)))
        header = rng.choice([b"", b"group,member\n"])
        comparison.check_input(header + text, "-i", graph, "-loadgroupcsv", "IN", "-minsize", 0,
                               "-writecsv", "OUT/a.csv", "-merge", "-verify", "-")
    words = ["1", "2", "3", "5", "7", "10", "0.5", "1.0", "4.5", "1e2", ".7", "-1", "x", "nan",
             "inf", "+3", "0", "#", "0x5", "\n", "\n", "\n", " ", "\u00a0"]
    for _ in range(500):
        text = " ".join(rng.choices(words, k=rng.randint(1, 12)))
        comparison.check_input(text.encode(), "-i", graph, "-find", "-param", "IN", "-build",
                               "-prune", "-writecsv", "OUT/a.csv")


def compare_options(comparison, rng):
    data = "testdata/2018_world_cup_qualifiers.csv"
    values = ["0", "1", "5", "-1", "+4", "x", "", "0.5", "1e-1", "nan", "inf", "99999999999999999999",
              "9223372036854775807", "4294967296", "-", "é", b"\xff"]
    for option in ["-minsize", "-passes", "-mergeparams", "-prefix", "-t", "-timelimit"]:
        for value in values:
            # That many passes could take a while without finding anything new.
            comparison.check("-i", data, option, value, "-find", "-merge", "-rename",
                             "-writecsv", "OUT/a.csv")
    options = ["-i", data, "-f", "-find", "-b", "-build", "-buildx", "-merge", "-merg", "-prune",
               "-sort", "-rename", "-p", PARAMS, "-parameters", "-exact", "-maxclique", "-version", "-h",
               "-minsize", "4", "-verify", "-", "-writecsv", "OUT/a.csv", "-loadgroupcsv",
               "OUT/a.csv", "-html", "-markdown", "-v", "-dimacs", "testdata", "/nonexistent"]
    comparison.check()
    for _ in range(500):
        start = rng.choice([[], ["-i", data], ["-i", data, "-minsize", 4, "-find"]])
        comparison.check(*start, *rng.choices(options, k=rng.randint(1, 5)))


def compare_section(programs, section):
    """Run one section in its own directory. Returns the comparison."""
    with tempfile.TemporaryDirectory() as directory:
        comparison = Comparison(programs, Path(directory))
        section(comparison, random.Random(1))
    return comparison


def main():
    programs = [str(Path(program).resolve()) for program in sys.argv[1:]]
    if len(programs) != 2:
        sys.exit(__doc__)
    sections = [compare_random_graphs, compare_odd_links, compare_odd_groups_and_params,
                compare_options, compare_sample_data, compare_dense_graphs]
    # The programs do the work, so threads are enough to run sections at once.
    with concurrent.futures.ThreadPoolExecutor(max_workers=3) as executor:
        results = list(executor.map(lambda s: compare_section(programs, s), sections))
    differences = sum(result.differences for result in results)
    print(f"{differences} of {sum(result.count for result in results)} runs differed")
    sys.exit(differences != 0)


if __name__ == "__main__":
    main()
