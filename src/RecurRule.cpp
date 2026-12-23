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
#include <RecurRule.h>
#include <algorithm>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <utility>

static const long long DAY = 86400;
static const int SOMEDAY_YEAR = 9999;              // someday is 9999-12-30; nothing there recurs
static const long long HUGE_NUMBER = 1000000000000LL;   // As good as infinite, whatever the unit
static const int WINDOW_DAYS = 366;
static const int NEVER_DAYS = 200 * 366;           // Nothing in this long: the rule never happens
static const int ROLL_PAD = 3;                     // A weekend date rolls at most 2 days
static const std::string EXAMPLES = "like 7d, 2w, 1mo, 1y, P1M or monthly";

static const std::vector <std::string> dayNames {
  "monday", "tuesday", "wednesday", "thursday", "friday", "saturday", "sunday"};
static const std::vector <std::string> monthNames {
  "january", "february", "march", "april", "may", "june", "july", "august", "september",
  "october", "november", "december"};

////////////////////////////////////////////////////////////////////////////////
// Calendar dates are days since 1970-01-01, and local times seconds since then on the local clock.
// Not mktime: it answers differently on different systems for a time that a clock change skips or
// repeats.

struct Date
{
  long long year;
  int month;   // 1-12
  int day;     // 1-31
};

static long long floorDiv (long long a, long long b)
{
  return a / b - (a % b != 0 && (a % b < 0) != (b < 0) ? 1 : 0);
}

