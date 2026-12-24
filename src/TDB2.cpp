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
#include <TDB2.h>
#include <fstream>
#include <iostream>
#include <sstream>
#include <algorithm>
#include <list>
#include <set>
#include <stdlib.h>
#include <signal.h>
#include <Context.h>
#include <Recurrence.h>
#include <Color.h>
#include <Datetime.h>
#include <Table.h>
#include <shared.h>
#include <format.h>
#include <main.h>
#include <util.h>

#define STRING_TDB2_REVERTED         "Modified task reverted."

bool TDB2::debug_mode = false;

////////////////////////////////////////////////////////////////////////////////
TF2::TF2 ()
: _read_only (false)
, _dirty (false)
, _loaded_tasks (false)
, _loaded_lines (false)
, _has_ids (false)
, _auto_dep_scan (false)
{
}

////////////////////////////////////////////////////////////////////////////////
TF2::~TF2 ()
{
  if (_dirty && TDB2::debug_mode)
    std::cout << format ("Exiting with unwritten changes to {1}\n", std::string (_file));
}

////////////////////////////////////////////////////////////////////////////////
void TF2::target (const std::string& f)
{
  _file = File (f);

  // A missing file is not considered unwritable.
  _read_only = false;
  if (_file.exists () && ! _file.writable ())
    _read_only = true;
}

////////////////////////////////////////////////////////////////////////////////
const std::vector <Task>& TF2::get_tasks ()
{
  if (! _loaded_tasks)
    load_tasks ();

  return _tasks;
}

////////////////////////////////////////////////////////////////////////////////
const std::vector <std::string>& TF2::get_lines ()
{
  if (! _loaded_lines)
    load_lines ();

  return _lines;
}

////////////////////////////////////////////////////////////////////////////////
// Locate task by id.
bool TF2::get (int id, Task& task)
{
  if (! _loaded_tasks)
    load_tasks ();

  // This is an optimization.  Since the 'id' is based on the line number of
  // pending.data file, the task in question cannot appear earlier than line
  // (id - 1) in the file.  It can, however, appear significantly later because
  // it is not known how recent a GC operation was run.
  for (unsigned int i = id - 1; i < _tasks.size (); ++i)
  {
    if (_tasks[i].id == id)
    {
      task = _tasks[i];
      return true;
    }
  }

  return false;
}

////////////////////////////////////////////////////////////////////////////////
// Locate task by uuid, which may be a partial UUID.
bool TF2::get (const std::string& uuid, Task& task)
{
  if (! _loaded_tasks)
    load_tasks ();

  if (_tasks_map.size () > 0 && uuid.size () == 36)
  {
    // Fast lookup, same result as below. Only used during "task import".
    auto i = _tasks_map.find (uuid);
    if (i != _tasks_map.end ())
    {
      task = i->second;
      return true;
    }
  }
  else
  {
    // Slow lookup, same result as above.
    for (auto& i : _tasks)
    {
      if (closeEnough (i.get ("uuid"), uuid, uuid.length ()))
      {
        task = i;
        return true;
      }
    }
  }

  return false;
}

////////////////////////////////////////////////////////////////////////////////
bool TF2::has (const std::string& uuid)
{
  if (! _loaded_tasks)
    load_tasks ();

  for (auto& i : _tasks)
    if (i.get ("uuid") == uuid)
      return true;

  return false;
}

////////////////////////////////////////////////////////////////////////////////
void TF2::add_task (Task& task)
{
  _tasks.push_back (task);           // For subsequent queries
  _added_tasks.push_back (task);     // For commit/synch

  // For faster lookup
  if (Context::getContext ().cli2.getCommand () == "import")
    _tasks_map.emplace (task.get("uuid"), task);

  Task::status status = task.getStatus ();
  if (task.id == 0 &&
      (status == Task::pending   ||
       status == Task::recurring ||
       status == Task::waiting))
  {
    task.id = Context::getContext ().tdb2.next_id ();
  }

  _I2U[task.id] = task.get ("uuid");
  _U2I[task.get ("uuid")] = task.id;

  _dirty = true;
}

////////////////////////////////////////////////////////////////////////////////
bool TF2::modify_task (const Task& task)
{
  std::string uuid = task.get ("uuid");

  if (Context::getContext ().cli2.getCommand () == "import")
  {
    // Update map used for faster lookup
    auto i = _tasks_map.find (uuid);
    if (i != _tasks_map.end ())
    {
      i->second = task;
    }
  }

  for (auto& i : _tasks)
  {
    if (i.get ("uuid") == uuid)
    {
      // Modify in-place.
      i = task;
      _modified_tasks.push_back (task);
      _dirty = true;

      return true;
    }
  }

  return false;
}

////////////////////////////////////////////////////////////////////////////////
bool TF2::purge_task (const Task& task)
{
  // Bail out if task is not found in this file
  std::string uuid = task.get ("uuid");
  if (!has (uuid))
    return false;

  // Mark the task to be purged
  _purged_tasks.insert (uuid);
  _dirty = true;

  return true;
}

////////////////////////////////////////////////////////////////////////////////
void TF2::add_line (const std::string& line)
{
  _lines.push_back (line);
  _added_lines.push_back (line);
  _dirty = true;
}

////////////////////////////////////////////////////////////////////////////////
void TF2::clear_tasks ()
{
  _tasks.clear ();
  _dirty = true;
}

////////////////////////////////////////////////////////////////////////////////
void TF2::clear_lines ()
{
  _lines.clear ();
  _dirty = true;
}

