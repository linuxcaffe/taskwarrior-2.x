#!/usr/bin/env python3
# -*- coding: utf-8 -*-
###############################################################################
#
# Copyright 2026, D. J. Patterson.
#
# Permission is hereby granted, free of charge, to any person obtaining a copy
# of this software and associated documentation files (the "Software"), to deal
# in the Software without restriction, including without limitation the rights
# to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
# copies of the Software, and to permit persons to whom the Software is
# furnished to do so, subject to the following conditions:
#
# The above copyright notice and this permission notice shall be included
# in all copies or substantial portions of the Software.
#
# THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
# OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
# FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
# THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
# LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
# OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
# SOFTWARE.
#
# https://www.opensource.org/licenses/mit-license.php
#
###############################################################################

"""'task sync' picks gittw or the Taskserver. gittw is a stand-in here, which writes down how it
was called; HOME is a throwaway folder, so nothing can reach the real ~/.task."""

import os
import shutil
import sys
import tempfile
import unittest
# Ensure python finds the local simpletap module
sys.path.append(os.path.dirname(os.path.abspath(__file__)))

from basetest import Task, TestCase, Taskd, ServerTestCase

STAND_IN = """#!/bin/sh
if [ "$1" = --version ]; then echo "gittw 9.8.7"; exit 0; fi
{
  echo "called"
  for a in "$@"; do echo "arg=$a"; done
  echo "dir=$TW_TASK_DIR"
  echo "rc=$TASKRC"
  echo "data=$TASKDATA"
  echo "pid=$$"
} >> "$HOME/calls"
echo "gittw says hello"
echo "gittw warns" >&2
exit ${GITTW_EXIT:-0}
"""


class SyncCase(TestCase):
    def setUp(self):
        self.t = Task()
        self.home = os.path.realpath(tempfile.mkdtemp(prefix="sync_"))
        self.addCleanup(shutil.rmtree, self.home)
        self.t.env["HOME"] = self.home
        self.bin = os.path.join(self.home, "bin")
        os.mkdir(self.bin)
        # No gittw but ours, even where one is installed
        self.t.env["PATH"] = self.bin + ":/usr/bin:/bin"
        for name in ("TW_TASK_DIR", "GITTW_EXIT"):
            self.t.env.pop(name, None)
        self.data = os.path.realpath(self.t.datadir)

    def install(self, folder=None):
        folder = folder or self.bin
        os.makedirs(folder, exist_ok=True)
        path = os.path.join(folder, "gittw")
        with open(path, "w") as f:
            f.write(STAND_IN)
        os.chmod(path, 0o755)
        return path

    def repo(self, gittw=True):
        """The data folder as gittw sets it up; or a git repository of someone's own"""
        os.mkdir(os.path.join(self.data, ".git"))
        if gittw:
            with open(os.path.join(self.data, ".gitattributes"), "w") as f:
                f.write("*.creds filter=git-crypt\n# Taskwarrior data\npending.data merge=twdata\n"
                        "completed.data merge=twdata\n")

    def calls(self):
        try:
            with open(os.path.join(self.home, "calls")) as f:
                return f.read().splitlines()
        except FileNotFoundError:
            return []


