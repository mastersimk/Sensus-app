/* fmplay.c - the catalog and the stream: what the app shows and what it plays.
 *
 * The catalog is the public JSON that the fmplay site itself uses:
 *   https://fmplay.ru/stations_mobile.json   (301 -> http://109.239.133.242/stations_mobile.php)
 * It is { "key": { "name", "logo", "category", "url", "url_low", "url_hi", ... }, ... }.
 * Logos: https://pic.fmplay.ru/<logo>      Streams: AAC over plain HTTP (progressive, not HLS).
 *
 * Nothing here talks to the car: this file only fills a list and hands the chosen stream to the player. */
#include "fmplay.h"

#include <ihu/ihu.h>
#include "aac_out.h"
#include "net_route.h"
#include "net_permit.h"

void fm_log(int level, const char *f, ...);
#define LOG(...)  fm_log(1, __VA_ARGS__)
static int g_err = 0;

int fm_http_err(void) { return g_err; }

/* the SDK's libc has no strcmp/strncmp/strncpy: the few we need */
static int s_eq(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }
int str_start(const char *s, const char *p) { while (*p) { if (*s++ != *p++) return 0; } return 1; }

/* The catalog keeps every stream as a numeric address: most of them on fmplay.ru's own stream hosts
 * (109.239.133.138:8000, 109.239.133.141:8000), the rest on the stations' own servers. A network that hands
 * out names by lookup (the unit's own network framework, the emulator's filtered gate) does not carry a stream
 * to a bare address, while fmplay.ru's stream hosts do have names: fed.fmplay.ru is 109.239.133.138 and
 * reg.fmplay.ru is 109.239.133.141. So the name goes in place of the number, port and path kept. */
static const char *const g_stream_ip[]   = { "109.239.133.138", "109.239.133.141" };
static const char *const g_stream_name[] = { "fed.fmplay.ru",    "reg.fmplay.ru" };

static void name_host(char *url)
{
  int i;
  if (!str_start(url, "http://")) return;
  for (i = 0; i < (int)(sizeof g_stream_ip / sizeof g_stream_ip[0]); i++) {
    int n = (int)strlen(g_stream_ip[i]);
    if (str_start(url + 7, g_stream_ip[i]) && (url[7 + n] == ':' || url[7 + n] == '/')) {
      char rest[FM_URL_MAX];
      int m;
      str_copy(rest, url + 7 + n, (int)sizeof rest);
      str_copy(url, "http://", FM_URL_MAX);
      str_copy(url + 7, g_stream_name[i], FM_URL_MAX - 7);
      m = 7 + (int)strlen(g_stream_name[i]);
      str_copy(url + m, rest, FM_URL_MAX - m);
      return;
    }
  }
}

/* the stream to play: the best of the three that stands on an fmplay.ru host (a name the unit's network knows),
 * else the first that exists - so a station whose own server is only a number still plays from fmplay.ru */
const char *fm_stream_url(const FmStation *s)
{
  const char *cand[3];
  int k;
  cand[0] = s->url; cand[1] = s->url_hi; cand[2] = s->url_low;
  for (k = 0; k < 3; k++)
    if (cand[k][0] && (str_start(cand[k], "http://fed.fmplay.ru") || str_start(cand[k], "http://reg.fmplay.ru"))) return cand[k];
  for (k = 0; k < 3; k++) if (cand[k][0]) return cand[k];
  return "";
}
void str_copy(char *d, const char *s, int cap)
{
  int i = 0;
  while (s[i] && i < cap - 1) { d[i] = s[i]; i++; }
  d[i] = 0;
}


/* ---- tiny JSON reader: only what the catalog needs (objects, strings, numbers) ---- */

static const char *js;        /* the whole answer */
static const char *js_end;

static void skip_ws(void) { while (js < js_end && (*js == ' ' || *js == '\t' || *js == '\r' || *js == '\n')) js++; }

