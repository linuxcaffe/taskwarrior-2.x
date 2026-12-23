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

# Recurrence by the rules of 'r'.  The dates that rules give are tested in recur_rule.t; the
# behaviour that it shares with the recurrence-overhaul hook, by that hook's own tests (in its
# repository, with RECURRENCE_BUILTIN=1).  This is what only Taskwarrior does.

import sys
import json
import os
import unittest
import uuid
# Ensure python finds the local simpletap module
sys.path.append(os.path.dirname(os.path.abspath(__file__)))

from basetest import Task, TestCase


class RulesTestCase(TestCase):
    def setUp(self):
        """Executed before each test in the class"""
        self.t = Task()
        self.t.env["TZ"] = "America/Toronto"

    def data(self, *filt):
        """The tasks as stored: with recurrence off, reading makes nothing"""
        code, out, err = self.t(("rc.recurrence.rules=0",) + filt + ("export",))
        return json.loads(out)

    def template(self):
        [task] = self.data("status:recurring")
        return task

    def open(self):
        return sorted(self.data("rtemplate.any:", "status.not:completed", "status.not:deleted"),
                      key=lambda t: int(t["rindex"]))

    def instance(self):
        [task] = self.open()
        return task

    def put(self, *tasks):
        """Imports with recurrence off: data as another version may have left it"""
        self.t("rc.recurrence.rules=0 import -", input=json.dumps(tasks))


class TestInstances(RulesTestCase):
    def test_uuid(self):
        """The UUID of an instance follows from the template's and the number"""
        self.t("add foo r:1w due:2030-01-07")
        parent = uuid.UUID(self.template()["uuid"])
        for index in ("1", "2", "3"):
            self.assertEqual(self.instance()["uuid"], str(uuid.uuid5(parent, index)))
            self.t("rtemplate.any: +PENDING done")

    def test_uuid_number_used_again(self):
        """A number that is used again gets another UUID, and the finished task stays"""
        self.t("add foo r:1w due:2030-01-07")
        parent = uuid.UUID(self.template()["uuid"])
        self.t("rtemplate.any: +PENDING done")
        self.t("rtemplate.any: +PENDING done")
        self.t("status:recurring modify due:2030-06-03")        # #3 is #1 now
        self.t("rtemplate.any: +PENDING done")
        self.assertEqual(self.instance()["rindex"], "2")
        self.assertEqual(self.instance()["uuid"], str(uuid.uuid5(parent, "2.2")))
        self.assertEqual(len(self.data("status:completed")), 3)

    def test_two_machines_make_the_same_instance(self):
        self.t("add foo r:1w due:2030-01-07")
        everything = self.data()
        self.t("rtemplate.any: +PENDING done")
        here = self.instance()

        other = Task()
        other.env["TZ"] = "America/Toronto"
        other("rc.recurrence.rules=0 import -", input=json.dumps(everything))
        other("rtemplate.any: +PENDING done")
        code, out, err = other("rtemplate.any: +PENDING export")
        [there] = json.loads(out)
        self.assertEqual((here["uuid"], here["due"]), (there["uuid"], there["due"]))

    def test_everything_is_copied(self):
        self.t.config("uda.size.type", "numeric")
        self.t("add other")
        self.t("add foo r:1w due:2030-01-07 project:P +a +b priority:H size:3 depends:1")
        self.t("status:recurring annotate note")
        self.t("rtemplate.any: +PENDING done")
        task = self.instance()
        self.assertEqual((task["project"], task["priority"], task["size"]), ("P", "H", 3))
        self.assertEqual(sorted(task["tags"]), ["a", "b"])
        self.assertEqual([a["description"] for a in task["annotations"]], ["note"])
        self.assertEqual(len(task["depends"]), 1)
        for name in ("r", "type", "ranchor", "rlast"):
            self.assertNotIn(name, task)

    def test_recurring_report(self):
        """Templates with their instances, also those that wait, and the older kind"""
        self.t("add rent r:1mo due:2030-01-31 wait:due-5d")
        self.t("add ferns r:3d type:chain due:2030-01-02")
        self.t("rc.recurrence.rules=0 add older recur:weekly due:2030-01-07 wait:due-1d")
        self.t("add plain")
        code, out, err = self.t("recurring")
        self.assertRegex(out, r"1 +1 .*period +1mo +rent")
        self.assertRegex(out, r"2 R 1 .* 1mo +rent")
        self.assertRegex(out, r"3 +1 .*chain +3d +ferns")
        self.assertRegex(out, r"4 R 1 .* 3d +ferns")
        self.assertRegex(out, r"P7D +older(.|\n)*P7D +older")
        self.assertIn("due-5d", out)
        self.assertNotIn("plain", out)

    def test_numbers_with_decimals(self):
        """rindex and rlast were numeric once, in recurrence-overhaul, and stored like 2.000000"""
        parent = str(uuid.uuid4())
        self.put({"description": "foo", "status": "recurring", "uuid": parent, "entry": "20260101T000000Z", "r": "1w",
                  "type": "period", "ranchor": "due", "rlast": "2.000000", "due": "20300107T050000Z"},
                 {"description": "foo", "status": "pending", "uuid": str(uuid.uuid4()), "entry": "20260101T000000Z",
                  "rtemplate": parent, "rindex": "2.000000", "due": "20300114T050000Z"})
        self.t("rtemplate.any: done")
        self.assertEqual((self.instance()["rindex"], self.instance()["due"]), ("3", "20300121T050000Z"))
        self.assertEqual(self.template()["rlast"], "3")

    def test_no_attributes_of_the_older_recurrence(self):
        self.t("add foo r:1w due:2030-01-07")
        for task in self.data():
            for name in ("rtype", "recur", "mask", "imask", "parent"):
                self.assertNotIn(name, task)

    def test_a_started_task_that_recurs(self):
        """The work goes on in the first instance, and not in each one after it"""
        self.t("add foo due:2030-01-07")
        self.t("1 start")
        self.t("1 modify r:1w")
        self.assertIn("start", self.instance())
        self.assertNotIn("start", self.template())
        self.t("rtemplate.any: +PENDING done")
        self.assertNotIn("start", self.instance())

    def test_a_report_makes_what_is_missing(self):
        """In the report itself, not after it"""
        self.t("add foo r:1w due:2030-01-07")
        self.t("rc.recurrence.rules=0 rtemplate.any: done")
        code, out, err = self.t("rtemplate.any: +PENDING ids")
        self.assertEqual(self.instance()["rindex"], "2")
        self.assertRegex(out, r"\d")

    def test_reading_without_gc_makes_nothing(self):
        self.t("add foo r:1w due:2030-01-07")
        self.t("rc.recurrence.rules=0 rtemplate.any: done")
        self.t("rc.gc=off export")
        self.assertEqual(self.open(), [])

    def test_only_with_verbose_recur(self):
        code, out, err = self.t("rc.verbose=footnote add foo r:1w due:2030-01-07")
        self.assertNotIn("instance", err)


