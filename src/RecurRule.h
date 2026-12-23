////////////////////////////////////////////////////////////////////////////////
//
// Copyright 2006 - 2021, Tomas Babej, Paul Beckingham, Federico Hernandez.
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included
// in all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
// OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
// THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.
//
// https://www.opensource.org/licenses/mit-license.php
//
////////////////////////////////////////////////////////////////////////////////


#ifndef INCLUDED_RECURRULE
#define INCLUDED_RECURRULE

#include <ctime>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

// What a recurring template's 'r' means, and the dates it gives.
//
//   auto rule = RecurRule::parse ("1mo");    // RecurRuleError for anything else
//   rule.nth (anchor, n);                    // Periodic: instance n, 1 is the anchor itself
//   rule.after (completed);                  // Chained: the next one after a completion
//   rule.offset (due, -1);                   // Relative dates: due-1mo (periods only)
//
// There are two kinds: periods ("this long": 7d, 2w, 1mo, P1M, monthly) and position rules
// ("on these calendar dates": m:2tue, w:mon,fri, m:lbd@t=09:00).
//
// The recurrence-overhaul hook has the same rules in Python (recurrence_rules.py), and the two must
// give the same dates and the same messages: test/recur_rule.txt is checked by both.  Nothing here
// depends on the rest of Taskwarrior.

class RecurRuleError : public std::runtime_error
{
public:
  RecurRuleError (const std::string& message, size_t pos)
  : std::runtime_error (message)
  , _pos (pos)
  {
  }

  size_t pos () const { return _pos; }    // The character of r, from 0, where the problem is

private:
  size_t _pos;
};

class RecurRule
{
public:
  class Node;                             // Part of a position rule

  static RecurRule parse (const std::string&);

  bool isPosition () const { return _node != nullptr; }
  const std::string& text () const { return _text; }

  time_t nth (time_t anchor, int n) const;
  time_t after (time_t) const;
  time_t offset (time_t, int sign) const;

  // The calendar months of a period that is nothing else, or 0.
  long long months () const { return _node || _days || _seconds ? 0 : _months; }

  // Whether both are the same period, however they were typed (monthly, 1mo, P1M).
  bool samePeriod (const RecurRule&) const;

private:
  friend class RecurRuleParser;

  std::string _text {};
  long long _months {0};                  // Calendar months per step (periodic)
  long long _days {0};                    // Whole local days per step
  long long _seconds {0};                 // Elapsed seconds per step
  long long _chained {0};                 // Days the months count as on a chained template
  std::shared_ptr <const Node> _node {};  // Position rules only
};

#endif
////////////////////////////////////////////////////////////////////////////////
