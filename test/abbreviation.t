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

from basetest import Task, TestCase


class TestAbbreviation(TestCase):
    def setUp(self):
        self.t = Task()
        self.t.config("abbreviation.minimum", "1")

        self.t("add project:home priority:H hasattributes")
        self.t("add noattributes")

    def verify_attribute(self, expr):
        code, out, err = self.t("list {0}".format(expr))

        self.assertIn("hasattributes", out)
        self.assertNotIn("noattributes", out)

    def test_attribute_abbreviations(self):
        "Test project attribute abbrevations"

        self.verify_attribute("project:home")
        self.verify_attribute("projec:home")
        self.verify_attribute("proje:home")
        self.verify_attribute("proj:home")
        self.verify_attribute("pro:home")

    def test_uda_abbreviations(self):
        "Test uda attribute abbrevations"
        # NOTE This will be a UDA when TW-1541 is closed, for now it is just
        #      one more attribute

        self.verify_attribute("priority:H")
        self.verify_attribute("priorit:H")
        self.verify_attribute("priori:H")
        self.verify_attribute("prior:H")
        self.verify_attribute("prio:H")
        self.verify_attribute("pri:H")

    def verify_command(self, cmd):
        code, out, err = self.t(cmd)

        self.assertIn("MIT license", out)

    def test_command_abbreviations(self):
        "Test version command abbrevations"

        self.verify_command("version")
        self.verify_command("versio")
        self.verify_command("versi")
        self.verify_command("vers")
        self.verify_command("ver")
        self.verify_command("ve")
        self.verify_command("v")


class TestBug1006(TestCase):
    """Bug with expansion of abbreviation "des" in task descriptions and annotations.
       It happens for all the shortcuts for column attributes that are automatically
       completed. This is because DOM elements are checked before standard words
       when strings are tokenized.
    """
    def setUp(self):
        self.t = Task()
        self.t.config("verbose", "affected")

    def initial_tasks(self):
        self.t("add des")
        self.t("1 annotate des")

    def test_completion_of_des_inactive(self):
        "1006: Check that the completion is inactive in task descriptions"

        self.initial_tasks()
        code, out, err = self.t("1 info")

        expected = "Description +des\n"
        errormsg = "Attribute not completed in description"
        self.assertRegex(out, expected, msg=errormsg)

        notexpected = "description"
        self.assertNotIn(notexpected, out, msg=errormsg)

    def test_completion_as_expected(self):
        "1006: Check that the completion works when needed"

        self.initial_tasks()
        code, out, err = self.t("des:des")

        errormsg = "Task found using its description"
        self.assertIn("1 task", out, msg=errormsg)

    def test_accented_chars(self):
        "1006: Check that é in entrée remains untouched"

        self.t("add entrée interdite")
        code, out, err = self.t("list interdite")

        errormsg = "'entrée' left intact"
        self.assertIn("entrée interdite", out, msg=errormsg)


class TestBug1687(TestCase):
    def setUp(self):
        """Executed before each test in the class"""
        self.t = Task()

    def test_som(self):
        """1687: The named date 'som' should take precedence over 'someday', for an exact match"""
        self.t("rc.abbreviation.minimum=2 add one due:som")
        code, out, err = self.t("_get 1.due.year")
        self.assertNotEqual("9999\n", out)

        self.t("rc.abbreviation.minimum=3 add two due:som")
        code, out, err = self.t("_get 2.due.year")
        self.assertNotEqual("9999\n", out)

        self.t("rc.abbreviation.minimum=4 add three due:som")
        code, out, err = self.t("_get 3.due.year")
        self.assertNotEqual("9999\n", out)

        self.t("rc.abbreviation.minimum=4 add three due:some")
        code, out, err = self.t("_get 4.due.year")
        self.assertEqual("9999\n", out)


