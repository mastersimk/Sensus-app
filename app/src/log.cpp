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
  /* the unit mounts a USB stick as \UH10 (other sockets \UH20..\UH90): the first one that is there is used */
  {
    static const wchar_t *const UH[] = { L"\\UH10", L"\\UH20", L"\\UH30", L"\\UH40", L"\\UH50", L"\\UH60", L"\\UH70", L"\\UH80", L"\\UH90" };
    int i;
    for (i = 0; i < (int)(sizeof UH / sizeof UH[0]); i++) uhlog_start(UH[i], L"fmplayRadio", L"view");
  }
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
      /* also to the unit's debug output: "ihu try" and ser0.txt show the lines of the app's own process */
      {
        wchar_t w[1024];
        int i = 0, o = 0;
        while (line[i] && o < 1022) {
          unsigned c = (unsigned char)line[i];
          if (c < 0x80) { w[o++] = (wchar_t)c; i++; }
          else if ((c & 0xE0) == 0xC0 && (unsigned char)line[i+1]) { w[o++] = (wchar_t)(((c & 0x1F) << 6) | ((unsigned char)line[i+1] & 0x3F)); i += 2; }
          else if ((c & 0xF0) == 0xE0 && (unsigned char)line[i+1] && (unsigned char)line[i+2]) { w[o++] = (wchar_t)(((c & 0x0F) << 12) | (((unsigned char)line[i+1] & 0x3F) << 6) | ((unsigned char)line[i+2] & 0x3F)); i += 3; }
          else { w[o++] = L'?'; i++; }
        }
        w[o] = 0;
        OutputDebugStringW(w);
      }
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
