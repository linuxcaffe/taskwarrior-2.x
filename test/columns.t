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


class TestDescriptionFormats(TestCase):
    @classmethod
    def setUpClass(cls):
        """Executed once before any test in the class"""
        cls.t = Task()
        cls.t.config("report.xxx.columns", "id,description")
        cls.t.config("verbose",            "nothing")

        cls.t("add zero")
        cls.t("add one long description to exceed a certain string size")
        cls.t("2 annotate annotation")

    def setUp(self):
        """Executed before each test in the class"""

    def test_description_combined(self):
        """Verify formatting of 'description.combined' column"""
        code, out, err = self.t("xxx rc.report.xxx.columns:id,description.combined")
        self.assertIn("one long description to exceed a certain string size", out)
        self.assertRegex(out, r"\d{4}-\d{2}-\d{2} annotation")
        self.assertNotIn("[1]", out)

    def test_description_desc(self):
        """Verify formatting of 'description.desc' column"""
        code, out, err = self.t("xxx rc.report.xxx.columns:id,description.desc")
        self.assertIn("one long description to exceed a certain string size", out)
        self.assertNotIn("[1]", out)

    def test_description_oneline(self):
        """Verify formatting of 'description.oneline' column"""
        code, out, err = self.t("xxx rc.report.xxx.columns:id,description.oneline")
        self.assertRegex(out, r"one long description to exceed a certain string size \d{4}-\d{2}-\d{2}")
        self.assertIn("annotation", out)
        self.assertNotIn("[1]", out)

    def test_description_oneline_annotation_width(self):
        """Annotations stay on one line when the report has enough space (#3652)."""
        t = Task()
        t.config("verbose", "nothing")
        t("add first task")
        t("1 annotate task one annotation one")
        t("1 annotate task one annotation two")
        code, out, err = t(
            "next rc.report.next.columns:description.oneline "
            "rc.report.next.labels:Description rc.dateformat.annotation:Y-M-D "
            "rc.detection:off rc.defaultwidth:200 rc.color:off"
        )
        self.assertEqual(code, 0)
        self.assertRegex(
            out,
            r"first task \d{4}-\d{2}-\d{2} task one annotation one "
            r"\d{4}-\d{2}-\d{2} task one annotation two",
        )

    def test_description_truncated(self):
        """Verify formatting of 'description.truncated' column"""
        code, out, err = self.t("xxx rc.detection:off rc.defaultwidth:40 rc.report.xxx.columns:id,description.truncated")
        self.assertIn("exceed a c...", out)
        self.assertNotIn("annotation", out)
        self.assertNotIn("[1]", out)

    def test_description_count(self):
        """Verify formatting of 'description.count' column"""
        code, out, err = self.t("xxx rc.report.xxx.columns:id,description.count")
        self.assertIn("size [1]", out)
        self.assertNotIn("annotation", out)

    def test_description_truncated_count(self):
        """Verify formatting of 'description.truncated_count' column"""
        code, out, err = self.t("xxx rc.detection:off rc.defaultwidth:40 rc.report.xxx.columns:id,description.truncated_count")
        self.assertIn("exceed... [1]", out)
        self.assertNotIn("annotation", out)

    def test_description_format_unrecognized(self):
        """Verify descriptionuuid.donkey formatting fails"""
        code, out, err = self.t.runError("xxx rc.report.xxx.columns:id,description.donkey")
        self.assertEqual(err, "Unrecognized column format 'description.donkey'\n")


class TestUUIDFormats(TestCase):
    @classmethod
    def setUpClass(cls):
        """Executed once before any test in the class"""
        cls.t = Task()
        cls.t.config("report.xxx.columns", "id,uuid")
        cls.t.config("verbose",            "nothing")

        cls.t("add zero")
        code, out, err = cls.t("_get 1.uuid")
        cls.uuid = out.strip()

    def setUp(self):
        """Executed before each test in the class"""

    def test_uuid_long(self):
        """Verify formatting of 'uuid.long' column"""
        code, out, err = self.t("xxx rc.report.xxx.columns:id,uuid.long")
        self.assertIn(self.uuid, out)

    def test_uuid_short(self):
        """Verify formatting of 'uuid.short' column"""
        code, out, err = self.t("xxx rc.report.xxx.columns:id,uuid.short")
        self.assertIn(self.uuid[:7], out)

    def test_uuid_format_unrecognized(self):
        """Verify uuid.donkey formatting fails"""
        code, out, err = self.t.runError("xxx rc.report.xxx.columns:id,uuid.donkey")
        self.assertEqual(err, "Unrecognized column format 'uuid.donkey'\n")


