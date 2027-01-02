/* aac_out.c - an fmplay station on the speaker: HTTP stream in, AAC decoded, PCM out through the unit's waveOut.
 *
 * Two threads: one reads the stream and drops it into a ring; the other decodes and writes to waveOut. Both end
 * when the station is stopped. The decoder is Helix (ihu/aac), fixed point, no floating point, no C library.
 *
 * Nothing here knows about Qt: the shell asks it to start and to stop, and reads a status number. */
#include "aac_out.h"

#include <ihu/ihu.h>
#include "aacdec.h"
#include "net_route.h"
#include "net_permit.h"

/* the log, as in view.h but this file is C */
void fm_log(int level, const char *f, ...);
#define LOG(...)  fm_log(1, __VA_ARGS__)
#define LOGE(...) fm_log(0, __VA_ARGS__)
#define LOGD(...) fm_log(2, __VA_ARGS__)

/* ---- waveOut, from the unit's own wave device (as SensusAndroidAutoPlus does) ---- */

typedef struct { void *lpData; unsigned long dwBufferLength, dwBytesRecorded, dwUser, dwFlags, dwLoops; void *lpNext, *reserved; } WAVEHDR;
typedef struct { unsigned short wFormatTag, nChannels; unsigned long nSamplesPerSec, nAvgBytesPerSec; unsigned short nBlockAlign, wBitsPerSample, cbSize; } WAVEFORMATEX_;

typedef unsigned (__stdcall *w_open_fn)(void **, unsigned, void *, void *, unsigned, unsigned);
typedef unsigned (__stdcall *w_close_fn)(void *);
typedef unsigned (__stdcall *w_prepare_fn)(void *, WAVEHDR *, unsigned);
typedef unsigned (__stdcall *w_unprepare_fn)(void *, WAVEHDR *, unsigned);
typedef unsigned (__stdcall *w_write_fn)(void *, WAVEHDR *, unsigned);
typedef unsigned (__stdcall *w_reset_fn)(void *);

typedef struct {
  void *handle;
  w_open_fn open;
  w_close_fn close;
  w_prepare_fn prepare;
  w_unprepare_fn unprepare;
  w_write_fn write;
  w_reset_fn reset;
} wave_api;

static wave_api wv;

static int wave_load(void)
{
  LPCWSTR names[6] = { L"wavedevRG1.dll", L"wavedevRG2.dll", L"wavedevCA1.dll", L"wavedevHF.dll", L"waveapi.dll", L"coredll.dll" };
  int k;
  if (wv.open) return 1;
  for (k = 0; k < 6; k++) {
    HANDLE h = LoadLibraryW(names[k]);
    if (!h) continue;
    wv.open      = (w_open_fn)     GetProcAddressW(h, L"waveOutOpen");
    wv.close     = (w_close_fn)    GetProcAddressW(h, L"waveOutClose");
    wv.prepare   = (w_prepare_fn)  GetProcAddressW(h, L"waveOutPrepareHeader");
    wv.unprepare = (w_unprepare_fn)GetProcAddressW(h, L"waveOutUnprepareHeader");
    wv.write     = (w_write_fn)    GetProcAddressW(h, L"waveOutWrite");
    wv.reset     = (w_reset_fn)    GetProcAddressW(h, L"waveOutReset");
    if (wv.open && wv.write) { LOG("[aac] wave from %S", names[k]); return 1; }
  }
  LOG("[aac] no wave device");
  return 0;
}

volatile int g_state = AOUT_STOPPED;
char g_url[512];

/* ---- the ring between the reader and the decoder ---- */

#define RING (96 * 1024)
static unsigned char ring[RING];
static volatile int rd_pos, wr_pos, running;
volatile int g_gen;                      /* a start makes a new generation: an old thread then leaves the state alone */
static HANDLE data_ready;

/* ---- the stream ---- */