class TestTemplates(RulesTestCase):
    def test_offsets_as_typed(self):
        """wait:due-1mo is a calendar month, for every instance"""
        self.t("add foo r:1mo due:2030-03-31 wait:due-1mo until:due+5d")
        self.assertEqual(self.template()["rwait"], "due-1mo")
        self.assertEqual(self.template()["runtil"], "due+5d")
        self.assertTrue(self.instance()["wait"].startswith("20300228"))

    def test_an_offset_from_another_date(self):
        """scheduled is an offset itself, so what counts from it is kept from the anchor"""
        self.t("add foo r:1mo due:2030-03-31 scheduled:due-2d wait:scheduled-1d")
        self.assertEqual(self.template()["rwait"], "due-259200s")

    def test_clearing_a_date(self):
        self.t("add foo r:1w due:2030-01-07 wait:due-2d scheduled:due-1d until:due+2d")
        for name in ("wait", "scheduled", "until"):
            self.t("status:recurring modify {0}:".format(name))
            self.assertNotIn("r" + name, self.template())
            self.assertNotIn(name, self.instance())

    def test_rule_and_date_stay(self):
        self.t("add foo r:1w due:2030-01-07")
        code, out, err = self.t.runError("status:recurring modify r:")
        self.assertIn("cannot remove the recurrence", err)
        code, out, err = self.t.runError("status:recurring modify due:")
        self.assertIn("cannot remove the due date", err)
        self.assertEqual(self.template()["r"], "1w")

    def test_anchor_stays(self):
        """A series counts from the date that it was made with"""
        self.t("add foo r:1w scheduled:2030-01-07 wait:sched-1d")
        self.t("rtemplate.any: done")

        # A due date is as far from scheduled for each instance
        self.t("status:recurring modify due:2030-01-10")
        self.assertEqual(self.template()["ranchor"], "sched")
        dates = lambda: [self.instance()[d][:8] for d in ("wait", "scheduled", "due")]
        self.assertEqual((self.instance()["rindex"], dates()), ("2", ["20300113", "20300114", "20300117"]))
        self.t("rindex:2 done")
        self.assertEqual(dates(), ["20300120", "20300121", "20300124"])

        # It goes along when the series moves, and can be removed
        self.t("status:recurring modify scheduled:2030-02-04")
        self.assertEqual(self.template()["due"][:8], "20300207")
        self.assertEqual((self.instance()["rindex"], dates()), ("1", ["20300203", "20300204", "20300207"]))
        self.t("status:recurring modify due:")
        self.assertNotIn("due", self.instance())

        for change in ("scheduled:", "scheduled: due:2030-03-04", "ranchor:due"):
            self.t.runError("status:recurring modify " + change)

    def test_due_stays_the_anchor(self):
        self.t("add foo r:1w due:2030-01-07 scheduled:2030-01-05")
        self.assertEqual((self.template()["ranchor"], self.template()["rscheduled"]), ("due", "due-172800s"))
        self.t.runError("status:recurring modify due: scheduled:2030-02-04")

    def test_a_chain_with_due_and_scheduled(self):
        self.t("add foo r:3d type:chain scheduled:2020-01-07")
        self.t("rtemplate.any: done")
        scheduled = self.instance()["scheduled"]
        self.t("status:recurring modify due:2020-01-08")
        task = self.instance()
        self.assertEqual(task["scheduled"], scheduled)
        code, out, err = self.t(["calc", "{0} - {1}".format(task["due"], scheduled)])
        self.assertEqual(out.strip(), "P1D")

    def test_rlast(self):
        self.t("add foo r:1w due:2030-01-07")
        for bad in ("0", "x", "-1"):
            self.t.runError("status:recurring modify rlast:{0}".format(bad))
        self.t("status:recurring modify rlast:3")
        self.assertEqual((self.instance()["rindex"], self.instance()["due"][:8]), ("3", "20300121"))

    def test_rindex(self):
        """An instance's number is the template's count"""
        self.t("add foo r:1w due:2030-01-07")
        self.t("rtemplate.any: modify rindex:4")
        self.assertEqual((self.instance()["rindex"], self.instance()["due"][:8]), ("4", "20300128"))
        self.assertEqual(self.template()["rlast"], "4")

    def test_a_rule_for_an_instance(self):
        self.t("add foo r:1w due:2030-01-07")
        code, out, err = self.t.runError("rtemplate.any: modify r:2w")
        self.assertIn("task 1 mod r:2w", err)

    def test_duplicate(self):
        self.t("add foo r:1w due:2030-01-07")
        self.t("rtemplate.any: +PENDING done")
        self.t("status:recurring duplicate")
        self.assertEqual(sorted(t["rlast"] for t in self.data("status:recurring")), ["1", "2"])
        self.t("rindex:2 duplicate")
        copies = [t for t in self.data("status:pending") if "rtemplate" not in t]
        self.assertEqual(len(copies), 1)
        self.assertNotIn("rindex", copies[0])

    def test_default_due(self):
        """A template may count from default.due"""
        self.t.config("default.due", "2030-01-07")
        self.t("add foo r:1w")
        self.assertTrue(self.instance()["due"].startswith("20300107"))

    def test_log(self):
        code, out, err = self.t.runError("log foo r:1w due:today")
        self.assertIn("cannot log recurring tasks", err)

    def test_virtual_tags(self):
        self.t("add foo r:1w due:2030-01-07")
        for tag in ("TEMPLATE", "PARENT", "INSTANCE", "CHILD"):
            code, out, err = self.t("_get 1.tags.{0} 2.tags.{0}".format(tag))
            self.assertIn(tag, out)
        code, out, err = self.t("+INSTANCE ids")
        self.assertEqual(out.strip(), "2")
        code, out, err = self.t("+TEMPLATE ids")
        self.assertEqual(out.strip(), "1")