static int read_string(char *out, int cap)     /* js at '"' -> out, capped, 0-terminated; 1 on success */
{
  int n = 0;
  if (js >= js_end || *js != '"') return 0;
  js++;
  while (js < js_end && *js != '"') {
    unsigned c = (unsigned char)*js++;
    if (c == '\\' && js < js_end) {
      char e = *js++;
      switch (e) {
        case 'n': c = '\n'; break; case 't': c = '\t'; break; case 'r': c = '\r'; break;
        case 'b': c = '\b'; break; case 'f': c = '\f'; break;
        case 'u': {
          unsigned v = 0; int k;
          for (k = 0; k < 4 && js < js_end; k++) {
            char h = *js++; v <<= 4;
            v |= (h >= '0' && h <= '9') ? (unsigned)(h - '0') : (h >= 'a' && h <= 'f') ? (unsigned)(h - 'a' + 10)
               : (h >= 'A' && h <= 'F') ? (unsigned)(h - 'A' + 10) : 0u;
          }
          c = v < 0x80 ? v : '?';              /* the catalog's names are Russian: UTF-8 passes through, \uXXXX is rare */
          if (v >= 0x80) { if (n + 2 < cap) { out[n++] = (char)(0xC0 | (v >> 6)); out[n++] = (char)(0x80 | (v & 0x3F)); } continue; }
          break;
        }
        case '"': case '\\': case '/': default: break;
      }
    }
    if (n + 1 < cap) out[n++] = (char)c;
  }
  if (js < js_end && *js == '"') js++;
  out[n] = 0;
  return 1;
}

static void skip_value(void)
{
  skip_ws();
  if (js >= js_end) return;
  if (*js == '"') { js++; while (js < js_end && *js != '"') { if (*js == '\\') js++; js++; } if (js < js_end) js++; return; }
  if (*js == '{' || *js == '[') {
    int depth = 0;
    while (js < js_end) {
      char c = *js++;
      if (c == '"') { while (js < js_end && *js != '"') { if (*js == '\\') js++; js++; } if (js < js_end) js++; continue; }
      if (c == '{' || c == '[') depth++;
      else if (c == '}' || c == ']') { if (--depth == 0) return; }
    }
    return;
  }
  while (js < js_end && *js != ',' && *js != '}' && *js != ']') js++;
}

/* ---- the catalog ---- */

int fm_stations_json(const char *json, int len, FmStation *out, int cap)
{
  int n = 0;
  js = json; js_end = json + len;
  skip_ws();
  if (js >= js_end || *js != '{') return 0;
  js++;
  for (;;) {
    char key[64];
    skip_ws();
    if (js >= js_end) break;
    if (*js == '}') break;
    if (!read_string(key, sizeof key)) break;
    skip_ws();
    if (js < js_end && *js == ':') js++;
    skip_ws();
    if (js < js_end && *js == '{') {
      FmStation s;
      memset(&s, 0, sizeof s);
      js++;
      for (;;) {
        char field[64];
        skip_ws();
        if (js >= js_end) break;
        if (*js == '}') { js++; break; }
        if (!read_string(field, sizeof field)) break;
        skip_ws();
        if (js < js_end && *js == ':') js++;
        skip_ws();
        if (js < js_end && *js == '"') {
          if (s_eq(field, "name"))         read_string(s.name, sizeof s.name);
          else if (s_eq(field, "logo"))    read_string(s.logo, sizeof s.logo);
          else if (s_eq(field, "category"))read_string(s.category, sizeof s.category);
          else if (s_eq(field, "url"))     read_string(s.url, sizeof s.url);
          else if (s_eq(field, "url_hi"))  read_string(s.url_hi, sizeof s.url_hi);
          else if (s_eq(field, "url_low")) read_string(s.url_low, sizeof s.url_low);
          else skip_value();
        } else skip_value();
        skip_ws();
        if (js < js_end && *js == ',') js++;
      }
      if (s.name[0] && (s.url[0] || s.url_hi[0] || s.url_low[0])) {
        str_copy(s.key, key, sizeof s.key);
        name_host(s.url); name_host(s.url_hi); name_host(s.url_low);
        if (n < cap) out[n++] = s;
      }
    } else skip_value();
    skip_ws();
    if (js < js_end && *js == ',') js++;
  }
  return n;
}

