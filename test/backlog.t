#!/usr/bin/env python3
# -*- coding: utf-8 -*-
###############################################################################
#
# Copyright 2006 - 2021, Tomas Babej, Paul Beckingham, Federico Hernandez.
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

import sys
import os
import unittest

# Ensure python finds the local simpletap module
sys.path.append(os.path.dirname(os.path.abspath(__file__)))

from basetest import Task, TestCase, Taskd, ServerTestCase


class Test1510(TestCase):
    def setUp(self):
        self.t = Task()
        self.t.config("taskd.server", "localhost:1")

    def assertNoEmptyValueInBacklog(self, attribute_name):
        backlog_path = os.path.join(self.t.datadir, 'backlog.data')
        with open(backlog_path) as backlog:
            empty_value = '"%s":""' % attribute_name
            self.assertFalse(any(empty_value in line
                                 for line in backlog.readlines()))

    def test_no_empty_value_for_deleted_due_in_backlog(self):
        """
        1510: Make sure deleted due attribute does not get into
        backlog.data with empty string value
        """

        self.t('add test due:2015-05-05')
        self.t('1 mod due:')
        self.assertNoEmptyValueInBacklog('due')

    def test_no_empty_value_for_empty_priority_in_backlog(self):
        """
        1510: Make sure empty priority attribute does not get into
        backlog.data with empty string value
        """

        self.t('add test pri:""')
        self.t("add test2 pri:''")
        self.t("add test3 pri:")
        self.t("add test4 pri:H")
        self.assertNoEmptyValueInBacklog('priority')

    def test_no_empty_value_for_empty_project_in_backlog(self):
        """
        1510: Make sure empty project attribute does not get into
        backlog.data with empty string value
        """

        self.t('add test project:""')
        self.t("add test2 project:''")
        self.t("add test3 project:")
        self.t("add test4 project:random")
        self.assertNoEmptyValueInBacklog('project')


class TestBacklogOnlyForAServer(TestCase):
    """backlog.data holds the changes that a Taskserver doesn't have yet. Without one it grew for ever."""
    KEY = "00cd2755-a25d-4742-83af-0ba85daf499a\n"

    def setUp(self):
        self.t = Task()
        self.t.config("confirmation", "off")
        self.path = os.path.join(self.t.datadir, "backlog.data")

    def lines(self):
        if not os.path.exists(self.path):
            return []
        with open(self.path) as f:
            return f.read().splitlines()

    def descriptions(self):
        return sorted(t["description"] for t in self.t.export() if t["status"] != "deleted")

    def test_no_server(self):
        """Without a server nothing is recorded, whatever the command"""
        self.t("add one")
        self.t("add two r:1w due:tomorrow")
        self.t("1 modify +x")
        self.t("1 done")
        self.t("log three")
        self.t("undo")
        self.t("import -", input='{"description":"four","status":"pending"}')
        self.assertEqual(self.lines(), [])

    def test_undo_without_server(self):
        """undo works without a backlog: of an add, a modify, a done and a log"""
        self.t("add one")
        self.t("1 modify two")
        self.t("undo")
        self.assertEqual(self.descriptions(), ["one"])
        self.t("1 done")
        self.t("undo")
        self.assertEqual(self.t.export()[0]["status"], "pending")
        self.t("log three")
        self.t("undo")
        self.assertEqual(self.descriptions(), ["one"])
        self.t("undo")
        self.assertEqual(self.t.export(), [])
        self.assertEqual(self.lines(), [])

    def test_with_server(self):
        """With a server set each change is recorded, as before"""
        self.t.config("taskd.server", "localhost:1")
        self.t("add one")
        self.t("1 modify +x")
        self.assertEqual(len(self.lines()), 2)
        self.t("undo")
        self.assertEqual(len(self.lines()), 3)

    def test_synced_before(self):
        """A folder that has synced with a server goes on recording when the setting is gone: if it
        comes back, those changes must still get there"""
        with open(self.path, "w") as f:
            f.write(self.KEY)
        self.t("add one")
        self.assertEqual(len(self.lines()), 2)
        self.assertEqual(self.lines()[0] + "\n", self.KEY)
        code, out, err = self.t.diag()
        self.assertRegex(out, r"Backlog: 1 change\b.*Taskserver")

    def test_file_from_before(self):
        """A backlog that never met a server is left as it is"""
        with open(self.path, "w") as f:
            f.write('{"description":"old","uuid":"a0000000-0000-0000-0000-000000000001"}\n')
        self.t("add one")
        self.t("undo")
        self.assertEqual(len(self.lines()), 1)

    def test_undo_after_server_is_set(self):
        """A change from before the server was set was never synced, so it can be undone"""
        self.t("add one")
        self.t("1 modify two")
        self.t.config("taskd.server", "localhost:1")
        self.t("undo")
        self.assertEqual(self.descriptions(), ["one"])

    def test_undo_of_synced(self):
        """What the server has can't be undone, as before"""
        self.t.config("taskd.server", "localhost:1")
        self.t("add one")
        with open(self.path, "w") as f:
            f.write(self.KEY)
        code, out, err = self.t.runError("undo")
        self.assertIn("already synced", err)


class TestFirstSync(ServerTestCase):
    """Against a real Taskserver; skipped without one"""
    @classmethod
    def setUpClass(cls):
        cls.taskd = Taskd()
        cls.taskd.start()

    def plain(self, t):
        return sorted(({k: v for k, v in x.items() if k not in ("id", "urgency")} for x in t.export()),
                      key=lambda x: x["uuid"])

    def test_first_sync_sends_everything(self):
        """Tasks from before the server was set reach it on the first sync, without 'init', and
        merge with those of another client"""
        one, two = Task(), Task()
        one("add from one r:1w due:tomorrow")
        one("log finished")
        two("add from two")
        two("1 modify +x")
        for t in (one, two):
            t.bind_taskd_server(self.taskd)
        code, out, err = one("_get tw.syncneeded")
        self.assertEqual(out.strip(), "1")
        for t in (one, two, one):
            t("sync")
        self.assertEqual(len(self.plain(one)), 4)
        self.assertEqual(self.plain(one), self.plain(two))
        code, out, err = one("_get tw.syncneeded")
        self.assertEqual(out.strip(), "0")

        # 'init' too works without a backlog.data
        three = Task()
        three("add from three")
        three.bind_taskd_server(self.taskd)
        three.set_taskd_user(self.taskd.create_user(org="other"))
        three("sync init", input="y\n")
        three("sync")
        self.assertEqual(len(self.plain(three)), 1)

        # From then on only the changes
        one("add later")
        code, out, err = one("sync")
        self.assertIn("1 changes uploaded", err)

        # The setting goes away for a while, and comes back
        one.config("taskd.server", "")
        one("add in between")
        one.bind_taskd_server(self.taskd)
        one("sync")
        two("sync")
        self.assertEqual(self.plain(one), self.plain(two))
        self.assertEqual(len(self.plain(two)), 6)


if __name__ == "__main__":
    from simpletap import TAPTestRunner
    unittest.main(testRunner=TAPTestRunner())

# vim: ai sts=4 et sw=4 ft=python