class TestRecur(RulesTestCase):
    def test_recur_is_r(self):
        for word in ("recur", "rec"):
            t = Task()
            code, out, err = t("add foo {0}:monthly due:2030-01-31".format(word))
            self.assertIn("r:monthly", err)
            code, out, err = t("1 export")
            [task] = json.loads(out)
            self.assertEqual((task["r"], task["type"]), ("monthly", "period"))
            self.assertNotIn("recur", task)

    def test_the_words_of_recur(self):
        """What the older recurrence understands is still understood"""
        for word, r in (("day", "1d"), ("2mths", "2mo"), ("1m", "1mo"), ("qtr", "1q"), ("2wks", "2wks"),
                        ("fortnight", "fortnight"), ("weekdays", "weekdays"), ("sennight", "2w")):
            self.t("add {0} due:2030-01-07 recur:{0}".format(word))
            [task] = self.data("status:recurring", "desc:" + word)
            self.assertEqual(task["r"], r)

    def test_recur_changes_r(self):
        self.t("add foo r:1w due:2030-01-07")
        self.t("status:recurring modify recur:2w")
        self.assertEqual(self.template()["r"], "2w")

    def test_filter_and_column(self):
        """What recurs, of either kind"""
        self.t("add foo r:1mo due:tomorrow")
        self.t("add bar r:m:2tue due:tomorrow")
        self.t("add baz recur:monthly due:tomorrow rc.recurrence.rules:0")
        self.t("add plain")
        for filt, found in (("recur:monthly", {"foo", "baz"}),
                            ("recur.any:",    {"foo", "bar", "baz"}),
                            ("recur.none:",   {"plain"})):
            code, out, err = self.t(filt + " +PENDING export")
            self.assertEqual({t["description"] for t in json.loads(out)}, found)
        code, out, err = self.t("all rc.report.all.columns:description,recur rc.report.all.labels:D,R")
        self.assertRegex(out, r"foo\s+1mo")
        self.assertRegex(out, r"bar\s+m:2tue")
        code, out, err = self.t("rindex:1 r.none: desc:foo info")
        self.assertRegex(out, r"Recurrence\s+1mo")

    def test_switched_off(self):
        """rc.recurrence.rules=0: recur is the older recurrence, and r is nothing special"""
        self.t.config("recurrence.rules", "0")
        self.t("add foo recur:weekly due:tomorrow")
        self.t("add bar r:1w due:tomorrow")
        self.t("list")
        [task] = self.data("status:recurring")
        self.assertEqual((task["description"], task["recur"]), ("foo", "weekly"))
        self.assertIn("mask", task)

    def test_the_older_kind_goes_on(self):
        """Its tasks are left to it, and can't have both"""
        self.t("add foo recur:weekly due:tomorrow rc.recurrence.rules:0")
        self.t("list")
        code, out, err = self.t.runError("status:recurring modify r:1w rc.recurrence.confirmation:no")
        self.assertIn("older way", err)
        self.t("status:recurring modify recur:2wks rc.recurrence.confirmation:no")
        self.assertEqual(self.template()["recur"], "2wks")
        self.assertNotIn("r", self.template())

    def test_only_the_older_kind_is_switched_off(self):
        """recurrence=no, as the hook's configuration has it"""
        self.t.config("recurrence", "no")
        self.t("add foo r:1w due:2030-01-07")
        self.assertEqual(self.instance()["rindex"], "1")