////////////////////////////////////////////////////////////////////////////////
// Whether tasks are written as JSON lines.  Both formats are always read.
static bool writes_json ()
{
  auto wanted = Context::getContext ().config.get ("data.format");
  if (wanted != "json" && wanted != "ff4")
    throw format ("The 'data.format' setting may be 'ff4' or 'json', not '{1}'.", wanted);

  return wanted == "json";
}

////////////////////////////////////////////////////////////////////////////////
// Whether this line of pending.data or completed.data, in either format, is that task.
static bool is_task (const std::string& line, const std::string& uuid)
{
  return line.find ((line[0] == '{' ? "\"uuid\":\"" : "uuid:\"") + uuid + '"') != std::string::npos;
}

////////////////////////////////////////////////////////////////////////////////
// Top-down recomposition.
void TF2::commit ()
{
  // The _dirty flag indicates that the file needs to be written.
  if (_dirty)
  {
    // Special case: added but no modified means just append to the file.
    if (!_modified_tasks.size () && !_purged_tasks.size () &&
        (_added_tasks.size () || _added_lines.size ()))
    {
      // Composed before the file is touched: a failure here changes nothing.
      std::vector <std::string> composed;
      if (_added_tasks.size ())
      {
        auto json = writes_json ();
        for (auto& task : _added_tasks)
          composed.push_back (task.composeLine (json) + '\n');
      }

      if (_file.open ())
      {
        if (Context::getContext ().config.getBoolean ("locking"))
          _file.lock ();

        // Write out all the added tasks.
        _file.append (std::string(""));  // Seek to end of file
        for (auto& line : composed)
          _file.write_raw (line);

        _added_tasks.clear ();

        // Write out all the added lines.
        _file.append (_added_lines);

        _added_lines.clear ();
        _file.close ();
        _dirty = false;
      }
    }
    else
    {
      // Only write out _tasks, because any deltas have already been applied.
      // Composed before the file is truncated: a failure here changes nothing.
      std::vector <std::string> composed;
      if (_tasks.size ())
      {
        auto json = writes_json ();
        for (auto& task : _tasks)
          // Skip over the tasks that are marked to be purged
          if (_purged_tasks.find (task.get ("uuid")) == _purged_tasks.end ())
            composed.push_back (task.composeLine (json) + '\n');
      }

      if (_file.open ())
      {
        if (Context::getContext ().config.getBoolean ("locking"))
          _file.lock ();

        // Truncate the file and rewrite.
        _file.truncate ();

        _file.append (std::string(""));  // Seek to end of file
        for (auto& line : composed)
          _file.write_raw (line);

        // Write out all the added lines.
        _file.append (_added_lines);

        _added_lines.clear ();
        _file.close ();
        _dirty = false;
      }
    }
  }
}

////////////////////////////////////////////////////////////////////////////////
// Load a single Task object, handle necessary plumbing work
Task TF2::load_task (const std::string& line)
{
  Task task (line);

  // Some tasks get an ID.
  if (_has_ids)
  {
    Task::status status = task.getStatus ();
    // Completed / deleted tasks in pending.data get an ID if GC is off.
    if (! Context::getContext ().run_gc ||
        (status != Task::completed && status != Task::deleted))
      task.id = Context::getContext ().tdb2.next_id ();
  }

  // Maintain mapping for ease of link/dependency resolution.
  // Note that this mapping is not restricted by the filter, and is
  // therefore a complete set.
  if (task.id)
  {
    _I2U[task.id] = task.get ("uuid");
    _U2I[task.get ("uuid")] = task.id;
  }

  return task;
}

////////////////////////////////////////////////////////////////////////////////
// Check whether task needs to be relocated to pending/completed,
// or needs to be 'woken'.
void TF2::load_gc (Task& task)
{
  Datetime now;

  std::string status = task.get ("status");
  if (status == "pending" ||
      status == "recurring")
  {
    Context::getContext ().tdb2.pending._tasks.push_back (task);
  }
  // 2.6.0: Waiting status is deprecated. Convert to pending to upgrade status
  // field value in the data files.
  else if (status == "waiting")
  {
    task.set ("status", "pending");
    Context::getContext ().tdb2.pending._tasks.push_back (task);
    Context::getContext ().tdb2.pending._dirty = true;
  }
  else
  {
    Context::getContext ().tdb2.completed._tasks.push_back (task);
  }
}

////////////////////////////////////////////////////////////////////////////////
void TF2::load_tasks (bool from_gc /* = false */)
{
  Timer timer;

  if (! _loaded_lines)
  {
    load_lines ();

    // Apply previously added lines.
    for (auto& line : _added_lines)
      _lines.push_back (line);
  }

  // Reduce unnecessary allocations/copies.
  // Calling it on _tasks is the right thing to do even when from_gc is set.
  _tasks.reserve (_lines.size ());

  int line_number = 0;  // Used for error message in catch block.
  try
  {
    for (auto& line : _lines)
    {
      ++line_number;
      auto task = load_task (line);

      if (from_gc)
        load_gc (task);
      else
        _tasks.push_back (task);

      if (Context::getContext ().cli2.getCommand () == "import")  // For faster lookup only
        _tasks_map.emplace (task.get("uuid"), task);
    }

    // TDB2::gc() calls this after loading both pending and completed
    if (_auto_dep_scan && !from_gc)
      dependency_scan ();

    _loaded_tasks = true;
  }

  catch (const std::string& e)
  {
    throw e + format (" in {1} at line {2}", _file._data, line_number);
  }

  Context::getContext ().time_load_us += timer.total_us ();
}

////////////////////////////////////////////////////////////////////////////////
void TF2::load_lines ()
{
  if (_file.open ())
  {
    if (Context::getContext ().config.getBoolean ("locking"))
      _file.lock ();

    _file.read (_lines);
    _file.close ();
    _loaded_lines = true;
  }
}