class TestUnclearNames(TestCase):
    """Short attribute names that fit several attributes"""
    def setUp(self):
        self.t = Task()

    def udas(self):
        self.t.config("uda.sched_duration.type", "duration")
        self.t.config("uda.due_duration.type", "duration")

    def test_uda_leaves_builtin_names_alone(self):
        """A UDA doesn't break the short name of a built-in attribute"""
        self.udas()
        self.t("add one sched:2030-01-02")
        task = self.t.export()[0]
        self.assertEqual(task["description"], "one")
        self.assertIn("scheduled", task)
        code, out, err = self.t("sched:2030-01-02 count")
        self.assertEqual(out, "1\n")

    def test_in_a_date(self):
        """... nor in a date, on a task and on a recurring one"""
        self.udas()
        self.t("add one sched:2030-01-02 wait:sched-8h until:sched+4h")
        self.assertIn("wait", self.t.export()[0])
        self.t("add 'Wake up!' r:1d sched:tomorrow+8h wait:sched-8h until:sched+4h")
        template = [t for t in self.t.export() if t["status"] == "recurring"][0]
        self.assertEqual(template["rwait"], "sched-8h")
        self.assertEqual(template["runtil"], "sched+4h")

    def test_uda_names(self):
        """A UDA's own name works, whole or as short as is clear"""
        self.udas()
        self.t("add one sched_duration:2h")
        self.t("add two sched_d:2h")
        for task in self.t.export():
            self.assertEqual(task["sched_duration"], "PT2H")

    def test_synonyms(self):
        """'pri' and 'sched' are synonyms: no minimum length or UDA changes them"""
        self.udas()
        self.t.config("uda.private.type", "string")
        self.t.config("uda.pri_note.type", "string")
        self.t.config("abbreviation.minimum", "9")
        self.t("add one pri:H sched:2030-01-02 wait:sched-8h")
        task = self.t.export()[0]
        self.assertEqual(task["description"], "one")
        self.assertEqual(task["priority"], "H")
        self.assertIn("scheduled", task)
        self.assertIn("wait", task)
        code, out, err = self.t("pri:H sched.after:2030-01-01 count")
        self.assertEqual(out, "1\n")
        # The words themselves stay words.
        self.t("add fix the sched and pri")
        self.assertEqual(self.t.export("2")[0]["description"], "fix the sched and pri")
        # Ordinary abbreviations do follow the minimum.
        self.t("add three prio:H")
        self.assertNotIn("priority", self.t.export("3")[0])

    def test_synonym_and_uda(self):
        """A UDA with exactly that name keeps it"""
        self.t.config("uda.sched.type", "string")
        self.t("add one sched:maybe scheduled:2030-01-02")
        task = self.t.export()[0]
        self.assertEqual(task["sched"], "maybe")
        self.assertIn("scheduled", task)

    def test_priority(self):
        """Priority counts as built-in: 'pr' is not suddenly the project"""
        code, out, err = self.t("add one pr:H")
        self.assertNotIn("project", self.t.export()[0])
        self.assertIn("'pr:H' became part of the text, because 'pr' could be priority or project", err)

    def test_warning(self):
        """What looks like an attribute, but became text, is mentioned"""
        code, out, err = self.t("add one en:tomorrow")
        self.assertEqual(self.t.export()[0]["description"], "one en:tomorrow")
        self.assertIn("'en' could be end or entry", err)

    def test_warning_once(self):
        """Once, for several tasks"""
        self.t("add one")
        self.t("add two")
        code, out, err = self.t("1,2 modify /o/0/ three en:tomorrow")
        self.assertEqual(err.count("could be"), 1)

    def test_no_warning(self):
        """Not for ordinary text"""
        for words in (["re: rent"], ["re:", "rent"], ["see", "foo:bar"], ["at", "12:30"],
                      ["http://example.com"], ["--", "en:tomorrow"], ["mail en:tomorrow please"]):
            code, out, err = self.t(["add"] + words)
            self.assertNotIn("could be", err, words)

    def test_date_message(self):
        """An unclear name in a date is what the message is about"""
        for date in ("en+1d", "en-1d"):
            code, out, err = self.t.runError("add one wait:" + date)
            self.assertIn("'%s' is not a valid date, because 'en' could be end or entry" % date, err)
        code, out, err = self.t.runError("add one wait:nonsense")
        self.assertIn("not a valid date in the", err)


if __name__ == "__main__":
    from simpletap import TAPTestRunner
    unittest.main(testRunner=TAPTestRunner())

# vim: ai sts=4 et sw=4 ft=python