class TestUndo(RulesTestCase):
    def undo(self):
        return self.t("undo", input="y\n")

    def test_add(self):
        self.t("add foo r:1w due:2030-01-07")
        code, out, err = self.undo()
        self.assertIn("Instance #1 of 'foo' will be removed", out)
        self.assertEqual(self.data(), [])

    def test_done(self):
        self.t("add foo r:1w due:2030-01-07")
        before = self.instance()
        self.t("rtemplate.any: +PENDING done")
        self.undo()
        after = self.instance()
        self.assertEqual((after["uuid"], after["rindex"], after["status"]),
                         (before["uuid"], "1", "pending"))
        self.assertEqual(self.template()["rlast"], "1")
        self.t("list")
        self.assertEqual(self.instance()["rindex"], "1")

    def test_only_the_last_change(self):
        """done, right after the instance was made, is not part of making it"""
        self.t("add foo r:1w due:2030-01-07")
        self.t("rtemplate.any: +PENDING modify +x")
        self.undo()
        self.assertEqual(len(self.data()), 2)
        self.assertNotIn("tags", self.instance())

    def test_changed_template(self):
        self.t("add foo r:1w due:2030-01-07")
        self.t("status:recurring modify due:2030-02-04 wait:due-1d")
        self.undo()
        self.assertTrue(self.template()["due"].startswith("20300107"))
        self.assertTrue(self.instance()["due"].startswith("20300107"))
        self.assertNotIn("wait", self.instance())

    def test_step_by_step(self):
        self.t("add foo r:1w due:2030-01-07")
        self.t("rtemplate.any: +PENDING done")
        self.t("rtemplate.any: +PENDING done")
        for index in ("2", "1"):
            self.undo()
            self.assertEqual(self.instance()["rindex"], index)
        self.undo()
        self.assertEqual(self.data(), [])