class TestUrgencyFormats(TestCase):
    @classmethod
    def setUpClass(cls):
        """Executed once before any test in the class"""
        cls.t = Task()
        cls.t.config("report.xxx.columns", "id,urgency")
        cls.t.config("verbose",            "nothing")

        cls.t("add one project:A due:yesterday +tag")

    def setUp(self):
        """Executed before each test in the class"""

    def test_urgency_real(self):
        """Verify formatting of 'urgency.real' column"""
        code, out, err = self.t("xxx rc.report.xxx.columns:id,urgency.real")
        self.assertIn("11.", out)

    def test_urgency_integer(self):
        """Verify formatting of 'urgency.integer' column"""
        code, out, err = self.t("xxx rc.report.xxx.columns:id,urgency.integer")
        self.assertIn("11", out)
        self.assertNotIn("11.", out)

    def test_urgency_format_unrecognized(self):
        """Verify urgency.donkey formatting fails"""
        code, out, err = self.t.runError("xxx rc.report.xxx.columns:id,urgency.donkey")
        self.assertEqual(err, "Unrecognized column format 'urgency.donkey'\n")


class TestIDFormats(TestCase):
    @classmethod
    def setUpClass(cls):
        """Executed once before any test in the class"""
        cls.t = Task()
        cls.t.config("report.xxx.columns", "id")
        cls.t.config("verbose",            "nothing")

        cls.t("add zero")

    def setUp(self):
        """Executed before each test in the class"""

    def test_id_number(self):
        """Verify formatting of 'id.number' column"""
        code, out, err = self.t("xxx ")
        code, out, err = self.t("xxx rc.report.xxx.columns:id.number")
        self.assertEqual(" 1\n", out)

    def test_id_format_unrecognized(self):
        """Verify id.donkey formatting fails"""
        code, out, err = self.t.runError("xxx rc.report.xxx.columns:id.donkey")
        self.assertEqual(err, "Unrecognized column format 'id.donkey'\n")


class TestStatusFormats(TestCase):
    @classmethod
    def setUpClass(cls):
        """Executed once before any test in the class"""
        cls.t = Task()
        cls.t.config("report.xxx.columns", "id,status")
        cls.t.config("verbose",            "nothing")

        cls.t("add zero")
        cls.t("add one")
        cls.t("2 delete", input="y\n")
        cls.t("log two")
        cls.t("add three due:eom recur:weekly")
        cls.t("add four wait:eom")
        cls.t("list")

    def setUp(self):
        """Executed before each test in the class"""

    def test_status_short(self):
        """Verify formatting of 'status.short' column"""
        code, out, err = self.t("xxx rc.report.xxx.columns:id,status.short")
        self.assertIn(" 1 P", out)
        self.assertIn(" 2 R", out)
        self.assertIn(" 3 W", out)
        self.assertIn(" 4 P", out)
        self.assertIn(" - D", out)
        self.assertIn(" - C", out)

    def test_status_long(self):
        """Verify formatting of 'status.long' column"""
        code, out, err = self.t("xxx rc.report.xxx.columns:id,status.long")
        self.assertIn(" 1 Pending", out)
        self.assertIn(" 2 Recurring", out)
        self.assertIn(" 3 Waiting", out)
        self.assertIn(" 4 Pending", out)
        self.assertIn(" - Deleted", out)
        self.assertIn(" - Completed", out)

    def test_status_format_unrecognized(self):
        """Verify status.donkey formatting fails"""
        code, out, err = self.t.runError("xxx rc.report.xxx.columns:id,status.donkey")
        self.assertEqual(err, "Unrecognized column format 'status.donkey'\n")


