# Taskwarrior 2

People have found surprising ways to extend Taskwarrior. They pull issues from GitHub and Jira into it,
track time with Timewarrior, and turn tasks into calendar events, ledger entries and journal notes. They
sync `~/.task` between machines with git, and they've built dozens of reports, themes, clients and phone
apps. Most of it rests on what 2.x provides: tasks kept as plain text, JSON in and out, and a hook API that
hands every change to code you wrote yourself.

All of that still runs on 2.6.2, and 2.6.2 is still what Debian 13, Ubuntu 24.04 LTS and Raspberry Pi OS
ship. That is changing. Arch, Fedora, Homebrew and Termux have moved to 3.x, and Debian 14 and Ubuntu 26.10
follow. Under 3.x your tasks live in a SQLite database instead of text files, with no simple way back.
Meanwhile 2.6.2 is going stale where it stands: its build instructions no longer work, CMake 4 won't
configure the source, and the documentation online now describes 3.x.

This project keeps 2.6 buildable and maintained. It has more than fifty bug fixes and corrections, most of
them picked from upstream's later work, and it builds cleanly on current compilers. It passes Taskwarrior's
own test suite, including the tests that came with those fixes.

## This branch: 2.7

`2.7-dev` is what 2.7 will be: new features, on the same data files as 2.6. So far:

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
- **A symbol for each value of a UDA.** `uda.user.alice.indicator=A` shows A in the `user.indicator` column for
  `user:alice`. Other values show `uda.user.indicator`, as before. 2.6 accepts the setting and ignores it.
- **Dates as people say them.** `due.nice` in a report's columns shows Yesterday, Today, Tomorrow 3pm, Thursday,
  Nov20 or Apr1'27, for any date column. The `nice.*` settings change the wording. 2.6 refuses a report that uses it,
  so on machines that share a `.taskrc` with 2.6, keep it in a file of their own.
- **Date UDAs have every date format:** `relative`, `countdown`, `age` and the rest, not only the plain date.
- **Dates in order.** `add` and `modify` refuse a wait after the due, scheduled or until date, and an until in the
  past or before the due or scheduled date, where 2.6 warned or said nothing. `wait:someday` always works, `import` only warns, and a task
  that already has such dates can still be changed. The warnings now say which task they are about.

### Sharing tasks with 2.6

2.7 and 2.6 can work on the same tasks, with one condition: **recurring tasks made by 2.7 need the
[recurrence-overhaul hook](https://github.com/linuxcaffe/tw-recurrence_overhaul-hook), 3.3.0 or later, on every
2.6 machine** to come back there. It gives 2.6 the same recurrence. Without the hook, 2.6.4 shows such tasks and
leaves them alone. 2.6.2 and 2.6.3 don't: they make a stray copy, stop every report once the date has passed, and
delete a template that has only a scheduled date. Update those, or set `recurrence=no` in their `.taskrc`. On 2.7 the hook isn't needed, and from 3.3.0 on it stands aside.

### Try it

On Linux, into `~/.local`, with no sudo:

```bash
curl -fsSL https://raw.githubusercontent.com/linuxcaffe/taskwarrior-2.6/main/install.sh | TASK_REF=2.7-dev bash
```

Put `TASK_REF=release` there to go back to 2.6.4. It's in daily use here, on a laptop and a phone, but it isn't a
release yet: back up `~/.task` first.

## What's in 2.6.4

[Released on 2026-12-23](https://github.com/linuxcaffe/taskwarrior-2.x/releases/tag/v2.6.4), a day after 2.6.3. The next
2.6.x grows on the `2.6-dev` branch.

- **Safe with the new recurring tasks.** Those made by the
  [recurrence-overhaul hook](https://github.com/linuxcaffe/tw-recurrence_overhaul-hook), and by the coming 2.7, are left
  alone where the hook isn't installed.
- **No crash** when `TASKDATA` is set but empty: an error message says so.

And from [2.6.3](https://github.com/linuxcaffe/taskwarrior-2.x/releases/tag/v2.6.3):

- **Bug fixes from upstream.** About fifty fixes made upstream after 2.6.2, picked by hand onto 2.6
  wherever the 2.x code has the same bug. Each one keeps its original commit and author (`cherry picked
  from commit …`). Most of 2.6.3 is upstream's work, now in a 2.x build.
- **Bugs found in 2.6.2 and fixed here.** For example, `annotate` mangled backslashes (`C:\new` was stored
  with a newline), and a context defined as `a or b` made `task add` save "or" into the description.
- **Builds clean** with CMake 4, current GCC, and clang 21 on Android (Termux), with no compiler warnings.
- **Docs, completions, man pages.** Typos fixed, and the zsh and fish completions no longer fire your hooks.

## The rule for 2.6.x

A 2.6.x release has to be safe to run beside 2.6.2 on the same task data, and differ from it only in that
a bug is gone. So 2.6.x takes fixes for clearly wrong behaviour, build fixes, typos, man pages,
completions and tests. It never adds a new setting, command or flag, changes a default, changes output
that scripts read, or changes the data files.

New features wait for **2.7**, which uses the same data files, so 2.7 and 2.6 machines can share
tasks ([with one condition](#sharing-tasks-with-26)). A new data format would be **2.8**.

## How it's tested

Every change on `2.6-dev` gets the same checks:
- the bug is reproduced on 2.6.2 first;
- a fresh clone builds with no warnings;
- Taskwarrior's own test suite passes (about 3,900 tests), and so do the test suites of vit and tw-web,
  which read `task`'s output;
- a differential run against 2.6.2 shows identical output, apart from the bug being gone;
- the same build and suite also run on an Android phone (Termux, CMake 4, clang 21).

## Install

The one-line installer (Linux builds into `~/.local` with no sudo; Termux gets a `task2` package), from
[linuxcaffe/taskwarrior-2.6](https://github.com/linuxcaffe/taskwarrior-2.6):

```bash
curl -fsSL https://raw.githubusercontent.com/linuxcaffe/taskwarrior-2.6/main/install.sh | bash
```

That is the latest release, 2.6.4. For the development build (Linux only), end the line with `TASK_REF=2.6-dev bash` (or `2.7-dev`, see above)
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
