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

"""data.format=json writes pending.data and completed.data as JSON lines. Both formats are always read."""

import json
import os
import sys
import unittest
# Ensure python finds the local simpletap module
sys.path.append(os.path.dirname(os.path.abspath(__file__)))

from basetest import Task, TestCase

UUID = "11111111-1111-4111-8111-111111111111"
RICH = ['description:"a \\"q\\" \\\\ &open;x&close; http:\\/\\/é"', 'entry:"1700000000"', 'due:"1800000000"',
        'eta:"1800000001"', 'size:"5"', 'long:"P1D"', 'note:"it\'s, \'so\'"', 'orphan:"x: y"',
        'tags:"b,a"', 'tags_a:"x"', 'tags_b:"x"', 'annotation_1700000005:"n [1] \\"m\\""', 'project:"a.b"',
        'status:"pending"', 'uuid:"%s"' % UUID]


class FormatCase(TestCase):
    def setUp(self):
        self.t = Task()
        for name, kind in (("eta", "date"), ("size", "numeric"), ("long", "duration"), ("note", "string")):
            self.t.config("uda.%s.type" % name, kind)
        self.t.config("data.format", "json")
        self.t.config("confirmation", "off")

    def path(self, name):
        return os.path.join(self.t.datadir, name)

    def lines(self, name="pending.data"):
        if not os.path.exists(self.path(name)):
            return []
        with open(self.path(name), encoding="utf-8") as f:
            return f.read().splitlines()

    def write(self, *lines, **kw):
        with open(self.path(kw.get("name", "pending.data")), "w", encoding="utf-8") as f:
            f.write("".join(l + "\n" for l in lines))

    def exported(self):
        """Every task by UUID, less what's computed or changes by itself"""
        return {t["uuid"]: {k: v for k, v in t.items() if k not in ("id", "urgency", "modified")}
                for t in self.t.export()}


class TestWriting(FormatCase):
    def test_default_is_ff4(self):
        """Without data.format, tasks are written as F4"""
        self.t.del_config("data.format")
        self.t("add one")
        self.assertTrue(self.lines()[0].startswith("[description:"))

    def test_add_modify_done(self):
        """add, modify and done write JSON lines, without id or urgency"""
        self.t("add one +x due:2030-01-01 size:5")
        task = json.loads(self.lines()[0])
        self.assertEqual((task["description"], task["tags"], task["size"]), ("one", ["x"], 5))
        self.assertNotIn("id", task)
        self.assertNotIn("urgency", task)
        self.t("1 modify project:p")
        self.assertEqual(json.loads(self.lines()[0])["project"], "p")
        self.t("1 done")
        self.t.runError("list")
        self.assertEqual(self.lines(), [])
        self.assertEqual(json.loads(self.lines("completed.data")[0])["status"], "completed")

    def test_undo_data_stays_ff4(self):
        """undo.data is F4 still"""
        self.t("add one")
        self.assertIn("new [", "\n".join(self.lines("undo.data")))

    def test_every_type_survives(self):
        """A task with every kind of attribute is the same after F4 -> JSON -> F4"""
        self.write("[" + " ".join(RICH) + "]")
        before = self.exported()
        self.assertEqual(before[UUID]["size"], 5)
        self.t("add another")
        self.t("2 modify +y")                          # which writes the whole file
        self.assertTrue(all(l.startswith("{") for l in self.lines()))
        self.assertEqual(self.exported()[UUID], before[UUID])
        self.assertEqual(json.loads(self.lines()[0])["description"], 'a "q" \\ [x] http://é')
        self.t.config("data.format", "ff4")
        self.t("2 modify -y")
        self.assertTrue(all(l.startswith("[") for l in self.lines()))
        self.assertEqual(self.exported()[UUID], before[UUID])

    def test_mixed_file(self):
        """F4 and JSON lines in one file"""
        self.t("add one")
        self.t("rc.data.format:ff4 add two")
        self.assertEqual([l[0] for l in self.lines()], ["{", "["])
        self.assertEqual(sorted(t["description"] for t in self.exported().values()), ["one", "two"])

    def test_what_json_cannot_hold_stays_ff4(self):
        """A bad date, or a number with many decimals, keeps its task as F4, whole"""
        for bad in ('entry:"1700000000" size:"0.123456789"', 'due:"soon" entry:"1700000000"'):
            line = '[description:"odd" %s status:"pending" uuid:"%s"]' % (bad, UUID)
            self.write(line)
            self.t("add another")
            self.t("2 modify +y")
            self.assertEqual(self.lines()[0], line)
            self.assertTrue(self.lines()[1].startswith("{"))

    def test_wrong_setting(self):
        """Any other data.format is refused, and nothing is written"""
        self.t("add one")
        before = self.lines(), self.lines("undo.data")
        for command in ("add two", "1 modify +x", "undo"):
            code, out, err = self.t.runError("rc.data.format:xml " + command)
            self.assertIn("data.format", err)
        self.assertEqual((self.lines(), self.lines("undo.data")), before)


class TestUndo(FormatCase):
    def test_undo(self):
        """undo of modify, done, add and log, on JSON lines"""
        self.t("add one")
        self.t("1 modify project:p")
        self.t("undo")
        self.assertNotIn("project", json.loads(self.lines()[0]))
        self.t("1 done")
        self.t.runError("list")                        # gc moves it
        self.assertEqual(len(self.lines("completed.data")), 1)
        self.t("undo")
        self.assertEqual(self.lines("completed.data"), [])
        self.assertEqual(json.loads(self.lines()[0])["status"], "pending")
        self.t("undo")
        self.assertEqual(self.lines(), [])
        self.t("log two")
        self.t("undo")
        self.assertEqual(self.lines("completed.data"), [])

    def test_undo_in_the_other_format(self):
        """undo finds a task written in the format that isn't set now"""
        for now, then in (("json", "ff4"), ("ff4", "json")):
            self.t("rc.data.format:%s add %s" % (then, then))
            self.t("rc.data.format:%s +LATEST modify project:p" % then)
            self.t("rc.data.format:%s undo" % now)
            self.assertNotIn("project", "".join(self.lines()))


class TestDates(FormatCase):
    def test_iso_date_in_ff4(self):
        """A date UDA that a 2.6 without the UDA wrote in ISO form is that date"""
        self.write('[description:"x" entry:"1700000000" eta:"20270101T120000Z" status:"pending" uuid:"%s"]' % UUID)
        code, out, err = self.t("_get 1.eta.year")
        self.assertEqual(out.strip(), "2027")
        self.t("rc.data.format:ff4 1 modify +y")
        self.assertIn('eta:"1798804800"', self.lines()[0])

    def test_date_uda_unknown_here(self):
        """A station without the UDA passes its date on"""
        self.write('[description:"x" entry:"1700000000" eta:"1798804800" status:"pending" uuid:"%s"]' % UUID)
        self.t("rc.uda.eta.type= 1 modify +y")
        self.assertTrue(self.lines()[0].startswith("{"))
        code, out, err = self.t("_get 1.eta.year")
        self.assertEqual(out.strip(), "2027")

    def test_iso_text_in_a_string_is_text(self):
        """Text that looks like a date stays text"""
        self.write('[description:"20270101T120000Z" entry:"1700000000" status:"pending" uuid:"%s"]' % UUID)
        self.assertEqual(self.exported()[UUID]["description"], "20270101T120000Z")


if __name__ == "__main__":
    from simpletap import TAPTestRunner
    unittest.main(testRunner=TAPTestRunner())

# vim: ai sts=4 et sw=4 ft=python