////////////////////////////////////////////////////////////////////////////////
std::string TF2::uuid (int id)
{
  if (! _loaded_tasks)
  {
    load_tasks ();

    // Apply previously added tasks.
    for (auto& task : _added_tasks)
      _tasks.push_back (task);
  }

  auto i = _I2U.find (id);
  if (i != _I2U.end ())
    return i->second;

  return "";
}

////////////////////////////////////////////////////////////////////////////////
int TF2::id (const std::string& uuid)
{
  if (! _loaded_tasks)
  {
    load_tasks ();

    // Apply previously added tasks.
    for (auto& task : _added_tasks)
      _tasks.push_back (task);
  }

  auto i = _U2I.find (uuid);
  if (i != _U2I.end ())
    return i->second;

  return 0;
}

////////////////////////////////////////////////////////////////////////////////
void TF2::has_ids ()
{
  _has_ids = true;
}

////////////////////////////////////////////////////////////////////////////////
void TF2::auto_dep_scan ()
{
  _auto_dep_scan = true;
}

////////////////////////////////////////////////////////////////////////////////
// Completely wipe it all clean.
void TF2::clear ()
{
  _read_only       = false;
  _dirty           = false;
  _loaded_tasks    = false;
  _loaded_lines    = false;

  // Note that these are deliberately not cleared.
  //_file._data      = "";
  //_has_ids         = false;
  //_auto_dep_scan   = false;

  _tasks.clear ();
  _added_tasks.clear ();
  _modified_tasks.clear ();
  _purged_tasks.clear ();
  _lines.clear ();
  _added_lines.clear ();
  _I2U.clear ();
  _U2I.clear ();
}

////////////////////////////////////////////////////////////////////////////////
// For any task that has depenencies, follow the chain of dependencies until the
// end.  Along the way, update the Task::is_blocked and Task::is_blocking data
// cache.
void TF2::dependency_scan ()
{
  // Iterate and modify TDB2 in-place.  Don't do this at home.
  for (auto& left : _tasks)
  {
    for (auto& dep : left.getDependencyUUIDs ())
    {
      for (auto& right : _tasks)
      {
        if (right.get ("uuid") == dep)
        {
          // GC hasn't run yet, check both tasks for their current status
          Task::status lstatus = left.getStatus ();
          Task::status rstatus = right.getStatus ();
          if (lstatus != Task::completed &&
              lstatus != Task::deleted &&
              rstatus != Task::completed &&
              rstatus != Task::deleted)
          {
            left.is_blocked = true;
            right.is_blocking = true;
          }

          // Only want to break out of the "right" loop.
          break;
        }
      }
    }
  }
}

////////////////////////////////////////////////////////////////////////////////
const std::string TF2::dump ()
{
  Color red    ("rgb500 on rgb100");
  Color yellow ("rgb550 on rgb220");
  Color green  ("rgb050 on rgb010");

  // File label.
  std::string label;
  auto slash = _file._data.rfind ('/');
  if (slash != std::string::npos)
    label = rightJustify (_file._data.substr (slash + 1), 14);

  // File mode.
  std::string mode = std::string (_file.exists () && _file.readable () ? "r" : "-") +
                     std::string (_file.exists () && _file.writable () ? "w" : "-");
       if (mode == "r-") mode = red.colorize (mode);
  else if (mode == "rw") mode = green.colorize (mode);
  else                   mode = yellow.colorize (mode);

  // Hygiene.
  std::string hygiene = _dirty ? red.colorize ("O") : green.colorize ("-");

  std::string tasks          = green.colorize  (rightJustifyZero ((int) _tasks.size (),          4));
  std::string tasks_added    = red.colorize    (rightJustifyZero ((int) _added_tasks.size (),    3));
  std::string tasks_modified = yellow.colorize (rightJustifyZero ((int) _modified_tasks.size (), 3));
  std::string tasks_purged   = red.colorize    (rightJustifyZero ((int) _purged_tasks.size (),   3));
  std::string lines          = green.colorize  (rightJustifyZero ((int) _lines.size (),          4));
  std::string lines_added    = red.colorize    (rightJustifyZero ((int) _added_lines.size (),    3));

  char buffer[256];  // Composed string is actually 246 bytes.  Yikes.
  snprintf (buffer, 256, "%14s %s %s T%s+%s~%s-%s L%s+%s",
            label.c_str (),
            mode.c_str (),
            hygiene.c_str (),
            tasks.c_str (),
            tasks_added.c_str (),
            tasks_modified.c_str (),
            tasks_purged.c_str (),
            lines.c_str (),
            lines_added.c_str ());

  return std::string (buffer);
}

////////////////////////////////////////////////////////////////////////////////
TDB2::TDB2 ()
: _location ("")
, _id (1)
{
  // Mark the pending file as the only one that has ID numbers.
  pending.has_ids ();

  // Indicate that dependencies should be automatically scanned on startup,
  // setting Task::is_blocked and Task::is_blocking accordingly.
  pending.auto_dep_scan ();
}

////////////////////////////////////////////////////////////////////////////////
// Once a location is known, the files can be set up.  Note that they are not
// read.
void TDB2::set_location (const std::string& location)
{
  _location = location;

  pending.target   (location + "/pending.data");
  completed.target (location + "/completed.data");
  undo.target      (location + "/undo.data");
  backlog.target   (location + "/backlog.data");
  _synced_before = unknown;
}