class TestOtherData(RulesTestCase):
    def test_import_as_it_is(self):
        """A template and its instance, from an export"""
        self.t("add foo r:1w due:2030-01-07 wait:due-1d")
        self.t("rtemplate.any: status.not:completed done")
        everything = self.data()
        other = Task()
        other("import -", input=json.dumps(everything))
        code, out, err = other("rc.recurrence.rules=0 export")
        same = lambda tasks: {t["uuid"]: {k: v for k, v in t.items() if k not in ("id", "urgency", "modified")}
                              for t in tasks}
        self.assertEqual(same(json.loads(out)), same(everything))

    def test_import_makes_templates(self):
        self.t("import -", input=json.dumps([{"description": "foo", "r": "1w", "due": "20300107T050000Z"}]))
        self.assertEqual(self.instance()["rindex"], "1")

    def test_import_never_refuses(self):
        code, out, err = self.t("import -", input=json.dumps([
            {"description": "foo", "r": "nonsense", "due": "20300107T050000Z"},
            {"description": "bar"}]))
        self.assertIn("'foo' was imported, but doesn't recur", err)
        self.assertEqual(len(self.data()), 2)

    def test_damaged_templates(self):
        """A warning at most, and only from a command that concerns them"""
        self.t("add fine r:1w due:2030-01-07")
        broken = [{"description": "a", "status": "recurring", "r": "??", "due": "20300107T050000Z"},
                  {"description": "b", "status": "recurring", "r": "1w"},
                  {"description": "c", "status": "recurring", "r": "1w", "due": "20300107T050000Z",
                   "ranchor": "sched", "rlast": "x"},
                  {"description": "d", "status": "recurring", "r": "1w", "due": "20300107T050000Z",
                   "rwait": "whenever", "rlast": "99999999999999999999"},
                  {"description": "e", "status": "recurring", "due": "20300107T050000Z"}]
        self.put(*broken)
        code, out, err = self.t("list")
        self.assertIn("fine", out)
        self.assertNotIn("Couldn't", err)
        self.t("desc:fine rtemplate.any: done")
        code, out, err = self.t("desc:a status:recurring modify +x")
        self.assertIn("next instance of 'a'", err)
        self.assertEqual({t["description"] for t in self.open()}, {"fine", "d"})

    def test_a_users_own_attributes(self):
        """uda.r and uda.type of someone's own keep their type and meaning"""
        self.t.config("uda.r.type", "numeric")
        self.t.config("uda.r.label", "Rating")
        self.t.config("uda.type.type", "string")
        self.t.config("uda.type.values", "bug,feature,")
        self.t("add foo r:5 type:bug due:2030-01-07")
        [task] = self.data()
        self.assertEqual((task["r"], task["type"], task["status"]), (5, "bug", "pending"))

        # A number can't hold a rule, so recur stays the older recurrence
        self.t("1 modify recur:1w")
        task = self.template()
        self.assertEqual((task["r"], task["recur"]), (5, "1w"))

    def test_a_users_own_text(self):
        """Their r can hold a rule, but only recur makes it one"""
        self.t.config("uda.r.type", "string")
        self.t.config("uda.type.type", "string")
        self.t("add foo r:1w type:bug due:2030-01-07")
        self.assertEqual(self.data()[0]["status"], "pending")
        self.t("add bar recur:1w type:bug due:2030-01-07")
        self.assertEqual(self.instance()["type"], "bug")
        self.assertEqual(self.template()["type"], "bug")

    def test_r_and_type_are_words(self):
        """Not references to those attributes, when alone"""
        self.t("add foo project:r")
        self.t("add type project:type")
        code, out, err = self.t("_get 1.project 2.project")
        self.assertEqual(out.strip(), "r type")
        code, out, err = self.t("project:r count")
        self.assertEqual(out.strip(), "1")
        code, out, err = self.t("count type")
        self.assertEqual(out.strip(), "1")

    def test_references(self):
        self.t("add foo r:1w due:2030-01-07 rend:2031-02-03")
        code, out, err = self.t("_get 1.r 1.type 1.rend.year 2.rindex")
        self.assertEqual(out.strip(), "1w period 2031 1")

    def test_the_definitions_of_the_hook(self):
        """recurrence.rc is harmless"""
        for name in ("type", "r", "rtemplate", "rlast", "rindex", "rwait", "rscheduled", "runtil", "ranchor"):
            self.t.config("uda.{0}.type".format(name), "string")
        self.t.config("uda.rend.type", "date")
        self.t.config("recurrence", "no")
        self.t("add foo r:1w due:2030-01-07")
        self.assertEqual(self.instance()["rindex"], "1")