/* ---- the one HTTP GET we need (ws2.dll, as in SensusAndroidAutoPlus' net.c) ---- */

typedef struct { void *ptr; unsigned n; } wsabuf;
typedef struct {
  int family, type, protocol;
  unsigned char addr[16];
  unsigned padding[4];
} sockaddr_in;

typedef struct {
  unsigned short family, port;
  unsigned char addr[4];
  unsigned char zero[8];
} sin4;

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
} ws2_api;

static HANDLE ws_dll;
typedef int (__stdcall *wsa_startup_fn)(unsigned short, void *);

static int ws_open(ws2_api *a)
{
  HANDLE d = LoadLibraryW(L"ws2.dll");
  if (!d) return 0;
  a->socket      = (HANDLE (__stdcall *)(int,int,int))      GetProcAddressW(d, L"socket");
  a->connect     = (int (__stdcall *)(HANDLE,const void*,int)) GetProcAddressW(d, L"connect");
  a->send        = (int (__stdcall *)(HANDLE,const char*,int,int)) GetProcAddressW(d, L"send");
  a->recv        = (int (__stdcall *)(HANDLE,char*,int,int)) GetProcAddressW(d, L"recv");
  a->closesocket = (int (__stdcall *)(HANDLE))              GetProcAddressW(d, L"closesocket");
  a->inet_addr   = (unsigned long (__stdcall *)(const char*)) GetProcAddressW(d, L"inet_addr");
  a->ioctlsocket = (int (__stdcall *)(HANDLE,long,void*)) GetProcAddressW(d, L"ioctlsocket");
  a->getsockopt  = (int (__stdcall *)(HANDLE,int,int,char*,int*)) GetProcAddressW(d, L"getsockopt");
  a->select      = (int (__stdcall *)(int,void*,void*,void*,void*)) GetProcAddressW(d, L"select");
  a->wsaerr      = (int (__stdcall *)(void)) GetProcAddressW(d, L"WSAGetLastError");
  if (!a->socket || !a->connect || !a->send || !a->recv || !a->closesocket || !a->inet_addr || !a->ioctlsocket || !a->getsockopt || !a->select || !a->wsaerr) { FreeLibrary(d); return 0; }
  /* инициализация Winsock (как Homebrew pl_net_init): без неё socket() может не работать на устройстве */
  {
    static int started;
    if (!started) {
      unsigned char ws[1024];
      wsa_startup_fn wsa = (wsa_startup_fn)GetProcAddressW(d, L"WSAStartup");
      if (!wsa || wsa(0x0202, ws) != 0) { FreeLibrary(d); return 0; }
      started = 1;
    }
  }
  ws_dll = d;
  return 1;
}

static unsigned short htons16(unsigned short v) { return (unsigned short)((v >> 8) | (v << 8)); }

/* resolve a plain host name with gethostbyname from ws2 (the unit has no DNS helper in coredll) */
typedef struct { char *h_name; char **h_aliases; short h_addrtype, h_length; unsigned char **h_addr_list; } hostent_t;
typedef hostent_t *(__stdcall *ghbn_fn)(const char *);
typedef struct { int s_addr; } in_addr_t;

static int resolve_host(ws2_api *a, const char *host, unsigned *ipv4)
{
  /* как Homebrew parse_ip: литеральный адрес разбирается без DNS */
  unsigned long v = a->inet_addr(host);
  if (v != 0xFFFFFFFFu) { memcpy(ipv4, &v, 4); return 1; }
  {
    ghbn_fn g = (ghbn_fn)GetProcAddressW(ws_dll, L"gethostbyname");
    if (g) {
      hostent_t *h = g(host);
      if (h && h->h_addr_list && h->h_addr_list[0]) {
        memcpy(ipv4, h->h_addr_list[0], 4);
        return 1;
      }
    }
  }
  return 0;
}