typedef struct {
  HANDLE (__stdcall *socket)(int, int, int);
  int (__stdcall *connect)(HANDLE, const void *, int);
  int (__stdcall *send)(HANDLE, const char *, int, int);
  int (__stdcall *recv)(HANDLE, char *, int, int);
  int (__stdcall *closesocket)(HANDLE);
  unsigned long (__stdcall *inet_addr)(const char *);
  int (__stdcall *ioctlsocket)(HANDLE, long, void *);
  int (__stdcall *getsockopt)(HANDLE, int, int, char *, int *);
  int (__stdcall *select)(int, void *, void *, void *, void *);
  int (__stdcall *wsaerr)(void);
} ws2_s;
static ws2_s ws;
typedef struct { char *h_name; char **h_aliases; short h_addrtype, h_length; unsigned char **h_addr_list; } hostent_t;
typedef hostent_t *(__stdcall *ghbn_t)(const char *);

/* как Homebrew wait_sock: select по 250 мс, error-set -> -1 -> читаем SO_ERROR */
static int wait_stream_connect(HANDLE s, unsigned timeout_ms)
{
  unsigned elapsed = 0;
  while (elapsed < timeout_ms) {
    unsigned char set[4 + 64], err[4 + 64], tv[8];
    int r;
    *(unsigned *)(set + 0) = 1; *(HANDLE *)(set + 4) = s;
    *(unsigned *)(err + 0) = 1; *(HANDLE *)(err + 4) = s;
    *(long *)(tv + 0) = 0;
    *(long *)(tv + 4) = 250000;
    r = ws.select(0, 0, set, err, tv);
    if (r < 0) return -1;
    if (r > 0 && !*(unsigned *)(set + 0)) return -1;
    if (r > 0 && *(unsigned *)(set + 0)) return 0;
    elapsed += 250;
  }
  return -2;
}