////////////////////////////////////////////////////////////////////////////////
// What to call a task in a message: its ID, or else the start of its UUID. Hooks return
// a task without its ID.
static std::string taskName (const Task& task)
{
  auto id = task.id ? task.id : Context::getContext ().tdb2.id (task.get ("uuid"));
  return id ? format (id) : task.identifier (true);
}

////////////////////////////////////////////////////////////////////////////////
static std::string misorderedError (
  const Task& task,
  const std::pair <std::string, std::string>& pair,
  bool addition)
{
  auto text = task.misorderedText (pair);
  std::string hint = pair.first == "wait" ? " To put a task aside, use wait:someday." : "";
  return addition ? format ("The task was not added: its {1}.{2}", text, hint)
                  : format ("Nothing was changed: task {1}'s {2}.{3}", taskName (task), text, hint);
}

////////////////////////////////////////////////////////////////////////////////
// Dates that the command line put in an impossible order are refused, before any hook
// runs. Tasks that got such dates another way (2.6, import, sync) can still be changed.
//
// Returns the pairs that can't be judged until hooks have run.
static Task::DatePairs refuseMisorderedDates (const Task& task, bool addition)
{
  Task::DatePairs undecided;
  for (const auto& pair : task.misorderedDates (true))
  {
    if (task.given_dates.count (pair.first) ||
        task.given_dates.count (pair.second))
    {
      if (! task.hooksMayReorder (pair))
        throw misorderedError (task, pair, addition);

      undecided.push_back (pair);
    }
  }

  return undecided;
}

////////////////////////////////////////////////////////////////////////////////
// Once hooks have run: an order that they didn't put right is refused as well. One that
// they brought about is not the user's doing, and gets a warning.
static void refuseMisorderedDates (
  const Task& task,
  const Task::DatePairs& undecided,
  bool addition)
{
  for (const auto& pair : task.misorderedDates (true))
    if (std::find (undecided.begin (), undecided.end (), pair) != undecided.end ())
      throw misorderedError (task, pair, addition);
}

////////////////////////////////////////////////////////////////////////////////
// Add the new task to the appropriate file.
void TDB2::add (Task& task, bool add_to_backlog /* = true */)
{
  auto& recurrence = Context::getContext ().recurrence;

  // A task that recurs becomes a template.  It may count from a default date.
  auto defaults = add_to_backlog;
  if (add_to_backlog && Recurrence::wantsTemplate (task))
  {
    task.validate (true);
    recurrence.adding (task);
    defaults = false;
  }

  refuseMisorderedDates (task, true);

  // Ensure the task is consistent, and provide defaults if necessary.
  // bool argument to validate() is "applyDefault". Pass add_to_backlog through
  // in order to not apply defaults to synchronized tasks.
  task.validate (defaults);
  auto undecided = refuseMisorderedDates (task, true);
  std::string uuid = task.get ("uuid");

  // If the tasks are loaded, then verify that this uuid is not already in
  // the file.
  if (!verifyUniqueUUID (uuid))
    throw format ("Cannot add task because the uuid '{1}' is not unique.", uuid);

  // Only locally-added tasks trigger hooks.  This means that tasks introduced
  // via 'sync' do not trigger hooks.
  if (add_to_backlog)
  {
    Context::getContext ().hooks.onAdd (task);

    // In case it's a hook that gave it 'r'.
    if (Recurrence::wantsTemplate (task))
      recurrence.adding (task);
  }

  refuseMisorderedDates (task, undecided, true);

  update (task, add_to_backlog, true);

  if (add_to_backlog)
    recurrence.added (task);
}

////////////////////////////////////////////////////////////////////////////////
void TDB2::modify (Task& task, bool add_to_backlog /* = true */)
{
  auto& recurrence = Context::getContext ().recurrence;

  // Get the unmodified task as reference, so that recurrence and the hooks can compare.
  std::string uuid = task.get ("uuid");
  Task original;
  if (add_to_backlog && get (uuid, original))
    recurrence.changing (original, task);

  auto undecided = refuseMisorderedDates (task, false);

  // Ensure the task is consistent.
  task.validate (false);

  if (add_to_backlog)
  {
    Context::getContext ().hooks.onModify (original, task);

    // In case it's a hook that gave it 'r'.
    if (original.get ("r") == "" && Recurrence::wantsTemplate (task))
      recurrence.changing (original, task);
  }

  refuseMisorderedDates (task, undecided, false);

  update (task, add_to_backlog);

  if (add_to_backlog)
    recurrence.changed (original, task);
}

////////////////////////////////////////////////////////////////////////////////
// For what recurrence does by itself: as is, and hooks don't run.
void TDB2::store (Task& task, bool addition)
{
  update (task, true, addition, true);
}

////////////////////////////////////////////////////////////////////////////////
bool TDB2::changed () const
{
  return pending._dirty || completed._dirty;
}

////////////////////////////////////////////////////////////////////////////////
void TDB2::purge (Task& task)
{
  // Delete the task from completed.data
  completed.purge_task (task);
}

