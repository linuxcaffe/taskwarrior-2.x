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

#ifndef INCLUDED_RECURRENCE
#define INCLUDED_RECURRENCE

#include <Task.h>
#include <map>
#include <set>
#include <string>
#include <vector>

// Recurring tasks, by the rules of 'r' (see RecurRule).
//
// A template (status:recurring) holds the rule, and has one open instance at a time, the task to
// work on.  Finishing, deleting or expiring that one makes the next.
//
//   Template:  r, type (period, chain), ranchor (due, sched: the date r counts from), rlast (the
//              last instance's number), rend (none after this), and offsets from the anchor:
//              rwait, rscheduled, runtil (due-10d, or someday).  The anchor stays the one that
//              it was made with
//   Instance:  rtemplate (the template's UUID), rindex (its number)
//
// The recurrence-overhaul hook gives Taskwarrior 2.6 the same recurrence, on the same data, and
// where it is installed the work is left to it.  Taskwarrior's older recurrence (recur, mask,
// parent) is in recur.cpp; the two don't touch each other's tasks.  'task convert' makes the one of
// the other.
//
// TDB2 calls adding/changing before hooks run, which may refuse the task by throwing, and
// added/changed once it is stored.  Context calls spawn, before the commit.
class Recurrence
{
public:
  static const std::vector <std::string>& attributes ();
  static bool enabled ();                        // rc.recurrence.rules
  static bool isUsersOwn (const std::string&);   // A UDA of that name, not for recurrence
  static bool isRecurR (const Task&);            // 'recur' means 'r' for this task
  static std::string fromRecur (const std::string&);
  static bool wantsTemplate (const Task&);       // A plain task that was given 'r'

  bool active () const;                          // Enabled, and not the hook's job

  void adding (Task&) const;
  void added (const Task&);
  void changing (const Task&, Task&) const;
  void changed (const Task&, const Task&);

  void beforeReport ();
  void spawn ();                                 // The next instance, where there is none

  // A template of the older recurrence, as one with 'r'
  struct Conversion
  {
    Task templ                    {};
    std::vector <Task> instances  {};            // The open ones, changed
    std::string problem           {};            // Why it can't be converted
    std::string text              {};            // What will change
  };

  Conversion conversion (const Task&) const;
  void convert (Conversion&);

private:
  struct Dates
  {
    std::map <std::string, time_t> at {};        // None: they can't be computed
    bool ended                        {false};   // Past rend
    std::string problem               {};
  };

  void create (Task&) const;
  void changeTemplate (const Task&, Task&) const;
  void changeInstance (const Task&, Task&) const;
  void syncInstance (const Task&, const Task&) const;
  void spawnFor (Task);

  static Dates dates (const Task&, long, time_t completed = 0, bool periodic = false);
  static bool openInstance (const std::string&, Task&);
  static time_t lastFinished (const Task&);

private:
  std::map <std::string, Task> _finished {};     // By template: the instance that ended
  std::vector <Task>           _ended    {};     // Templates completed or deleted
  std::set <std::string>       _touched  {};     // Templates added or changed
};

#endif
////////////////////////////////////////////////////////////////////////////////
