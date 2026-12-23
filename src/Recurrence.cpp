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
#include <Recurrence.h>
#include <Context.h>
#include <Datetime.h>
#include <RecurRule.h>
#include <format.h>
#include <main.h>
#include <shared.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <regex>

// Attributes of the older recurrence.
static const std::vector <std::string> OLD {
  "recur", "mask", "imask", "parent", "rtype", "template", "last"};

static const std::vector <std::string> TEMPLATE_ONLY {
  "r", "type", "ranchor", "rlast", "rend", "rwait", "rscheduled", "runtil"};

static const std::vector <std::string> INSTANCE_ONLY {"rtemplate", "rindex"};

// A template's offsets, and the dates that they give an instance.
static const std::vector <std::pair <std::string, std::string>> OFFSETS {
  {"rwait", "wait"}, {"rscheduled", "scheduled"}, {"runtil", "until"}};

static const long long DAY = 86400;

////////////////////////////////////////////////////////////////////////////////
static time_t now ()
{
  return time (nullptr);
}

////////////////////////////////////////////////////////////////////////////////
// The last date that a recurring task gets.
static time_t someday ()
{
  static const time_t value = Datetime ("someday").toEpoch ();
  return value;
}

////////////////////////////////////////////////////////////////////////////////
static bool isSomeday (const std::string& text)
{
  return text == "someday" || text == "later";
}

////////////////////////////////////////////////////////////////////////////////
static bool differ (const Task& one, const Task& other, const std::string& name)
{
  return one.get (name) != other.get (name);
}

////////////////////////////////////////////////////////////////////////////////
static bool isFinished (const Task& task)
{
  auto status = task.getStatus ();
  return status == Task::completed || status == Task::deleted;
}

////////////////////////////////////////////////////////////////////////////////
static bool importing ()
{
  return Context::getContext ().cli2.getCommand () == "import";
}

////////////////////////////////////////////////////////////////////////////////
static bool isTypeWord (const std::string& text, const std::string& word)
{
  return text != "" && word.compare (0, text.length (), lowerCase (text)) == 0;
}

////////////////////////////////////////////////////////////////////////////////
// Anything but chain (or c, ch...) is a period.
static bool isChain (const Task& task)
{
  return isTypeWord (task.get ("type"), "chain");
}

////////////////////////////////////////////////////////////////////////////////
static void normalizeType (Task& task)
{
  auto type = task.get ("type");
  if (type == "" ||
      ! Recurrence::isUsersOwn ("type") ||
      isTypeWord (type, "chain") ||
      isTypeWord (type, "period"))
    task.set ("type", isChain (task) ? "chain" : "period");
}

////////////////////////////////////////////////////////////////////////////////
// The date that a template's rule counts from: due, or scheduled.
static std::string anchorOf (const Task& task)
{
  return task.get ("ranchor") == "sched" ? "scheduled" : "due";
}

////////////////////////////////////////////////////////////////////////////////
// A whole number, or -1.  Where rindex and rlast were numeric UDAs, they are like 2.000000.
static long number (const std::string& text)
{
  auto digits = text.find_first_not_of ("0123456789");
  if (digits != std::string::npos &&
      (text[digits] != '.' || text.find_first_not_of ('0', digits + 1) != std::string::npos))
    return -1;

  auto whole = text.substr (0, digits);
  return whole == "" || whole.length () > 9 ? -1 : strtol (whole.c_str (), nullptr, 10);
}

////////////////////////////////////////////////////////////////////////////////
static std::string say (time_t when)
{
  struct tm local {};
  localtime_r (&when, &local);
  char buffer[64];
  auto midnight = ! local.tm_hour && ! local.tm_min && ! local.tm_sec;
  strftime (buffer, sizeof (buffer), midnight ? "%a %Y-%m-%d" : "%a %Y-%m-%d %H:%M", &local);
  return buffer;
}

////////////////////////////////////////////////////////////////////////////////
static void footnote (const std::string& message)
{
  Context::getContext ().footnote (message);
}

////////////////////////////////////////////////////////////////////////////////
// How to name a task on the command line.
static std::string idOrUUID (const Task& task)
{
  auto uuid = task.get ("uuid");
  auto id = Context::getContext ().tdb2.pending.id (uuid);
  return id ? format (id) : uuid.substr (0, 8);
}

////////////////////////////////////////////////////////////////////////////////
// An offset, such as due-10d, sched+2h or due-1mo.  Units are those that mean the same to
// Taskwarrior's own dates and to recurrence-overhaul, so not "m": a month to one, a minute to the
// other.  Only stored offsets have it.
struct Offset
{
  std::string from {};
  int         sign {1};
  std::string count {};
  std::string unit {};
};

static bool parseOffset (const std::string& text, Offset& offset, bool stored)
{
  static const std::regex pattern (
    "(due|sched|scheduled|wait)\\s*([+-])\\s*(\\d+)"
    "(seconds?|s|minutes?|min|months?|mo|m|hours?|h|days?|d|weeks?|w|years?|y)\\s*");

  std::smatch match;
  auto lower = lowerCase (text);
  if (! std::regex_match (lower, match, pattern))
    return false;

  offset.from  = match[1] == "scheduled" ? "sched" : match[1].str ();
  offset.sign  = match[2] == "-" ? -1 : 1;
  offset.count = match[3];
  offset.unit  = match[4];
  return stored || offset.unit != "m";
}