////////////////////////////////////////////////////////////////////////////////
void TDB2::update (
  Task& task,
  const bool add_to_backlog,
  const bool addition /* = false */,
  const bool quiet    /* = false */)
{
  // Validate to add metadata.
  task.validate (false);

  // If the task already exists, it is a modification, else addition.
  Task original;
  if (not addition && get (task.get ("uuid"), original))
  {
    // Update only if the tasks differ
    if (task == original)
      return;

    if (add_to_backlog)
    {
      // All locally modified tasks are timestamped, implicitly overwriting any
      // changes the user or hooks tried to apply to the "modified" attribute.
      task.setAsNow ("modified");
    }

    // Update the task, wherever it is.
    if (!pending.modify_task (task))
      completed.modify_task (task);

    // time <time>
    // old <task>
    // new <task>
    // ---
    undo.add_line ("time " + Datetime ().toEpochString () + '\n');
    undo.add_line ("old " + original.composeF4 () + '\n');
    undo.add_line ("new " + task.composeF4 () + '\n');
    undo.add_line ("---\n");
  }
  else
  {
    // Add new task to either pending or completed.
    std::string status = task.get ("status");
    if (status == "completed" ||
        status == "deleted")
      completed.add_task (task);
    else
      pending.add_task (task);

    // Add undo data lines:
    //   time <time>
    //   new <task>
    //   ---
    undo.add_line ("time " + Datetime ().toEpochString () + '\n');
    undo.add_line ("new " + task.composeF4 () + '\n');
    undo.add_line ("---\n");
  }

  // Now that a new task has its ID, warn about dates that are out of order.
  if (! quiet)
    for (const auto& pair : task.misorderedDates (false))
      Context::getContext ().footnote (format ("Warning: Task {1}'s {2}.",
                                               taskName (task),
                                               task.misorderedText (pair)));

  // Add task to backlog.  Composed even if it isn't kept: this is what refuses a
  // date that can't be written, before anything is saved.
  if (add_to_backlog)
  {
    auto json = task.composeJSON ();
    if (keeps_backlog ())
      backlog.add_line (json + '\n');
  }
}

////////////////////////////////////////////////////////////////////////////////
// backlog.data holds the changes that a Taskserver doesn't have yet, so without
// one it would only grow. A folder that did sync with one goes on keeping them:
// if the server comes back, it must get what changed meanwhile. A folder that
// never did sends all its tasks the first time.
bool TDB2::keeps_backlog ()
{
  return Context::getContext ().config.get ("taskd.server") != "" ||
         synced_before ();
}

////////////////////////////////////////////////////////////////////////////////
// The server's sync key is the first line: a sync leaves only that.
bool TDB2::synced_before ()
{
  if (_synced_before == unknown)
  {
    std::ifstream file (backlog._file._data);
    std::string line;
    _synced_before = std::getline (file, line) && line != "" && line[0] != '{' ? yes : no;
  }

  return _synced_before == yes;
}

////////////////////////////////////////////////////////////////////////////////
void TDB2::commit ()
{
  Timer timer;

  // A wrong setting is refused before anything is written.
  if (changed ())
    writes_json ();

  // Ignore harmful signals.
  signal (SIGHUP,    SIG_IGN);
  signal (SIGINT,    SIG_IGN);
  signal (SIGPIPE,   SIG_IGN);
  signal (SIGTERM,   SIG_IGN);
  signal (SIGUSR1,   SIG_IGN);
  signal (SIGUSR2,   SIG_IGN);

  dump ();
  gather_changes ();
  pending.commit ();
  completed.commit ();
  undo.commit ();
  backlog.commit ();

  // Restore signal handling.
  signal (SIGHUP,    SIG_DFL);
  signal (SIGINT,    SIG_DFL);
  signal (SIGPIPE,   SIG_DFL);
  signal (SIGTERM,   SIG_DFL);
  signal (SIGUSR1,   SIG_DFL);
  signal (SIGUSR2,   SIG_DFL);

  Context::getContext ().time_commit_us += timer.total_us ();
}

////////////////////////////////////////////////////////////////////////////////
void TDB2::gather_changes ()
{
  _changes.clear ();
  for (auto& task : pending._added_tasks)
    _changes.push_back (task);

  for (auto& task : pending._modified_tasks)
    _changes.push_back (task);

  for (auto& task : completed._added_tasks)
    _changes.push_back (task);

  for (auto& task : completed._modified_tasks)
    _changes.push_back (task);
}

////////////////////////////////////////////////////////////////////////////////
void TDB2::get_changes (std::vector <Task>& changes)
{
  changes = _changes;
}