class TestHandover(SyncCase):
    def setUp(self):
        super().setUp()
        self.install()
        self.repo()

    def test_runs_gittw_sync(self):
        """'task sync' runs 'gittw sync', and its messages come through"""
        code, out, err = self.t("sync")
        self.assertEqual(self.calls()[:2], ["called", "arg=sync"])
        self.assertEqual(out, "gittw says hello\n")
        self.assertIn("gittw warns", err)

    def test_the_right_folder(self):
        """gittw is told which data folder and which .taskrc are in use"""
        self.t("sync")
        self.assertIn("dir=" + self.data, self.calls())
        self.assertIn("data=" + self.data, self.calls())
        self.assertIn("rc=" + os.path.realpath(self.t.taskrc), self.calls())

    def test_folder_from_the_command_line(self):
        """rc.data.location wins over TASKDATA and over an inherited TW_TASK_DIR"""
        other = os.path.join(self.home, "other")
        shutil.copytree(self.data, other)
        self.t.env["TW_TASK_DIR"] = os.path.join(self.home, ".task")
        self.t(("rc.data.location=" + other, "sync"))
        self.assertIn("dir=" + other, self.calls())
        self.assertIn("data=" + other, self.calls())

    def test_folder_with_tilde_and_relative(self):
        """'~' and relative folders reach gittw as full paths"""
        shutil.copytree(self.data, os.path.join(self.home, "other"))
        self.t(("rc.data.location=~/other", "sync"))
        self.assertIn("dir=" + os.path.join(self.home, "other"), self.calls())
        os.remove(os.path.join(self.home, "calls"))
        relative = os.path.relpath(os.path.join(self.home, "other"))
        self.t(("rc.data.location=" + relative, "sync"))
        self.assertIn("dir=" + os.path.join(self.home, "other"), self.calls())

    def test_exit_code(self):
        """gittw's exit code is task's"""
        self.t.env["GITTW_EXIT"] = "7"
        code, out, err = self.t.runError("sync")
        self.assertEqual(code, 7)

    def test_message(self):
        """-m gives the commit a note, as one argument whatever is in it"""
        for given in (["-m", "before the trip"], ["--message", "before the trip"],
                      ["--message=before the trip"]):
            self.t(["sync"] + given)
            self.assertEqual(self.calls()[1:3], ["arg=sync", "arg=--message=before the trip"], given)
            os.remove(os.path.join(self.home, "calls"))

    def test_odd_messages(self):
        """A note that looks like a tag, an attribute, an option or a formula stays as typed"""
        for note in ("+home", "due:friday", "-m", "2 + 2", "it's \"quoted\"", "init", "(a or b)", "/a/b/"):
            self.t(["sync", "-m", note])
            self.assertEqual(self.calls()[2], "arg=--message=" + note)
            os.remove(os.path.join(self.home, "calls"))

    def test_message_missing(self):
        """-m without a note is an error"""
        code, out, err = self.t.runError("sync -m")
        self.assertIn("needs a note", err)
        self.assertEqual(self.calls(), [])

    def test_init(self):
        """'sync init' belongs to the Taskserver: say so, and do nothing"""
        for word in ("init", "initialize"):
            code, out, err = self.t.runError("sync " + word)
            self.assertIn("gittw init", err)
        self.assertEqual(self.calls(), [])

    def test_unknown_word(self):
        """A word that isn't understood stops it"""
        code, out, err = self.t.runError("sync now")
        self.assertIn("now", err)
        self.assertIn("gittw -h", err)
        self.assertEqual(self.calls(), [])

    def test_tasks_untouched(self):
        """task writes nothing to the data on the way"""
        self.t("add one")
        with open(os.path.join(self.data, "pending.data")) as f:
            before = f.read()
        self.t("sync")
        with open(os.path.join(self.data, "pending.data")) as f:
            self.assertEqual(before, f.read())

    def test_diag(self):
        """'task diag' shows the sync in use, with gittw's version and this station's name"""
        with open(os.path.join(self.data, "local.rc"), "w") as f:
            f.write("# mine\ngittw.device = lappy  # the laptop\n")
        code, out, err = self.t.diag()
        self.assertRegex(out, r"Sync: gittw 9\.8\.7, station lappy")