////////////////////////////////////////////////////////////////////////////////
// The date that a stored offset gives, never past someday.  False if there is none.
// Whole days count on the local calendar, so that a clock change doesn't move the time of day.
static bool applyOffset (const std::string& text, time_t anchor, time_t& when)
{
  if (isSomeday (lowerCase (text)))
  {
    when = someday ();
    return true;
  }

  Offset offset;
  if (! parseOffset (text, offset, true))
    return false;

  try
  {
    long long count = offset.count.length () > 15 ? 999999999999999LL : std::stoll (offset.count);
    auto& unit = offset.unit;

    if (unit.substr (0, 2) == "mo" || unit[0] == 'y')
      when = RecurRule::parse (offset.count + (unit[0] == 'y' ? "y" : "mo")).offset (anchor, offset.sign);
    else
    {
      long long seconds = unit[0] == 's' ? 1
                        : unit[0] == 'm' ? 60
                        : unit[0] == 'h' ? 3600
                        : unit[0] == 'd' ? DAY
                        :                  7 * DAY;
      auto days = count / (DAY / seconds);
      auto rest = count % (DAY / seconds) * seconds;
      if (unit[0] == 'w')
      {
        days = count * 7;
        rest = 0;
      }

      when = anchor;
      if (days)
        when = RecurRule::parse (std::to_string (days) + "d").offset (anchor, offset.sign);
      when += offset.sign * rest;
    }
  }
  catch (const RecurRuleError&)
  {
    // Zero months, or beyond what a date can hold.
    if (offset.count.find_first_not_of ('0') == std::string::npos)
      when = anchor;
    else if (offset.sign < 0)
      return false;
    else
      when = someday ();
  }

  if (when > someday ())
    when = someday ();

  return true;
}

////////////////////////////////////////////////////////////////////////////////
static std::string secondsFrom (const std::string& ranchor, time_t anchor, time_t when)
{
  auto delta = static_cast <long long> (when) - static_cast <long long> (anchor);
  return ranchor + (delta < 0 ? "" : "+") + std::to_string (delta) + 's';
}

////////////////////////////////////////////////////////////////////////////////
// A template's date is stored as an offset from its anchor: as typed if possible, because
// due-1mo is a calendar month, and otherwise the distance in seconds.
static std::string makeOffset (const Task& task, const std::string& name)
{
  std::string ranchor = task.get ("ranchor");
  auto when = task.get_date (name);
  if (when >= someday ())
    return "someday";

  auto typed = task.given_text.find (name);
  Offset offset;
  if (typed != task.given_text.end () &&
      parseOffset (typed->second, offset, false) &&
      offset.from == ranchor)
    return offset.from + (offset.sign < 0 ? '-' : '+') + offset.count + offset.unit;

  return secondsFrom (ranchor, task.get_date (anchorOf (task)), when);
}

////////////////////////////////////////////////////////////////////////////////
// A template that counts from scheduled may have a due date too: that of its first instance.  Each
// instance is due as long after its own scheduled date.
static std::string dueOffset (const Task& task)
{
  if (anchorOf (task) != "scheduled" ||
      task.get ("due") == ""         ||
      task.get ("scheduled") == "")
    return "";

  return secondsFrom ("sched", task.get_date ("scheduled"), task.get_date ("due"));
}

////////////////////////////////////////////////////////////////////////////////
// wait, scheduled and until become rwait, rscheduled and runtil.  What is typed replaces what the
// template had, and if both are typed, the offset wins.
static void convertDates (const Task& before, Task& task)
{
  for (const auto& [offset, plain] : OFFSETS)
  {
    if (plain == anchorOf (task) || task.get (plain) == "")
      continue;

    auto typed = differ (before, task, plain) &&
                 ! differ (before, task, offset);
    if (task.get (offset) == "" || typed)
      task.set (offset, makeOffset (task, plain));

    task.remove (plain);
  }
}

////////////////////////////////////////////////////////////////////////////////
// Refuses offsets that would put an instance's dates out of order.
static void checkDates (const Task& task)
{
  auto anchor = anchorOf (task);
  std::map <std::string, time_t> at {{anchor, task.get_date (anchor)}};
  std::map <std::string, std::string> text;

  for (const auto& [offset, plain] : OFFSETS)
  {
    auto value = task.get (offset);
    if (value == "" || plain == anchor)
      continue;

    time_t when;
    if (! applyOffset (value, at[anchor], when))
      throw format ("'{1}' is not an offset for {2}. Use, for example, {2}:due-2d.", value, offset);

    at[plain] = when;
    text[plain] = offset + '=' + value;
  }

  time_t due;
  if (applyOffset (dueOffset (task), at[anchor], due))
  {
    at["due"] = due;
    text["due"] = "due is " + say (due);
  }

  if (at.count ("wait") && at["wait"] > at[anchor] && ! isSomeday (task.get ("rwait")))
    throw format ("The wait date must be before {1}: {2}, {1} is {3}.\n"
                  "  To park the whole series, use wait:someday.",
                  anchor, text["wait"], say (at[anchor]));

  if (at.count ("until") && at["until"] < at[anchor])
    throw format ("The until date must be after {1}: {2}, {1} is {3}.",
                  anchor, text["until"], say (at[anchor]));

  static const std::vector <std::pair <std::string, std::string>> pairs {
    {"wait", "scheduled"}, {"wait", "until"}, {"scheduled", "until"}, {"due", "until"}};

  for (const auto& [first, second] : pairs)
    if (text.count (first) && text.count (second) &&
        at[first] > at[second] && at[first] != someday ())
      throw format ("{1} would be after {2}: {3}, {4}.", first, second, text[first], text[second]);
}

////////////////////////////////////////////////////////////////////////////////
// Refuses a rule that isn't one, or that doesn't suit the type of the template.
static void checkRule (const Task& task)
{
  auto r = task.get ("r");
  auto position = false;
  try
  {
    position = RecurRule::parse (r).isPosition ();
  }
  catch (const RecurRuleError& e)
  {
    throw format ("Invalid recurrence r:{1}\n  {2}", r, std::string (e.what ()));
  }

  if (! isChain (task))
    return;

  if (position)
    throw format ("r:{1} is a position rule, for periodic templates only;\n"
                  "  a chained template (type:chain) needs a period, like 1mo.", r);

  // An instance that expires makes the next one, which expires too.
  if (task.get ("until") != "" || task.get ("runtil") != "")
    throw std::string ("A chained template (type:chain) takes no until:\n"
                       "  each expired instance would make the next. Use rend: to stop the chain.");
}

////////////////////////////////////////////////////////////////////////////////
// Whether two templates have the same type and period, however it was typed (monthly, 1mo).
static bool sameRule (const Task& one, const Task& other)
{
  if (isChain (one) != isChain (other))
    return false;

  if (one.get ("r") == other.get ("r"))
    return true;

  try
  {
    return RecurRule::parse (one.get ("r")).samePeriod (RecurRule::parse (other.get ("r")));
  }
  catch (const RecurRuleError&)
  {
    return false;
  }
}

