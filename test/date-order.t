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

import json
import os
import sys
import unittest

# Ensure python finds the local simpletap module
sys.path.append(os.path.dirname(os.path.abspath(__file__)))

from basetest import Task, TestCase


class DateOrder(TestCase):
    def setUp(self):
        self.t = Task()

    def tasks(self):
        return self.t.export()

    def refused(self, command, *words):
        """The command fails, names both dates, and changes nothing"""
        before = self.tasks()
        code, out, err = self.t.runError(command)
        self.assertEqual(code, 2)
        for word in words:
            self.assertIn(word, err)
        self.assertNotIn("Warning", err)
        self.assertEqual(self.tasks(), before)
        return err


class TestAdd(DateOrder):
    def test_errors(self):
        """add refuses a wait after, or an until before, any other date"""
        for dates, first, second in (("wait:2037-02-02 due:2037-02-01", "'wait'", "'due'"),
                                     ("wait:2037-02-02 scheduled:2037-02-01", "'wait'", "'scheduled'"),
                                     ("wait:2037-02-02 until:2037-02-01", "'wait'", "'until'"),
                                     ("until:2037-02-01 due:2037-02-02", "'due'", "'until'"),
                                     ("until:2037-02-01 scheduled:2037-02-02", "'scheduled'", "'until'")):
            err = self.refused("add foo " + dates, first, second, "2037-02-01", "2037-02-02")
            self.assertIn("The task was not added", err)
            self.assertEqual("wait:someday" in err, "wait:" in dates)

    def test_allowed(self):
        """Dates in order, or equal, say nothing"""
        for dates in ("wait:2037-02-01 scheduled:2037-02-02 due:2037-02-03 until:2037-02-04",
                      "wait:2037-02-01 scheduled:2037-02-01 due:2037-02-01 until:2037-02-01"):
            code, out, err = self.t("add foo " + dates)
            self.assertNotIn("date", err.replace("dateformat", ""))
        self.assertEqual(len(self.tasks()), 2)

    def test_scheduled_after_due_warns(self):
        """scheduled after due is odd, but allowed"""
        code, out, err = self.t("add foo scheduled:2037-02-02 due:2037-02-01")
        self.assertIn("Warning: Task 1's 'scheduled' date (2037-02-02 00:00:00) is after its 'due' date (2037-02-01 00:00:00).", err)
        self.assertEqual(len(self.tasks()), 1)

    def test_warning_names_each_task(self):
        """Several tasks in one command each get their own warning; a finished one goes by UUID"""
        self.t("add one due:2037-02-01")
        self.t("add two due:2037-02-02")
        code, out, err = self.t("rc.bulk=0 rc.confirmation=0 1,2 modify scheduled:2037-02-03")
        self.assertIn("Warning: Task 1's 'scheduled'", err)
        self.assertIn("Warning: Task 2's 'scheduled'", err)
        uuid = self.tasks()[0]["uuid"]
        self.t("1 done")
        self.t("all")       # it loses its ID
        code, out, err = self.t(uuid + " modify +tag")
        self.assertIn("Warning: Task " + uuid[:8] + "'s 'scheduled'", err)

    def test_someday(self):
        """wait:someday, or later, parks a task whatever its other dates"""
        for day in ("someday", "later"):
            code, out, err = self.t("add foo wait:%s scheduled:2037-02-01 due:2037-02-02 until:2037-02-03" % day)
            self.assertNotIn("Warning", err)
        self.assertEqual(len(self.tasks()), 2)

    def test_until_in_the_past(self):
        """An until that has passed would delete the task at once"""
        for until in ("2020-01-01", "yesterday", "today", "now-1h"):
            err = self.refused("add foo until:" + until, "The task was not added: its 'until' date", "is in the past")
        self.t("add foo until:tomorrow")
        self.t("add bar until:now+1h")
        self.refused("1 modify until:yesterday", "Nothing was changed: task 1's 'until' date", "is in the past")

    def test_until_in_the_past_allowed(self):
        """... but it's where a recurring task ended, and means nothing to a finished one"""
        self.t("add foo due:2010-01-01 recur:annual until:2015-01-01")
        self.t("log bar until:yesterday")
        self.assertIn("completed", [t["status"] for t in self.tasks()])

    def test_default_due(self):
        """default.due counts"""
        self.t.config("default.due", "2037-02-01")
        code, out, err = self.t.runError("add foo wait:2037-02-02")
        self.assertIn("The task was not added", err)
        self.assertEqual(self.tasks(), [])