////////////////////////////////////////////////////////////////////////////////
void TDB2::revert ()
{
  writes_json ();  // A wrong setting is refused before anything is written.

  // Extract the details of the last txn, and roll it back.
  std::vector <std::string> u = undo.get_lines ();
  std::string uuid;
  std::string when;
  std::string current;
  std::string prior;

  // What recurrence did by itself goes together with the change that led to it.
  std::vector <std::pair <std::string, std::string>> consequences;
  auto count = consequential (u);
  for (int i = 0; i < count; ++i)
  {
    revert_undo (u, uuid, when, current, prior);
    consequences.emplace_back (current, prior);
  }

  revert_undo (u, uuid, when, current, prior);

  // Display diff and confirm.
  show_diff (current, prior, when);
  for (const auto& consequence : consequences)
  {
    Task task (consequence.first);
    if (task.is_instance ())
      std::cout << format (consequence.second == ""
                             ? "Instance #{1} of '{2}' will be removed.\n"
                             : "Instance #{1} of '{2}' will be changed back.\n",
                           task.get ("rindex"), task.get ("description"));
    else if (Task (consequence.second).has ("parent"))
      std::cout << format ("'{1}' will be an instance again, as it was.\n", task.get ("description"));
  }
  if (! Context::getContext ().config.getBoolean ("confirmation") ||
      confirm ("The undo command is not reversible.  Are you sure you want to revert to the previous state?"))
  {
    // There are six kinds of change possible.  Determine which one, and act
    // accordingly.
    //
    // Revert: task add
    // [1] 0 --> p
    //   - erase from pending
    //   - if in backlog, erase, else cannot undo
    //
    // Revert: task modify
    // [2] p --> p'
    //   - write prior over current in pending
    //   - add prior to backlog
    //
    // Revert: task done/delete
    // [3] p --> c
    //   - add prior to pending
    //   - erase from completed
    //   - add prior to backlog
    //
    // Revert: task modify
    // [4] c --> p
    //   - add prior to completed
    //   - erase from pending
    //   - add prior to backlog
    //
    // Revert: task modify
    // [5] c --> c'
    //   - write prior over current in completed
    //   - add prior to backlog
    //
    // Revert: task log
    // [6] 0 --> c
    //   - erase from completed
    //   - if in backlog, erase, else cannot undo

    Task old;
    if (prior != "")
      old = Task (prior);

    // Undoing an 'add' or 'log' leaves no task to modify.  A hook would get '{}', and be refused for
    // returning it.
    if (prior != "")
      Context::getContext ().hooks.onModify (Task (current), old);

    // Modify other data files accordingly.
    std::vector <std::string> p = pending.get_lines ();
    std::vector <std::string> c = completed.get_lines ();
    auto keeps = keeps_backlog ();
    std::vector <std::string> b;
    if (keeps)
      b = backlog.get_lines ();

    for (const auto& consequence : consequences)
    {
      auto other = Task (consequence.first).get ("uuid");
      revert_pending (p, other, consequence.second, true);
      revert_completed (p, c, other, consequence.second);
      if (keeps)
        revert_backlog (b, other, consequence.first, consequence.second);
    }

    revert_pending (p, uuid, prior);
    revert_completed (p, c, uuid, prior);
    if (keeps)
      revert_backlog (b, uuid, current, prior);

    // Commit.  If processing makes it this far with no exceptions, then we're
    // done.
    File::write (undo._file._data, u);
    File::write (pending._file._data, p);
    File::write (completed._file._data, c);
    if (keeps)
      File::write (backlog._file._data, b);
  }
  else
    std::cout << "No changes made.\n";
}

////////////////////////////////////////////////////////////////////////////////
// How many of the last transactions recurrence made as a consequence of the one before them:
//   - an instance that was made, and its number in the template's rlast
//   - an instance, or a template's rlast, that followed a change of the other
int TDB2::consequential (const std::vector <std::string>& undo_lines)
{
  struct Transaction
  {
    Task current  {};
    Task prior    {};
    bool addition {false};
    long when     {0};
  };

  auto lines = undo_lines;
  auto next = [&] (Transaction& found)
  {
    if (lines.size () < 3)
      return false;

    std::string uuid, when, current, prior;
    revert_undo (lines, uuid, when, current, prior);
    found.current  = Task (current);
    found.addition = prior == "";
    found.prior    = found.addition ? Task () : Task (prior);
    found.when     = strtol (when.c_str (), nullptr, 10);
    return true;
  };

  auto only = [] (const Transaction& tx, const std::vector <std::string>& names)
  {
    auto one = tx.prior;
    auto other = tx.current;
    for (const auto& name : names)
    {
      one.remove (name);
      other.remove (name);
    }

    return ! tx.addition && one == other;
  };

  // Whether only the template's count changed.
  auto counted = [&only] (const Transaction& tx)
  {
    return tx.current.is_template () &&
           tx.current.get ("rlast") != tx.prior.get ("rlast") &&
           only (tx, {"rlast", "modified", "start", "rtype"});
  };

  // Whether an instance of the older recurrence was cut loose from its template.
  auto converted = [] (const Transaction& tx)
  {
    return ! tx.addition &&
           tx.prior.get ("parent") != "" && tx.current.get ("parent") == "" &&
           tx.prior.get ("recur")  != "" && tx.current.get ("recur")  == "";
  };

  Transaction last;
  Transaction before;
  if (! next (last))
    return 0;

  auto count = 0;
  while (next (before))
  {
    auto& a = last.current;
    auto& b = before.current;

    if (counted (last)  &&  before.addition &&
        b.get ("rtemplate") == a.get ("uuid") &&
        b.get ("rindex")    == a.get ("rlast"))
    {
      count += 2;
      if (! next (last))
        return 0;
      continue;
    }

    // The older recurrence was converted: first the template, then its open instances.
    if (converted (last))
    {
      auto parent = last.prior.get ("parent");
      auto instances = 1;
      while (converted (before) && before.prior.get ("parent") == parent)
      {
        ++instances;
        if (! next (before))
          return count;
      }

      if (before.current.get ("uuid") == parent && before.current.is_template () &&
          before.prior.get ("recur") != "")
        count += instances;
      break;
    }

    // The template was changed, and its instance got the dates.
    auto synced = a.is_instance () && b.is_template () &&
                  a.get ("rtemplate") == b.get ("uuid") &&
                  only (last, {"due", "scheduled", "wait", "until", "rindex", "modified"}) &&
                  (! counted (before) || a.get ("rindex") != last.prior.get ("rindex"));

    // The instance was given another number, and the template that count.
    auto followed = counted (last) && b.is_instance () &&
                    b.get ("rtemplate") == a.get ("uuid") &&
                    b.get ("rindex") == a.get ("rlast") &&
                    b.get ("rindex") != before.prior.get ("rindex");

    if (! last.addition && ! before.addition &&
        std::abs (last.when - before.when) <= 1 &&
        (synced || followed))
      ++count;

    break;
  }

  return count;
}