////////////////////////////////////////////////////////////////////////////////
// A position rule's anchor moves to its first date, on or after the one given.
static void alignToRule (Task& task)
{
  try
  {
    auto rule = RecurRule::parse (task.get ("r"));
    if (! rule.isPosition ())
      return;

    auto name = anchorOf (task);
    auto anchor = task.get_date (name);
    auto first = rule.nth (anchor, 1);
    if (first == anchor)
      return;

    task.set (name, static_cast <long long> (first));
    footnote (format ("Moved {1} from {2} to {3}, the first '{4}' on or after it.",
                      name, say (anchor), say (first), rule.text ()));
  }
  catch (const RecurRuleError& e)
  {
    throw format ("Invalid recurrence r:{1}\n  {2}", task.get ("r"), std::string (e.what ()));
  }
}

////////////////////////////////////////////////////////////////////////////////
// Notes on a template that is fine, but may not do what was meant.
static void noteOddities (const Task& task, bool isNew)
{
  auto anchor = task.get_date (anchorOf (task));
  auto rule = RecurRule::parse (task.get ("r"));
  Datetime date (anchor);

  // From the last day of a short month, a month is that day number.  Not on a chain: it counts
  // days, from completions.
  auto months = rule.months ();
  if (months % 12 && ! isChain (task) &&
      date.day () < 31 && date.day () == Datetime::daysInMonth (date.year (), date.month ()))
    footnote (format ("Note: {1} {2} is a month end, but r:{3} repeats on the {2}th. ",
                      Datetime::monthNameShort (date.month ()), date.day (), rule.text ()) +
              format ("For every month end use {1}.",
                      months == 1 ? "r:m:-1" : format ("r:m/{1}:-1", static_cast <int> (months))));

  if (isNew && anchor < now () && task.get ("runtil") == "")
    footnote (format ("Note: this starts {1}, in the past: its first instance is overdue already.",
                      say (anchor)));
}

////////////////////////////////////////////////////////////////////////////////
// What didn't reach the other one: the command that would do it.
static void noteUnshared (
  const Task& before,
  const Task& after,
  const Task& other,
  const std::vector <std::string>& names,
  const std::string& where)
{
  std::string fields;
  std::string mods;
  for (const auto& name : names)
  {
    if (! differ (before, after, name))
      continue;

    auto value = after.get (name);
    if (value.find_first_of (" \t'\"\\$&|;<>()*?!#`~") != std::string::npos)
    {
      std::string quoted;
      for (auto c : value)
        quoted += c == '\'' ? std::string ("'\\''") : std::string (1, c);
      value = '\'' + quoted + '\'';
    }

    fields += (fields == "" ? "" : ", ") + name;
    mods   += ' ' + name + ':' + value;
  }

  if (fields != "")
    footnote (format ("Non-recurrence fields changed: {1}\nTo apply to {2}:\ntask {3} mod{4}",
                      fields, where, idOrUUID (other), mods));
}

////////////////////////////////////////////////////////////////////////////////
// SHA-1, for UUIDs only.
static std::array <uint8_t, 20> sha1 (std::string data)
{
  auto rotate = [] (uint32_t x, int n) { return (x << n) | (x >> (32 - n)); };

  uint64_t bits = data.length () * 8;
  data += '\x80';
  while (data.length () % 64 != 56)
    data += '\0';
  for (int i = 7; i >= 0; --i)
    data += static_cast <char> (bits >> (i * 8));

  uint32_t h[5] {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
  for (size_t block = 0; block < data.length (); block += 64)
  {
    uint32_t w[80];
    for (int i = 0; i < 16; ++i)
    {
      w[i] = 0;
      for (int j = 0; j < 4; ++j)
        w[i] = (w[i] << 8) | static_cast <uint8_t> (data[block + i * 4 + j]);
    }
    for (int i = 16; i < 80; ++i)
      w[i] = rotate (w[i-3] ^ w[i-8] ^ w[i-14] ^ w[i-16], 1);

    auto a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; ++i)
    {
      uint32_t f = i < 20 ? ((b & c) | (~b & d))
                 : i < 40 ? (b ^ c ^ d)
                 : i < 60 ? ((b & c) | (b & d) | (c & d))
                 :          (b ^ c ^ d);
      uint32_t k = i < 20 ? 0x5A827999 : i < 40 ? 0x6ED9EBA1 : i < 60 ? 0x8F1BBCDC : 0xCA62C1D6;
      uint32_t next = rotate (a, 5) + f + e + k + w[i];
      e = d;
      d = c;
      c = rotate (b, 30);
      b = a;
      a = next;
    }

    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
    h[4] += e;
  }

  std::array <uint8_t, 20> digest;
  for (int i = 0; i < 20; ++i)
    digest[i] = static_cast <uint8_t> (h[i / 4] >> (24 - i % 4 * 8));

  return digest;
}

////////////////////////////////////////////////////////////////////////////////
// A name-based UUID (RFC 4122, version 5): uuid.uuid5 (uuid.UUID (space), name) in Python.
static std::string uuid5 (const std::string& space, const std::string& name)
{
  std::string data;
  std::string digits;
  for (auto c : space)
    if (c != '-')
      digits += c;
  for (size_t i = 0; i + 1 < digits.length (); i += 2)
    data += static_cast <char> (strtol (digits.substr (i, 2).c_str (), nullptr, 16));

  auto digest = sha1 (data + name);
  digest[6] = (digest[6] & 0x0F) | 0x50;
  digest[8] = (digest[8] & 0x3F) | 0x80;

  std::string uuid;
  for (int i = 0; i < 16; ++i)
  {
    if (i == 4 || i == 6 || i == 8 || i == 10)
      uuid += '-';
    char hex[3];
    snprintf (hex, sizeof (hex), "%02x", digest[i]);
    uuid += hex;
  }

  return uuid;
}