class TestRecurringAttributeFormats(TestCase):
    @classmethod
    def setUpClass(cls):
        """Executed once before any test in the class"""
        cls.t = Task()
        cls.t.config("report.xxx.columns", "id")
        cls.t.config("verbose",            "nothing")

        cls.t("add one due:eoy recur:monthly")
        cls.t("list")

    def setUp(self):
        """Executed before each test in the class"""

    def test_recurrence_formats_short(self):
        """Verify formatting of assorted short recurrence columns"""
        code, out, err = self.t("xxx rc.report.xxx.columns:id,status,due,recur.indicator,mask,imask,parent.short")
        self.assertRegex(out, r"1\sRecurring\s+\d{4}-\d{2}-\d{2}\s+R\s+-")
        self.assertRegex(out, r"2\sPending\s+\d{4}-\d{2}-\d{2}\s+R\s+0\s+[0-9a-fA-F]{8}")

    def test_recurrence_formats_long(self):
        """Verify formatting of assorted long recurrence columns"""
        code, out, err = self.t("xxx rc.report.xxx.columns:id,status,due,recur.duration,mask,imask,parent.long")
        self.assertRegex(out, r"1\sRecurring\s+\d{4}-\d{2}-\d{2}\s+P30D\s+-")
        self.assertRegex(out, r"2\sPending\s+\d{4}-\d{2}-\d{2}\s+P30D\s+0\s+[0-9a-fA-F-]{36}")

    def test_recurrence_format_unrecognized(self):
        """Verify *.donkey formatting fails"""
        code, out, err = self.t.runError("xxx rc.report.xxx.columns:id,status,due,recur.donkey,mask,imask,parent.long")
        self.assertEqual(err, "Unrecognized column format 'recur.donkey'\n")

        code, out, err = self.t.runError("xxx rc.report.xxx.columns:id,status,due,recur.duration,mask,imask,parent.donkey")
        self.assertEqual(err, "Unrecognized column format 'parent.donkey'\n")


class TestProjectFormats(TestCase):
    @classmethod
    def setUpClass(cls):
        """Executed once before any test in the class"""
        cls.t = Task()
        cls.t.config("report.xxx.columns", "id,project,description")
        cls.t.config("verbose",            "nothing")

        cls.t("add one   project:TOP")
        cls.t("add two   project:TOP.MIDDLE")
        cls.t("add three project:TOP.MIDDLE.BOTTOM")

    def setUp(self):
        """Executed before each test in the class"""

    def test_project_format_full(self):
        """Verify project.full formatting"""
        code, out, err = self.t("xxx rc.report.xxx.columns:id,project.full,description")
        self.assertRegex(out, r'1\s+TOP\s+one')
        self.assertRegex(out, r'2\s+TOP.MIDDLE\s+two')
        self.assertRegex(out, r'3\s+TOP.MIDDLE.BOTTOM\s+three')

    def test_project_format_parent(self):
        """Verify project.parent formatting"""
        code, out, err = self.t("xxx rc.report.xxx.columns:id,project.parent,description")
        self.assertRegex(out, r'1\s+TOP\s+one')
        self.assertRegex(out, r'2\s+TOP\s+two')
        self.assertRegex(out, r'3\s+TOP\s+three')

    def test_project_format_indented(self):
        """Verify project.indented formatting"""
        code, out, err = self.t("xxx rc.report.xxx.columns:id,project.indented,description")
        self.assertRegex(out, r'1\s+TOP\s+one')
        self.assertRegex(out, r'2\s+MIDDLE\s+two')
        self.assertRegex(out, r'3\s+BOTTOM\s+three')

    def test_project_format_unrecognized(self):
        """Verify project.donkey formatting fails"""
        code, out, err = self.t.runError("xxx rc.report.xxx.columns:id,project.donkey,description")
        self.assertEqual(err, "Unrecognized column format 'project.donkey'\n")


class TestTagsFormats(TestCase):
    @classmethod
    def setUpClass(cls):
        """Executed once before any test in the class"""
        cls.t = Task()
        cls.t.config("report.xxx.columns", "id,tags,description")
        cls.t.config("verbose",            "nothing")

        cls.t("add one +tag1 +tag2")

    def test_tags_format_list(self):
        """Verify tags.list formatting"""
        code, out, err = self.t("xxx rc.report.xxx.columns:id,tags.list")
        self.assertRegex(out, r'1\s+tag1\stag2$')

    def test_tags_format_indicator(self):
        """Verify tags.indicator formatting"""
        code, out, err = self.t("xxx rc.report.xxx.columns:id,tags.indicator")
        self.assertRegex(out, r'1\s+\+$')

    def test_tags_format_count(self):
        """Verify tags.count formatting"""
        code, out, err = self.t("xxx rc.report.xxx.columns:id,tags.count")
        self.assertRegex(out, r'1\s+\[2\]$')

    def test_tags_format_unrecognized(self):
        """Verify tags.donkey formatting fails"""
        code, out, err = self.t.runError("xxx rc.report.xxx.columns:id,tags.donkey,description")
        self.assertEqual(err, "Unrecognized column format 'tags.donkey'\n")


