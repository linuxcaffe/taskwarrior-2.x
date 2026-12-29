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


class TestHooksOnAdd(TestCase):
    def setUp(self):
        """Executed before each test in the class"""
        self.t = Task()
        self.t.activate_hooks()

    def test_onadd_builtin_accept(self):
        """on-add-accept - a well-behaved, successful, on-add hook."""
        hookname = 'on-add-accept'
        self.t.hooks.add_default(hookname, log=True)

        code, out, err = self.t("add foo")

        hook = self.t.hooks[hookname]
        hook.assertTriggeredCount(1)
        hook.assertExitcode(0)

        logs = hook.get_logs()
        self.assertEqual(logs["output"]["msgs"][0], "FEEDBACK")

        code, out, err = self.t("1 info")
        self.assertIn("Description   foo", out)

    def test_onadd_builtin_reject(self):
        """on-add-reject - a well-behaved, failing, on-add hook."""
        hookname = 'on-add-reject'
        self.t.hooks.add_default(hookname, log=True)

        code, out, err = self.t.runError("add foo")

        hook = self.t.hooks[hookname]
        hook.assertTriggeredCount(1)
        hook.assertExitcode(1)

        logs = hook.get_logs()
        self.assertEqual(logs["output"]["msgs"][0], "FEEDBACK")

        # task was not added
        code, out, err = self.t.runError("1 info")
        self.assertIn("No matches", err)

    def test_onadd_builtin_misbehave1(self):
        """on-add-misbehave1 - does not consume input."""
        hookname = 'on-add-misbehave1'
        self.t.hooks.add_default(hookname, log=True)

        code, out, err = self.t.runError("add foo")

        hook = self.t.hooks[hookname]
        hook.assertTriggeredCount(1)
        hook.assertExitcode(1)

        logs = hook.get_logs()
        self.assertEqual(logs["output"]["msgs"][0], "FEEDBACK")

    def test_onadd_builtin_misbehave2(self):
        """on-add-misbehave2 - does not emit JSON."""
        hookname = 'on-add-misbehave2'
        self.t.hooks.add_default(hookname, log=True)

        code, out, err = self.t.runError("add foo")
        self.assertIn("Hook Error: Expected 1 JSON task(s), found 0", err)

        hook = self.t.hooks[hookname]
        hook.assertTriggeredCount(1)
        hook.assertExitcode(0)

    def test_onadd_builtin_misbehave3(self):
        """on-add-misbehave3 - emits additional JSON."""
        hookname = 'on-add-misbehave3'
        self.t.hooks.add_default(hookname, log=True)

        code, out, err = self.t.runError("add foo")
        self.assertIn("Hook Error: Expected 1 JSON task(s), found 2", err)

        hook = self.t.hooks[hookname]
        hook.assertTriggeredCount(1)
        hook.assertExitcode(0)

    def test_onadd_builtin_misbehave4(self):
        """on-add-misbehave4 - emits different task JSON."""
        hookname = 'on-add-misbehave4'
        self.t.hooks.add_default(hookname, log=True)

        code, out, err = self.t.runError("add foo")
        self.assertIn("Hook Error: JSON must be for the same task:", err)

        hook = self.t.hooks[hookname]
        hook.assertTriggeredCount(1)
        hook.assertExitcode(0)

        logs = hook.get_logs()
        self.assertEqual(logs["output"]["msgs"][0], "FEEDBACK")

    def test_onadd_builtin_misbehave5(self):
        """on-add-misbehave5 - emits syntactically wrong JSON."""
        hookname = 'on-add-misbehave5'
        self.t.hooks.add_default(hookname, log=True)

        code, out, err = self.t.runError("add foo")
        self.assertIn("Hook Error: JSON syntax error in: {\"}", err)

        hook = self.t.hooks[hookname]
        hook.assertTriggeredCount(1)
        hook.assertExitcode(0)
        hook.assertInvalidJSONOutput()

        logs = hook.get_logs()
        self.assertEqual(logs["output"]["msgs"][0], "FEEDBACK")

    def test_onadd_builtin_misbehave6(self):
        """on-add-misbehave6 - emits incomplete JSON."""
        hookname = 'on-add-misbehave6'
        self.t.hooks.add_default(hookname, log=True)

        code, out, err = self.t.runError("add foo")
        self.assertIn("Hook Error: JSON Object missing 'uuid' attribute from hook script: on-add-misbehave6", err)

        hook = self.t.hooks[hookname]
        hook.assertTriggeredCount(1)
        hook.assertExitcode(0)

        logs = hook.get_logs()
        self.assertEqual(logs["output"]["msgs"][0], "FEEDBACK")

    def test_onadd_escaped_emoji(self):
        """on-add - an emoji that a hook hands back as \\ud83c\\udf89 is stored as that emoji"""
        # What Python's json.dumps writes, unless told not to
        self.t.hooks.add("on-add-escapes", "#!/usr/bin/env python3\n"
                                           "import json, sys\n"
                                           "print(json.dumps(json.loads(sys.stdin.buffer.readline().decode())))\n")

        self.t("add party \U0001f389 caf\u00e9")

        with open(os.path.join(self.t.datadir, "pending.data"), "rb") as f:
            self.assertIn("party \U0001f389 caf\u00e9".encode("utf-8"), f.read())

        code, out, err = self.t("_get 1.description")
        self.assertEqual("party \U0001f389 caf\u00e9\n", out)

    def test_onadd_escaped_tags(self):
        """on-add - escaped tags from a hook are stored as those tags, and found"""
        self.t.hooks.add("on-add-escapes", "#!/usr/bin/env python3\n"
                                           "import json, sys\n"
                                           "task = json.loads(sys.stdin.buffer.readline().decode())\n"
                                           "task['tags'].append('c/d')\n"
                                           "print(json.dumps(task))\n")

        tags = ["\U0001f697", "caf\u00e9", 'a"b', "plain"]
        self.t(["add", "drive"] + ["+" + tag for tag in tags])
        tags.append("c/d")

        self.assertEqual(sorted(tags), sorted(self.t.export()[0]["tags"]))
        for tag in ["\U0001f697", "caf\u00e9", "plain"]:
            code, out, err = self.t("+" + tag + " count")
            self.assertEqual("1\n", out, tag)

        # A slash needs no escape, and older versions would keep the backslash
        code, out, err = self.t("export")
        self.assertIn('"c/d"', out)
        self.t(("1", "modify", "+again"))
        self.assertEqual(sorted(tags + ["again"]), sorted(self.t.export()[0]["tags"]))

if __name__ == "__main__":
    from simpletap import TAPTestRunner
    unittest.main(testRunner=TAPTestRunner())

# vim: ai sts=4 et sw=4 ft=python