////////////////////////////////////////////////////////////////////////////////
// The same instance gets the same UUID wherever it is made, so that two machines that both make it
// have one task between them.  A number that was used before (the count restarted) gets another.
static std::string instanceUUID (const std::string& uuid, long index)
{
  auto name = std::to_string (index);
  auto candidate = uuid5 (uuid, name);
  for (int again = 2; Context::getContext ().tdb2.has (candidate); ++again)
    candidate = uuid5 (uuid, name + '.' + std::to_string (again));

  return candidate;
}

////////////////////////////////////////////////////////////////////////////////
const std::vector <std::string>& Recurrence::attributes ()
{
  static const std::vector <std::string> names = [] ()
  {
    auto all = TEMPLATE_ONLY;
    all.insert (all.end (), INSTANCE_ONLY.begin (), INSTANCE_ONLY.end ());
    return all;
  } ();

  return names;
}

////////////////////////////////////////////////////////////////////////////////
bool Recurrence::enabled ()
{
  return Context::getContext ().config.getBoolean ("recurrence.rules");
}

////////////////////////////////////////////////////////////////////////////////
// A user may have a UDA 'type' or 'r' of their own, which keeps its meaning.  The definitions that
// recurrence-overhaul brings are ours; those always include rtemplate.
bool Recurrence::isUsersOwn (const std::string& name)
{
  auto& config = Context::getContext ().config;
  return config.has ("uda." + name + ".type") &&
         ! config.has ("uda.rtemplate.type");
}

////////////////////////////////////////////////////////////////////////////////
bool Recurrence::active () const
{
  return enabled () &&
         ! Context::getContext ().hooks.hasRecurrence ();
}

////////////////////////////////////////////////////////////////////////////////
// Whether 'recur' is another word for 'r'.  Not for a task that recurs the older way already, and
// not if 'r' is a number or a date of the user's own, which can't hold a rule.
bool Recurrence::isRecurR (const Task& task)
{
  if (! enabled () || task.get ("recur") != "" || task.get ("parent") != "")
    return false;

  auto type = Context::getContext ().columns["r"]->type ();
  return type == "string" || type == "duration";
}

////////////////////////////////////////////////////////////////////////////////
// The words for a period that only 'recur' knows (day, 2mths, 1m), as 'r' has them.
std::string Recurrence::fromRecur (const std::string& value)
{
  try
  {
    RecurRule::parse (value);
    return value;
  }
  catch (const RecurRuleError&)
  {
  }

  static const std::map <std::string, std::string> units {
    {"day", "d"}, {"days", "d"}, {"da", "d"}, {"d", "d"},
    {"week", "w"}, {"weeks", "w"}, {"wk", "w"}, {"wks", "w"}, {"w", "w"},
    {"month", "mo"}, {"months", "mo"}, {"mnths", "mo"}, {"mths", "mo"}, {"mth", "mo"},
    {"mos", "mo"}, {"mo", "mo"}, {"m", "mo"},
    {"quarter", "q"}, {"quarters", "q"}, {"qrtrs", "q"}, {"qrtr", "q"}, {"qtrs", "q"}, {"qtr", "q"}, {"q", "q"},
    {"year", "y"}, {"years", "y"}, {"yrs", "y"}, {"yr", "y"}, {"y", "y"},
    {"hour", "h"}, {"hours", "h"}, {"hrs", "h"}, {"hr", "h"}, {"h", "h"},
    {"minute", "min"}, {"minutes", "min"}, {"mins", "min"}, {"min", "min"},
    {"second", "s"}, {"seconds", "s"}, {"secs", "s"}, {"sec", "s"}, {"s", "s"}};

  if (value == "sennight")
    return "2w";                             // To Taskwarrior, if to nobody else

  auto digits = value.find_first_not_of ("0123456789");
  if (digits == std::string::npos)
    return value;

  auto unit = units.find (value.substr (digits));
  return unit == units.end () ? value
                              : (digits ? value.substr (0, digits) : "1") + unit->second;
}

////////////////////////////////////////////////////////////////////////////////
bool Recurrence::wantsTemplate (const Task& task)
{
  auto status = task.getStatus ();
  return task.get ("r") != "" &&
         (status == Task::pending || status == Task::waiting) &&
         (! Recurrence::isUsersOwn ("r") || task.given_text.count ("recur"));
}

////////////////////////////////////////////////////////////////////////////////
// Imported tasks come as they are.  One that would be refused is kept, but doesn't recur.
void Recurrence::adding (Task& task) const
{
  if (! wantsTemplate (task) || ! enabled ())
    return;

  if (! active ())
  {
    if (Context::getContext ().config.getBoolean ("hooks"))
      footnote ("Note: the recurrence-overhaul hook makes the recurring tasks here. Taskwarrior does that "
                "itself, once the hook is updated (tw -u recurrence-overhaul) or removed.");
    return;
  }

  if (! importing ())
  {
    create (task);
    return;
  }

  // An instance, or a task that was a template once.
  if (task.get ("rtemplate") != "")
    return;

  Task given (task);
  try
  {
    create (task);
  }
  catch (const std::string& message)
  {
    task = given;
    footnote (format ("Warning: '{1}' was imported, but doesn't recur. {2}",
                      task.get ("description"), message));
  }
}

////////////////////////////////////////////////////////////////////////////////
void Recurrence::added (const Task& task)
{
  if (task.is_template ())
    _touched.insert (task.get ("uuid"));
}

////////////////////////////////////////////////////////////////////////////////
void Recurrence::changing (const Task& before, Task& after) const
{
  if (! active () || importing ())
    return;

  if (before.is_template ())
    changeTemplate (before, after);

  else if (before.get ("rtemplate") != "")
    changeInstance (before, after);

  else if (differ (before, after, "r") && ! Recurrence::isUsersOwn ("r") && after.get ("r") != "" &&
           (before.get ("recur") != "" || before.get ("parent") != ""))
    throw format ("Task {1} recurs the older way, by 'recur'. It can't have 'r' as well.\n"
                  "  To convert it: task {1} convert",
                  idOrUUID (before));

  else if (differ (before, after, "r") && wantsTemplate (after))
    create (after);
}