static long long toDays (long long y, int m, int d)
{
  y -= m <= 2;
  long long era = floorDiv (y, 400);
  long long yoe = y - era * 400;
  long long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  long long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

static Date toDate (long long days)
{
  days += 719468;
  long long era = floorDiv (days, 146097);
  long long doe = days - era * 146097;
  long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  long long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  long long mp = (5 * doy + 2) / 153;
  int d = static_cast <int> (doy - (153 * mp + 2) / 5 + 1);
  int m = static_cast <int> (mp < 10 ? mp + 3 : mp - 9);
  return {yoe + era * 400 + (m <= 2), m, d};
}

static int monthLength (long long y, int m)
{
  return static_cast <int> (m == 12 ? 31 : toDays (y, m + 1, 1) - toDays (y, m, 1));
}

// Monday is 0.
static int weekday (long long days)
{
  return static_cast <int> (days + 3 - floorDiv (days + 3, 7) * 7);
}

static bool isBusinessDay (long long days)
{
  return weekday (days) < 5;
}

[[noreturn]] static void tooFar ()
{
  throw RecurRuleError ("this date is too far ahead to recur from", 0);
}

static void checkYear (long long seconds, int last)
{
  long long year = toDate (floorDiv (seconds, DAY)).year;
  if (year < 1 || year > last)
    tooFar ();
}

static long long toLocal (long long utc)
{
  auto t = static_cast <time_t> (utc);
  struct tm tm {};
  if (static_cast <long long> (t) != utc || ! localtime_r (&t, &tm))
    tooFar ();                                      // Past 2038, where time_t has 32 bits

  return toDays (tm.tm_year + 1900LL, tm.tm_mon + 1, tm.tm_mday) * DAY
         + tm.tm_hour * 3600 + tm.tm_min * 60 + tm.tm_sec;
}

// A time that happens twice, when clocks go back, is the first of them.  One that doesn't happen,
// when they go forward, is as much later: 2:30 becomes 3:30.
static long long toUTC (long long local)
{
  long long a = local - (toLocal (local - DAY) - (local - DAY));   // With the offset before
  long long b = local - (toLocal (local + DAY) - (local + DAY));   // and after a change nearby
  bool a_ok = toLocal (a) == local;
  bool b_ok = toLocal (b) == local;
  if (a_ok && b_ok) return std::min (a, b);
  if (a_ok)         return a;
  if (b_ok)         return b;
  return std::max (a, b);
}

static time_t checked (long long utc)
{
  checkYear (utc, SOMEDAY_YEAR - 1);
  auto t = static_cast <time_t> (utc);
  if (static_cast <long long> (t) != utc)
    tooFar ();

  return t;
}

// 'from' plus months on the local calendar, clamped to the month's end, then plus seconds: whole days
// on the local calendar, so the time of day survives a clock change, and the rest as elapsed time.
static time_t shift (time_t from, long long months, long long seconds)
{
  checkYear (from, SOMEDAY_YEAR - 1);
  auto wall = toLocal (from);
  if (months)
  {
    auto days = floorDiv (wall, DAY);
    auto date = toDate (days);
    auto month = date.year * 12 + date.month - 1 + months;
    auto year = floorDiv (month, 12);
    if (year < 1 || year >= SOMEDAY_YEAR)
      tooFar ();

    int m = static_cast <int> (month - year * 12) + 1;
    wall += (toDays (year, m, std::min (date.day, monthLength (year, m))) - days) * DAY;
  }

  wall += seconds / DAY * DAY;
  checkYear (wall, SOMEDAY_YEAR);
  return checked (toUTC (wall) + seconds % DAY);
}

// Saturated, so that no number a person can type overflows.
static long long times (long long a, long long b)
{
  static const long long limit = std::numeric_limits <long long>::max () / 8;
  bool negative = (a < 0) != (b < 0);
  a = a < 0 ? -a : a;
  b = b < 0 ? -b : b;
  long long product = a && b > limit / a ? limit : a * b;
  return negative ? -product : product;
}

// The number of seconds, or too far for any date.
static long long span (long long days, long long seconds)
{
  if (std::abs (days) > 4000000 || std::abs (seconds) > 4000000 * DAY)
    tooFar ();

  return days * DAY + seconds;
}

////////////////////////////////////////////////////////////////////////////////
// Text

static bool isDigit (char c) { return c >= '0' && c <= '9'; }
static bool isSpace (char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }

// Any part of a UTF-8 character counts as a letter, so none is ever cut in two.
static bool isLetter (char c)
{
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || static_cast <unsigned char> (c) >= 0x80;
}

static std::string lower (std::string text)
{
  for (auto& c : text)
    if (c >= 'A' && c <= 'Z')
      c += 'a' - 'A';

  return text;
}

static bool allDigits (const std::string& text)
{
  return ! text.empty () && std::all_of (text.begin (), text.end (), isDigit);
}

static long long number (const std::string& digits)
{
  long long n = 0;
  for (auto c : digits)
    n = std::min (n * 10 + (c - '0'), HUGE_NUMBER);

  return n;
}

// The whole character at i, for messages.
static std::string characterAt (const std::string& text, size_t i)
{
  size_t end = i + 1;
  while (end < text.length () && (static_cast <unsigned char> (text[end]) & 0xC0) == 0x80)
    ++end;

  return text.substr (i, end - i);
}

static bool startsWith (const std::string& text, const std::string& start)
{
  return text.compare (0, start.length (), start) == 0;
}

static bool endsWith (const std::string& text, const std::string& end)
{
  return text.length () >= end.length () &&
         text.compare (text.length () - end.length (), end.length (), end) == 0;
}

static std::vector <std::string> splitOn (const std::string& text, char separator)
{
  std::vector <std::string> parts;
  size_t start = 0;
  for (size_t i = 0; i <= text.length (); ++i)
    if (i == text.length () || text[i] == separator)
    {
      parts.push_back (text.substr (start, i - start));
      start = i + 1;
    }

  return parts;
}

// The full name or its first three letters; -1 for anything else.
static int nameIndex (const std::vector <std::string>& names, const std::string& name)
{
  for (size_t i = 0; i < names.size (); ++i)
    if (name == names[i] || name == names[i].substr (0, 3))
      return static_cast <int> (i);

  return -1;
}

////////////////////////////////////////////////////////////////////////////////
// Position rules: "on these calendar dates"
//
//   atom      w:mon,fri  w:mon..fri  weekdays  w/2:mon
//             m:14  m:1,15  m:31 (clamped to the month's end)  m:-1  m:2tue  m:last-fri  m:5bd
//             m:lbd  m/3:1
//             y:04-12  y:01-15,07-15  y:apr  y/2:06-01
//   a + b     dates in both (+ binds tighter)        a | b   dates in either
//   ( ... )   grouping
//   @t=09:00,17:30   times of day (else the anchor's)   @nbd / @pbd   roll a weekend date to the
//                    next / previous business day (Mon-Fri)
//
// Each node lists its occurrences in a window of local dates; the rule walks windows forward from
// the anchor's date.

typedef std::pair <long long, int> Occurrence;     // The day, and seconds into it
typedef std::vector <Occurrence> Occurrences;

struct Anchor
{
  long long day;                                   // Intervals count from it
  int time;                                        // Occurrences without @t= take it
};

class RecurRule::Node
{
public:
  virtual ~Node () = default;
  virtual Occurrences between (const Anchor&, long long start, long long stop) const = 0;
};

typedef std::shared_ptr <const RecurRule::Node> NodePtr;
typedef std::function <bool (long long, const Date&)> DayTest;

////////////////////////////////////////////////////////////////////////////////
class Atom : public RecurRule::Node
{
public:
  Atom (char unit, long long interval, std::vector <DayTest> tests)
  : _unit (unit)
  , _interval (interval)
  , _tests (std::move (tests))
  {
  }

  Occurrences between (const Anchor& anchor, long long start, long long stop) const override
  {
    Occurrences found;
    auto ref = toDate (anchor.day);
    for (auto day = start; day < stop; ++day)
    {
      auto date = toDate (day);
      if (std::any_of (_tests.begin (), _tests.end (),
                       [&] (const DayTest& test) { return test (day, date); }) &&
          steps (day, date, anchor.day, ref) % _interval == 0)
        found.emplace_back (day, anchor.time);
    }

    return found;
  }

private:
  // Weeks, months or years since the anchor's.
  long long steps (long long day, const Date& date, long long ref_day, const Date& ref) const
  {
    if (_unit == 'w')
      return ((day - weekday (day)) - (ref_day - weekday (ref_day))) / 7;
    if (_unit == 'm')
      return (date.year - ref.year) * 12 + date.month - ref.month;
    return date.year - ref.year;
  }

  char _unit;
  long long _interval;
  std::vector <DayTest> _tests;
};

////////////////////////////////////////////////////////////////////////////////
class Either : public RecurRule::Node
{
public:
  explicit Either (std::vector <NodePtr> parts) : _parts (std::move (parts)) {}

  Occurrences between (const Anchor& anchor, long long start, long long stop) const override
  {
    std::set <Occurrence> found;
    for (auto& part : _parts)
      for (auto& o : part->between (anchor, start, stop))
        found.insert (o);

    return {found.begin (), found.end ()};
  }

private:
  std::vector <NodePtr> _parts;
};

////////////////////////////////////////////////////////////////////////////////
// The occurrences of the first part on the dates the others have too.  Times come from the first.
class Both : public RecurRule::Node
{
public:
  explicit Both (std::vector <NodePtr> parts) : _parts (std::move (parts)) {}

  Occurrences between (const Anchor& anchor, long long start, long long stop) const override
  {
    auto found = _parts[0]->between (anchor, start, stop);
    for (size_t i = 1; i < _parts.size (); ++i)
    {
      std::set <long long> days;
      for (auto& o : _parts[i]->between (anchor, start, stop))
        days.insert (o.first);

      found.erase (std::remove_if (found.begin (), found.end (),
                                   [&] (const Occurrence& o) { return ! days.count (o.first); }),
                   found.end ());
    }

    return found;
  }

private:
  std::vector <NodePtr> _parts;
};

////////////////////////////////////////////////////////////////////////////////
// @t=09:00,17:30
class AtTimes : public RecurRule::Node
{
public:
  AtTimes (NodePtr inner, std::set <int> times)
  : _inner (std::move (inner))
  , _times (std::move (times))
  {
  }

  Occurrences between (const Anchor& anchor, long long start, long long stop) const override
  {
    std::set <Occurrence> found;
    for (auto& o : _inner->between (anchor, start, stop))
      for (auto time : _times)
        found.emplace (o.first, time);

    return {found.begin (), found.end ()};
  }

private:
  NodePtr _inner;
  std::set <int> _times;
};

////////////////////////////////////////////////////////////////////////////////
// @nbd, @pbd: a weekend date moves to the next or previous business day.
class Roll : public RecurRule::Node
{
public:
  Roll (NodePtr inner, int step)
  : _inner (std::move (inner))
  , _step (step)
  {
  }

  Occurrences between (const Anchor& anchor, long long start, long long stop) const override
  {
    std::set <Occurrence> found;
    for (auto& o : _inner->between (anchor, start - ROLL_PAD, stop + ROLL_PAD))
    {
      auto day = o.first;
      while (! isBusinessDay (day))
        day += _step;

      if (start <= day && day < stop)
        found.emplace (day, o.second);
    }

    return {found.begin (), found.end ()};
  }

private:
  NodePtr _inner;
  int _step;
};

////////////////////////////////////////////////////////////////////////////////
// Parses both kinds.  Positions in errors are bytes here; RecurRule::parse makes them characters.
class RecurRuleParser
{
public:
  explicit RecurRuleParser (const std::string& raw)
  {
    size_t end = raw.length ();
    while (_lead < end && isSpace (raw[_lead])) ++_lead;
    while (end > _lead && isSpace (raw[end - 1])) --end;
    _text = raw.substr (_lead, end - _lead);
  }

  RecurRule rule ()
  {
    if (_text.empty ())
      fail ("r is empty: give a period, " + EXAMPLES);

    if (_text.find_first_of (":|+()@") != std::string::npos || lower (_text) == "weekdays")
    {
      tokenize ();
      _rule._node = either ();
      if (_next < _tokens.size ())
        fail ("unexpected '" + peek ().text + "' in '" + _text + "': join rules with + or |", peek ().pos);
    }
    else
      period ();

    _rule._text = _text;
    return _rule;
  }

private:
  struct Unit
  {
    long long months;
    long long days;
    long long seconds;
    bool years;
  };

  struct Token
  {
    char type;                                     // ( ) | + @, 'a' for an atom, 0 at the end
    std::string text;
    size_t pos;
  };

  [[noreturn]] void fail (const std::string& message, size_t pos = 0) const
  {
    throw RecurRuleError (message, pos);
  }

  //////////////////////////////////////////////////////////////////////////////
  // Periods

  void period ()
  {
    static const std::map <std::string, Unit> named {
      {"daily",      { 0,  1, 0, false}}, {"weekly",    { 0,  7, 0, false}},
      {"biweekly",   { 0, 14, 0, false}}, {"fortnight", { 0, 14, 0, false}},
      {"monthly",    { 1,  0, 0, false}}, {"bimonthly", { 2,  0, 0, false}},
      {"quarterly",  { 3,  0, 0, false}}, {"semiannual",{ 6,  0, 0, false}},
      {"annual",     {12,  0, 0, true}},  {"yearly",    {12,  0, 0, true}},
      {"biannual",   {24,  0, 0, true}},  {"biyearly",  {24,  0, 0, true}}};

    auto name = named.find (lower (_text));
    if (name != named.end ())
      add (1, name->second);
    else if (_text[0] == 'P' || _text[0] == 'p')
      iso ();
    else
      shorthand ();

    if (! _rule._months && ! _rule._days && ! _rule._seconds)
      fail ("'" + _text + "': a period must be longer than zero", _lead);
  }

  void add (long long n, const Unit& unit)
  {
    _rule._months  += n * unit.months;
    _rule._days    += n * unit.days;
    _rule._seconds += n * unit.seconds;
    _rule._chained += n * (unit.years ? unit.months / 12 * 365 : unit.months * 30);
  }

  // 7d, 2w, 1mo, 3days.
  void shorthand ()
  {
    static const std::vector <std::pair <std::vector <std::string>, Unit>> units {
      {{"d", "day", "days"},                         {0, 1, 0, false}},
      {{"w", "wk", "wks", "week", "weeks"},          {0, 7, 0, false}},
      {{"h", "hr", "hrs", "hour", "hours"},          {0, 0, 3600, false}},
      {{"min", "mins", "minute", "minutes"},         {0, 0, 60, false}},
      {{"s", "sec", "secs", "second", "seconds"},    {0, 0, 1, false}},
      {{"mo", "mos", "month", "months"},             {1, 0, 0, false}},
      {{"q", "qtr", "qtrs", "quarter", "quarters"},  {3, 0, 0, false}},
      {{"y", "yr", "yrs", "year", "years"},          {12, 0, 0, true}}};

    size_t j = 0;
    while (j < _text.length () && isDigit (_text[j])) ++j;
    auto digits = _text.substr (0, j);

    if (j == 0 && _text[0] == '-')
      fail ("'" + _text + "': a period can't be negative", _lead);
    if (j == 0)
      fail ("'" + _text + "' isn't a period: use one " + EXAMPLES, _lead);
    if (j == _text.length ())
      fail ("'" + _text + "' needs a unit: " + _text + "d, " + _text + "w, " + _text + "mo, " + _text + "y...",
            _lead + j);
    if (_text[j] == '.' || _text[j] == ',')
      fail ("'" + _text + "': whole numbers only", _lead + j);

    size_t k = j;
    while (k < _text.length () && isLetter (_text[k])) ++k;
    auto typed = _text.substr (j, k - j);
    auto name = lower (typed);
    if (name == "m")
      fail ("'" + _text + "' is ambiguous: " + digits + "mo for months, " + digits + "min for minutes", _lead + j);

    for (auto& unit : units)
      if (std::find (unit.first.begin (), unit.first.end (), name) != unit.first.end ())
      {
        if (k < _text.length ())
          fail ("unexpected '" + _text.substr (k) + "' after '" + _text.substr (0, k) +
                "': one unit per period here; for a mix use ISO 8601, like P1DT2H", _lead + k);

        add (number (digits), unit.second);
        return;
      }

    fail ("unknown unit '" + typed + "' in '" + _text + "': use d, w, h, min, s, mo, q or y", _lead + j);
  }

  // ISO 8601 durations as Taskwarrior stores them: P30D, P1M, P1Y2M, PT1H, P1DT12H.
  void iso ()
  {
    static const std::map <char, Unit> dates {
      {'Y', {12, 0, 0, true}}, {'M', {1, 0, 0, false}}, {'W', {0, 7, 0, false}}, {'D', {0, 1, 0, false}}};
    static const std::map <char, Unit> clock {
      {'H', {0, 0, 3600, false}}, {'M', {0, 0, 60, false}}, {'S', {0, 0, 1, false}}};

    if (_text.length () == 1)
      fail ("'" + _text + "' needs at least one part, like P1M or P30D", _lead + 1);

    std::string order = "YMWD";                    // The units that may still come
    bool in_time = false;
    size_t i = 1;
    while (i < _text.length ())
    {
      if (_text[i] == 'T' || _text[i] == 't')
      {
        if (in_time)
          fail ("'" + _text + "' has two T's", _lead + i);

        in_time = true;
        order = "HMS";
        if (++i == _text.length ())
          fail ("'" + _text + "' needs a time part after the T, like PT1H", _lead + i);
        continue;
      }

      size_t j = i;
      while (j < _text.length () && isDigit (_text[j])) ++j;
      auto digits = _text.substr (i, j - i);
      if (j == i)
        fail ("unexpected '" + characterAt (_text, i) + "' in '" + _text + "': expected a number", _lead + i);
      if (j == _text.length ())
        fail ("'" + _text + "' needs a unit after " + digits, _lead + j);
      if (_text[j] == '.' || _text[j] == ',')
        fail ("'" + _text + "': whole numbers only", _lead + j);

      char unit = _text[j] >= 'a' && _text[j] <= 'z' ? _text[j] - 'a' + 'A' : _text[j];
      auto found = order.find (unit);
      if (found == std::string::npos)
      {
        std::string name (1, unit);
        if (! in_time && (unit == 'H' || unit == 'S'))
          fail ("'" + name + "' needs a T before it in '" + _text + "', like PT1" + name, _lead + j);
        if (dates.count (unit) || clock.count (unit))
          fail ("'" + name + "' is out of order in '" + _text + "' (ISO 8601 order: P Y M W D T H M S)", _lead + j);
        fail ("unknown unit '" + characterAt (_text, j) + "' in '" + _text + "'", _lead + j);
      }

      order = order.substr (found + 1);
      add (number (digits), (in_time ? clock : dates).at (unit));
      i = j + 1;
    }
  }

  //////////////////////////////////////////////////////////////////////////////
  // Position rules

  void tokenize ()
  {
    size_t i = 0;
    while (i < _text.length ())
    {
      char c = _text[i];
      size_t j = i + 1;
      if (isSpace (c))
        ;
      else if (std::string ("()|+").find (c) != std::string::npos)
        _tokens.push_back ({c, std::string (1, c), _lead + i});
      else
      {
        while (j < _text.length () && ! isSpace (_text[j]) &&
               std::string ("()|+@").find (_text[j]) == std::string::npos)
          ++j;
        _tokens.push_back ({c == '@' ? '@' : 'a', _text.substr (i, j - i), _lead + i});
      }

      i = j;
    }
  }

  Token peek () const
  {
    return _next < _tokens.size () ? _tokens[_next] : Token {0, "", _lead + _text.length ()};
  }

  Token take ()
  {
    auto token = peek ();
    ++_next;
    return token;
  }

  NodePtr either ()
  {
    std::vector <NodePtr> parts {both ()};
    while (peek ().type == '|')
    {
      take ();
      parts.push_back (both ());
    }

    return parts.size () == 1 ? parts[0] : std::make_shared <Either> (parts);
  }

  NodePtr both ()
  {
    std::vector <NodePtr> parts {factor ()};
    while (peek ().type == '+')
    {
      take ();
      parts.push_back (factor ());
    }

    return parts.size () == 1 ? parts[0] : std::make_shared <Both> (parts);
  }

  NodePtr factor ()
  {
    NodePtr node;
    auto token = take ();
    if (token.type == '(')
    {
      if (++_depth > 100)
        fail ("too many brackets", token.pos);
      node = either ();
      --_depth;
      auto close = take ();
      if (close.type != ')')
        fail ("expected ')' in '" + _text + "'", close.pos);
    }
    else if (token.type == 'a')
      node = atom (token);
    else if (! token.type)
      fail ("'" + _text + "' ends where a rule should be, like m:1 or w:mon", token.pos);
    else
      fail ("unexpected '" + token.text + "' in '" + _text + "': expected a rule, like m:1 or w:mon", token.pos);

    while (peek ().type == '@')
      node = modifier (node, take ());

    return node;
  }

  NodePtr modifier (const NodePtr& node, const Token& token)
  {
    auto low = lower (token.text);
    if (low == "@nbd")
      return std::make_shared <Roll> (node, 1);
    if (low == "@pbd")
      return std::make_shared <Roll> (node, -1);
    if (! startsWith (low, "@t="))
      fail ("unknown modifier '" + token.text + "': use @t=HH:MM, @nbd or @pbd", token.pos);

    auto pos = token.pos + 3;
    if (low.length () == 3)
      fail ("@t= needs a time, like @t=09:00", pos);

    std::set <int> times;
    for (auto& part : splitOn (token.text.substr (3), ','))
    {
      auto hm = splitOn (part, ':');
      if (hm.size () != 2 || ! allDigits (hm[0]) || ! allDigits (hm[1]) || hm[0].length () > 2 ||
          hm[1].length () != 2 || number (hm[0]) > 23 || number (hm[1]) > 59)
        fail ("'" + part + "' isn't a time of day: use HH:MM, like 09:00", pos);

      times.insert (static_cast <int> (number (hm[0]) * 3600 + number (hm[1]) * 60));
      pos += part.length () + 1;
    }

    return std::make_shared <AtTimes> (node, times);
  }

  NodePtr atom (const Token& token)
  {
    auto low = lower (token.text);
    if (low == "weekdays")
      return std::make_shared <Atom> ('w', 1, std::vector <DayTest> {
        [] (long long day, const Date&) { return isBusinessDay (day); }});

    auto colon = low.find (':');
    auto unit = low.substr (0, colon);
    long long interval = 1;
    auto slash = unit.find ('/');
    if (slash != std::string::npos)
    {
      auto digits = unit.substr (slash + 1);
      unit = unit.substr (0, slash);
      if (! allDigits (digits) || number (digits) < 1)
        fail ("'" + token.text + "': the interval after / is a whole number from 1", token.pos + slash + 1);
      interval = number (digits);
    }

    if (colon == std::string::npos || (unit != "w" && unit != "m" && unit != "y"))
    {
      if (colon == std::string::npos && isPeriod (token.text))
      {
        if (peek ().type == '@')
          fail ("modifiers (@t=, @nbd, @pbd) work on position rules only, like m:1@nbd", peek ().pos);
        fail ("'" + token.text + "' is a period: periods can't be combined with position rules", token.pos);
      }
      fail ("'" + token.text + "' isn't a rule: use w:, m: or y:, like w:mon, m:14 or y:04-12", token.pos);
    }

    auto pos = token.pos + colon + 1;
    if (colon + 1 == low.length ())
      fail ("'" + token.text + "' is empty after the colon", pos);

    std::vector <DayTest> tests;
    for (auto& item : splitOn (low.substr (colon + 1), ','))
    {
      if (item.empty ())
        fail ("'" + token.text + "' has an empty item", pos);
      tests.push_back (unit == "w" ? inWeek (item, pos) : unit == "m" ? inMonth (item, pos) : inYear (item, pos));
      pos += item.length () + 1;
    }

    return std::make_shared <Atom> (unit[0], interval, tests);
  }

  static bool isPeriod (const std::string& text)
  {
    try
    {
      RecurRuleParser (text).rule ();
      return true;
    }
    catch (const RecurRuleError&)
    {
      return false;
    }
  }

  DayTest inWeek (const std::string& item, size_t pos) const
  {
    auto dots = item.find ("..");
    if (dots != std::string::npos)
    {
      int first = nameIndex (dayNames, item.substr (0, dots));
      int last  = nameIndex (dayNames, item.substr (dots + 2));
      if (first < 0 || last < 0)
        fail ("'" + item + "' isn't a range of days, like mon..fri", pos);

      return [=] (long long day, const Date&) {
        return (weekday (day) - first + 7) % 7 <= (last - first + 7) % 7; };
    }

    int wanted = nameIndex (dayNames, item);
    if (wanted < 0)
      fail ("'" + item + "' isn't a day: use mon, tue, wed, thu, fri, sat, sun", pos);

    return [=] (long long day, const Date&) { return weekday (day) == wanted; };
  }

  DayTest inMonth (const std::string& item, size_t pos) const
  {
    bool negative = item[0] == '-';
    if (allDigits (item.substr (negative ? 1 : 0)))
    {
      auto n = number (item.substr (negative ? 1 : 0));
      if (n < 1 || n > 31)
        fail ("'" + item + "' isn't a day of the month: 1 to 31, or -1 for the last", pos);

      if (negative)
        return [=] (long long, const Date& d) { return d.day == monthLength (d.year, d.month) - n + 1; };
      return [=] (long long, const Date& d) { return d.day == std::min <long long> (n, monthLength (d.year, d.month)); };
    }

    if (item == "lbd")
      return [] (long long day, const Date& d) {
        if (! isBusinessDay (day))
          return false;
        for (int k = monthLength (d.year, d.month) - d.day; k > 0; --k)
          if (isBusinessDay (day + k))
            return false;
        return true; };

    if (endsWith (item, "bd") && allDigits (item.substr (0, item.length () - 2)))
    {
      auto n = number (item.substr (0, item.length () - 2));
      if (n < 1)
        fail ("'" + item + "': business days count from 1 (1bd, 2bd...)", pos);

      return [=] (long long day, const Date& d) {
        long long count = 0;
        for (int k = 0; k < d.day; ++k)
          count += isBusinessDay (day - k);
        return isBusinessDay (day) && count == n; };
    }

    if (startsWith (item, "last"))
    {
      int wanted = nameIndex (dayNames, item.substr (startsWith (item, "last-") ? 5 : 4));
      if (wanted >= 0)
        return [=] (long long day, const Date& d) {
          return weekday (day) == wanted && d.day + 7 > monthLength (d.year, d.month); };
    }

    if (item[0] >= '1' && item[0] <= '5')
    {
      int n = item[0] - '0';
      int wanted = nameIndex (dayNames, item.substr (1));
      if (wanted >= 0)
        return [=] (long long day, const Date& d) {
          return weekday (day) == wanted && (d.day - 1) / 7 == n - 1; };
    }

    fail ("'" + item + "' isn't a day of the month: use 14, -1, 2tue, last-fri, 5bd or lbd", pos);
  }

  DayTest inYear (const std::string& item, size_t pos) const
  {
    int month = nameIndex (monthNames, item) + 1;
    if (month > 0)
      return [=] (long long, const Date& d) { return d.month == month; };

    auto dash = item.find ('-');
    if (dash != std::string::npos && allDigits (item.substr (0, dash)) && allDigits (item.substr (dash + 1)))
    {
      auto m = number (item.substr (0, dash));
      auto n = number (item.substr (dash + 1));
      if (m >= 1 && m <= 12 && n >= 1 && n <= monthLength (2028, static_cast <int> (m)))   // A leap year
        return [=] (long long, const Date& d) {
          return d.month == m && d.day == std::min <long long> (n, monthLength (d.year, d.month)); };
    }

    fail ("'" + item + "' isn't a date in the year: use MM-DD, like 04-12, or a month, like apr", pos);
  }

  RecurRule _rule {};
  std::string _text {};
  size_t _lead {0};
  std::vector <Token> _tokens {};
  size_t _next {0};
  int _depth {0};
};

////////////////////////////////////////////////////////////////////////////////
RecurRule RecurRule::parse (const std::string& text)
{
  try
  {
    return RecurRuleParser (text).rule ();
  }
  catch (const RecurRuleError& e)
  {
    // Bytes to characters.
    size_t pos = 0;
    for (size_t i = 0; i < e.pos () && i < text.length (); ++i)
      pos += (static_cast <unsigned char> (text[i]) & 0xC0) != 0x80;

    throw RecurRuleError (e.what (), pos);
  }
}

////////////////////////////////////////////////////////////////////////////////
time_t RecurRule::nth (time_t anchor, int n) const
{
  if (n < 1)
    throw RecurRuleError ("instance numbers start at 1 (got " + std::to_string (n) + ")", 0);

  if (! _node)
  {
    auto months = times (_months, n - 1);
    if (months > 12 * SOMEDAY_YEAR)
      tooFar ();
    return shift (anchor, months, span (times (_days, n - 1), times (_seconds, n - 1)));
  }

  checkYear (anchor, SOMEDAY_YEAR - 1);
  auto wall = toLocal (anchor);
  Anchor from {floorDiv (wall, DAY), static_cast <int> (wall - floorDiv (wall, DAY) * DAY)};
  auto start = from.day;
  auto found_until = start;
  int count = 0;
  while (true)
  {
    auto stop = start + WINDOW_DAYS;
    if (toDate (stop).year >= SOMEDAY_YEAR)
      tooFar ();

    auto found = _node->between (from, start, stop);
    if (count + static_cast <long long> (found.size ()) >= n)
    {
      auto& o = found[n - count - 1];
      return checked (toUTC (o.first * DAY + o.second));
    }

    count += static_cast <int> (found.size ());
    if (! found.empty ())
      found_until = stop;
    else if (stop - found_until > NEVER_DAYS)
      throw RecurRuleError ("'" + _text + "' never happens (nothing in 200 years)", 0);

    start = stop;
  }
}

////////////////////////////////////////////////////////////////////////////////
time_t RecurRule::after (time_t completed) const
{
  if (_node)
    throw RecurRuleError ("'" + _text + "' is a position rule: those work on periodic templates only (ty:p); "
                          "a chained template needs a period, like 1mo", 0);

  return shift (completed, 0, span (_chained + _days, _seconds));
}

////////////////////////////////////////////////////////////////////////////////
time_t RecurRule::offset (time_t from, int sign) const
{
  if (_node)
    throw RecurRuleError ("'" + _text + "' is a position rule: relative dates take a period, like due-1mo", 0);

  if (_months > 12 * SOMEDAY_YEAR)
    tooFar ();
  sign = sign < 0 ? -1 : 1;
  return shift (from, sign * _months, sign * span (_days, _seconds));
}

////////////////////////////////////////////////////////////////////////////////
bool RecurRule::samePeriod (const RecurRule& other) const
{
  return ! _node && ! other._node &&
         _months == other._months && _days == other._days && _seconds == other._seconds;
}

////////////////////////////////////////////////////////////////////////////////