static HANDLE stream_open(const char *url)
{
  char host[128], path[400];
  int port = 80, hi = 0, pi = 0, k;
  unsigned char ip[4];
  unsigned long v;
  unsigned short fam = 2, p;
  unsigned char sa[16];
  HANDLE s;
  HANDLE hsock = (HANDLE)0;
  const char *q = url;
  HANDLE dll = LoadLibraryW(L"ws2.dll");

  if (!dll) return 0;
  ws.socket      = (HANDLE (__stdcall *)(int,int,int))GetProcAddressW(dll, L"socket");
  ws.connect     = (int (__stdcall *)(HANDLE,const void*,int))GetProcAddressW(dll, L"connect");
  ws.send        = (int (__stdcall *)(HANDLE,const char*,int,int))GetProcAddressW(dll, L"send");
  ws.recv        = (int (__stdcall *)(HANDLE,char*,int,int))GetProcAddressW(dll, L"recv");
  ws.closesocket = (int (__stdcall *)(HANDLE))GetProcAddressW(dll, L"closesocket");
  ws.inet_addr   = (unsigned long (__stdcall *)(const char*))GetProcAddressW(dll, L"inet_addr");
  ws.ioctlsocket = (int (__stdcall *)(HANDLE,long,void*))GetProcAddressW(dll, L"ioctlsocket");
  ws.getsockopt  = (int (__stdcall *)(HANDLE,int,int,char*,int*))GetProcAddressW(dll, L"getsockopt");
  ws.select      = (int (__stdcall *)(int,void*,void*,void*,void*))GetProcAddressW(dll, L"select");
  ws.wsaerr      = (int (__stdcall *)(void))GetProcAddressW(dll, L"WSAGetLastError");
  if (!ws.socket || !ws.connect || !ws.ioctlsocket || !ws.getsockopt || !ws.select || !ws.wsaerr) return 0;
  {  /* инициализация Winsock: без неё socket() может не работать на устройстве */
    static int started;
    if (!started) {
      int (__stdcall *wsa)(unsigned short, void *) = (int (__stdcall *)(unsigned short, void *))GetProcAddressW(dll, L"WSAStartup");
      unsigned char wsdata[1024];
      if (wsa) wsa(0x0202, wsdata);
      started = 1;
    }
  }

  if (!str_start(q, "http://")) return 0;
  q += 7;
  while (*q && *q != '/' && *q != ':' && hi < 127) host[hi++] = *q++;
  host[hi] = 0;
  if (*q == ':') { port = 0; for (q++; *q >= '0' && *q <= '9'; q++) port = port * 10 + (*q - '0'); }
  if (!*q) { path[pi++] = '/'; }
  while (*q && pi < 399) path[pi++] = *q++;
  path[pi] = 0;

  {
    /* как Homebrew 1.7.0: view регистрирует адрес в QVICIFStreamCore перед connect.
     * Порт — настоящий, из URL потока (у fmplay.ru это 8000), а не 443. */
    char pwhy[120];
    pwhy[0] = 0;
    if (permit_acquire_url("http", host, (unsigned)port, pwhy, (int)sizeof pwhy) < 0) {
      LOG("[aac] permit not granted for http://%s:%d/ : %s", host, port, pwhy);
      if (permit_acquire(host, pwhy, (int)sizeof pwhy) < 0)
        LOG("[aac] nor https:443 for %s: %s", host, pwhy);
    }
  }

  {
    /* как Homebrew parse_ip: литеральный адрес без DNS */
    v = ws.inet_addr(host);
    if (v != 0xFFFFFFFFu) memcpy(ip, &v, 4);
    else {
      ghbn_t g = (ghbn_t)GetProcAddressW(dll, L"gethostbyname");
      hostent_t *h = g ? g(host) : 0;
      if (h && h->h_addr_list && h->h_addr_list[0]) memcpy(ip, h->h_addr_list[0], 4);
      else { LOG("[aac] cannot resolve %s", host); return 0; }
    }
    LOG("[aac] %s -> %u.%u.%u.%u:%d", host, (unsigned)ip[0], (unsigned)ip[1], (unsigned)ip[2], (unsigned)ip[3], port);
  }
  s = ws.socket(2, 1, 6);
  if (!s || s == (HANDLE)-1) return 0;
  memset(sa, 0, sizeof sa);
  sa[0] = 2; sa[1] = 0;
  p = (unsigned short)((port >> 8) | (port << 8));
  sa[2] = (unsigned char)(p >> 8); sa[3] = (unsigned char)p;
  sa[4] = ip[0]; sa[5] = ip[1]; sa[6] = ip[2]; sa[7] = ip[3];
  {
    unsigned dest = (unsigned)ip[0] | ((unsigned)ip[1] << 8) | ((unsigned)ip[2] << 16) | ((unsigned)ip[3] << 24);
    unsigned on = 1, off = 0;
    int e = 0;
    ws.ioctlsocket(s, 0x8004667Eu, &on);
    if (ws.connect(s, sa, 16) != 0) {
      e = ws.wsaerr();
      if (e == 10035) {
        e = wait_stream_connect(s, 10000);
        if (e == -1) { int so = 0, nso = sizeof so; if (ws.getsockopt(s, 0xffff, 0x1007, (char *)&so, &nso) == 0 && so) e = so; }
        else if (e == -2) e = 10060;
      }
      if (e) {
        LOG("[aac] connect %s:%d -> %d", host, port, e);
        if ((e == 10050 || e == 10051 || e == 10065) && net_add_host_route(dest) == 0) {
          if (ws.closesocket) ws.closesocket(s);
          s = ws.socket(2, 1, 6);
          if (!s || s == (HANDLE)-1) return 0;
          net_bind_internet((unsigned)s, dest);
          ws.ioctlsocket(s, 0x8004667Eu, &on);
          if (ws.connect(s, sa, 16) != 0) {
            int e2 = ws.wsaerr();
            if (e2 == 10035) {
              e2 = wait_stream_connect(s, 10000);
              if (e2 == -1) { int so = 0, nso = sizeof so; if (ws.getsockopt(s, 0xffff, 0x1007, (char *)&so, &nso) == 0 && so) e2 = so; }
              else if (e2 == -2) e2 = 10060;
            }
            if (e2) { LOG("[aac] connect после маршрута -> %d", e2); if (ws.closesocket) ws.closesocket(s); return 0; }
          }
        } else { if (ws.closesocket) ws.closesocket(s); return 0; }
      }
    }
    ws.ioctlsocket(s, 0x8004667Eu, &off);
  }

  {
    static char req[700];
    const char *a = "GET ", *b = " HTTP/1.0\r\nHost: ", *c = "\r\nUser-Agent: fmplay-ihu/1.0\r\nIcy-MetaData: 0\r\nConnection: close\r\nAccept: */*\r\n\r\n";
    int i = 0;
    for (k = 0; a[k]; k++) req[i++] = a[k];
    for (k = 0; path[k] && i < 460; k++) req[i++] = path[k];
    for (k = 0; b[k]; k++) req[i++] = b[k];
    for (k = 0; host[k]; k++) req[i++] = host[k];
    for (k = 0; c[k]; k++) req[i++] = c[k];
    if (ws.send(s, req, i, 0) != i) { if (ws.closesocket) ws.closesocket(s); return 0; }
  }
  LOG("[aac] stream %s%s", host, path);
  hsock = s;
  return hsock;
}