////////////////////////////////////////////////////////////////////////////////
void Recurrence::changed (const Task& before, const Task& after)
{
  if (! active ())
    return;

  auto uuid = after.get ("uuid");
  auto parent = after.get ("rtemplate");

  if (after.is_template ())
  {
    _touched.insert (uuid);
    if (before.is_template () && ! importing ())
      syncInstance (before, after);
  }

  else if (before.is_template ())
  {
    if (isFinished (after))
      _ended.push_back (after);
  }

  else if (parent != "")
  {
    if (isFinished (after))
    {
      if (! isFinished (before))
        _finished[parent] = after;
    }

    // The template's count follows a number that was given to its instance.
    else if (differ (before, after, "rindex") && ! importing ())
    {
      Task templ;
      if (Context::getContext ().tdb2.pending.get (parent, templ) &&
          templ.is_template () &&
          differ (templ, after, "rindex"))
      {
        templ.set ("rlast", after.get ("rindex"));
        Context::getContext ().tdb2.store (templ, false);
      }
    }
  }
}

////////////////////////////////////////////////////////////////////////////////
// A task with 'r' becomes a template.  Throws if it can't be one.
void Recurrence::create (Task& task) const
{
  for (const auto& name : INSTANCE_ONLY)
    if (task.get (name) != "")
      throw format ("A recurring task can't have '{1}', which is for the instances of a template.", name);

  auto anchor = task.get ("due")       != "" ? "due"
              : task.get ("scheduled") != "" ? "sched"
              :                                "";
  if (! *anchor)
    throw std::string ("anchor date required: a recurring task needs due: or scheduled:");

  checkRule (task);

  if (task.get ("rend") != "" && task.get_date ("rend") < now ())
    throw format ("The rend date is in the past ({1}): there would be no instances.",
                  say (task.get_date ("rend")));

  for (const auto& name : OLD)
    task.remove (name);

  normalizeType (task);
  task.setStatus (Task::recurring);
  task.set ("ranchor", anchor);
  task.set ("rlast", "0");

  convertDates (Task (), task);
  checkDates (task);
  alignToRule (task);
  noteOddities (task, true);

  auto word = task.given_text.find ("recur");
  if (word != task.given_text.end ())
    footnote (format ("Note: 'recur' now makes the same recurring task as 'r': r:{1}. See 'man task'.",
                      task.get ("r")));
}

////////////////////////////////////////////////////////////////////////////////
void Recurrence::changeTemplate (const Task& before, Task& after) const
{
  if (after.getStatus () != Task::recurring)
    return;

  after.remove ("rtype");
  for (const auto& name : INSTANCE_ONLY)
    if (after.get (name) != "" && differ (before, after, name))
      throw format ("A template can't have '{1}', which is for its instances. "
                    "Its count is rlast.", name);

  if (after.get ("r") == "" && before.get ("r") != "")
    throw std::string ("You cannot remove the recurrence from a recurring task. "
                       "Delete it, or give it an end with rend:.");

  Task open;
  auto hasOpen = openInstance (after.get ("uuid"), open);

  // The anchor stays the one that the series was made with.
  auto anchor = anchorOf (after);
  if (differ (before, after, "ranchor"))
    throw std::string ("You cannot change ranchor: a template counts from the date it was made with.");
  if (after.get (anchor) == "" && before.get (anchor) != "")
    throw format ("You cannot remove the {1} date from a recurring task, which counts from it.", anchor);

  convertDates (before, after);
  if (differ (before, after, "type"))
    normalizeType (after);

  auto ruleChanged = differ (before, after, "r") || differ (before, after, "type");
  if (ruleChanged || differ (before, after, "runtil"))
    checkRule (after);

  // Only offsets that change: a template from before these were checked can still be edited.
  if (differ (before, after, "rwait")      ||
      differ (before, after, "rscheduled") ||
      differ (before, after, "runtil")     ||
      dueOffset (before) != dueOffset (after))
    checkDates (after);

  auto counted = differ (before, after, "rlast");
  if (counted && number (after.get ("rlast")) < (hasOpen ? 1 : 0))
    throw format ("rlast is the number of the last instance, from 1: '{1}' won't do.",
                  after.get ("rlast"));

  // A moved date starts the series there.  With the old count, the next instance would be that
  // many periods after it.
  auto restarted = differ (before, after, anchor) && ! counted;

  // Another period starts from the open instance, for the same reason.  A chain counts from
  // completions, whatever the number.
  if (ruleChanged && ! restarted && ! counted &&
      hasOpen && open.get (anchor) != "" &&
      ! isChain (after) && ! sameRule (before, after))
  {
    after.set (anchor, open.get (anchor));
    restarted = true;
  }

  if (ruleChanged || differ (before, after, anchor))
    alignToRule (after);

  // A due date goes along with the scheduled date that is counted from.
  if (differ (before, after, anchor) && ! differ (before, after, "due"))
  {
    time_t due;
    if (applyOffset (dueOffset (before), after.get_date (anchor), due))
      after.set ("due", static_cast <long long> (due));
  }

  if (differ (before, after, "r"))
    noteOddities (after, false);

  if (restarted)
  {
    after.set ("rlast", hasOpen ? "1" : "0");
    footnote (format ("The count restarts at #1, {1} {2}.", anchor, say (after.get_date (anchor))));
  }

  if (hasOpen)
    noteUnshared (before, after, open,
                  {"project", "priority", "tags", "description"},
                  "current instance");
}

