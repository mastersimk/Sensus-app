/* log.cpp - one file of the last three runs, under <data>out\, as CarPlay Core does.
 *
 * Also every line goes to the shared log folder of Homebrew: \HDD3\homebrew\logs\fmplayRadio\view.log,
 * with the nine runs before kept - so any app (Homebrew's log viewer) or a USB copy can read it.
 *
 * The same log is copied to removable media when one is plugged in: \SD\homebrew\logs\fmplayRadio\
 * and \UH1\homebrew\logs\fmplayRadio\ (a drive that is not there is simply skipped). */
#include "view.h"
#include <ihu/ihu.h>
#include "applog.h"                    /* \HDD3: rules of aaayd/SPAppstore, do not change */
#include "applog_sd.h"                 /* the same file, renamed sdlog_*: \SD */
#include "applog_uh.h"                 /* the same file, renamed uhlog_*: \UH1 */

/* once, at the start of the program (after the Windows declarations above) */
extern "C" void fm_log_share(void)
{
  applog_start(L"\\HDD3", L"fmplayRadio", L"view");
  sdlog_start(L"\\SD", L"fmplayRadio", L"view");          /* the SD card, if one is in */
  uhlog_start(L"\\UH1", L"fmplayRadio", L"view");         /* USB mass storage, if one is in */
}

extern "C" void fm_log(int level, const char *f, ...)
{
  static HANDLE file;
  static int started;
  static unsigned long written;
  static wchar_t path[400];
  char line[1024];
  DWORD put = 0;

  if (!started) {
    started = 1;
    wsprintfW(path, L"%sout", g_data);
    CreateDirectoryW(path, 0);
    wsprintfW(path, L"%sout\\radio.log", g_data);
    file = CreateFileW(path, 0x40000000 /*GENERIC_WRITE*/, 0, 0, 2 /*CREATE_ALWAYS*/, 0x80 /*FILE_ATTRIBUTE_NORMAL*/, 0);
  }
  {
    va_list ap;
    int n;
    va_start(ap, f);
    n = fmt_v(line, sizeof line, f, ap);
    va_end(ap);
    if (n > 0 && n < (int)sizeof line - 2) { line[n++] = '\r'; line[n++] = '\n'; line[n] = 0; }
    if (n > 0) {
      applog_write(line, (unsigned)n);                     /* \HDD3\homebrew\logs\fmplayRadio */
      sdlog_write(line, (unsigned)n);                      /* \SD\homebrew\logs\fmplayRadio */
      uhlog_write(line, (unsigned)n);                      /* \UH1\homebrew\logs\fmplayRadio */
    }
  }
  if (file && file != (HANDLE)-1) {
    DWORD n = (DWORD)strlen(line);
    /* Keep the diagnostic log bounded. A run starts fresh and is capped at 64 KiB. */
    if (written + n > 64u * 1024u) {
      CloseHandle(file);
      file = CreateFileW(path, 0x40000000 /*GENERIC_WRITE*/, 0, 0, 2 /*CREATE_ALWAYS*/, 0x80 /*FILE_ATTRIBUTE_NORMAL*/, 0);
      written = 0;
    }
    if (file && file != (HANDLE)-1 && WriteFile(file, line, n, &put, 0)) written += put;
  }
}
