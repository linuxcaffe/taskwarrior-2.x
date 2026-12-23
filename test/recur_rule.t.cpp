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
#include <test.h>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <string>
#include <vector>

////////////////////////////////////////////////////////////////////////////////
static void zone (const std::string& name)
{
  setenv ("TZ", name.c_str (), 1);
  tzset ();
}

static std::string answer (const std::function <time_t ()>& date)
{
  try
  {
    return std::to_string (static_cast <long long> (date ()));
  }
  catch (const RecurRuleError& e)
  {
    return "E" + std::to_string (e.pos ()) + " " + e.what ();
  }
}

static std::string answer (const std::string& op, time_t when, int n, const std::string& text)
{
  return answer ([&] {
    auto rule = RecurRule::parse (text);
    return op == "nth"   ? rule.nth (when, n) :
           op == "after" ? rule.after (when)  :
                           rule.offset (when, n); });
}

// Local time in the current zone, to read the tests by.
static std::string shown (time_t t)
{
  char buffer[32];
  struct tm tm {};
  localtime_r (&t, &tm);
  strftime (buffer, sizeof (buffer), "%Y-%m-%d %H:%M", &tm);
  return buffer;
}

////////////////////////////////////////////////////////////////////////////////
int main (int, char**)
{
  UnitTest test (24);

  // The table shared with recurrence-overhaul, the same rules in Python.
  std::ifstream table (TEST_DIR "/recur_rule.txt");
  std::map <std::string, int> lines;
  std::map <std::string, int> wrong;
  std::string line;
  while (std::getline (table, line))
  {
    std::vector <std::string> f;
    size_t start = 0;
    for (size_t tab; (tab = line.find ('\t', start)) != std::string::npos; start = tab + 1)
      f.push_back (line.substr (start, tab - start));
    f.push_back (line.substr (start));
    if (f.size () != 6)
      continue;

    // Not where time_t ends in 2038.
    if (sizeof (time_t) == 4 && f[5][0] != 'E' && std::stoll (f[5]) > INT32_MAX - 86400LL)
      continue;

    zone (f[0]);
    ++lines[f[0]];
    auto got = answer (f[1], static_cast <time_t> (std::stoll (f[2])), std::stoi (f[3]), f[4]);
    if (got != f[5] && ++wrong[f[0]] <= 5)
      test.diag (line + "\n#   got " + got);
  }

  for (auto& name : {"UTC", "America/Toronto", "Europe/London", "Australia/Lord_Howe", "Asia/Kolkata"})
  {
    test.ok (lines[name] > 500,  std::string (name) + ": the shared table was read");
    test.is (wrong[name], 0,     std::string (name) + ": no date or message differs from it");
  }

  // By hand.
  zone ("America/Toronto");
  const time_t jan31 = 1801372500;                                          // 2027-01-31 00:15
  auto monthly = RecurRule::parse ("1mo");
  test.is (shown (monthly.nth (jan31, 1)), "2027-01-31 00:15", "1mo from Jan 31: #1 is the date itself");
  test.is (shown (monthly.nth (jan31, 2)), "2027-02-28 00:15", "1mo from Jan 31: #2 is Feb 28");
  test.is (shown (monthly.nth (jan31, 3)), "2027-03-31 00:15", "1mo from Jan 31: #3 is Mar 31, at the same local time");
  test.is (shown (monthly.after (jan31)),  "2027-03-02 00:15", "1mo in a chain is 30 days");
  test.is (shown (monthly.offset (jan31, -1)), "2026-12-31 00:15", "due-1mo is a calendar month");

  auto night = RecurRule::parse ("m:14@t=02:30");
  test.is (shown (night.nth (jan31, 1)), "2027-02-14 02:30", "2:30 on an ordinary day");
  test.is (shown (night.nth (jan31, 2)), "2027-03-14 03:30", "2:30 on the day clocks go from 2:00 to 3:00 is 3:30");

  test.is (shown (RecurRule::parse ("(m:1|m:15)+weekdays").nth (jan31, 1)), "2027-02-01 00:15", "| and + with brackets");

  test.ok (RecurRule::parse ("monthly").samePeriod (RecurRule::parse ("P1M")), "monthly and P1M are the same period");
  test.notok (RecurRule::parse ("30d").samePeriod (monthly),                   "30d and 1mo aren't");
  test.notok (RecurRule::parse ("m:1").samePeriod (RecurRule::parse ("m:1")),  "a position rule isn't a period");

  test.is (answer ("nth", jan31, 0, "1d"), "E0 instance numbers start at 1 (got 0)", "there is no #0");
  test.is (answer ("nth", jan31, 1, "7\u00e9"), "E1 unknown unit '\u00e9' in '7\u00e9': use d, w, h, min, s, mo, q or y",
           "a message never cuts a character in two");
  test.is (answer ("nth", jan31, 1, std::string (5000, '(')), "E100 too many brackets", "brackets without end are refused");

  return 0;
}

////////////////////////////////////////////////////////////////////////////////