/* skips the HTTP answer's headers, keeps what follows */
static int in_data, seen_end;
static void feed(const char *p, int n)
{
  int i = 0;
  if (!in_data) {
    for (; i < n; i++) {
      if (p[i] == '\n') { seen_end++; if (seen_end == 2) { i++; in_data = 1; break; } }
      else if (p[i] != '\r') seen_end = 0;
    }
    if (!in_data) return;
  }
  for (; i < n; i++) {
    int nx = (wr_pos + 1) % RING;
    while (nx == rd_pos) { if (!running) return; Sleep(5); }      /* the decoder catches up */
    ring[wr_pos] = (unsigned char)p[i];
    wr_pos = nx;
  }
}

static DWORD __stdcall reader(void *arg)
{
  int my = (int)arg;
  HANDLE s = stream_open(g_url);
  char buf[2048];
  int got;
  if (!s) { if (g_gen == my) { g_state = AOUT_NO_STREAM; running = 0; } return 0; }
  if (g_gen == my) g_state = AOUT_PLAYING;
  while (running && g_gen == my) {
    got = ws.recv(s, buf, sizeof buf, 0);
    if (got <= 0) break;
    feed(buf, got);
  }
  if (ws.closesocket) ws.closesocket(s);
  if (g_gen == my) running = 0;
  return 0;
}

/* ---- the decoder thread ---- */