////////////////////////////////////////////////////////////////////////////////
void Recurrence::changeInstance (const Task& before, Task& after) const
{
  auto parent = before.get ("rtemplate");
  if (after.get ("rtemplate") != "" && differ (before, after, "rtemplate"))
    throw std::string ("You cannot change rtemplate: it says which template the task is an instance of.");

  Task templ;
  auto found = Context::getContext ().tdb2.pending.get (parent, templ) &&
               templ.is_template ();

  if (differ (before, after, "r") && after.get ("r") != "" &&
      (! Recurrence::isUsersOwn ("r") || after.given_text.count ("recur")))
    throw format ("This is an instance of a recurring task. To change how it recurs: task {1} mod r:{2}",
                  found ? idOrUUID (templ) : parent, after.get ("r"));

  // The other fields of a template have no meaning here.
  std::string removed;
  for (const auto& name : TEMPLATE_ONLY)
    if (after.get (name) != "" && ! Recurrence::isUsersOwn (name))
    {
      after.remove (name);
      removed += (removed == "" ? "" : ", ") + name;
    }
  if (removed != "")
    footnote (format ("Warning: only a template has {1}. Removed.", removed));

  if (isFinished (after) || after.get ("rtemplate") == "")
    return;

  if (differ (before, after, "rindex"))
  {
    auto index = number (after.get ("rindex"));
    if (index < 1)
      throw format ("rindex is the number of the instance, from 1: '{1}' won't do.", after.get ("rindex"));

    if (found)
    {
      // Computed as if periodic: a chain has no completion to go by.
      auto found = dates (templ, index, 0, true);
      for (const auto& [name, when] : found.at)
        after.set (name, static_cast <long long> (when));

      footnote (format ("Instance #{1} of '{2}' is #{3} now, and so are its dates and the template's count.",
                        before.get ("rindex"), after.get ("description"), after.get ("rindex")));
    }
  }

  if (found)
    noteUnshared (before, after, templ,
                  {"project", "priority", "tags"},
                  "template (future instances)");
}

////////////////////////////////////////////////////////////////////////////////
// A template was changed: its open instance gets the new dates.
void Recurrence::syncInstance (const Task& before, const Task& after) const
{
  auto anchor = anchorOf (after);
  auto names = TEMPLATE_ONLY;
  names.insert (names.begin (), anchor);
  if (anchor != "due")
    names.insert (names.begin (), "due");

  std::set <std::string> changes;
  std::string list;
  for (const auto& name : names)
    if (differ (before, after, name))
    {
      changes.insert (name);
      list += (list == "" ? "" : ", ") + name;
    }

  Task open;
  if (! changes.size () || ! openInstance (after.get ("uuid"), open))
    return;

  Task updated (open);
  auto index = number (open.get ("rindex"));
  if (changes.count ("rlast"))
  {
    index = number (after.get ("rlast"));
    updated.set ("rindex", after.get ("rlast"));
  }

  auto moved = changes.count (anchor);
  auto dated = moved || changes.count ("r") || changes.count ("rlast");

  // Without a completion to go by, only a moved date moves the instance of a chain.
  Dates found;
  if (dated && ! isChain (after))
    found = dates (after, index);
  else if (moved)
    found = dates (after, 1);

  for (const auto& [name, when] : found.at)
    updated.set (name, static_cast <long long> (when));

  for (const auto& [offset, plain] : OFFSETS)
  {
    if (! changes.count (offset) || plain == anchor)
      continue;

    time_t when;
    if (after.get (offset) == "" || (found.at.size () && ! found.at.count (plain)))
      updated.remove (plain);
    else if (! found.at.size () && open.get (anchor) != "" &&
             applyOffset (after.get (offset), open.get_date (anchor), when))
      updated.set (plain, static_cast <long long> (when));
  }

  if (anchor != "due" && changes.count ("due"))
  {
    time_t due;
    if (applyOffset (dueOffset (after), updated.get_date (anchor), due))
      updated.set ("due", static_cast <long long> (due));
    else
      updated.remove ("due");
  }

  if (updated != open)
  {
    Context::getContext ().tdb2.store (updated, false);
    footnote (format ("Instance #{1} of '{2}' synced ({3}).",
                      updated.get ("rindex"), after.get ("description"), list));
  }
}

////////////////////////////////////////////////////////////////////////////////
// The dates of instance #index: its anchor, and what the template's offsets make of that.
Recurrence::Dates Recurrence::dates (
  const Task& task,
  long index,
  time_t completed /* = 0 */,
  bool periodic    /* = false */)
{
  Dates found;
  auto anchor = anchorOf (task);
  auto start = task.get_date (anchor);
  if (index < 1 || ! start)
  {
    found.problem = format ("it has no {1} date", anchor);
    return found;
  }

  time_t when;
  try
  {
    auto rule = RecurRule::parse (task.get ("r"));
    if (periodic || ! isChain (task))
      when = rule.nth (start, static_cast <int> (index));
    else
      when = index == 1 ? start : rule.after (completed ? completed : now ());
  }
  catch (const RecurRuleError& e)
  {
    found.problem = e.what ();
    return found;
  }

  auto& at = found.at;
  at[anchor] = when;
  for (const auto& [offset, plain] : OFFSETS)
  {
    time_t date;
    if (plain != anchor && task.get (offset) != "" && applyOffset (task.get (offset), when, date))
      at[plain] = date;
  }

  time_t due;
  if (applyOffset (dueOffset (task), when, due))
    at["due"] = due;

  // The instance matters more than a date that doesn't fit.
  auto drop = [&at] (const std::string& name, const std::vector <std::string>& others, int sign)
  {
    if (at.count (name))
      for (const auto& other : others)
        if (at.count (other) && sign * (at[name] - at[other]) > 0)
        {
          at.erase (name);
          return;
        }
  };

  drop ("until", {"due", "scheduled"}, -1);
  if (at.count ("wait") && at["wait"] != someday ())
    drop ("wait", {"due", "scheduled", "until"}, 1);

  auto rend = task.get ("rend");
  time_t end = 0;
  if (rend != "" && ! applyOffset (rend, start, end))
    end = task.get_date ("rend");
  found.ended = end && when > end;

  return found;
}

////////////////////////////////////////////////////////////////////////////////
// How long a date is before or after another, in days if it's whole ones by the calendar.
static std::string offsetBetween (const std::string& ranchor, time_t anchor, time_t when)
{
  if (when >= someday ())
    return "someday";

  auto days = std::lround ((static_cast <double> (when) - anchor) / DAY);
  auto text = ranchor + (days < 0 ? "-" : "+") + std::to_string (std::labs (days)) + 'd';
  time_t same;
  if (applyOffset (text, anchor, same) && same == when)
    return text;

  return secondsFrom (ranchor, anchor, when);
}

