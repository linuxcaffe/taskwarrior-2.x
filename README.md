# Taskwarrior 2

**2.6** [![2.6 tests](https://raw.githubusercontent.com/linuxcaffe/taskwarrior-2.x/badges/tests-2.6-dev.svg)](https://github.com/linuxcaffe/taskwarrior-2.x/actions/workflows/tests.yaml?query=branch%3A2.6-dev) &nbsp; **2.7, in development** [![2.7 tests](https://raw.githubusercontent.com/linuxcaffe/taskwarrior-2.x/badges/tests-2.7-dev.svg)](https://github.com/linuxcaffe/taskwarrior-2.x/actions/workflows/tests.yaml?query=branch%3A2.7-dev)

People have found surprising ways to extend Taskwarrior. They pull issues from GitHub and Jira into it,
track time with Timewarrior, and turn tasks into calendar events, ledger entries and journal notes. They
sync `~/.task` between machines with git, and they've built dozens of reports, themes, clients and phone
apps. Most of it rests on what 2.x provides: tasks kept as plain text, JSON in and out, and a hook API that
hands every change to code you wrote yourself.

All of that still runs on 2.6.2, and 2.6.2 is still what Debian 13, Ubuntu 24.04 LTS and Raspberry Pi OS
ship. That is changing. Arch, Fedora, Homebrew and Termux have moved to 3.x, and Debian 14 and Ubuntu 26.10
follow. Under 3.x your tasks live in a SQLite database instead of text files, and coming back to 2.6 means exporting
them and importing them again.
Meanwhile 2.6.2 is going stale where it stands: its build instructions no longer work, CMake 4 won't
configure the source, and the documentation online now describes 3.x.

This project keeps 2.6 buildable and maintained. It has more than fifty bug fixes and corrections, most of
them picked from upstream's later work, and it builds cleanly on current compilers. It passes Taskwarrior's
own test suite, including the tests that came with those fixes.

**Two versions to choose from:**

- **2.6.5** is the release: 2.6.2 with its bugs fixed, and nothing else changed. If you use 2.6.2,
  [start there](#coming-from-262).
- **2.7** is in development, on this branch: new recurrence, sync through git, tasks stored as JSON lines if you want them.

## This branch: 2.7

`2.7-dev` is what 2.7 will be: everything in 2.6.5, and new features. It uses the same data files unless you ask for
JSON lines.

- **Recurrence that works like you do.** Built in, with no hook:

  ```bash
  task add Pay the rent    r:1mo due:2027-01-31 wait:due-5d    # Jan 31, Feb 28, Mar 31...
  task add Team meeting    r:m:2tue due:2027-01-12             # the second Tuesday
  task add Water the ferns r:3d type:chain due:tomorrow        # three days after you last did
  ```

  There's one open instance at a time, and finishing it makes the next. A series can be changed afterwards, one
  `undo` takes back a completion and what it led to, and two machines that make the same instance end up with
  one task. Tasks with the older `recur` go on as they were; `task convert` shows what they would become, and
  asks. All of it is under RECURRENCE in `man task`.
- **`task sync` knows git.** With [gittw](https://github.com/linuxcaffe/gittw) set up, `task sync` runs it:
  tasks sync through a git repository of your own, merged by task and by attribute. gittw stays a separate program, and
  2.6 machines use it as `gittw sync`. If you have a Taskserver, `task sync` goes on using that. See `man task-sync`.
- **Tasks as JSON lines.** This isn't a new format: it's the JSON that `task export` has always given, one task per
  line, without the computed `id` and `urgency`. Taskwarrior 2.6 can already read it. Set `data.format=json`, and
  `pending.data` and `completed.data` are written that way. Anything can read your tasks then:

  ```bash
  jq -r 'select(.status == "pending") | .description' ~/.task/pending.data
  ```

  It's off unless you set it, both formats are always read, and setting it back to `ff4` changes the files back as
  they're written. Only read the files that way: change tasks with `task`, so that hooks and `undo` work.

  Two things to know if you also use 2.6: its `undo` can't take back a change that 2.7 wrote as JSON, and if you sync
  with gittw, every machine needs gittw 0.14.0 or later before one of them uses `json`. Older ones can lose tasks in
  a merge.
- **The configuration as JSON.** `task _show json` prints every setting in effect as one JSON object, defaults and
  included files too: `task _show json | jq -r '."data.location"'`. 2.6 refuses it, and `task _show` is as before.
- **A symbol for each value of a UDA.** `uda.user.alice.indicator=A` shows A in the `user.indicator` column for
  `user:alice`. Other values show `uda.user.indicator`, as before. 2.6 accepts the setting and ignores it.
- **A symbol for each tag.** With `tag.car.indicator=🚗` and `tag.home.indicator=🏠`, the `tags.indicator` column
  shows 🚗🏠 for a task with both, and `tag.indicator` (`+`) once for tags without a symbol. The tag stays `car`: that's
  what you type, filter on and use in contexts. 2.6 ignores the setting and shows its one `+`.
- **Task info from the top.** With `pager.info=less -FRX`, a long `task 42 info` opens in `less`, at its first line. One
  that fits on the screen is shown as before, and so is output to a pipe or a script. `pager.report` does it for
  reports. 2.6 ignores both settings.
- **Dates as people say them.** `due.nice` in a report's columns shows Yesterday, Today, Tomorrow 3pm, Thursday,
  Nov20 or Apr1'27, for any date column. The `nice.*` settings change the wording. 2.6 refuses a report that uses it,
  so on machines that share a `.taskrc` with 2.6, keep it in a file of their own.
- **Date UDAs have every date format:** `relative`, `countdown`, `age` and the rest, not only the plain date.
- **Dates in order.** `add` and `modify` refuse a wait after the due, scheduled or until date, and an until in the
  past or before the due or scheduled date, where 2.6 warned or said nothing. `wait:someday` always works, `import` only warns, and a task
  that already has such dates can still be changed. The warnings now say which task they are about.

### How finished is it?

Everything above has its own tests, and the whole of Taskwarrior's suite passes (about 4,200 tests). What it doesn't
have yet is months of daily use: it was written in the last days of December 2026. Recurrence has the best start, since
it follows a [hook](https://github.com/linuxcaffe/tw-recurrence_overhaul-hook) already in daily use. JSON lines and `task sync`
through gittw are the newest. If something surprises you,
[please say so](https://github.com/linuxcaffe/taskwarrior-2.x/issues).

### Sharing tasks with 2.6

2.7 and 2.6 can work on the same tasks. Two things need care.

**Recurring tasks** made by 2.7 need the
[recurrence-overhaul hook](https://github.com/linuxcaffe/tw-recurrence_overhaul-hook), 3.3.0 or later, on every
2.6 machine to come back there. It gives 2.6 the same recurrence. Without the hook, 2.6.4 and later show such tasks and
leave them alone. 2.6.2 and 2.6.3 don't: they make a stray copy, stop every report once the date has passed, and
delete a template that has only a scheduled date. Update those, or set `recurrence=no` in their `.taskrc`. On 2.7 the hook isn't needed, and from 3.3.0 on it stands aside.

**JSON lines,** if you use them: 2.6 reads them, but writes the old format, and its `undo` doesn't find a task stored
that way. If you sync with gittw, every machine needs gittw 0.14.0 or later first, since older ones can lose tasks
when they merge JSON lines.

### Try it

Back up `~/.task` first. Then, on Linux, into `~/.local`, with no sudo:

```bash
curl -fsSL https://raw.githubusercontent.com/linuxcaffe/taskwarrior-2.6/main/install.sh | TASK_REF=2.7-dev bash
```

Put `TASK_REF=release` there to go back to 2.6.5. If you've switched to JSON lines, 2.6.5 still reads your tasks.

## Coming from 2.6.2

There's nothing to learn and nothing to convert. Your commands, `.taskrc`, reports, hooks and scripts work as they
did, on the same data files. You can run 2.6.5 on one machine and 2.6.2 on another, and go back whenever you like.

Some of what's fixed:

| In 2.6.2 | In 2.6.5 |
|---|---|
| One date it can't read, and `task export` stops halfway: scripts get broken JSON | The date is left out, with a warning, and every task is exported |
| An emoji written by a Python hook or import turns into garbage | It's stored as the emoji |
| One pasted color code in a task breaks the JSON that scripts and hooks read | It's escaped |
| A context such as `project:a or project:b` puts "or" at the start of each task you add | It doesn't |
| A recurring task with `wait:someday` can stop every report | Reports work |
| With an on-modify hook installed, finishing the middle task of a chain breaks the chain | The chain is repaired |
| `task 1 annotate -- 'C:\new'` stores a line break | It's stored as typed |
| Tab completion in zsh and fish runs your hooks | It doesn't |
| Dates past January 2038 go wrong in places | They work throughout |
| CMake 4 won't configure the source | It builds, without a warning, with CMake 4, current GCC and clang |

There are more than fifty in all, listed in the [ChangeLog](ChangeLog) and in the release notes of
[2.6.3](https://github.com/linuxcaffe/taskwarrior-2.x/releases/tag/v2.6.3),
[2.6.4](https://github.com/linuxcaffe/taskwarrior-2.x/releases/tag/v2.6.4) and
[2.6.5](https://github.com/linuxcaffe/taskwarrior-2.x/releases/tag/v2.6.5). Most were made upstream after 2.6.2 and
picked by hand wherever 2.6 has the same bug. Each keeps its author and the original commit's number.

One fix may change what you see: tag completion now does what `complete.all.tags` says, so by default it offers
the tags of pending tasks only.

[Install it](#install) with one command.

## The rule for 2.6.x

A 2.6.x release has to be safe to run beside 2.6.2 on the same task data, and differ from it only in that
a bug is gone. So 2.6.x takes fixes for clearly wrong behaviour, build fixes, typos, man pages,
completions and tests. It never adds a new setting, command or flag, changes a default, changes output
that scripts read, or changes the data files.

New features wait for 2.7.

## How it's tested

Every change on `2.6-dev` gets the same checks:
- the bug is reproduced on 2.6.2 first;
- a fresh clone builds with no warnings;
- Taskwarrior's own test suite passes (about 4,000 tests), and so do the test suites of vit and tw-web,
  which read `task`'s output;
- a differential run against 2.6.2 shows identical output, apart from the bug being gone.

GitHub repeats the build and the suite in public after every push, for 2.6 and 2.7, on Ubuntu 24.04 and the newest
Ubuntu, with gcc and clang. One warning or one failed test turns the badge at the top red. (The few tests that need a
running Taskserver are skipped there.)

Before a release, the same build and suite also run on an Android phone (Termux, CMake 4, clang 21).

## Install

The one-line installer (Linux builds into `~/.local` with no sudo; Termux gets a `task2` package), from
[linuxcaffe/taskwarrior-2.6](https://github.com/linuxcaffe/taskwarrior-2.6):

```bash
curl -fsSL https://raw.githubusercontent.com/linuxcaffe/taskwarrior-2.6/main/install.sh | bash
```

That is the latest release, 2.6.5. For the development build (Linux only), end the line with `TASK_REF=2.6-dev bash`
instead of `bash`. If a Taskwarrior 3.x is installed, the installer offers to replace it, and saves your tasks (`task export`) before removing anything. With
[awesome-taskwarrior](https://github.com/linuxcaffe/awesome-taskwarrior)'s `tw`, the same thing is
`tw -I taskwarrior`.

Or build it yourself. You need git, cmake, make, a C++17 compiler, `uuid-dev`, and `libgnutls28-dev` (for
sync):

```bash
git clone --recursive -b 2.6-dev https://github.com/linuxcaffe/taskwarrior-2.x.git
cd taskwarrior-2.x
cmake -DCMAKE_BUILD_TYPE=Release .
make -j"$(nproc)"
sudo make install          # or: cmake -DCMAKE_INSTALL_PREFIX="$HOME/.local" . && make install
```

## Taskwarrior 2 and 3

Taskwarrior 3.x is the upstream project's current line, developed at
[GothenburgBitFactory/taskwarrior](https://github.com/GothenburgBitFactory/taskwarrior). It keeps tasks in
a TaskChampion database, syncs differently, and has its own direction. This line exists for people who
want or need 2.x. It isn't a rival: if 3.x suits you, use 3.x.

To move from 3.x to 2.x, run `task export > tasks.json` while 3.x is still installed. 2.6 can't read 3.x's
database, so keep that file. Bringing it back in with `task import` is being tested.

## Branches

- `2.6-dev` (default) is the next 2.6.x, and `task --version` says `2.6.N-dev`. Releases are tags `v2.6.N`.
- `2.7-dev` is where new features go, on top of everything in `2.6-dev`.
- `develop` and `stable` are upstream's, kept as the source of picks.
- libshared comes from [linuxcaffe/libshared](https://github.com/linuxcaffe/libshared), branch `2.6`:
  2.6.2's pinned version plus picked fixes.

## Bugs and contributions

Report bugs in this release on [this repository's issues](https://github.com/linuxcaffe/taskwarrior-2.x/issues),
with the output of `task diagnostics`. If a bug is also in 3.x, upstream will want to hear about it too.
Pull requests for fixes are welcome against `2.6-dev`; for anything new, open an issue first, since it
waits for 2.7.

## Credits

Taskwarrior was written by Paul Beckingham, Federico Hernandez, Tomas Babej and many contributors (see
[AUTHORS](AUTHORS)), and designed by David J Patrick, who maintains this line. The fixes picked from
upstream are by their original authors, whose names stay on every commit.

The tools built on 2.x (hooks, the `tw` wrapper, a web UI, sync between machines) are collected in
[awesome-taskwarrior](https://github.com/linuxcaffe/awesome-taskwarrior).

## License

MIT, as Taskwarrior has always been. See [LICENSE](LICENSE).