class TestChoice(SyncCase):
    def test_neither(self):
        """Nothing set up: name both ways"""
        code, out, err = self.t.runError("sync")
        self.assertIn("gittw init", err)
        self.assertIn("taskd.server", err)
        code, out, err = self.t.diag()
        self.assertRegex(out, r"Sync: Not set up")

    def test_server_wins(self):
        """With a server set, a failure doesn't fall back on gittw"""
        self.install()
        self.repo()
        self.t.config("taskd.server", "localhost:1")
        self.t.config("taskd.credentials", "a/b/c")
        code, out, err = self.t.runError("sync")
        self.assertRegex(err, "certificate|without GnuTLS")
        self.assertEqual(self.calls(), [])
        code, out, err = self.t.diag()
        self.assertRegex(out, r"Sync: Taskserver")

    def test_method_gittw(self):
        """sync.method=gittw, with a server set too"""
        self.install()
        self.repo()
        self.t.config("taskd.server", "localhost:1")
        self.t.config("sync.method", "gittw")
        self.t("sync")
        self.assertIn("arg=sync", self.calls())

    def test_method_taskd(self):
        """sync.method=taskd without a server says what's missing"""
        self.install()
        self.repo()
        self.t.config("sync.method", "taskd")
        code, out, err = self.t.runError("sync")
        self.assertRegex(err, "Taskserver is not configured|without GnuTLS")
        self.assertEqual(self.calls(), [])

    def test_method_bad(self):
        """Another sync.method is an error"""
        self.install()
        self.repo()
        self.t.config("sync.method", "dropbox")
        code, out, err = self.t.runError("sync")
        self.assertIn("dropbox", err)
        self.assertEqual(self.calls(), [])
        code, out, err = self.t.diag()
        self.assertIn("dropbox", out)

    def test_own_repository(self):
        """A git repository that isn't gittw's is left alone"""
        self.install()
        self.repo(gittw=False)
        code, out, err = self.t.runError("sync")
        self.assertIn("gittw setup", err)
        self.assertEqual(self.calls(), [])

    def test_no_repository(self):
        """sync.method=gittw without a repository in the folder itself: gittw could commit to one
        in a folder above"""
        self.install()
        self.t.config("sync.method", "gittw")
        code, out, err = self.t.runError("sync")
        self.assertIn("gittw init", err)
        self.assertEqual(self.calls(), [])

    def test_not_installed(self):
        """Set up, but gittw isn't here"""
        self.repo()
        code, out, err = self.t.runError("sync")
        self.assertIn("https://github.com/linuxcaffe/gittw", err)
        code, out, err = self.t.diag()
        self.assertRegex(out, r"Sync: gittw, not installed")

    def test_in_the_scripts_folder(self):
        """gittw is found in the data folder's scripts too, where tw installs it"""
        self.repo()
        self.install(os.path.join(self.data, "scripts"))
        self.t("sync")
        self.assertIn("arg=sync", self.calls())

    def test_setting_is_known(self):
        """'task show' knows sync.method"""
        self.t.config("sync.method", "gittw")
        code, out, err = self.t("show sync.method")
        self.assertIn("sync.method", out)
        self.assertNotIn("unrecognized", out + err)


class TestServer(ServerTestCase):
    """Against a real Taskserver; skipped without one"""
    @classmethod
    def setUpClass(cls):
        cls.taskd = Taskd()
        cls.taskd.start()

    def test_server_as_before(self):
        """Tasks travel by the server, both ways, though gittw is set up too; and when the server is
        gone, 'task sync' fails rather than turn to gittw"""
        one, two = Task(taskd=self.taskd), Task(taskd=self.taskd)
        home = tempfile.mkdtemp(prefix="sync_")
        self.addCleanup(shutil.rmtree, home)
        gittw = os.path.join(home, "gittw")
        with open(gittw, "w") as f:
            f.write("#!/bin/sh\ntouch \"$HOME/called\"\n")
        os.chmod(gittw, 0o755)
        for t in (one, two):
            t.env["HOME"] = home
            t.env["PATH"] = home + ":" + t.env["PATH"]
            os.mkdir(os.path.join(t.datadir, ".git"))
            with open(os.path.join(t.datadir, ".gitattributes"), "w") as f:
                f.write("pending.data merge=twdata\n")

        one("add from one")
        one("sync init", input="y\n")
        two("sync")
        two("add from two r:1w due:tomorrow")
        two("1 modify +seen")
        two("sync")
        one("sync")
        strip = lambda t: sorted(({k: v for k, v in x.items() if k not in ("id", "urgency")} for x in t.export()),
                                 key=lambda x: x["uuid"])
        self.assertEqual(strip(one), strip(two))
        self.assertEqual(len(strip(one)), 3)

        one("add later")
        self.taskd.stop()
        code, out, err = one.runError("sync")
        self.assertIn("Could not connect to the Taskserver", err)
        self.assertFalse(os.path.exists(os.path.join(home, "called")))


if __name__ == "__main__":
    from simpletap import TAPTestRunner
    unittest.main(testRunner=TAPTestRunner())

# vim: ai sts=4 et sw=4 ft=python