////////////////////////////////////////////////////////////////////////////////
// What becomes of a template of the older recurrence, and of its open instances.
//
// The older one made every instance up to the next, so several can be open.  The latest goes on as
// the template's instance; the others have nothing to do with what is next, and become ordinary
// tasks.  Finished ones stay as they are.
Recurrence::Conversion Recurrence::conversion (const Task& before) const
{
  Conversion found;
  found.templ = before;
  auto& task = found.templ;
  auto& tdb2 = Context::getContext ().tdb2;

  auto recur = before.get ("recur");
  auto due = before.get_date ("due");
  if (! due)
  {
    found.problem = "it has no due date";
    return found;
  }

  for (const auto& names : {TEMPLATE_ONLY, INSTANCE_ONLY})
    for (const auto& name : names)
      if (name != "type" && (isUsersOwn (name) || before.get (name) != ""))
      {
        found.problem = format ("it would need '{1}', which is in use already", name);
        return found;
      }

  // The instances were numbered from 0, in the order of the mask.
  long count = before.get ("mask").length ();
  std::vector <std::pair <long, Task>> open;
  for (const auto& other : tdb2.pending.get_tasks ())
    if (other.get ("parent") == before.get ("uuid") && ! isFinished (other))
    {
      auto number = strtol (other.get ("imask").c_str (), nullptr, 10) + 1;
      count = std::max (count, number);
      open.emplace_back (number, other);
    }

  std::stable_sort (open.begin (), open.end (),
                    [] (const auto& one, const auto& other) { return one.first < other.first; });

  long index = count;
  time_t olderNext = due;
  try
  {
    for (const auto& name : OLD)
      task.remove (name);

    task.set ("r", fromRecur (recur));
    if (before.get ("type") == "" || ! isUsersOwn ("type"))
      task.set ("type", "period");
    task.set ("ranchor", "due");
    if (before.has ("until"))
      task.set ("rend", static_cast <long long> (before.get_date ("until")));
    task.remove ("until");
    for (const auto& [offset, plain] : OFFSETS)
      if (task.get (plain) != "")
      {
        task.set (offset, offsetBetween ("due", due, task.get_date (plain)));
        task.remove (plain);
      }

    checkRule (task);
    checkDates (task);

    auto rule = RecurRule::parse (task.get ("r"));
    auto start = rule.nth (due, 1);
    task.set ("due", static_cast <long long> (start));

    // The rule may give other dates: a month was 30 days to '1mo', and 'monthly' never came back
    // from the 28th.  So the count goes on from the number whose date is nearest.
    Datetime date (due);
    time_t latest = due;
    for (long i = 0; i < count; ++i)
    {
      latest = date.toEpoch ();
      date = getNextRecurrence (date, recur);
    }
    olderNext = date.toEpoch ();

    auto distance = [&] (long n)
    {
      return std::llabs (static_cast <long long> (rule.nth (start, static_cast <int> (n))) - latest);
    };
    while (index && distance (index + 1) < distance (index))
      ++index;
    while (index > 1 && distance (index - 1) < distance (index))
      --index;
  }
  catch (const RecurRuleError& e)
  {
    found.problem = format ("recur:{1} can't be a rule: {2}", recur, std::string (e.what ()));
    return found;
  }
  catch (const std::string& message)
  {
    found.problem = message;
    return found;
  }

  task.set ("rlast", format (static_cast <int> (index)));

  std::string ordinary;
  auto others = 0;
  std::string instance;
  for (auto& [number, other] : open)
  {
    for (const auto& name : OLD)
      other.remove (name);

    if (number == count)
    {
      other.set ("rtemplate", before.get ("uuid"));
      other.set ("rindex", format (static_cast <int> (index)));
      count = 0;                                 // There can be one
      instance = format ("Task {1} is its #{2}", idOrUUID (other), static_cast <int> (index)) +
                 (other.has ("due") ? ", due " + say (other.get_date ("due")) : "") + ".";
    }
    else if (++others <= 10)
      ordinary += (ordinary == "" ? "" : ", ") + idOrUUID (other);

    found.instances.push_back (other);
  }

  auto next = dates (task, index + 1);
  if (instance == "" && next.ended)
  {
    found.problem = format ("it has ended ({1})", say (before.get_date ("until")));
    return found;
  }

  auto& text = found.text;
  text = format ("  becomes r:{1}, from {2}", task.get ("r"), say (task.get_date ("due")));
  for (const auto& [offset, plain] : OFFSETS)
    if (task.get (offset) != "")
      text += ", " + offset + ':' + task.get (offset);
  if (task.has ("rend"))
    text += ", rend:" + Datetime (task.get_date ("rend")).toString ("Y-M-D");
  text += '\n';

  if (instance != "")
    text += "  " + instance + '\n';

  if (next.ended)
    text += "  That is the last one.\n";
  else if (! next.at.count ("due"))
  {
    found.problem = next.problem;
    return found;
  }
  else
  {
    auto when = say (next.at["due"]);
    text += format (instance == "" ? "  #{1} will be made now, due {2}" : "  The next is #{1}, due {2}",
                    static_cast <int> (index + 1), when) +
            (when == say (olderNext) ? "" : format (" (it would have been {1})", say (olderNext))) + ".\n";
  }

  if (others)
    text += format (others == 1 ? "  1 older one is open, and becomes an ordinary task: "
                                : "  {1} older ones are open, and become ordinary tasks: ", others) +
            ordinary + (others > 10 ? ", ..." : "") + '\n';

  return found;
}

////////////////////////////////////////////////////////////////////////////////
// Stored in an order that TDB2::consequential knows, so that one undo takes it all back.
void Recurrence::convert (Conversion& conversion)
{
  auto& tdb2 = Context::getContext ().tdb2;
  auto open = false;

  tdb2.store (conversion.templ, false);
  for (auto& task : conversion.instances)
  {
    open = open || task.is_instance ();
    tdb2.store (task, false);
  }

  if (! open)
    spawnFor (conversion.templ);
}

////////////////////////////////////////////////////////////////////////////////
bool Recurrence::openInstance (const std::string& uuid, Task& open)
{
  for (const auto& task : Context::getContext ().tdb2.pending.get_tasks ())
    if (task.get ("rtemplate") == uuid && ! isFinished (task))
    {
      open = task;
      return true;
    }

  return false;
}