class TestDateFormats(TestCase):
    @classmethod
    def setUpClass(cls):
        """Executed once before any test in the class"""
        cls.t = Task()
        cls.t.config("report.xxx.columns", "id,due")
        cls.t.config("verbose",            "nothing")

        cls.t("add one due:yesterday")
        cls.t("add two due:tomorrow")

    def test_date_format_formatted(self):
        """Verify due.formatted formatting"""
        code, out, err = self.t("xxx rc.report.xxx.columns:id,due.formatted")
        self.assertRegex(out, r'1\s+\d{4}-\d{2}-\d{2}')
        self.assertRegex(out, r'2\s+\d{4}-\d{2}-\d{2}')

    def test_date_format_julian(self):
        """Verify due.julian formatting"""
        code, out, err = self.t("xxx rc.report.xxx.columns:id,due.julian")
        self.assertRegex(out, r'1\s+\d+\.\d+')
        self.assertRegex(out, r'2\s+\d+\.\d+')

    def test_date_format_epoch(self):
        """Verify due.epoch formatting"""
        code, out, err = self.t("xxx rc.report.xxx.columns:id,due.epoch")
        self.assertRegex(out, r'1\s+\d{10}')
        self.assertRegex(out, r'2\s+\d{10}')

    def test_date_format_iso(self):
        """Verify due.iso formatting"""
        code, out, err = self.t("xxx rc.report.xxx.columns:id,due.iso")
        self.assertRegex(out, r'1\s+\d{8}T\d{6}Z')
        self.assertRegex(out, r'2\s+\d{8}T\d{6}Z')

    def test_date_format_age(self):
        """Verify due.age formatting"""
        code, out, err = self.t("xxx rc.report.xxx.columns:id,due.age")
        self.assertRegex(out, r'1\s+[0-9.]+d')
        self.assertRegex(out, r'2\s+-[0-9.]+[hmin]+')

    def test_date_format_remaining(self):
        """Verify due.remaining formatting"""
        code, out, err = self.t("xxx rc.report.xxx.columns:id,due.remaining")
        self.assertRegex(out, r'1')
        self.assertRegex(out, r'2\s+\d+\S+')

    def test_date_format_relative(self):
        """Verify due.relative formatting"""
        code, out, err = self.t("xxx rc.report.xxx.columns:id,due.relative")
        self.assertRegex(out, r'1\s+-[0-9.]+d')
        self.assertRegex(out, r'2\s+[0-9.]+[hmin]+')

    def test_date_format_countdown(self):
        """Verify due.countdown formatting"""
        code, out, err = self.t("xxx rc.report.xxx.columns:id,due.countdown")
        self.assertRegex(out, r'1\s+')
        self.assertRegex(out, r'2\s+\d+\S+')

    def test_date_format_unrecognized(self):
        """Verify due.donkey formatting fails"""
        code, out, err = self.t.runError("xxx rc.report.xxx.columns:id,due.donkey,description")
        self.assertEqual(err, "Unrecognized column format 'due.donkey'\n")


class TestCustomColumns(TestCase):
    def setUp(self):
        """Executed before each test in the class"""
        self.t = Task()

    def test_unrecognized_column(self):
        """verify that using a bogus colum generates an error"""
        self.t.config("report.foo.description", "DESC")
        self.t.config("report.foo.columns",     "id,foo,description")
        self.t.config("report.foo.sort",        "id+")
        self.t.config("report.foo.filter",      "project:A")

        # Generate the usage screen, and locate the custom report on it.
        code, out, err = self.t.runError("foo")
        self.assertIn("Unrecognized column name 'foo'.", err)


class TestUDAFormats(TestCase):
    @classmethod
    def setUpClass(cls):
        """Executed once before any test in the class"""
        cls.t = Task()
        cls.t.config("report.xxx.columns",     "id,priority")
        cls.t.config("verbose",                "nothing")
        cls.t.config("uda.priority.indicator", "P")

        cls.t("add one priority:H")

    def test_uda_format_formatted(self):
        """Verify priority.default formatting"""
        code, out, err = self.t("xxx rc.report.xxx.columns:id,priority.default")
        self.assertRegex(out, r'1\s+H')

    def test_uda_format_indicator(self):
        """Verify priority.indicator formatting"""
        code, out, err = self.t("xxx rc.report.xxx.columns:id,priority.indicator")
        self.assertRegex(out, r'1\s+P')

    def test_uda_format_unrecognized(self):
        """Verify priority.donkey formatting fails"""
        code, out, err = self.t.runError("xxx rc.report.xxx.columns:id,priority.donkey")
        self.assertEqual(err, "Unrecognized column format 'priority.donkey'\n")


        """
depends     list*             1 2 10
            count             [3]
            indicator         D

start       active*           ✓
        """


