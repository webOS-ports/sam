# sam unit tests

gtest-based tests for the parts of SAM that can be exercised without a running
luna-service bus: the JSON/​path/logging utilities and the application-description
scan.

Everything except `src/Main.cpp` builds into a `sam-core` static library, and
both the daemon and `sam_test` link it, so the tests run against the same
objects that ship.

## Building

Tests are off by default; an ordinary build does not compile them and does not
need gtest at build time:

    cmake <src> -DWEBOS_CONFIG_BUILD_TESTS=TRUE     # build only
    cmake <src> -DWEBOS_CONFIG_INSTALL_TESTS=TRUE   # build and install

`sam.bb` passes `WEBOS_CONFIG_INSTALL_TESTS`, so `bitbake sam` produces a
`sam-tests` package installing `sam_test` to `${webos_testsdir}/sam`.

gtest comes prebuilt from the sysroot through pkg-config. `webos_use_gtest()`
is deliberately not used: it expects gtest *sources* under
`${WEBOS_INSTALL_SRCDIR}/gtest`, which the Yocto `gtest` recipe does not stage.

## Running

On target:

    /usr/opt/webos/tests/sam/sam_test

Nothing here talks to the bus or touches system paths — `TempTree` gives each
test its own directory under `/tmp`, and the fixtures that reach SAMConf point
`$HOME` at it so its read-write config stays inside the sandbox. The exception
is `RuntimeInfo` and the respawn marker, which use their fixed paths in
`/run/sam`: without that directory, as on a build host, they log a warning and
stay in memory. As root on a device they do reach the running SAM's files, so
run the suite with `sam.service` stopped there.

A cross-built x86-64 binary also runs on an x86-64 build host, because the
Yocto sysroot ships its own loader:

    LD_LIBRARY_PATH=<sysroot>/usr/lib \
      <sysroot>/usr/lib/ld-linux-x86-64.so.2 <build>/tests/sam_test

The ARM builds run under qemu user-mode, which is worth doing rather than
trusting the x86-64 run alone: armv7 is 32-bit, so `ssize_t` and `gsize` are
half the width they are on the other targets.

    qemu-arm     -L <sysroot> -E LD_LIBRARY_PATH=<sysroot>/usr/lib <build>/tests/sam_test
    qemu-aarch64 -L <sysroot> -E LD_LIBRARY_PATH=<sysroot>/usr/lib <build>/tests/sam_test

The suite passes on x86-64, armv7 and aarch64 (the latter against the
halium-arm64 sysroot), and on a real device.

Running it on a device is worth doing rather than trusting emulation:
`JValueUtil::getSchema()` falls back to `JSchema::AllSchema()` when the schemas
are not installed, so a synthetic `appinfo.json` missing a field the real
`ApplicationDescription.schema` requires passes on a build host and fails on a
target. Push the binary and run it there:

    adb push tests/sam_test /tmp/sam_test
    adb shell 'chmod 0755 /tmp/sam_test && cd /tmp && HOME=/tmp/samtest-home ./sam_test'

`AppDescriptionScanTest.ScansASyntheticApplication` guards exactly that: if the
fixtures stop satisfying the schema it says so directly, instead of every
scan-based test failing on some later assertion.

## What is covered, and why

Each suite guards a defect that static analysis found in this tree, so a
regression shows up as a failing test rather than as a field report:

| Suite | Guards |
| --- | --- |
| `JValueUtilTest` | `getValue()` never writes its out-parameter on a failure path. Three uninitialized-read defects came from callers assuming it did. |
| `LoggerFormatTest` | `format()` is reentrant and does not truncate. It used to build results in a shared `static char[1024]`. |
| `LoggerPmlogTest` | A debug line's detail is logged as text, not used as PmLog's format string. |
| `FileTest` | `join`/`trimPath`/`concatToFilename` edge cases, the stat-based predicates, and `makeDirectory()` refusing a symlink. |
| `AnchorLocalePathTest` | Both localized-appinfo conventions, which wins when both resolve, and that the result is never absolute. |
| `AppDescriptionScanTest` | Version parsing against a third-party `appinfo.json`, including versions that used to throw out of the scan. |
| `AppDescriptionCompareTest` | Version ordering and the `appLocation` tiebreak that a self-comparison had disabled. |
| `SAMConfLocaleTest` | `setLocale()` round-trip, persistence, reload, and that a locale removed from the config reads back as `""` rather than as the previous value. |
| `LocalizedAppinfoTest` | Which `resources/<language>[/<script>][/<region>]` overlays a scan applies, and that a legacy relative `main` is re-anchored exactly once. |
| `SafeFileTest` | `File::writeFile()` never follows a symlink, at the target or at its temporary name, dangling or not; replaces by rename, so a failed write leaves the old file whole; keeps an existing file's mode without group/other write. `readStateFile()` refuses symlinks, FIFOs and files SAM does not own or others can write; native-app logs are not opened through a symlink. |
| `NativeLogPathTest` | A native app's log name cannot leave `/var/log`: an id or user with `/` or `..` is refused. |
| `SAMConfSymlinkTest` | A symlink at the read-write `sam-conf.json`, or at `$HOME/.config` above it, is neither read nor written through (the audit's "truncated to `{}`"). |
| `SignalHandlerTest` | That signals arrive as main-loop events and not through a handler: no `sigaction` handler installed, the handled set blocked, `SIGPIPE` left at `SIG_IGN`, and a raised `SIGTERM` read back off the signalfd instead of killing the process. |
| `LunaTaskTest` | `hasErrorCallback()` reports the error callback, not the success one. It tested the wrong member, so `PolicyManager::pre()` never set a default error callback and a failed close was never answered. |
| `OomScoreAdj` | Which `oom_score_adj` an app gets: background above foreground, the system UI and `[KeepAlive]` apps spared like a service (left alone, the launcher's renderer kept Chromium's 300 and went first), the most spared app deciding for a shared renderer, and an app that is not shown within 30 seconds of its launch counting as a background app. |
| `OomScoreAdjWriteTest`, `RunningAppOomTest` | SAM writes the score as root to a path built from the pid WAM gave: only digits and not `0` make a pid. A web app's score goes to its renderer, never to its own pid, which is WebAppMgr. |
| `KeptRunningTest` | The `[KeepAlive]` list is read as LunaAppManager reads it: a later file's list replaces an earlier one's. |
| `OomScoreAdjSpawnTest` | A spawned app starts with 0 instead of inheriting SAM's -1000. Needs root, so it is skipped on a build host: it runs on a device. |
| `RunningListTest` | An app that was launched and has its process does not hold back the `running` list (the launcher and the system UI never leave LAUNCHING), and WAM's pid `"0"` is no process. |
| `WamRunningTest` | Reading WAM's list of running apps: when a pid is still missing, and both spellings of the instance id. |

Verified by mutation: reintroducing each original defect makes the
corresponding test fail. For `SignalHandlerTest` that was done two ways -
reinstalling an `SA_SIGINFO` handler alongside the signalfd fails
`InstallsNoHandlerForTheSignalsItTakes`, and skipping the `sigprocmask()` fails
`BlocksThoseSignalsProcessWide` and then kills the test binary outright on the
next case, which is the point. One case does **not** hold, and is called out in the
test itself — removing the "skip empty locale components" change leaves every
test green, because `resources/en//` and `resources/en/` are the same directory
to POSIX and re-applying an overlay is idempotent. That change is tidiness
rather than behaviour, so there is nothing to regress.

## Not covered

The bus clients (`WAM`, `LSM`, `ApplicationManager`, ...) are singletons that
register on luna-service in their constructors, so they need a live bus or a
seam that does not exist yet. They are worth revisiting if these classes ever
grow a constructor that takes its dependencies.

That covers `RunningApp::setLifeStatus()` and `RunningAppList::add()` too, which
post on the bus: a test cannot give an app a status or put it in the list. So
`RunningAppList::isTransition()` and `getOomScoreAdjOfWebprocess()` are only
tested through the static functions they call (`holdsRunningList()`,
`lowerOomScoreAdj()`), `updateOomScoreAdj()` only for apps whose score does not
depend on their status, and the timers (WAM's and its `listRunningApps` call, the
one that ends a launch's 30 seconds as the app in front) not at all.

Nothing here starts the daemon. `sam` registering on the bus, answering
`launch`, and driving an application through its lifecycle are all untested by
this suite and still need a device or a booted image.

`AbsLunaClient::releaseCall()` is in that category too, and it is worth being
explicit about because it fixes a crash. `LS::Call::cancel()` clears its token
only when `LSCallCancel()` succeeds; during shutdown the hub is already gone, it
answers "Could not find call N to cancel", and the `Call` goes on reporting
`isActive()`. The bus clients are function-local statics, so that stale `Call`
is destroyed from `exit()` - after `ApplicationManager::detach()` has freed the
`LSHandle` it points at - and `~Call()` cancels once more into freed memory:

    #0 ___pthread_mutex_lock (mutex=0x17)
    #1 _CallMapLock ()
    #2 LSCallCancel ()
    #3 LS::Call::cancel (this=ISingleton<WAM>::_instance+416)
    #4 LS::Call::~Call ()
    #5 WAM::~WAM ()
    #6 __run_exit_handlers ()

Reproducing it needs a real bus *and* a real shutdown: `systemctl stop sam` on
its own exits cleanly, because the hub is still up and the cancel succeeds. It
was verified on a qemux86-64 image instead - segfault on most shutdowns before,
none in five consecutive reboots after, with the backtrace above taken from a
core dumped on the way down. Reproduce with:

    # on target, capture a core from the shutdown path
    printf 'kernel.core_pattern=/var/cores/core.%e.%p\n' > /etc/sysctl.d/99-sam-core.conf
    mkdir -p /var/cores && systemctl reboot
    # then, after it comes back
    ls /var/cores/ | grep sam        # a core here means the defect is back

A unit test would need a seam that lets a `Call` be given a token without a
hub behind it, which is the same missing seam the paragraph above describes. Treat a green run as
"the logic these tests reach is sound on this architecture", not as
"safe to ship".

## Two things to know before extending this

`SAMConfLocaleTest` restores `$HOME` and re-initializes `RuntimeInfo` on
teardown but deliberately does **not** re-initialize `SAMConf`.
`loadReadWriteConf()` creates `$HOME/.config/sam-conf.json` when it cannot parse
one, so re-reading it with the real `$HOME` back in place would write into the
developer's home directory.

The singletons live for the whole process, so a fixture that changes global
state has to put it back. `SAMConfLocaleTest` resets the locale to empty on
teardown; the `AppDescription` scan tests rely on that.
