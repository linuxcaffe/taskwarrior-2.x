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

#include <cmake.h>
#include <CmdConvert.h>
#include <Context.h>
#include <Filter.h>
#include <Recurrence.h>
#include <format.h>
#include <main.h>
#include <iostream>
#include <set>

////////////////////////////////////////////////////////////////////////////////
CmdConvert::CmdConvert ()
{
  _keyword               = "convert";
  _usage                 = "task <filter> convert";
  _description           = "Converts recurring tasks from the older 'recur' to 'r'";
  _read_only             = false;
  _displays_id           = false;
  _needs_confirm         = true;
  _needs_gc              = true;
  _uses_context          = false;                // Without a filter, it means all
  _accepts_filter        = true;
  _accepts_modifications = false;
  _accepts_miscellaneous = false;
  _category              = Command::Category::operation;
}

////////////////////////////////////////////////////////////////////////////////
// Shows what will become of each series first, and then asks.
int CmdConvert::execute (std::string&)
{
  auto& recurrence = Context::getContext ().recurrence;
  auto& tdb2 = Context::getContext ().tdb2;

  if (! Recurrence::enabled ())
    throw std::string ("Recurrence by 'r' is switched off, by rc.recurrence.rules.");
  if (! recurrence.active ())
    throw std::string ("The recurrence-overhaul hook makes the recurring tasks here, and it's an older version.\n"
                       "Update it first (tw -u recurrence-overhaul), or remove it.");

  // Showing what will change, and asking, is what a command without a filter needs.  If nothing will
  // be asked, it does need a filter.
  Filter filter;
  if (Context::getContext ().config.getBoolean ("confirmation"))
    filter.disableSafety ();

  std::vector <Task> filtered;
  filter.subset (filtered);

  // An instance stands for its series.
  std::vector <Task> templates;
  std::set <std::string> seen;
  for (const auto& task : filtered)
  {
    auto uuid = task.get ("parent") != "" ? task.get ("parent") : task.get ("uuid");
    Task found;
    if (seen.insert (uuid).second &&
        tdb2.pending.get (uuid, found) &&
        found.getStatus () == Task::recurring &&
        found.get ("recur") != "")
      templates.push_back (found);
  }

  if (! templates.size ())
  {
    Context::getContext ().footnote ("No tasks that recur the older way, by 'recur'.");
    return 1;
  }

  std::vector <Recurrence::Conversion> conversions;
  auto left = 0;
  for (const auto& task : templates)
  {
    auto conversion = recurrence.conversion (task);
    std::cout << format ("'{1}', recur:{2}\n", task.get ("description"), task.get ("recur"));
    if (conversion.problem == "")
    {
      std::cout << conversion.text;
      conversions.push_back (conversion);
    }
    else
    {
      std::cout << format ("  is left as it is: {1}\n", conversion.problem);
      ++left;
    }
  }

  auto count = 0;
  for (auto& conversion : conversions)
    if (permission (format ("Convert '{1}'?", conversion.templ.get ("description")),
                    conversions.size ()))
    {
      recurrence.convert (conversion);
      ++count;
    }

  feedback_affected (count == 1 ? "Converted {1} recurring task." : "Converted {1} recurring tasks.", count);
  if (left)
    Context::getContext ().footnote (format (left == 1 ? "{1} was left as it is." : "{1} were left as they are.", left));

  return count ? 0 : 1;
}

////////////////////////////////////////////////////////////////////////////////
