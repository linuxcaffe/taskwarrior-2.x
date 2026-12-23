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
###############################################################################

# 'convert' makes a series of the older recurrence (recur, mask, parent) one with 'r'.

import sys
import json
import os
import unittest
# Ensure python finds the local simpletap module
sys.path.append(os.path.dirname(os.path.abspath(__file__)))

from basetest import Task, TestCase

OLDER = "rc.recurrence.rules=0 "


class TestConvert(TestCase):
    def setUp(self):
        self.t = Task()
        self.t.env["TZ"] = "America/Toronto"

    def data(self, *filt):
        """As stored: nothing is made by reading"""
        code, out, err = self.t(("rc.recurrence.rules=0", "rc.recurrence=0") + filt + ("export",))
        return json.loads(out)

    def template(self):
        [task] = self.data("status:recurring")
        return task

    def instances(self):
        return self.data("rtemplate.any:", "status.not:completed", "status.not:deleted")

    def older(self, args, made=1):
        """A series as Taskwarrior 2.6 has it, with so many instances"""
        self.t(OLDER + "add " + args)
        self.t(OLDER + "rc.recurrence.limit={0} all".format(made))

    def convert(self, filt="status:recurring", answer="y\n", run=None):
        code, out, err = (run or self.t)(filt + " rc.confirmation=1 convert", input=answer)
        return out + err

    def test_one_series(self):
        self.older("pro:Home foo due:2030-01-31 recur:monthly wait:due-5d")
        [child] = self.data("parent.any:")
        text = self.convert()
        self.assertIn("becomes r:monthly, from Thu 2030-01-31, rwait:due-5d", text)
        self.assertIn("Task 2 is its #1, due Thu 2030-01-31.", text)
        self.assertIn("The next is #2, due Thu 2030-02-28.", text)
        self.assertIn("Converted 1 recurring task.", text)

        task = self.template()
        self.assertEqual({k: task.get(k) for k in ("r", "type", "ranchor", "rlast", "rwait", "due", "project")},
                         {"r": "monthly", "type": "period", "ranchor": "due", "rlast": "1", "rwait": "due-5d",
                          "due": "20300131T050000Z", "project": "Home"})
        [now] = self.instances()
        for name in ("recur", "mask", "imask", "parent", "rtype", "wait"):
            self.assertNotIn(name, task)
        for name in ("recur", "mask", "imask", "parent", "rtype"):
            self.assertNotIn(name, now)
        self.assertEqual((now["uuid"], now["due"], now["wait"], now["rindex"], now["rtemplate"]),
                         (child["uuid"], child["due"], child["wait"], "1", task["uuid"]))

        # It goes on
        self.t("rtemplate.any: done")
        [now] = self.instances()
        self.assertEqual((now["rindex"], now["due"], now["wait"]), ("2", "20300228T050000Z", "20300223T050000Z"))
        self.assertEqual(len(self.data()), 3)

    def test_older_open_ones_become_ordinary(self):
        self.older("foo due:2030-01-07 recur:weekly", made=4)
        text = self.convert()
        self.assertIn("is its #4", text)
        self.assertIn("3 older ones are open, and become ordinary tasks: 2, 3, 4", text)
        [now] = self.instances()
        self.assertEqual((now["rindex"], self.template()["rlast"]), ("4", "4"))
        plain = [t for t in self.data("status:pending") if "rtemplate" not in t]
        self.assertEqual(len(plain), 3)
        for task in plain:
            for name in ("recur", "imask", "parent", "rtype"):
                self.assertNotIn(name, task)

        # They have no part in the series
        self.t("rtemplate.none: status:pending done", input="all\n")
        self.assertEqual(self.template()["rlast"], "4")
        self.t("rtemplate.any: done")
        self.assertEqual([t["rindex"] for t in self.instances()], ["5"])

    def test_finished_ones_stay(self):
        self.older("foo due:2030-01-07 recur:weekly", made=3)
        self.t(OLDER + "2 done")
        self.t(OLDER + "3 delete", input="y\nn\n")
        before = self.data("(status:completed or status:deleted)")
        self.convert()
        self.assertEqual(self.data("(status:completed or status:deleted)"), before)
        self.assertEqual([t["rindex"] for t in self.instances()], ["3"])

        # Changing one doesn't give the template a mask
        self.t("rc.recurrence.confirmation=0 +COMPLETED modify +late")
        self.assertNotIn("mask", self.template())

    def test_the_latest_is_done_and_an_older_one_is_open(self):
        self.older("foo due:2030-01-07 recur:weekly", made=2)
        self.t(OLDER + "3 done")
        text = self.convert()
        self.assertIn("#3 will be made now, due Mon 2030-01-21", text)
        self.assertIn("1 older one is open, and becomes an ordinary task: 2", text)
        [now] = self.instances()
        self.assertEqual((now["rindex"], now["due"]), ("3", "20300121T050000Z"))

    def test_none_made_yet(self):
        self.t(OLDER + "add foo due:2030-01-07 recur:weekly")
        self.assertIn("#1 will be made now", self.convert())
        self.assertEqual([t["due"] for t in self.instances()], ["20300107T050000Z"])

    def test_until_is_the_end_of_the_series(self):
        self.older("foo due:2030-01-07 recur:weekly until:2030-01-20")
        self.assertIn("rend:2030-01-20", self.convert())
        self.assertEqual(self.template()["rend"], "20300120T050000Z")
        self.assertNotIn("runtil", self.template())
        self.t("rtemplate.any: done")
        self.assertEqual([t["rindex"] for t in self.instances()], ["2"])
        code, out, err = self.t("rtemplate.any: +PENDING done")
        self.assertIn("has ended", err)
        self.assertEqual(self.instances(), [])

    def test_scheduled_and_someday(self):
        self.older("foo due:2030-01-07 scheduled:due-2d wait:someday recur:weekly")
        self.convert()
        self.assertEqual((self.template()["rscheduled"], self.template()["rwait"]), ("due-2d", "someday"))

    def test_words(self):
        """What the older recurrence calls a month is 30 days: the preview has both dates"""
        self.older("foo due:2030-01-31 recur:1mo")
        text = self.convert()
        self.assertIn("due Thu 2030-02-28 (it would have been Sat 2030-03-02)", text)
        self.assertEqual(self.template()["r"], "1mo")

    def test_a_date_that_does_not_suit_the_rule(self):
        self.older("foo due:2030-01-05 recur:weekdays")          # A Saturday
        text = self.convert()
        self.assertIn("The next is #2, due Tue 2030-01-08 (it would have been Mon 2030-01-07)", text)

    def test_left_as_it_is(self):
        """What can't be converted goes on as it was"""
        self.older("good due:2030-01-07 recur:weekly")
        self.older("ended due:2020-01-07 recur:yearly until:2020-02-01")
        self.t(OLDER + "desc:ended status:pending done", input="all\n")
        before = {t["uuid"]: t for t in self.data("desc:ended")}
        text = self.convert()
        self.assertIn("is left as it is: it has ended (Sat 2020-02-01)", text)
        self.assertIn("1 was left as it is.", text)
        self.assertEqual({t["uuid"]: t for t in self.data("desc:ended")}, before)
        self.assertEqual(len(self.instances()), 1)

    def test_an_attribute_of_the_users_own(self):
        self.t.config("uda.r.type", "numeric")
        self.older("foo due:2030-01-07 recur:weekly r:5")
        before = self.data()
        self.assertIn("it would need 'r', which is in use already", self.convert(run=self.t.runError))
        self.assertEqual(self.data(), before)

    def test_type_of_the_users_own(self):
        self.t.config("uda.type.type", "string")
        self.older("foo due:2030-01-07 recur:weekly type:bug")
        self.convert()
        self.assertEqual((self.template()["type"], self.template()["r"]), ("bug", "weekly"))
        self.t("rtemplate.any: done")
        self.assertEqual([(t["type"], t["rindex"]) for t in self.instances()], [("bug", "2")])

    def test_preview_changes_nothing(self):
        self.older("one due:2030-01-07 recur:weekly", made=2)
        self.older("two due:2030-01-07 recur:monthly")
        before = self.data()
        code, out, err = self.t.runError("rc.confirmation=1 convert", input="quit\n")
        self.assertIn("'one', recur:weekly", out)
        self.assertIn("'two', recur:monthly", out)
        self.assertEqual(self.data(), before)

        code, out, err = self.t("rc.confirmation=1 convert", input="no\nyes\n")
        self.assertIn("Converted 1 recurring task.", out)
        self.assertEqual([t["description"] for t in self.data("status:recurring", "r.any:")], ["two"])

    def test_without_questions_it_takes_a_filter(self):
        self.older("foo due:2030-01-07 recur:weekly")
        self.t.runError("rc.confirmation=0 convert")
        self.assertIn("recur", self.template())
        self.t("1 rc.confirmation=0 convert")
        self.assertIn("r", self.template())

    def test_an_instance_stands_for_its_series(self):
        self.older("foo due:2030-01-07 recur:weekly")
        self.convert("2")
        self.assertEqual(self.template()["r"], "weekly")

    def test_nothing_to_convert(self):
        self.t("add foo r:1w due:2030-01-07")
        self.t("add bar")
        before = self.data()
        code, out, err = self.t.runError("rc.confirmation=1 convert")
        self.assertIn("No tasks that recur the older way", err)
        self.assertEqual(self.data(), before)

    def test_one_undo_for_each_series(self):
        self.older("one due:2030-01-07 recur:weekly wait:due-1d", made=3)
        self.older("two due:2030-01-07 recur:monthly")
        self.t(OLDER + "desc:two status:pending done")
        self.older("three due:2030-01-07 recur:daily")
        start = self.data()
        states = [start]
        for name in ("one", "two", "three"):
            self.convert("status:recurring desc:" + name)
            states.append(self.data())
        for state in reversed(states[:-1]):
            self.t("undo", input="y\n")
            self.assertEqual(self.data(), state)

        # The same if one command converted them all
        self.convert("status:recurring", "all\n")
        for _ in range(3):
            self.t("undo", input="y\n")
        self.assertEqual(self.data(), start)

        # And after that, it recurs as before
        self.t(OLDER + "rc.recurrence.limit=4 all")
        self.assertEqual(len(self.data("desc:one", "parent.any:")), 4)

    def test_undo_what_came_after(self):
        """The first undo is for the next instance only"""
        self.older("foo due:2030-01-07 recur:weekly")
        self.convert()
        converted = self.data()
        self.t("rtemplate.any: done")
        self.t("undo", input="y\n")
        self.assertEqual(self.data(), converted)

    def test_not_with_an_older_hook(self):
        self.t.activate_hooks()
        self.older("foo due:2030-01-07 recur:weekly")
        self.t.hooks.add("on-exit_recurrence.py", "#!/bin/sh\nexit 0\n")
        code, out, err = self.t.runError("1 convert")
        self.assertIn("Update it first", err)
        self.assertIn("recur", self.template())

    def test_the_way_is_shown(self):
        self.older("foo due:2030-01-07 recur:weekly")
        code, out, err = self.t.runError("1 modify r:1w")
        self.assertIn("task 1 convert", err)


if __name__ == "__main__":
    from simpletap import TAPTestRunner
    unittest.main(testRunner=TAPTestRunner())

# vim: ai sts=4 et sw=4 ft=python