static int wait_connect(ws2_api *a, HANDLE s, unsigned timeout_ms)
{
  unsigned elapsed = 0;
  while (elapsed < timeout_ms) {
    unsigned char set[4 + 64], err[4 + 64], tv[8];
    int r;
    *(unsigned *)(set + 0) = 1; *(HANDLE *)(set + 4) = s;
    *(unsigned *)(err + 0) = 1; *(HANDLE *)(err + 4) = s;
    *(long *)(tv + 0) = 0;
    *(long *)(tv + 4) = 250000;                  /* Homebrew wait_sock: 250 ms */
    r = a->select(0, 0, set, err, tv);
    if (r < 0) return -1;
    if (r > 0 && !*(unsigned *)(set + 0)) return -1; /* только error-set: читаем SO_ERROR */
    if (r > 0 && *(unsigned *)(set + 0)) return 0;   /* writable: connect completed */
    elapsed += 250;
  }
  return -2;                                    /* timeout */
}

int fm_http_get(const char *url, char **out, int *out_len, FmProgress progress)
{
  ws2_api a;
  char host[128], path[512];
  int port = 80, n;
  unsigned ip[1];
  HANDLE s;
  sin4 sa;

  *out = 0; *out_len = 0;
  /* parse http://host[:port]/path */
  {
    const char *p = url;
    int hi = 0;
    if (str_start(p, "http://")) p += 7; else if (str_start(p, "https://")) { g_err = -3; return 0; }
    while (*p && *p != '/' && *p != ':' && hi < (int)sizeof host - 1) host[hi++] = *p++;
    host[hi] = 0;
    if (*p == ':') {
      port = 0;
      for (p++; *p >= '0' && *p <= '9'; p++) port = port * 10 + (*p - '0');
    }
    if (!*p) { path[0] = '/'; path[1] = 0; } else {
      int pi = 0;
      while (*p && pi < (int)sizeof path - 1) path[pi++] = *p++;
      path[pi] = 0;
    }
  }
  if (!ws_open(&a)) { g_err = -1; LOG("[fmplay] ws2.dll не открылась"); return 0; }
  {
    /* как Homebrew 1.7.0: view регистрирует адрес в QVICIFStreamCore; без этого IHU закрывает адрес.
     * Регистрируем тот адрес, куда действительно идёт соединение: http и его порт (80/8000),
     * а не https:443 — иначе разрешение выдаётся на другой порт и connect получает 10013. */
    char pwhy[120];
    pwhy[0] = 0;
    if (permit_acquire_url("http", host, (unsigned)port, pwhy, (int)sizeof pwhy) < 0) {
      LOG("[fmplay] permit not granted for http://%s:%d/ : %s", host, port, pwhy);
      if (permit_acquire(host, pwhy, (int)sizeof pwhy) < 0)
        LOG("[fmplay] nor https:443 for %s: %s", host, pwhy);
    }
  }
  if (!resolve_host(&a, host, ip)) { g_err = -2; LOG("[fmplay] не резолвится: %s", host); return 0; }

  s = a.socket(2 /*AF_INET*/, 1 /*SOCK_STREAM*/, 6 /*IPPROTO_TCP*/);
  if (s == 0 || s == (HANDLE)-1) { g_err = -1; LOG("[fmplay] сокет не создался"); return 0; }
  memset(&sa, 0, sizeof sa);
  sa.family = 2;
  sa.port = htons16((unsigned short)port);
  memcpy(sa.addr, ip, 4);
  {
    unsigned dest = (unsigned)ip[0] | ((unsigned)ip[1] << 8) | ((unsigned)ip[2] << 16) | ((unsigned)ip[3] << 24);
    unsigned on = 1, off = 0;
    a.ioctlsocket(s, 0x8004667Eu, &on);       /* FIONBIO, как Homebrew */
    if (a.connect(s, &sa, sizeof sa) != 0) {
      int e = a.wsaerr();
      if (!e) e = net_last_error();
      if (e == 10035) {
        e = wait_connect(&a, s, 10000);
        if (e == -1) { int so = 0, nso = sizeof so; if (a.getsockopt(s, 0xffff, 0x1007, (char *)&so, &nso) == 0 && so) e = so; }
        else if (e == -2) e = 10060;
      }
      if (e) {
        g_err = e;
        LOG("[fmplay] connect %s:%d -> %d", host, port, g_err);
        if ((e == 10050 || e == 10051 || e == 10065) && net_add_host_route(dest) == 0) {
          a.closesocket(s); s = a.socket(2, 1, 6);
          if (s == 0 || s == (HANDLE)-1) { g_err = -1; return 0; }
          net_bind_internet((unsigned)s, dest); a.ioctlsocket(s, 0x8004667Eu, &on);
          if (a.connect(s, &sa, sizeof sa) != 0) {
            int e2 = a.wsaerr(); if (!e2) e2 = net_last_error();
            if (e2 == 10035) { e2 = wait_connect(&a, s, 10000); if (e2 == -1) { int so = 0, nso = sizeof so; if (a.getsockopt(s, 0xffff, 0x1007, (char *)&so, &nso) == 0 && so) e2 = so; } else if (e2 == -2) e2 = 10060; }
            if (e2) { g_err = e2; a.closesocket(s); return 0; }
          }
        } else { a.closesocket(s); return 0; }
      }
    }
    a.ioctlsocket(s, 0x8004667Eu, &off);       /* обратно blocking */
  }

  {
    char req[700];
    {
      const char *m1 = "GET ";
      const char *m2 = " HTTP/1.0\r\nHost: ";
      const char *m3 = "\r\nUser-Agent: fmplay-ihu/1.0\r\nAccept: */*\r\nConnection: close\r\n\r\n";
      int i = 0, k;
      for (k = 0; m1[k]; k++) req[i++] = m1[k];
      for (k = 0; path[k] && i < 480; k++) req[i++] = path[k];
      for (k = 0; m2[k]; k++) req[i++] = m2[k];
      for (k = 0; host[k]; k++) req[i++] = host[k];
      for (k = 0; m3[k]; k++) req[i++] = m3[k];
      n = i;
    }
    if (a.send(s, req, n, 0) != n) { g_err = -5; LOG("[fmplay] send %d байт не прошёл, код %d", n, net_last_error()); a.closesocket(s); return 0; }
  }

  /* read everything, then cut the headers off */
  {
    int cap = 64 * 1024, len = 0, got, body = -1, idle = 0;
    char *buf = (char *)ihu_alloc((unsigned)cap);
    for (;;) {
      if (len + 4096 > cap) {
        int ncap = cap * 2;
        char *nb = (char *)ihu_alloc((unsigned)ncap);
        memcpy(nb, buf, (unsigned)len);
        ihu_free(buf);
        buf = nb; cap = ncap;
        if (cap <= 0) break;
      }
      got = a.recv(s, buf + len, cap - len - 1, 0);
      if (got > 0) {
        idle = 0;
        len += got;
        buf[len] = 0;
        if (body < 0) {
          int i;
          for (i = 0; i + 3 < len; i++) if (buf[i] == '\r' && buf[i+1] == '\n' && buf[i+2] == '\r' && buf[i+3] == '\n') { body = i + 4; break; }
        }
        if (progress) progress(len, cap);
        continue;
      }
      if (got == 0) break;                       /* the server closed the connection */
      {
        int e = a.wsaerr();
        if (e == 10035) {                         /* the socket is still non-blocking: wait for data */
          if (++idle > 400) break;               /* 400 * 50 ms = 20 s of silence */
          Sleep(50);
          continue;
        }
        LOG("[fmplay] recv -> %d", e);
        break;
      }
    }
    a.closesocket(s);
    LOG("[fmplay] прочитано %d байт, тело с %d", len, body);
    if (body < 0) { ihu_free(buf); g_err = -4; LOG("[fmplay] нет конца HTTP-заголовков"); return 0; }
    *out_len = len - body;
    *out = (char *)ihu_alloc((unsigned)(*out_len + 1));
    memcpy(*out, buf + body, (unsigned)*out_len);
    (*out)[*out_len] = 0;
    ihu_free(buf);
    g_err = 0;
    LOG("[fmplay] каталог: %d байт", *out_len);
    return 1;
  }
}