class TestModify(DateOrder):
    def bad(self, **dates):
        """A task as 2.6 may have left it"""
        task = dict(description="old", status="pending", uuid="00000000-0000-0000-0000-000000000001",
                    entry="20261201T000000Z", wait="20370202T120000Z", due="20370201T120000Z", **dates)
        code, out, err = self.t("import -", input=json.dumps([task]))
        return err

    def test_errors(self):
        """modify refuses the same, and names the task"""
        self.t("add foo due:2037-02-10 wait:2037-02-01")
        self.assertIn("Nothing was changed: task 1", self.refused("1 modify wait:2037-02-11", "'wait'", "'due'"))
        self.refused("1 modify due:2037-01-31", "'wait'", "'due'")
        self.refused("1 modify until:2037-02-09", "'due'", "'until'")
        self.refused("1 modify until:2037-01-31", "'until'")
        self.refused("1 modify scheduled:2037-01-31", "'wait'", "'scheduled'")

    def test_moving_or_removing_both(self):
        """The order is that of the result, not of the arguments"""
        self.t("add foo due:2037-02-10 wait:2037-02-01")
        self.t("1 modify wait:2037-03-01 due:2037-03-10")
        self.t("1 modify due: wait:2037-04-01")
        self.assertNotIn("due", self.tasks()[0])

    def test_all_or_nothing(self):
        """One refusal among several tasks changes none of them"""
        self.t("add one due:2037-02-10")
        self.t("add two due:2037-02-05")
        self.refused("rc.bulk=0 rc.confirmation=0 1,2 modify wait:2037-02-07", "task 2", "'wait'")

    def test_import_warns(self):
        """import keeps a bad order, with a warning"""
        err = self.bad(until="20370115T000000Z")
        for a, b in (("wait", "due"), ("wait", "until"), ("due", "until")):
            self.assertRegex(err, r"Warning: Task 1's '%s' date \(.*\) is after its '%s' date" % (a, b))
        self.assertEqual(self.tasks()[0]["until"], "20370115T000000Z")

    def test_existing_order_is_no_obstacle(self):
        """A task with a bad order can be changed in every other way"""
        self.bad()
        self.t("1 modify +tag project:home renamed")
        self.t("1 modify wait:" + "2037-02-02T12:00:00Z")
        self.t("1 modify until:2037-03-01")
        self.t("1 annotate note")
        self.t("1 start")
        self.t("1 duplicate")
        self.t("1 modify wait:someday")
        self.t("1 modify wait:2037-01-15")
        self.t("1 done")
        self.assertEqual(sorted(t["status"] for t in self.tasks()), ["completed", "pending"])

    def test_existing_order_new_date(self):
        """... but not by another bad date"""
        self.bad()
        self.refused("1 modify wait:2037-02-05", "'wait'", "'due'")
        self.refused("1 modify until:2037-01-05", "'until'")


class TestRecurrence(DateOrder):
    def test_builtin_recurrence(self):
        """A recurring task's instances appear, even from a template with a bad order"""
        self.t("add foo due:tomorrow recur:weekly wait:due-2d until:due+60d")
        self.assertTrue(any(t["status"] != "recurring" for t in self.recurred()))

        self.t = Task()
        self.t("import -", input=json.dumps([dict(description="old", status="recurring", recur="weekly",
               uuid="00000000-0000-0000-0000-000000000001", entry="20261201T000000Z",
               due="20261201T000000Z", wait="20261203T000000Z", rtype="periodic")]))
        self.assertTrue(any(t["status"] != "recurring" for t in self.recurred()))

    def recurred(self):
        self.t.runSuccess("rc.report.all.filter= all")
        return self.tasks()