////////////////////////////////////////////////////////////////////////////////
// When a chain's last instance ended, if that wasn't now: on another machine, for example.
time_t Recurrence::lastFinished (const Task& task)
{
  auto uuid = task.get ("uuid");
  time_t end = 0;
  auto latest = false;

  for (const auto& other : Context::getContext ().tdb2.all_tasks ())
    if (other.get ("rtemplate") == uuid && isFinished (other))
    {
      auto isLatest = number (other.get ("rindex")) == number (task.get ("rlast"));
      if (isLatest && ! latest)
      {
        latest = true;
        end = 0;
      }

      if (isLatest == latest)
        end = std::max (end, other.get_date ("end"));
    }

  return end;
}

////////////////////////////////////////////////////////////////////////////////
// Before a report, so that it includes what has become due.  A client that reads with rc.gc=off
// expects nothing to change.
void Recurrence::beforeReport ()
{
  if (Context::getContext ().config.getBoolean ("gc"))
    spawn ();
}

////////////////////////////////////////////////////////////////////////////////
// Gives every template without an open instance its next one, whatever became of the last.
void Recurrence::spawn ()
{
  if (! active ())
    return;

  auto& tdb2 = Context::getContext ().tdb2;

  std::vector <Task> templates;
  std::map <std::string, std::vector <Task>> open;
  for (const auto& task : tdb2.pending.get_tasks ())
  {
    if (task.is_template ())
      templates.push_back (task);
    else if (task.has ("rtemplate") && ! isFinished (task))
      open[task.get ("rtemplate")].push_back (task);
  }

  for (const auto& task : _ended)
  {
    auto deleted = task.getStatus () == Task::deleted;
    std::string message = format ("{1} template '{2}' - all future instances stopped.",
                                  deleted ? "Deleted" : "Completed", task.get ("description"));

    auto& left = open[task.get ("uuid")];
    std::string ids;
    for (const auto& instance : left)
      ids += instance.get ("uuid").substr (0, 8) + ' ';     // IDs will change: a task is gone
    if (ids != "")
      message += format ("\nTo {1} the pending {2}: task {3}{4}",
                         deleted ? "delete" : "complete",
                         left.size () == 1 ? "instance" : "instances",
                         ids,
                         deleted ? "delete" : "done");
    footnote (message);
  }

  for (const auto& task : templates)
    if (! open.count (task.get ("uuid")))
    {
      // One damaged template must not stop every command.
      try
      {
        spawnFor (task);
      }
      catch (const std::string& message)
      {
        footnote (format ("Warning: Couldn't make the next instance of '{1}': {2}",
                          task.get ("description"), message));
      }
    }

  _ended.clear ();
  _finished.clear ();
  _touched.clear ();
}

////////////////////////////////////////////////////////////////////////////////
void Recurrence::spawnFor (Task task)
{
  auto& tdb2 = Context::getContext ().tdb2;
  auto uuid = task.get ("uuid");
  auto description = task.get ("description");
  auto finished = _finished.find (uuid);

  // What can't be done is said once, by the command that brought it about.
  auto speak = finished != _finished.end () || _touched.count (uuid);

  time_t completed = 0;
  if (isChain (task))
  {
    if (finished == _finished.end ())
      completed = lastFinished (task);
    else if (finished->second.getStatus () == Task::completed)
      completed = finished->second.get_date ("end");
  }

  // Occurrences that have expired already are skipped, so that catching up is one instance.
  auto index = std::max (0L, number (task.get ("rlast"))) + 1;
  auto skipped = 0;
  auto next = dates (task, index, completed);
  while (! next.ended && ! isChain (task) &&
         next.at.count ("until") && next.at["until"] <= now () &&
         skipped < 10000)
  {
    ++skipped;
    next = dates (task, ++index, completed);
  }

  if (next.ended)
  {
    if (speak)
      footnote (format ("Recurrence of '{1}' has ended (rend reached); no new instance.", description));
    return;
  }

  if (! next.at.size ())
  {
    if (speak)
      footnote (format ("Warning: Couldn't make the next instance of '{1}' ({2}); check its dates: task {3} info",
                        description, next.problem, idOrUUID (task)));
    return;
  }

  // Everything is copied, but for what makes it a template, and its own dates.
  Task instance (task);
  instance.id = tdb2.next_id ();
  for (const auto& name : OLD)
    instance.remove (name);
  for (const auto& name : TEMPLATE_ONLY)
    if (! Recurrence::isUsersOwn (name) || isTypeWord (task.get (name), "chain") || isTypeWord (task.get (name), "period"))
      instance.remove (name);
  for (const auto& name : {"due", "scheduled", "wait", "until", "end", "modified"})
    instance.remove (name);

  instance.setStatus (Task::pending);
  instance.set ("uuid", instanceUUID (uuid, index));
  instance.set ("rtemplate", uuid);
  instance.set ("rindex", format (static_cast <int> (index)));
  instance.setAsNow ("entry");
  for (const auto& [name, when] : next.at)
    instance.set (name, static_cast <long long> (when));

  tdb2.store (instance, true);

  // A task that was started before it was given 'r': the work is on this instance now.
  task.remove ("start");
  task.remove ("rtype");
  task.set ("rlast", format (static_cast <int> (index)));
  tdb2.store (task, false);

  if (! Context::getContext ().verbose ("recur"))
    return;

  std::string message;
  if (skipped)
    message = format (skipped == 1 ? "Skipped {1} expired occurrence of '{2}'. "
                                   : "Skipped {1} expired occurrences of '{2}'. ", skipped, description);
  message += format ("Created task {1} - '{2}' (recurrence instance #{3})",
                     instance.id, description, static_cast <int> (index));
  for (const auto& [offset, plain] : OFFSETS)
    if (task.get (offset) != "" && ! next.at.count (plain))
      message += format ("\nNote: it's without its {1} date, which is out of order; "
                         "check {2} of the template: task {3} info",
                         plain, offset, idOrUUID (task));
  footnote (message);
}

////////////////////////////////////////////////////////////////////////////////