static DWORD __stdcall player(void *arg)
{
  int my = (int)arg;
  HAACDecoder dec;
  AACFrameInfo info;
  unsigned char in[4096];
  unsigned char *p;
  int left, n, i;
  int opened = 0;
  int sr = 44100, ch = 2;

  /* four buffers used one after another: a write that is still playing is not waited for until the pool is full */
  enum { POOL = 4, BSIZE = 8192 };
  static short pcm[POOL][BSIZE / 2];
  static WAVEHDR hdr[POOL];
  int slot = 0;

  if (!wave_load()) { if (g_gen == my) { g_state = AOUT_NO_WAVE; running = 0; } return 0; }
  dec = AACInitDecoder();
  if (!dec) { LOGE("[aac] decoder cannot start"); if (g_gen == my) { g_state = AOUT_NO_DECODER; running = 0; } return 0; }
  LOG("[aac] decoder is up");

  while (running && g_gen == my) {
    left = 0;
    while (left < 512 && running && g_gen == my) {
      if (rd_pos == wr_pos) { Sleep(5); continue; }
      in[left++] = ring[rd_pos];
      rd_pos = (rd_pos + 1) % RING;
    }
    if (left == 0) break;
    p = in;
    n = left;
    while (n > 0 && running && g_gen == my) {
      int e = AACDecode(dec, &p, &n, pcm[slot]);
      if (e) { AACFlushCodec(dec); break; }
      AACGetLastFrameInfo(dec, &info);
      if (!info.sampRateOut) continue;
      {
        int bytes = info.outputSamps * 2;
        if (bytes > BSIZE) bytes = BSIZE;
        if (!opened) {
          WAVEFORMATEX_ f;
          int k;
          for (k = 0; k < 3 && !opened; k++) {
            sr = info.sampRateOut;
            ch = info.nChans ? info.nChans : 2;
            f.wFormatTag = 1; f.nChannels = (unsigned short)ch; f.nSamplesPerSec = (unsigned long)sr;
            f.nBlockAlign = (unsigned short)(ch * 2); f.nAvgBytesPerSec = f.nSamplesPerSec * f.nBlockAlign;
            f.wBitsPerSample = 16; f.cbSize = 0;
            if (wv.open(&wv.handle, 0xFFFFFFFFu, &f, 0, 0, 0) == 0) {
              opened = 1;
              LOG("[aac] waveOut %d Hz, %d ch, %d buffers", sr, ch, POOL);
              for (i = 0; i < POOL; i++) memset(&hdr[i], 0, sizeof hdr[i]);
            } else if (k == 2) { if (g_gen == my) { g_state = AOUT_NO_WAVE; running = 0; } }
          }
          if (!opened) break;
        }
        /* wait only when every buffer is still playing */
        for (i = 0; i < 1000 && (hdr[slot].dwFlags & 0x10) != 0 && hdr[slot].dwBufferLength && running && g_gen == my; i++) Sleep(2);
        if (hdr[slot].dwBufferLength) wv.unprepare(wv.handle, &hdr[slot], sizeof hdr[slot]);
        memset(&hdr[slot], 0, sizeof hdr[slot]);
        hdr[slot].lpData = pcm[slot];
        hdr[slot].dwBufferLength = (unsigned long)bytes;
        wv.prepare(wv.handle, &hdr[slot], sizeof hdr[slot]);
        wv.write(wv.handle, &hdr[slot], sizeof hdr[slot]);
        slot = (slot + 1) % POOL;
      }
    }
  }
  if (opened) {
    for (i = 0; i < POOL; i++) if (hdr[i].dwBufferLength) { wv.unprepare(wv.handle, &hdr[i], sizeof hdr[i]); hdr[i].dwBufferLength = 0; }
    wv.reset(wv.handle);
    wv.close(wv.handle);
  }
  AACFreeDecoder(dec);
  LOG("[aac] stopped");
  /* only a run that ended by itself is "stopped": an error state (no stream, no decoder, no sound) stays for follow() */
  if (g_gen == my && (g_state == AOUT_STARTING || g_state == AOUT_PLAYING)) g_state = AOUT_STOPPED;
  return 0;
}

/* ---- what the shell calls ---- */

int aout_start(const char *url)
{
  int my;
  aout_stop();
  str_copy(g_url, url, sizeof g_url);
  rd_pos = wr_pos = 0;
  in_data = seen_end = 0;
  running = 1;
  my = ++g_gen;
  g_state = AOUT_STARTING;
  CreateThread(0, 65536, player, (void *)my, 0, 0);
  CreateThread(0, 65536, reader, (void *)my, 0, 0);
  return 1;
}

void aout_stop(void)
{
  g_gen++;                                   /* threads of the run before leave the state alone */
  running = 0;
  Sleep(60);
  g_state = AOUT_STOPPED;
}
