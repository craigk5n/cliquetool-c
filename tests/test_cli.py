"""Runs the program on small graphs and on the sample data.

Set CLIQUETOOL to the program to test. Run from the top directory.
"""

import collections
import csv
import os
import random
import subprocess
import tempfile
import unittest
from pathlib import Path

PROGRAM = os.environ.get("CLIQUETOOL", "build/release/cliquetool")
BASKETBALL = "testdata/2018_NCAAB.csv"
FOOTBALL = "testdata/2002_NCAAF.csv"
FOOTBALL_PARAMS = "testdata/2002_NCAAF-params.txt"


def run(*args):
    return subprocess.run([PROGRAM, *map(str, args)], capture_output=True)


class CliTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.directory = Path(directory.name)
        self.output = self.directory / "out.csv"

    def write(self, name, contents):
        path = self.directory / name
        path.write_bytes(contents if isinstance(contents, bytes) else contents.encode())
        return path

    def run_ok(self, *args):
        result = run(*args)
        self.assertEqual(result.returncode, 0, result.stderr.decode())
        return result

    def groups(self):
        """The members of each group in the output, in order."""
        groups = collections.defaultdict(list)
        for row in csv.reader(self.output.read_text().splitlines()[2:]):
            name, member = row
            groups[name].append(member)
        return list(groups.values())

    def test_basketball(self):
        self.run_ok("-infile", BASKETBALL, "-minsize", 8, "-find", "-sort", "-rename",
                    "-writecsv", self.output)
        groups = self.groups()
        self.assertEqual((len(groups), len(groups[0])), (40, 15))

    def test_football_pipeline(self):
        self.run_ok("-i", FOOTBALL, "-minsize", 5, "-find", "-param", FOOTBALL_PARAMS,
                    "-build", "-mergeparams", 0.7, "-merge", "-prune", "-prefix", "NCAAF_Conf_",
                    "-sort", "-rename", "-minsize", 8, "-writecsv", self.output)
        groups = self.groups()
        self.assertEqual(len(groups), 39)
        self.assertTrue(all(len(group) >= 8 for group in groups))

    def test_exact_finds_every_clique_in_the_sample_data(self):
        for data, min_size, count, largest in [
            ("2018_NCAAB", 8, 41, 15),
            ("2019_NCAAB", 8, 33, 15),
            ("2019_soccer", 8, 28, 26),
            ("2018_world_cup_qualifiers", 4, 30, 10),
            ("us_subcommittees", 5, 5724, 50),
            ("2002_NCAAF", 5, 381, 11),
            ("dblp_systems", 5, 6460, 76),
        ]:
            with self.subTest(data):
                self.run_ok("-i", f"testdata/{data}.csv", "-minsize", min_size, "-exact",
                            "-passes", 2, "-find", "-writecsv", self.output)
                groups = self.groups()
                self.assertEqual((len(groups), len(groups[0])), (count, largest))

    def test_exact_affects_only_a_later_find(self):
        self.run_ok("-i", FOOTBALL, "-minsize", 5, "-find", "-exact", "-writecsv", self.output)
        self.assertEqual(len(self.groups()), 249)

    def test_the_number_of_threads_does_not_affect_the_output(self):
        for exact in [[], ["-exact"]]:
            outputs = set()
            for threads in [1, 2, 7]:
                self.run_ok("-i", FOOTBALL, "-minsize", 5, *exact, "-t", threads,
                            "-passes", 0, "-find", "-writecsv", self.output)
                outputs.add(self.output.read_bytes())
            self.assertEqual(len(outputs), 1)

    def test_groups_survive_being_written_and_loaded(self):
        links = self.write("links.csv", 'a,"b, c"\n"b, c",d\na,d\ne,f\nf,g\ne,g\n')
        text = 'group,member\n\nG1,a\nG1,"b, c"\nG1,d\nG2,e\nG2,f\nG2,g\n'
        result = self.run_ok("-i", links, "-loadgroupcsv", self.write("in.csv", text),
                             "-writecsv", self.output)
        self.assertEqual(self.output.read_text(), text)
        self.assertIn(b"Wrote 2 groups (largest is 3)", result.stderr)

    def test_bad_lines_and_unknown_members_are_skipped(self):
        links = self.write("links.csv", "a,b\n\na,\nx,y,z\nb,c\na,c\n")
        groups = self.write("groups.csv", "group,member\nG,a\nG,b\nG,c\nG,nobody\nG,a\n")
        result = self.run_ok("-i", links, "-loadgroupcsv", groups, "-writecsv", self.output)
        self.assertIn(b"skipped 2 invalid lines", result.stderr)
        self.assertIn(b"'nobody' is not in the graph", result.stderr)
        self.assertEqual(self.output.read_text(), "group,member\n\nG,a\nG,b\nG,c\n")

    def test_dimacs_files(self):
        data = self.write("g.clq", "c comment\np edge 4 4\ne 1 2\ne 2 3\ne 1 3\ne 3 4\n")
        self.run_ok("-dimacsinfile", data, "-find", "-writecsv", self.output)
        self.assertEqual([sorted(g) for g in self.groups()], [["1", "2", "3"]])

    def test_a_stray_quote_affects_only_its_own_line(self):
        links = self.write("q.csv", 'a,b\nb,c\nc,a\n"x,y\nd,e\ne,f\nd,f\n')
        self.assertIn(b"Loaded 8 nodes", self.run_ok("-i", links, "-find").stderr)

    def test_latin_1_files(self):
        links = self.write("in.csv", b"Jos\xe9,b\nb,c\nc,Jos\xe9\n")
        self.run_ok("-i", links, "-find", "-rename", "-writecsv", self.output)
        self.assertIn("cliquetool00000,Jos\u00e9\n".encode(), self.output.read_bytes())

    def test_a_report_on_stdout_contains_nothing_else(self):
        markdown = self.run_ok("-i", FOOTBALL, "-minsize", 8, "-find", "-verify", "-").stdout
        self.assertTrue(markdown.startswith(b"# Cliquetool Group Verification Results\n"))
        html = self.run_ok("-i", FOOTBALL, "-find", "-html", "-reportbyconcern",
                           "-report", "-").stdout
        self.assertTrue(html.startswith(b"<!DOCTYPE html>") and html.endswith(b"</html>\n"))

    def test_a_closed_pipe_is_an_error(self):
        read_end, write_end = os.pipe()
        os.close(read_end)
        with os.fdopen(write_end) as closed_pipe:
            result = subprocess.run([PROGRAM, "-i", FOOTBALL, "-find", "-verify", "-"],
                                    stdout=closed_pipe, stderr=subprocess.PIPE)
        self.assertEqual(result.returncode, 1)
        self.assertIn(b"Broken pipe", result.stderr)

    def test_problems_are_reported(self):
        empty = self.write("empty", "")
        bad_params = self.write("bad", "5 1\n6 x\n")
        find = ["-i", FOOTBALL, "-minsize", 8, "-find"]
        for args, message in [
            ([], "no options given"),
            (["-bogus"], "unrecognized option: -bogus"),
            (["-minsize"], "requires an integer"),
            (["-minsize", "-1"], "invalid value for -minsize: -1"),
            (["-t", "0"], "invalid value"),
            (["-t", "1025"], "at most 1024"),
            (["-timelimit", "0"], "must be above 0"),
            (["-timelimit", "nan"], "must be above 0"),
            (["-timelimit"], "requires a number of seconds"),
            (["-maxclique"], "before using -maxclique"),
            (["-huntclique", "1"], "before using -huntclique"),
            (["-huntclique", "0"], "must be above 0"),
            (["-huntclique"], "requires a number of seconds"),
            (["-i", FOOTBALL, "-t", "1", "-timelimit", "x"], "invalid value for -timelimit: x"),
            (["-mergeparam", "70"], "at most 1"),
            (["-mergeparam", "NaN"], "at most 1"),
            (["-i", "a", "-dimacs", "b"], "only one input file"),
            (["-p", "a", "-p", "b"], "only one group parameter file"),
            (["-find"], "before using -find"),
            (["-sort"], "no groups for -sort"),
            (["-rename"], "no groups for -rename"),
            (["-merge"], "no groups for -merge"),
            (["-i", FOOTBALL, "-loadgroupcsv"], "requires a filename"),
            (["-i", empty], "no linked nodes found"),
            (["-p", empty], "no group parameters found"),
            (["-p", bad_params], "bad: line 2: invalid density or link count 'x'"),
            (["-i", "testdata"], "testdata: Is a directory"),
            ([*find, "-build"], "-param before using -build"),
            ([*find, "-prune"], "-param before using -prune"),
            (["-i", "/nonexistent.csv"], "/nonexistent.csv: No such file"),
            ([*find, "-writecsv", "/nonexistent/out"], "/nonexistent/out: No such file"),
            ([*find, "-verify", "/nonexistent/out"], "/nonexistent/out: No such file"),
            ([*find, "-writecsv", "/dev/full"], "No space left"),
            ([*find, "-verify", "/dev/full"], "No space left"),
        ]:
            with self.subTest(args):
                result = run(*args)
                self.assertEqual(result.returncode, 1)
                self.assertIn(message, result.stderr.decode())

    def test_largest_clique(self):
        result = self.run_ok("-i", "testdata/us_subcommittees.csv", "-maxclique",
                             "-writecsv", self.output)
        self.assertIn(b"The largest clique has 50 nodes.", result.stderr)
        self.assertNotIn(b"Warning", result.stderr)
        self.assertEqual(self.groups(), [result.stdout.decode().splitlines()])

    def test_largest_clique_with_a_time_limit(self):
        # Most pairs are linked, which makes this slow to search in full.
        links = [f"e {a} {b}\n" for a in range(400) for b in range(a)
                 if (a * a + b * 7 + a * b) % 11 != 0]
        graph = self.write("dense.clq", "".join(links))
        result = self.run_ok("-dimacs", graph, "-timelimit", "0.01", "-maxclique")
        self.assertIn(b"there may be a larger one", result.stderr)
        self.assertNotEqual(result.stdout, b"")

    def test_hunting_for_a_clique(self):
        result = self.run_ok("-v", "-i", "testdata/us_subcommittees.csv", "-huntclique", "0.2",
                             "-writecsv", self.output)
        self.assertIn(b"The largest clique found has 50 nodes, but there may be", result.stderr)
        self.assertNotIn(b"Warning", result.stderr)
        self.assertEqual(self.groups(), [result.stdout.decode().splitlines()])

    def test_hunting_shows_each_larger_clique(self):
        # Adding nodes one by one does not find the largest here.
        rng = random.Random(1)
        links = [f"e {a} {b}\n" for a in range(200) for b in range(a) if rng.random() < 0.9]
        graph = self.write("dense.clq", "".join(links))
        result = self.run_ok("-v", "-dimacs", graph, "-huntclique", "0.5")
        names = [line.split(b"\t")[1:] for line in result.stderr.splitlines()
                 if line.startswith(b"Its nodes are:\t")]
        self.assertEqual(sorted(names[-1]), sorted(result.stdout.split()))

    def test_unsaved_groups_cause_a_warning(self):
        result = self.run_ok("-i", FOOTBALL, "-minsize", 8, "-find")
        self.assertIn(b"final data was not saved", result.stderr)

    def test_version_and_help(self):
        self.assertIn(b"cliquetool version", self.run_ok("-version").stdout)
        self.assertIn(b"Usage:", self.run_ok("-help").stdout)

    def test_repeating_verbose_shows_more(self):
        lines = [len(self.run_ok(*["-v"] * n, "-i", FOOTBALL, "-find").stderr.splitlines())
                 for n in range(3)]
        self.assertTrue(lines[0] < lines[1] < lines[2], lines)


if __name__ == "__main__":
    unittest.main()