HOOK = """#!/usr/bin/env python3
import json, sys
lines = sys.stdin.read().splitlines()
task = json.loads(lines[-1])
open(%r, "a").write("ran\\n")
%s
print(json.dumps(task))
"""


class TestHooks(DateOrder):
    def hook(self, code):
        self.t.activate_hooks()
        self.ran = os.path.join(self.t.datadir, "ran")
        for event in ("on-add", "on-modify"):
            self.t.hooks.add(event, HOOK % (self.ran, code))

    # What the time-defaults hook does: a date without a time gets one
    TIMES = """
import datetime
for name, h, m in (("until", 23, 59), ("wait", 6, 0), ("due", 21, 0)):
    if name in task:
        d = datetime.datetime.strptime(task[name], "%Y%m%dT%H%M%SZ").replace(tzinfo=datetime.timezone.utc).astimezone()
        if (d.hour, d.minute, d.second) == (0, 0, 0):
            task[name] = d.replace(hour=h, minute=m).astimezone(datetime.timezone.utc).strftime("%Y%m%dT%H%M%SZ")
"""

    def test_hook_gives_a_time(self):
        """until:<day> with due:<day>T15:00 is fine when a hook puts until at the end of the day"""
        self.hook(self.TIMES)
        code, out, err = self.t("add foo due:2037-02-01T15:00 until:2037-02-01")
        self.assertNotIn("Warning", err)
        self.t("add bar due:2037-02-02")
        code, out, err = self.t("2 modify wait:2037-02-02T10:00 due:2037-02-02")
        self.assertNotIn("Warning", err)
        self.assertEqual(len(self.tasks()), 2)

    def test_until_today_with_such_a_hook(self):
        """until:today is midnight, unless a hook puts it at the end of the day"""
        self.hook(self.TIMES)
        self.t("add foo until:today")
        self.assertEqual(len(self.tasks()), 1)
        self.refused("add foo until:yesterday", "is in the past")

    def test_same_day_without_such_a_hook(self):
        """... and refused when nothing does: it would expire before it's due"""
        self.refused("add foo due:2037-02-01T15:00 until:2037-02-01", "'due'", "'until'")
        self.hook("")
        self.refused("add foo due:2037-02-01T15:00 until:2037-02-01", "'due'", "'until'")

    def test_a_series_that_began_in_the_past(self):
        """A hook for recurrence may store an until as an offset"""
        dates = "due:2020-01-01 until:2020-01-02"
        self.refused("add foo " + dates, "is in the past")
        self.hook("task.pop('until', None)")
        self.t("add foo " + dates)
        self.assertEqual(len(self.tasks()), 1)

    def test_refused_before_the_hooks(self):
        """Hooks don't see a task that is refused"""
        self.hook("")
        self.refused("add foo due:2037-02-01 wait:2037-02-02", "'wait'", "'due'")
        self.refused("add foo until:yesterday", "is in the past")
        self.assertFalse(os.path.exists(self.ran))

    def test_the_hook_did_it(self):
        """A bad order that only a hook made is a warning, not an error"""
        self.hook("task['wait'] = '20370301T000000Z'")
        code, out, err = self.t("add foo due:2037-02-01")
        self.assertRegex(err, r"Warning: Task 1's 'wait' date \(.*\) is after its 'due' date")
        code, out, err = self.t("1 modify +tag")
        self.assertRegex(err, r"Warning: Task 1's 'wait' date \(.*\) is after its 'due' date")
        self.assertEqual(len(self.tasks()), 1)


if __name__ == "__main__":
    from simpletap import TAPTestRunner
    unittest.main(testRunner=TAPTestRunner())

# vim: ai sts=4 et sw=4 ft=python