////////////////////////////////////////////////////////////////////////////////
void TDB2::revert_undo (
  std::vector <std::string>& u,
  std::string& uuid,
  std::string& when,
  std::string& current,
  std::string& prior)
{
  if (u.size () < 3)
    throw std::string ("There are no recorded transactions to undo.");

  // pop last tx
  u.pop_back (); // separator.

  current = u.back ().substr (4);
  u.pop_back ();

  if (u.back ().substr (0, 5) == "time ")
  {
    when = u.back ().substr (5);
    u.pop_back ();
    prior = "";
  }
  else
  {
    prior = u.back ().substr (4);
    u.pop_back ();
    when = u.back ().substr (5);
    u.pop_back ();
  }

  // Extract identifying uuid.
  auto uuidAtt = current.find ("uuid:\"");
  if (uuidAtt != std::string::npos)
    uuid = current.substr (uuidAtt + 6, 36); // "uuid:"<uuid>" --> <uuid>
  else
    throw std::string ("Cannot locate UUID in task to undo.");
}

////////////////////////////////////////////////////////////////////////////////
void TDB2::revert_pending (
  std::vector <std::string>& p,
  const std::string& uuid,
  const std::string& prior,
  bool quiet /* = false */)
{
  // is 'current' in pending?
  for (auto task = p.begin (); task != p.end (); ++task)
  {
    if (is_task (*task, uuid))
    {
      Context::getContext ().debug ("TDB::revert - task found in pending.data");

      // Either revert if there was a prior state, or remove the task.
      if (prior != "")
      {
        *task = Task (prior).composeLine (writes_json ());
        if (! quiet)
          std::cout << STRING_TDB2_REVERTED << '\n';
      }
      else
      {
        p.erase (task);
        if (! quiet)
          std::cout << "Task removed.\n";
      }

      break;
    }
  }
}

////////////////////////////////////////////////////////////////////////////////
void TDB2::revert_completed (
  std::vector <std::string>& p,
  std::vector <std::string>& c,
  const std::string& uuid,
  const std::string& prior)
{
  // is 'current' in completed?
  for (auto task = c.begin (); task != c.end (); ++task)
  {
    if (is_task (*task, uuid))
    {
      Context::getContext ().debug ("TDB::revert_completed - task found in completed.data");

      // Either revert if there was a prior state, or remove the task.
      if (prior != "")
      {
        *task = Task (prior).composeLine (writes_json ());
        if (prior.find ("status:\"pending\"")   != std::string::npos ||
            prior.find ("status:\"waiting\"")   != std::string::npos ||
            prior.find ("status:\"recurring\"") != std::string::npos)
        {
          p.push_back (*task);
          c.erase (task);
          std::cout << STRING_TDB2_REVERTED << '\n';
          Context::getContext ().debug ("TDB::revert_completed - task belongs in pending.data");
        }
        else
        {
          std::cout << STRING_TDB2_REVERTED << '\n';
          Context::getContext ().debug ("TDB::revert_completed - task belongs in completed.data");
        }
      }
      else
      {
        c.erase (task);

        std::cout << STRING_TDB2_REVERTED << '\n';
        Context::getContext ().debug ("TDB::revert_completed - task removed");
      }

      std::cout << "Undo complete.\n";
      break;
    }
  }
}

////////////////////////////////////////////////////////////////////////////////
void TDB2::revert_backlog (
  std::vector <std::string>& b,
  const std::string& uuid,
  const std::string& current,
  const std::string& prior)
{
  std::string uuid_att = R"("uuid":")" + uuid + '"';

  bool found = false;
  for (auto task = b.rbegin (); task != b.rend (); ++task)
  {
    if (task->find (uuid_att) != std::string::npos)
    {
      Context::getContext ().debug ("TDB::revert_backlog - task found in backlog.data");
      found = true;

      // If this is a new task (no prior), then just remove it from the backlog.
      if (current != "" && prior == "")
      {
        // Yes, this is what is needed, when you want to erase using a reverse
        // iterator.
        b.erase ((++task).base ());
      }

      // If this is a modification of some kind, add the prior to the backlog.
      else
      {
        Task t (prior);
        b.push_back (t.composeJSON ());
      }

      break;
    }
  }

  // Never synced, then it's only that the change is older than the server's setting.
  if (!found && synced_before ())
    throw std::string ("Cannot undo change because the task was already synced.  Modify the task instead.");
}

////////////////////////////////////////////////////////////////////////////////
void TDB2::show_diff (
  const std::string& current,
  const std::string& prior,
  const std::string& when)
{
  Datetime lastChange (strtoll (when.c_str (), nullptr, 10));

  // Set the colors.
  Color color_red   (Context::getContext ().color () ? Context::getContext ().config.get ("color.undo.before") : "");
  Color color_green (Context::getContext ().color () ? Context::getContext ().config.get ("color.undo.after") : "");

  auto before = prior == "" ? Task() : Task(prior);
  auto after = Task(current);

  if (Context::getContext ().config.get ("undo.style") == "side")
  {
    Table view = before.diffForUndoSide(after);

    std::cout << '\n'
              << format ("The last modification was made {1}", lastChange.toString ())
              << '\n'
              << '\n'
              << view.render ()
              << '\n';
  }

  else if (Context::getContext ().config.get ("undo.style") == "diff")
  {
    Table view = before.diffForUndoPatch(after, lastChange);
    std::cout << '\n'
              << view.render ()
              << '\n';
  }
}