class TestHooks(RulesTestCase):
    def setUp(self):
        super().setUp()
        self.t.activate_hooks()

    def test_recurrence_overhaul_does_the_work(self):
        """Where that hook is installed, its tasks are left to it, with rc.hooks=off as well"""
        self.t.hooks.add("on-exit_recurrence.py", "#!/bin/sh\nexit 0\n")
        self.t("add foo r:1w due:2030-01-07")
        self.t("list")
        self.t("rc.hooks=off list")
        [task] = self.data()
        self.assertEqual((task["status"], task["r"]), ("pending", "1w"))

    def test_an_older_hook_is_named(self):
        self.t.hooks.add("on-exit_recurrence.py", "#!/bin/sh\nexit 0\n")
        code, out, err = self.t("add foo r:1w due:2030-01-07")
        self.assertIn("hook makes the recurring tasks here", err)
        code, out, err = self.t("diag")
        self.assertIn("By the recurrence-overhaul hook", out)

    def test_a_hook_that_knows(self):
        """It is told that recurrence is built in, unless that is switched off"""
        script = """#!/bin/sh
# recurrence:builtin
echo "$@" > "{0}/args"
""".format(self.t.datadir)
        self.t.hooks.add("on-exit_recurrence.py", script)

        def told():
            with open(os.path.join(self.t.datadir, "args")) as f:
                return "recurrence:builtin" in f.read().split()

        self.t("add foo r:1w due:2030-01-07")
        self.assertEqual(self.instance()["rindex"], "1")
        self.t("list")
        self.assertTrue(told())
        self.t("rc.recurrence.rules=0 list")
        self.assertFalse(told())
        code, out, err = self.t("diag")
        self.assertIn("Built in", out)

        # Partly updated: the older script would act
        self.t.hooks.add("on-add_recurrence.py", "#!/bin/sh\ncat\n")
        self.t("list")
        self.assertFalse(told())

    def test_a_hook_that_makes_it_recur(self):
        self.t.hooks.add("on-add-recur", """#!/usr/bin/env python3
import json, sys
task = json.loads(sys.stdin.readline())
task['r'] = '1w'
print(json.dumps(task))
""")
        self.t("add foo due:2030-01-07")
        self.assertEqual(self.instance()["rindex"], "1")

    def test_a_hook_that_changes_the_date(self):
        """The instance has the date as stored"""
        self.t.hooks.add("on-add-time", """#!/usr/bin/env python3
import json, sys
task = json.loads(sys.stdin.readline())
task['due'] = task['due'][:8] + 'T230000Z'
print(json.dumps(task))
""")
        self.t("add foo due:2030-01-07 r:1w wait:due-1d")
        self.assertEqual(self.instance()["due"], "20300107T230000Z")
        self.assertEqual(self.instance()["wait"], "20300106T230000Z")

    def test_on_exit_sees_the_instance(self):
        self.t.hooks.add("on-exit-log", "#!/bin/sh\ncat > \"{0}/seen\"\n".format(self.t.datadir))
        self.t("add foo r:1w due:2030-01-07")
        with open(os.path.join(self.t.datadir, "seen")) as f:
            self.assertIn('"rindex":"1"', f.read())


if __name__ == "__main__":
    from simpletap import TAPTestRunner
    unittest.main(testRunner=TAPTestRunner())

# vim: ai sts=4 et sw=4 ft=python
