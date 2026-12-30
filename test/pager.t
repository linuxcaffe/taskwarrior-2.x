#!/usr/bin/env python3
# -*- coding: utf-8 -*-

import os
import pty
import subprocess
import sys
import unittest
# Ensure python finds the local simpletap module
sys.path.append(os.path.dirname(os.path.abspath(__file__)))

from basetest import Task, TestCase


class TestPager(TestCase):
    """pager.info and pager.report: output goes through a pager, on a terminal only"""

    def setUp(self):
        self.t = Task()
        self.t("add foo")
        # Marks what it's given, so that paged and plain can be told apart
        self.t.config("pager.info", "sed s/^/P:/")

    def on_terminal(self, *args):
        """(exit code, output) of task on a terminal of its own"""
        argv = [self.t.taskw, "rc:" + self.t.taskrc, "rc.verbose=nothing"] + list(args)
        pid, fd = pty.fork()
        if pid == 0:
            try:
                os.execve(argv[0], argv, self.t.env)
            finally:
                os._exit(99)
        out = b""
        while True:
            try:
                data = os.read(fd, 65536)
            except OSError:     # Linux: the other end is closed
                break
            if not data:
                break
            out += data
        os.close(fd)
        return os.WEXITSTATUS(os.waitpid(pid, 0)[1]), out.decode("utf-8")

    def test_info_is_paged(self):
        """info goes through the pager, by any of its names"""
        for args in (["1", "info"], ["1", "information"], ["1"]):
            code, out = self.on_terminal(*args)
            self.assertEqual(code, 0)
            self.assertIn("P:Description", out.replace("\x1b[0m", ""))
            self.assertEqual(out.count("Description"), 1)

    def test_report_is_paged(self):
        """pager.report is for reports, and not for info or other commands"""
        self.t.config("pager.info", "")
        self.t.config("pager.report", "sed s/^/P:/")
        self.assertIn("P:", self.on_terminal("list")[1])
        self.assertIn("P:", self.on_terminal()[1])      # default.command
        self.assertNotIn("P:", self.on_terminal("1", "info")[1])
        self.assertNotIn("P:", self.on_terminal("projects")[1])

    def test_not_when_captured_on_a_terminal(self):
        """A pseudo-terminal that isn't task's own only captures: no pager waits there"""
        ours, theirs = pty.openpty()
        subprocess.run([self.t.taskw, "rc:" + self.t.taskrc, "1", "info"], env=self.t.env,
                       stdin=subprocess.DEVNULL, stdout=theirs, stderr=subprocess.DEVNULL, timeout=20)
        out = os.read(ours, 65536).decode("utf-8")
        os.close(ours)
        os.close(theirs)
        self.assertIn("Description", out)
        self.assertNotIn("P:", out)

    def test_reports_are_not_with_info(self):
        """pager.info leaves reports alone"""
        code, out = self.on_terminal("list")
        self.assertIn("foo", out)
        self.assertNotIn("P:", out)

    def test_not_without_a_terminal(self):
        """Output to a pipe is unchanged"""
        code, out, err = self.t("1 info")
        self.assertIn("Description", out)
        self.assertNotIn("P:", out)

    def test_empty_is_off(self):
        """An override switches it off once"""
        code, out = self.on_terminal("rc.pager.info=", "1", "info")
        self.assertEqual(code, 0)
        self.assertIn("Description", out)
        self.assertNotIn("P:", out)

    def test_no_such_pager(self):
        """A pager that can't be run loses nothing"""
        code, out = self.on_terminal("rc.pager.info=no-such-pager-x", "1", "info")
        self.assertEqual(code, 0)
        self.assertIn("Description", out)

    def test_pager_left_early(self):
        """A pager that stops reading is no error, and the output isn't repeated"""
        code, out = self.on_terminal("rc.pager.info=head -c 0", "1", "info")
        self.assertEqual(code, 0)
        self.assertNotIn("Description", out)


if __name__ == "__main__":
    from simpletap import TAPTestRunner
    unittest.main(testRunner=TAPTestRunner())

# vim: ai sts=4 et sw=4 ft=python