class TestUDAValueIndicators(TestCase):
    def setUp(self):
        """uda.<name>.<value>.indicator: a symbol for one value of a UDA"""
        self.t = Task()
        self.t.config("verbose", "nothing")
        self.t.config("report.xxx.sort", "id")

    def uda(self, name, type, **indicators):
        self.t.config("uda." + name + ".type", type)
        self.t.config("report.xxx.columns", "id," + name + ".indicator,description")
        for value, symbol in indicators.items():
            self.t.config("uda." + name + "." + value + ".indicator", symbol)

    def rows(self, *args):
        code, out, err = self.t("xxx", *args)
        return [line.lstrip() for line in out.splitlines() if line]

    def test_value_then_attribute_then_default(self):
        """A value's own symbol, else the attribute's, else U; nothing without a value"""
        self.uda("user", "string", djp="B", claude="R")
        self.t("add one user:djp")
        self.t("add two user:claude")
        self.t("add three user:sam")
        self.t("add four")
        self.assertEqual(self.rows(), ["1 B one", "2 R two", "3 U three", "4   four"])

        self.t.config("uda.user.indicator", "P")
        self.assertEqual(self.rows(), ["1 B one", "2 R two", "3 P three", "4   four"])

    def test_empty_value_indicator_falls_back(self):
        """An empty symbol counts as none"""
        self.uda("user", "string", djp="")
        self.t.config("uda.user.indicator", "P")
        self.t("add one user:djp")
        self.assertEqual(self.rows(), ["1 P one"])

    def test_widths(self):
        """The column is as wide as its widest symbol, an emoji two cells"""
        self.uda("user", "string", djp="\U0001f916", ann="abc")
        self.t("add one user:djp")
        self.t("add two user:sam")
        self.assertEqual(self.rows(), ["1 \U0001f916 one", "2  U two"])

        self.t("add three user:ann")
        self.assertEqual(self.rows(), ["1  \U0001f916 one", "2   U two", "3 abc three"])

    def test_exact_value(self):
        """The value is matched whole and with its case, dots and spaces included"""
        self.uda("user", "string", djp="B")
        self.t.config("uda.user.a.b.indicator", "D")
        self.t.config("uda.user.John Smith.indicator", "J")
        self.t("add one user:DJP")
        self.t("add two user:djp2")
        self.t("add three user:a.b")
        self.t(("add", "four", "user:John Smith"))
        self.assertEqual(self.rows(), ["1 U one", "2 U two", "3 D three", "4 J four"])

    def test_priority(self):
        """priority is a UDA too"""
        self.uda("priority", "string", H="!")
        self.t.config("report.xxx.labels", "ID,P,Description")
        self.t("add one priority:H")
        self.t("add two priority:L")
        self.assertEqual(self.rows(), ["1 ! one", "2 U two"])

    def test_numeric(self):
        """Numeric UDAs have value indicators"""
        self.uda("size", "numeric", **{"3": "B"})
        self.t("add one size:3")
        self.t("add two size:4")
        self.assertEqual(self.rows(), ["1 B one", "2 U two"])

    def test_duration(self):
        """Duration UDAs have value indicators, by the value as it is stored"""
        self.uda("est", "duration", P1D="B")
        self.t("add one est:1day")
        self.t("add two est:2days")
        self.assertEqual(self.rows(), ["1 B one", "2 U two"])

    def test_date(self):
        """Date UDAs have value indicators, by the value as it is stored"""
        self.uda("seen", "date", **{"1577880000": "B"})
        self.t("add one seen:1577880000")
        self.t("add two seen:1577880001")
        self.assertEqual(self.rows(), ["1 B one", "2 U two"])


class TestFeature1061(TestCase):
    def setUp(self):
        """Executed before each test in the class"""
        self.t = Task()

    def test_columns(self):
        """1061: Verify 'task columns' works"""
        code, out, err = self.t("columns")
        self.assertIn("description", out)
        self.assertIn("uuid", out)
        self.assertIn("project", out)

    def test_columns_color(self):
        """1061: Verify 'task columns rc._forcecolor:1' works"""
        code, out, err = self.t("columns rc._forcecolor:1")
        self.assertIn("description", out)
        self.assertIn("uuid", out)
        self.assertIn("project", out)

    def test_columns_specific(self):
        """1061: Verify 'task columns escr' works"""
        code, out, err = self.t("columns escr")
        self.assertIn("description", out)
        self.assertNotIn("uuid", out)
        self.assertNotIn("project", out)


if __name__ == "__main__":
    from simpletap import TAPTestRunner
    unittest.main(testRunner=TAPTestRunner())

# vim: ai sts=4 et sw=4 ft=python
