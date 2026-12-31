/* uhlog.h - the log folder that all apps share, so that any app can read the logs of any other:
 *
 *     \HDD3\homebrew\logs\<App>\<program>.log       this run, for example Weather\view.log and Weather\service.log
 *     \HDD3\homebrew\logs\<App>\<program>.1.log     the run before, and so on to .9
 *
 * This file is the same in every app and needs nothing of any app, Homebrew included: copy it, do not change it.
 *
 * An app that reads: list the folders, and *.log in each. Open them with FILE_SHARE_READ | FILE_SHARE_WRITE, and not for long.
 * The names move on at each start, so know a run by its first line ("==== ..."), of which a file can have several.
 * An app that writes: nothing private (position, VIN, network names). Any app can read this.
 *
 * Include it in exactly one source file of a program (it holds the open file), after the Win32 declarations. Then
 *     uhlog_start(L"\\HDD3", L"Weather", L"view");     once, at the start
 *     uhlog_write(line, length);                       for each line, with its line end
 * It comes on top of the app's own log in data\. If anything here fails, the app goes on without it. */
#pragma once

#define UHLOG_OLD 9                                   /* runs kept besides this one */
#define UHLOG_MOST (512u * 1024u)                     /* bytes; a longer run goes on in a new file */

static struct { HANDLE file, lock; DWORD size; wchar_t stem[300]; } uhlog;     /* stem: the path without ".log" */

/* out = a + b, where out may be a; 0 if it does not fit */
static int uhlog_join(wchar_t *out, const wchar_t *a, const wchar_t *b)
{
  int n = 0, fits;
  while (*a && n < 319) out[n++] = *a++;
  fits = !*a;                                          /* before b goes there, if out is a */
  while (*b && n < 319) out[n++] = *b++;
  out[n] = 0;
  return fits && !*b;
}

/* the path of the run that is `old` runs back; 0 is this one */
static void uhlog_path(wchar_t *out, int old)
{
  wchar_t end[8] = L".0.log";
  end[1] = (wchar_t)(L'0' + old);
  uhlog_join(out, uhlog.stem, old ? end : L".log");
}

/* Moves each run one back and opens a new file. A file that another program holds open cannot be moved: if that one only
 * reads, this run is added to the end of it; if it writes, it is this same program running already, and there is no log. */
static void uhlog_open(void)
{
  static wchar_t from[320], to[320];
  HANDLE h;
  uhlog.file = 0;
  uhlog_path(to, 0);
  h = CreateFileW(to, GENERIC_WRITE, 0, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
  if (h != INVALID_HANDLE_VALUE) {                     /* there is one, and nobody has it open */
    int i;
    CloseHandle(h);
    uhlog_path(to, UHLOG_OLD);
    DeleteFileW(to);
    for (i = UHLOG_OLD - 1; i >= 0; i--) {
      uhlog_path(from, i);
      uhlog_path(to, i + 1);
      MoveFileW(from, to);                             /* fails for those that do not exist yet */
    }
  }
  uhlog_path(to, 0);
  h = CreateFileW(to, GENERIC_WRITE, FILE_SHARE_READ, 0, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
  if (h == INVALID_HANDLE_VALUE) return;
  uhlog.size = GetFileSize(h, 0);
  SetFilePointer(h, 0, 0, FILE_END);
  uhlog.file = h;
}

static void uhlog_write(const char *line, unsigned n)
{
  DWORD put = 0;
  if (!uhlog.lock) return;
  WaitForSingleObject(uhlog.lock, 0xFFFFFFFFu);
  if (uhlog.file && uhlog.size > UHLOG_MOST) { CloseHandle(uhlog.file); uhlog_open(); uhlog.size = 0; }   /* 0: also when it could not be moved, or each line would try again */
  if (uhlog.file) {
    WriteFile(uhlog.file, line, n, &put, 0);
    FlushFileBuffers(uhlog.file);                     /* the unit may lose power at any time */
    uhlog.size += put;
  }
  ReleaseMutex(uhlog.lock);
}

static int uhlog_number(char *to, unsigned v, int digits)
{
  char t[12];
  int n = 0, i;
  do { t[n++] = (char)('0' + v % 10u); v /= 10u; } while (v || n < digits);
  for (i = 0; i < n; i++) to[i] = t[n - 1 - i];
  return n;
}

/* The first line of a run: "==== Weather view, 2026-12-26 09:05:07 UTC by the unit's clock, 71 s after the unit started" */
static void uhlog_first_line(const wchar_t *app, const wchar_t *program)
{
  static const char SEP[] = "-- :: ";
  WORD t[8] = { 0 };                                   /* SYSTEMTIME: year, month, day of the week, day, hour, minute, second */
  static const int AT[6] = { 0, 1, 3, 4, 5, 6 };
  const char *s;
  char l[220];
  int n = 0, i;
  GetSystemTime((void *)t);
  for (s = "==== "; *s; ) l[n++] = *s++;
  for (i = 0; app[i] && i < 40; i++) l[n++] = app[i] < 128 ? (char)app[i] : '?';
  l[n++] = ' ';
  for (i = 0; program[i] && i < 40; i++) l[n++] = program[i] < 128 ? (char)program[i] : '?';
  l[n++] = ','; l[n++] = ' ';
  for (i = 0; i < 6; i++) {
    n += uhlog_number(l + n, t[AT[i]], i ? 2 : 4);
    l[n++] = SEP[i];                                   /* 2026-12-26 09:05:07 and a blank */
  }
  for (s = "UTC by the unit's clock, "; *s; ) l[n++] = *s++;
  n += uhlog_number(l + n, GetTickCount() / 1000u, 1);
  for (s = " s after the unit started\r\n"; *s; ) l[n++] = *s++;
  uhlog_write(l, (unsigned)n);
}

/* drive: L"\\HDD3"; in a test on a PC the folder that stands in for it. It is never made: on the unit a missing one means
 * that the drive is not there. app and program: letters and digits, the same in every version. */
static void uhlog_start(const wchar_t *drive, const wchar_t *app, const wchar_t *program)
{
  static const wchar_t *const PARTS[] = { L"\\homebrew", L"\\logs", L"\\" };
  static wchar_t a[320], b[320];
  int i;
  if (uhlog.lock || GetFileAttributesW(drive) == 0xFFFFFFFFu) return;
  if (!uhlog_join(a, drive, L"")) return;
  for (i = 0; i < 3; i++) {
    if (!uhlog_join(b, a, PARTS[i])) return;
    if (i == 2 && !uhlog_join(b, b, app)) return;
    CreateDirectoryW(b, 0);                            /* fails if it is there already */
    uhlog_join(a, b, L"");
  }
  if (!uhlog_join(b, a, L"\\") || !uhlog_join(a, b, program)) return;
  for (i = 0; a[i]; i++) if (i >= 290) return;
  uhlog_join(uhlog.stem, a, L"");
  uhlog_open();
  if (!uhlog.file) return;
  uhlog.lock = CreateMutexW(0, 0, 0);
  uhlog_first_line(app, program);
}