////////////////////////////////////////////////////////////////////////////////
// Scans the pending tasks for any that are completed or deleted, and if so,
// moves them to the completed.data file.  Returns a count of tasks moved.
// Reverts expired waiting tasks to pending.
// Cleans up dangling dependencies.
//
// Possible scenarios:
// - task in pending that needs to be in completed
// - task in completed that needs to be in pending
void TDB2::gc ()
{
  Timer timer;

  // Allowed as an override, but not recommended.
  if (Context::getContext ().config.getBoolean ("gc"))
  {
    // Load pending, check whether completed changes size
    auto size_before = completed._tasks.size ();
    pending.load_tasks (/*from_gc =*/ true);
    if (size_before != completed._tasks.size ())
    {
      // GC moved tasks from pending to completed
      pending._dirty = true;
      completed._dirty = true;
    }
    else if (pending._dirty)
    {
      // A waiting task in pending was woken up
      pending._dirty = true;
    }

    // Load completed, check whether pending changes size
    size_before = pending._tasks.size ();
    completed.load_tasks (/*from_gc =*/ true);
    if (size_before != pending._tasks.size ())
    {
      // GC moved tasks from completed to pending
      pending._dirty = true;
      completed._dirty = true;
    }

    // Update blocked/blocking status after GC is finished
    if (pending._auto_dep_scan)
      pending.dependency_scan ();
    if (completed._auto_dep_scan)
      completed.dependency_scan ();
  }

  Context::getContext ().time_gc_us += timer.total_us ();
}

////////////////////////////////////////////////////////////////////////////////
// Next ID is that of the last pending task plus one.
int TDB2::next_id ()
{
  return _id++;
}

////////////////////////////////////////////////////////////////////////////////
// Latest ID is that of the last pending task.
int TDB2::latest_id ()
{
  return _id - 1;
}

////////////////////////////////////////////////////////////////////////////////
const std::vector <Task> TDB2::all_tasks ()
{
  std::vector <Task> all (pending._tasks.size () +
                          pending._added_tasks.size () +
                          completed._tasks.size () +
                          completed._added_tasks.size ());
  all = pending.get_tasks ();

  std::vector <Task> extra (completed._tasks.size () +
                            completed._added_tasks.size ());
  extra = completed.get_tasks ();

  for (auto& task : extra)
    all.push_back (task);

  return all;
}

////////////////////////////////////////////////////////////////////////////////
// Locate task by ID, wherever it is.
bool TDB2::get (int id, Task& task)
{
  return pending.get   (id, task) ||
         completed.get (id, task);
}

////////////////////////////////////////////////////////////////////////////////
// Locate task by UUID, wherever it is.
bool TDB2::get (const std::string& uuid, Task& task)
{
  return pending.get   (uuid, task) ||
         completed.get (uuid, task);
}

////////////////////////////////////////////////////////////////////////////////
// Locate task by UUID, wherever it is.
bool TDB2::has (const std::string& uuid)
{
  return pending.has (uuid) ||
         completed.has (uuid);
}

////////////////////////////////////////////////////////////////////////////////
const std::vector <Task> TDB2::siblings (Task& task)
{
  std::vector <Task> results;
  if (task.has ("parent"))
  {
    std::string parent = task.get ("parent");

    // First load and scan pending.
    if (! pending._loaded_tasks)
      pending.load_tasks ();

    for (auto& i : pending._tasks)
    {
      // Do not include self in results.
      if (i.id != task.id)
      {
        // Do not include completed or deleted tasks.
        if (i.getStatus () != Task::completed &&
            i.getStatus () != Task::deleted)
        {
          // If task has the same parent, it is a sibling.
          if (i.has ("parent") &&
              i.get ("parent") == parent)
          {
            results.push_back (i);
          }
        }
      }
    }
  }

  return results;
}

////////////////////////////////////////////////////////////////////////////////
const std::vector <Task> TDB2::children (Task& task)
{
  std::vector <Task> results;
  std::string parent = task.get ("uuid");

  // First load and scan pending.
  if (! pending._loaded_tasks)
    pending.load_tasks ();

  for (auto& i : pending._tasks)
  {
    // Do not include self in results.
    if (i.id != task.id)
    {
      // Do not include completed or deleted tasks.
      if (i.getStatus () != Task::completed &&
          i.getStatus () != Task::deleted)
      {
        // If task has the given task as a parent, it is a child task.
        if (i.get ("parent") == parent)
          results.push_back (i);
      }
    }
  }

  return results;
}

////////////////////////////////////////////////////////////////////////////////
std::string TDB2::uuid (int id)
{
  std::string result = pending.uuid (id);
  if (result == "")
    result = completed.uuid (id);

  return result;
}

////////////////////////////////////////////////////////////////////////////////
int TDB2::id (const std::string& uuid)
{
  int result = pending.id (uuid);
  if (result == 0)
    result = completed.id (uuid);

  return result;
}

////////////////////////////////////////////////////////////////////////////////
// Make sure the specified UUID does not already exist in the data.
bool TDB2::verifyUniqueUUID (const std::string& uuid)
{
  pending.get_tasks ();
  return pending.id (uuid) != 0 ? false : true;
}

////////////////////////////////////////////////////////////////////////////////
bool TDB2::read_only ()
{
  return pending._read_only   ||
         completed._read_only ||
         undo._read_only      ||
         backlog._read_only
         ;
}

////////////////////////////////////////////////////////////////////////////////
void TDB2::clear ()
{
  pending.clear ();
  completed.clear ();
  undo.clear ();
  backlog.clear ();

  _location = "";
  _id = 1;
}

////////////////////////////////////////////////////////////////////////////////
void TDB2::dump ()
{
  if (Context::getContext ().config.getBoolean ("debug"))
  {
    Context::getContext ().debug (pending.dump ());
    Context::getContext ().debug (completed.dump ());
    Context::getContext ().debug (undo.dump ());
    Context::getContext ().debug (backlog.dump ());
    Context::getContext ().debug (" ");
  }
}

////////////////////////////////////////////////////////////////////////////////
// vim: ts=2 et sw=2
