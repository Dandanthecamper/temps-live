/* temps-live: standalone PS5 payload, live CPU / SoC temperature page.
 * Send temps-live.elf to elfldr (port 9021). Then open http://<PS5-IP>:9123
 * on your phone or PC. The page refreshes every second.
 * NOT TESTED ON A CONSOLE.
 */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define PORT 9123

typedef struct notify_request {
  char useless1[45];
  char message[3075];
} notify_request_t;

int sceKernelSendNotificationRequest(int, notify_request_t*, size_t, int);
int sceKernelGetCpuTemperature(int*);
int sceKernelGetSocSensorTemperature(int, int*);

static void toast(const char* msg) {
  notify_request_t req;
  memset(&req, 0, sizeof(req));
  snprintf(req.message, sizeof(req.message), "%s", msg);
  sceKernelSendNotificationRequest(0, &req, sizeof(req), 0);
}

static const char PAGE[] =
"<!DOCTYPE html><html><head><meta charset='utf-8'>"
"<meta name='viewport' content='width=device-width,initial-scale=1'>"
"<title>PS5 Temps</title><style>"
"body{margin:0;background:#0b0f1a;color:#e8ecf5;font-family:system-ui,sans-serif;text-align:center}"
"h1{font-size:18px;margin:14px 0 4px;color:#8fa3d6}"
".row{display:flex;justify-content:center;gap:16px;flex-wrap:wrap;padding:8px}"
".card{background:#141b2d;border-radius:16px;padding:14px 22px;min-width:150px}"
".lbl{font-size:13px;color:#8fa3d6}.val{font-size:44px;font-weight:700}"
".mm{font-size:12px;color:#6c7aa0}canvas{width:92%;max-width:640px;height:200px;background:#141b2d;border-radius:16px;margin:8px}"
"#st{font-size:12px;color:#6c7aa0;margin:6px}"
"</style></head><body><h1>PS5 live temperatures</h1>"
"<div class='row'>"
"<div class='card'><div class='lbl'>CPU</div><div class='val' id='c'>--</div><div class='mm' id='cm'></div></div>"
"<div class='card'><div class='lbl'>GPU / SoC</div><div class='val' id='s'>--</div><div class='mm' id='sm'></div></div>"
"</div><canvas id='g' width='640' height='200'></canvas><div id='st'>connecting...</div>"
"<script>"
"var H={c:[],s:[]},M={c:[999,0],s:[999,0]},N=120;"
"function col(t){return t>=85?'#ff5470':t>=70?'#ffb454':'#4ade80'}"
"function put(k,v){if(v<0)return;H[k].push(v);if(H[k].length>N)H[k].shift();"
"M[k][0]=Math.min(M[k][0],v);M[k][1]=Math.max(M[k][1],v);"
"var e=document.getElementById(k);e.textContent=v+'\\u00b0C';e.style.color=col(v);"
"document.getElementById(k+'m').textContent='min '+M[k][0]+' / max '+M[k][1]}"
"function draw(){var cv=document.getElementById('g'),x=cv.getContext('2d'),w=cv.width,h=cv.height;"
"x.clearRect(0,0,w,h);x.strokeStyle='#26304d';x.fillStyle='#6c7aa0';x.font='11px sans-serif';"
"for(var t=20;t<=100;t+=20){var y=h-(t/100)*h;x.beginPath();x.moveTo(26,y);x.lineTo(w,y);x.stroke();x.fillText(t,2,y-2)}"
"[['c','#4da3ff'],['s','#ff7ac6']].forEach(function(p){var a=H[p[0]];if(a.length<2)return;"
"x.strokeStyle=p[1];x.lineWidth=2;x.beginPath();"
"a.forEach(function(v,i){var px=26+i*(w-26)/(N-1),py=h-(v/100)*h;if(i)x.lineTo(px,py);else x.moveTo(px,py)});x.stroke()})}"
"function tick(){fetch('/t').then(function(r){return r.json()}).then(function(d){"
"put('c',d.cpu);put('s',d.soc);draw();document.getElementById('st').textContent='live - '+new Date().toLocaleTimeString()"
"}).catch(function(){document.getElementById('st').textContent='no connection to the PS5'})}"
"tick();setInterval(tick,1000);"
"</script></body></html>";

static void send_all(int fd, const char* p, size_t n) {
  while (n > 0) {
    ssize_t w = write(fd, p, n);
    if (w <= 0) return;
    p += w;
    n -= (size_t)w;
  }
}

static void handle(int fd) {
  char req[512];
  char hdr[256];
  char body[128];
  ssize_t n = read(fd, req, sizeof(req) - 1);
  if (n <= 0) return;
  req[n] = 0;
  if (strncmp(req, "GET /t", 6) == 0) {
    int cpu = -1, soc = -1;
    sceKernelGetCpuTemperature(&cpu);
    sceKernelGetSocSensorTemperature(0, &soc);
    int bl = snprintf(body, sizeof(body), "{\"cpu\":%d,\"soc\":%d}", cpu, soc);
    int hl = snprintf(hdr, sizeof(hdr),
        "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
        "Cache-Control: no-store\r\nAccess-Control-Allow-Origin: *\r\n"
        "Content-Length: %d\r\nConnection: close\r\n\r\n", bl);
    send_all(fd, hdr, (size_t)hl);
    send_all(fd, body, (size_t)bl);
  } else if (strncmp(req, "GET / ", 6) == 0 || strncmp(req, "GET /?", 6) == 0) {
    int hl = snprintf(hdr, sizeof(hdr),
        "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\n"
        "Content-Length: %zu\r\nConnection: close\r\n\r\n", sizeof(PAGE) - 1);
    send_all(fd, hdr, (size_t)hl);
    send_all(fd, PAGE, sizeof(PAGE) - 1);
  } else {
    const char* nf = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    send_all(fd, nf, strlen(nf));
  }
}

int main(void) {
  int srv, yes = 1;
  struct sockaddr_in a;
  char msg[96];

  signal(SIGPIPE, SIG_IGN);
  srv = socket(AF_INET, SOCK_STREAM, 0);
  if (srv < 0) { toast("Temps Live: socket error"); return 1; }
  setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
  memset(&a, 0, sizeof(a));
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_ANY);
  a.sin_port = htons(PORT);
  if (bind(srv, (struct sockaddr*)&a, sizeof(a)) < 0 || listen(srv, 8) < 0) {
    toast("Temps Live: port 9123 busy");
    return 1;
  }
  snprintf(msg, sizeof(msg), "Temps Live ready: open http://PS5-IP:%d", PORT);
  toast(msg);
  for (;;) {
    int c = accept(srv, NULL, NULL);
    if (c < 0) continue;
    handle(c);
    close(c);
  }
  return 0;
}
