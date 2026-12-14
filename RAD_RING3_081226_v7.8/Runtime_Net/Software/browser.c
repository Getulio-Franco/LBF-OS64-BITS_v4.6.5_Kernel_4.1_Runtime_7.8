/* ============================================================================
   LBF BROWSER v7.2 - Janela grande + logica ANTIGA + diagnostico profundo
   
   ---------------------------------------------------------------------------
   PROPOSITO
   
   Janela 900x700 (a grande, que gostaste) mas com a LOGICA DE REDE ANTIGA
   que conseguia receber HTTP valido sobre TLS. Sem as "correccoes" que
   fiz no browsere.c e que pioraram as coisas.
   
   ---------------------------------------------------------------------------
   MANTIDO DO ANTIGO (nao mudado)
     find_http_body: \r\n\r\n OU \n\n, o que vier primeiro
     http_dechunk_inplace: versao original
     net_fetch: timeout por contador (300 inicial, rearma a 150)
     Sem net_poll no loop de espera
     Sem relogio de parede
     Roteamento do rato: debounce simples
   
   ---------------------------------------------------------------------------
   DIAGNOSTICO NOVO — para descobrir porque os headers nao sao encontrados
   
   [1] Onde esta o primeiro byte ZERO no buffer. Se houver um \0 antes do
       fim dos headers, o local_strstr para ai e nunca encontra \r\n\r\n.
       Esta e a hipotese mais forte para explicar 204 KB de HTTP valido
       sem separador encontrado.
   
   [2] Busca MANUAL do separador, byte a byte, ignorando zeros. Compara
       com o resultado do local_strstr. Se divergirem, confirma-se o \0.
   
   [3] Hex de 32 bytes em tres posicoes: inicio, meio, e perto do fim.
       Mostra se ha lixo binario misturado.
   
   [4] Contagem de bytes nao-ASCII nos primeiros 2 KB. HTML normal tem
       quase zero; dados cifrados tem ~50%.
   
   [5] Log persistente de 32 KB + SALVAR LOG -> C:/BROWSER.TXT
   
   [6] SALVAR RAW -> C:/BRRAW.BIN com o g_rx tal como chegou, sem parse.
       Assim podes enviar-me os bytes exactos.
   
   ---------------------------------------------------------------------------
   SECCOES
     [1] Includes e prototipos     [7] Rede (logica antiga)
     [2] Configuracao              [8] Parser HTML
     [3] Estado                    [9] Imagens
     [4] Helpers de string         [10] Navegacao
     [5] Log persistente           [11] Accoes
     [6] Helpers HTTP              [12] Layout, janela e Main
============================================================================ */

#include "Runtime_sdk/sdk/libgui.h"
#include "../system/graphics.h"
#include "../gui/wm.h"
#include "../system/string.h"
#include "../system/liblib.h"
#include "../system/sysutils.h"
#include "Runtime_sdk/components/TOS_IPC.h"

#include "net_user/net_utils.h"
#include "net_user/net_interface.h"
#include "net_user/net_poll.h"
#include "net_user/arp.h"
#include "net_user/ip.h"
#include "net_user/dhcp.h"
#include "net_user/dns.h"
#include "net_user/socket.h"

#include "Runtime_Net/sys_tls13/sys_tls13.h"

/* ============================================================================
   [1] PROTOTIPOS
============================================================================ */

extern void events_process_mouse(int x, int y, int pressed, int button);
extern int64_t sys_gui_get_prop(void* handle, int prop);
extern void GUI_Memo_AddStr(TGUIControl* memo, const char* str);
extern void GUI_Memo_Clear(TGUIControl* memo);
void gui_render_form(TForm* form);

extern WebDoc* webdoc_create(void);
extern void    webdoc_destroy(WebDoc* doc);
extern void    webdoc_add_line(WebDoc* doc, const char* text, uint8_t style,
                               int link_id, int img_slot);
extern int     webdoc_add_link(WebDoc* doc, const char* url);
extern int     webdoc_add_image(WebDoc* doc, const char* src);
extern void    webdoc_finalize(WebDoc* doc);
extern void    webdoc_set_wrap(int chars);
extern int     webimg_decode(const uint8_t* data, int len, uint32_t** out_px,
                             int* out_w, int* out_h);

void Flush_Grafico_Janela(void);
static void Log_Line(const char* s);
static void Log_Num(const char* tag, int v);
static void Log_Hex(const char* tag, const char* d, int n);
static void Log_Tempo(const char* tag);
static void free_doc(void);
static void html_to_webdoc(const char* html, WebDoc* doc);
static int  try_load_images(WebDoc* doc);
static void Aplicar_Layout(void);

/* ============================================================================
   [2] CONFIGURACAO — janela grande
============================================================================ */

#define APP_TITLE   "LBF Browser v7.2"

#define WIN_W       900
#define WIN_H       700

#define MX          10
#define LY_URL      36
#define URL_H       28
#define LY_BTNS     72
#define BTN_H       28
#define LY_PAGE     108

#define PAGE_H_FULL 548
#define PAGE_H_LOG  400
#define LOG_H       136

#define RX_CAP      (200*1024)
#define CHUNK_CAP   512
#define LOGBUF_CAP  (32*1024)
#define MAX_HISTORY 10

#define FILE_LOG    "C:/BROWSER.TXT"
#define FILE_HTML   "C:/PAGINA.HTM"
#define FILE_RAW    "C:/BRRAW.BIN"

/* ============================================================================
   [3] ESTADO
============================================================================ */

int my_app_slot = -1;
TGUIEnvironment MyApp;

static const int winWidth  = WIN_W;
static const int winHeight = WIN_H;

TGUIControl* EditURL    = NULL;
TGUIControl* BtnGo      = NULL;
TGUIControl* BtnBack    = NULL;
TGUIControl* BtnRefresh = NULL;
TGUIControl* BtnSave    = NULL;
TGUIControl* BtnLog     = NULL;
TGUIControl* BtnDump    = NULL;
TGUIControl* BtnRaw     = NULL;
TGUIControl* BtnStop    = NULL;
TGUIControl* LblStatus  = NULL;
TGUIControl* WebPage    = NULL;
TGUIControl* LogMemo    = NULL;

static bool g_log_visivel = true;   /* visivel: queremos ver o diagnostico */
static bool g_cancelar = false;

static char g_rx[RX_CAP];
static int  g_rx_len = 0;           /* comprimento REAL, mesmo com zeros dentro */
static char g_chunk[CHUNK_CAP];
static char* g_body = NULL;
static int   g_body_len = 0;
static char  g_host[128];
static WebDoc* g_doc = NULL;

static char g_logbuf[LOGBUF_CAP];
static int  g_logbuf_len = 0;
static uint64_t g_t_marca = 0;

static char g_history[MAX_HISTORY][192];
static int  g_history_top = 0;
static bool g_net_ready = false;
static uint32_t g_dns_server = 0x0302000A;

static int  ultimo_x=0, ultimo_y=0, mouse_hold_timer=0;
static bool ultimo_estado_foco=false;
static int  click_quiet=3, mouse_down=0;
static void* ultimo_controle_focado=NULL;

typedef struct {
    uint8_t dummy[sizeof(IPC_WINDOW_LIST[0])];
    volatile uint8_t fila_teclado_virtual;
    volatile uint8_t tem_evento_teclado;
} __attribute__((packed)) AppWindowInfoExtended;

static int dentro(TGUIControl* c, int x, int y) {
    return c && x >= c->Left && x < (c->Left+c->Width) &&
                y >= c->Top  && y < (c->Top+c->Height);
}

static bool Clique_Em_Texto(int rx, int ry) {
    if (dentro(EditURL,rx,ry)) return true;
    if (g_log_visivel && dentro(LogMemo,rx,ry)) return true;
    return false;
}

/* ============================================================================
   [4] HELPERS DE STRING — originais
============================================================================ */

static size_t safe_strcpy(char* d, const char* s, size_t n) {
    if (!d || n==0) return 0;
    size_t i = 0;
    if (s) while (s[i] && i < n-1) { d[i]=s[i]; i++; }
    d[i] = '\0';
    return i;
}

static size_t safe_strcat(char* d, const char* s, size_t n, size_t cur) {
    if (!d || !s || cur >= n) return cur;
    while (*s && cur < n-1) d[cur++] = *s++;
    d[cur] = '\0';
    return cur;
}

static const char* local_strstr(const char* h, const char* n) {
    if (!h || !n) return h;
    for (; *h; h++) {
        const char* a = h; const char* b = n;
        while (*b && *a == *b) { a++; b++; }
        if (!*b) return h;
    }
    return 0;
}

static bool starts_with_ci(const char* s, const char* pre) {
    while (*pre) {
        char a=*s, b=*pre;
        if (a>='A'&&a<='Z') a+=32;
        if (b>='A'&&b<='Z') b+=32;
        if (a!=b) return false;
        s++; pre++;
    }
    return true;
}

static void Label_SetText(TGUIControl* l, const char* t) {
    if (l && l->KernelHandle && t)
        gui_set_prop((void*)l->KernelHandle, PROP_CAPTION, (uintptr_t)t);
}

static uint64_t agora_ms(void) { return get_system_ticks(); }

/* ============================================================================
   [5] LOG PERSISTENTE
============================================================================ */

static void log_buf_append(const char* s) {
    if (!s) return;
    int n = (int)strlen(s);
    if (n <= 0) return;
    if (n >= LOGBUF_CAP) { s += (n-LOGBUF_CAP+1); n = LOGBUF_CAP-1; }
    if (g_logbuf_len + n >= LOGBUF_CAP) {
        int falta = (g_logbuf_len+n) - LOGBUF_CAP + 1;
        if (falta > g_logbuf_len) falta = g_logbuf_len;
        for (int i = 0; i < g_logbuf_len-falta; i++)
            g_logbuf[i] = g_logbuf[i+falta];
        g_logbuf_len -= falta;
    }
    for (int i = 0; i < n; i++) g_logbuf[g_logbuf_len++] = s[i];
    g_logbuf[g_logbuf_len] = '\0';
}

static void Log_Line(const char* s) {
    if (!s) return;
    log_buf_append(s);
    if (LogMemo) GUI_Memo_AddStr(LogMemo, s);
}

static void Log_Num(const char* tag, int v) {
    char b[128], n[16];
    safe_strcpy(b,tag,sizeof(b));
    IntToStr(v,n);
    safe_strcat(b,n,sizeof(b),strlen(b));
    safe_strcat(b,"\n",sizeof(b),strlen(b));
    Log_Line(b);
}

static void Log_Hex(const char* tag, const char* d, int n) {
    static const char* hx = "0123456789ABCDEF";
    char o[128]; int k = 0;
    if (n > 32) n = 32;
    for (int i = 0; i < n && k < 120; i++) {
        unsigned char b = (unsigned char)d[i];
        o[k++] = hx[b>>4];
        o[k++] = hx[b&15];
        o[k++] = ' ';
    }
    o[k] = '\0';
    Log_Line(tag);
    Log_Line(o);
    Log_Line("\n");
}

static void Log_Tempo(const char* tag) {
    uint64_t a = agora_ms();
    char b[128], n[16];
    safe_strcpy(b,tag,sizeof(b));
    safe_strcat(b," +",sizeof(b),strlen(b));
    IntToStr((int)(a-g_t_marca),n);
    safe_strcat(b,n,sizeof(b),strlen(b));
    safe_strcat(b,"ms\n",sizeof(b),strlen(b));
    Log_Line(b);
    g_t_marca = a;
}

/* ---------------------------------------------------------------------------
   [1][2][4] ANALISE PROFUNDA DO BUFFER
   
   Chamada quando o fetch termina sem ter encontrado os headers.
   Responde a tres perguntas:
     - Ha um byte zero antes do fim? Onde?
     - Existe \r\n\r\n se procurarmos ignorando zeros?
     - Quantos bytes nao-ASCII ha nos primeiros 2 KB?
--------------------------------------------------------------------------- */
static void Analisar_Buffer(const char* buf, int len) {
    Log_Line("--- ANALISE DO BUFFER ---\n");
    Log_Num("[AN] comprimento real=", len);

    /* primeiro zero */
    int pz = -1;
    for (int i = 0; i < len; i++) {
        if (buf[i] == '\0') { pz = i; break; }
    }
    Log_Num("[AN] primeiro ZERO em=", pz);

    /* strlen vs len: se divergirem, ha zeros dentro */
    int sl = (int)strlen(buf);
    Log_Num("[AN] strlen=", sl);
    if (sl != len) Log_Line("[AN] ATENCAO: zeros dentro do buffer!\n");

    /* busca manual de \r\n\r\n ignorando zeros */
    int man_crlf = -1, man_lf = -1;
    for (int i = 0; i+3 < len; i++) {
        if (buf[i]=='\r'&&buf[i+1]=='\n'&&buf[i+2]=='\r'&&buf[i+3]=='\n') {
            man_crlf = i; break;
        }
    }
    for (int i = 0; i+1 < len; i++) {
        if (buf[i]=='\n'&&buf[i+1]=='\n') { man_lf = i; break; }
    }
    Log_Num("[AN] CRLFCRLF manual em=", man_crlf);
    Log_Num("[AN] LFLF manual em=", man_lf);

    /* o que o local_strstr encontrou */
    const char* s1 = local_strstr(buf,"\r\n\r\n");
    const char* s2 = local_strstr(buf,"\n\n");
    Log_Num("[AN] strstr CRLFCRLF=", s1 ? (int)(s1-buf) : -1);
    Log_Num("[AN] strstr LFLF=", s2 ? (int)(s2-buf) : -1);

    if (man_crlf >= 0 && !s1)
        Log_Line("[AN] CONFIRMADO: zeros bloqueiam o strstr!\n");

    /* bytes nao-ASCII nos primeiros 2 KB */
    int lim = len < 2048 ? len : 2048;
    int na = 0;
    for (int i = 0; i < lim; i++) {
        unsigned char c = (unsigned char)buf[i];
        if (c > 127 || (c < 32 && c!='\r' && c!='\n' && c!='\t')) na++;
    }
    Log_Num("[AN] nao-ASCII em 2KB=", na);
    if (na > lim/4) Log_Line("[AN] Muitos binarios: parece cifrado.\n");
    else Log_Line("[AN] Poucos binarios: parece texto.\n");

    /* hex em tres posicoes */
    Log_Hex("[AN] hex inicio:", buf, 32);
    if (len > 1024) Log_Hex("[AN] hex @512:", buf+512, 32);
    if (len > 4096) Log_Hex("[AN] hex @2048:", buf+2048, 32);

    /* se achamos o separador manualmente, mostra o que ha a volta */
    if (man_crlf >= 0) {
        int ini = man_crlf - 40;
        if (ini < 0) ini = 0;
        Log_Hex("[AN] hex antes do sep:", buf+ini, 48);
    }
    Log_Line("--- FIM ANALISE ---\n");
    Flush_Grafico_Janela();
}

/* ============================================================================
   [6] HELPERS HTTP — ORIGINAIS, sem alteracao
============================================================================ */

static const char* find_http_body(const char* buf) {
    if (!buf) return NULL;
    const char* p1 = local_strstr(buf,"\r\n\r\n");
    const char* p2 = local_strstr(buf,"\n\n");
    if (p1 && p2) return (p1 < p2) ? (p1+4) : (p2+2);
    if (p1) return p1+4;
    if (p2) return p2+2;
    return NULL;
}

static uint32_t parse_ip(const char* s) {
    if (!s) return 0;
    uint32_t b[4]={0};
    int idx=0, val=0;
    bool dig=false;
    while (*s) {
        if (*s>='0'&&*s<='9') {
            val = val*10+(*s-'0');
            if (val>255) return 0;
            dig=true;
        } else if (*s=='.') {
            if (!dig||idx>=3) return 0;
            b[idx++]=val; val=0; dig=false;
        } else return 0;
        s++;
    }
    if (!dig||idx!=3) return 0;
    b[3]=val;
    return b[0]|(b[1]<<8)|(b[2]<<16)|(b[3]<<24);
}

static bool parse_url(const char* url, char* host, size_t hmax,
                      char* path, size_t pmax, bool* tls) {
    if (!url||!host||!path||!tls) return false;
    const char* p = url;
    *tls = false;
    if (starts_with_ci(p,"https://")) { p+=8; *tls=true; }
    else if (starts_with_ci(p,"http://")) { p+=7; }

    size_t hi=0;
    while (*p && *p!='/' && hi<hmax-1) host[hi++]=*p++;
    host[hi]='\0';

    size_t pi=0;
    if (*p=='/') { while (*p && pi<pmax-1) path[pi++]=*p++; }
    else path[pi++]='/';
    path[pi]='\0';
    return (hi>0);
}

static int http_status_of(const char* buf) {
    if (!buf||!(buf[0]=='H'&&buf[1]=='T'&&buf[2]=='T'&&buf[3]=='P')) return -1;
    const char* p = buf;
    while (*p && *p!=' ') p++;
    while (*p==' ') p++;
    int st=0;
    while (*p>='0'&&*p<='9') { st=st*10+(*p-'0'); p++; }
    return st;
}

static void resolve_url(const char* href, char* out, size_t max) {
    if (starts_with_ci(href,"http://")||starts_with_ci(href,"https://")) {
        safe_strcpy(out,href,max);
    } else if (href[0]=='/') {
        size_t l = safe_strcpy(out,g_host,max);
        safe_strcat(out,href,max,l);
    } else {
        size_t l = safe_strcpy(out,g_host,max);
        l = safe_strcat(out,"/",max,l);
        safe_strcat(out,href,max,l);
    }
}

static int hex_value(char c) {
    if (c>='0'&&c<='9') return c-'0';
    if (c>='a'&&c<='f') return 10+(c-'a');
    if (c>='A'&&c<='F') return 10+(c-'A');
    return -1;
}

/* dechunk ORIGINAL */
static int http_dechunk_inplace(char* body, int len) {
    if (!body||len<=0) return 0;
    int r=0, w=0;
    while (r<len) {
        int cs=0;
        while (r<len) {
            char c = body[r++];
            if (c=='\r') { if (r<len&&body[r]=='\n') r++; break; }
            if (c=='\n') break;
            if (c==';') { while (r<len&&body[r]!='\n') r++; if (r<len) r++; break; }
            int hv = hex_value(c);
            if (hv<0) return w;
            cs = (cs<<4)|hv;
        }
        if (cs==0) break;
        if (r+cs>len) cs=len-r;
        for (int i=0;i<cs;i++) body[w++]=body[r++];
        if (r<len&&body[r]=='\r') r++;
        if (r<len&&body[r]=='\n') r++;
    }
    return w;
}

static uint8_t pack_cp(uint32_t cp) {
    switch (cp) {
        case 0xE7: return 0x87; case 0xC7: return 0x80;
        case 0xE1: return 0xA0; case 0xC1: return 0xC1;
        case 0xE9: return 0x82; case 0xC9: return 0x90;
        case 0xED: return 0xA1; case 0xCD: return 0xCD;
        case 0xF3: return 0xA2; case 0xD3: return 0xD3;
        case 0xFA: return 0xA3; case 0xDA: return 0xDA;
        case 0xE2: return 0x83; case 0xEA: return 0x88;
        case 0xEE: return 0x8C; case 0xF4: return 0x93;
        case 0xFB: return 0x96; case 0xE0: return 0x85;
        case 0xFC: return 0x81; case 0xDC: return 0x9A;
        case 0xE4: return 0x84; case 0xC4: return 0x8E;
        case 0xEB: return 0x89; case 0xEF: return 0x8B;
        case 0xF6: return 0x94; case 0xD6: return 0x99;
        case 0xE3: return 0xE3; case 0xC3: return 0xC3;
        case 0xF5: return 0xF5; case 0xD5: return 0xD5;
        case 0xE8: return 0x8A; case 0xEC: return 0x8D;
        case 0xF2: return 0x95; case 0xF9: return 0x97;
        case 0xE5: return 0x86; case 0xC5: return 0x8F;
        case 0xE6: return 0x91; case 0xC6: return 0x92;
        case 0xF1: return 0xA4; case 0xD1: return 0xA5;
        case 0xFF: return 0x98; case 0xB4: return 0xB4;
        case 0xA9: return 0xA9; case 0xAE: return 0xAE;
        case 0xB0: return 0xB0; case 0xB1: return 0xB1;
        case 0xB2: return 0xB2; case 0xB3: return 0xB3;
        case 0xB5: return 0xB5; case 0xBF: return 0xBF;
        case 0xB7: return 0xB7; case 0xA7: return 0xA7;
        case 0xAA: return 0xAA; case 0xBA: return 0xBA;
        case 0xAB: return 0xAB; case 0xBB: return 0xBB;
        case 0xAC: return 0xAC; case 0xA1: return 0xA6;
        case 0xA0: return ' ';
        default:
            if (cp<0x80) return (uint8_t)cp;
            if (cp>=0xC0&&cp<=0xDE) return (uint8_t)(cp-0x20);
            return '?';
    }
}

/* ============================================================================
   [7] REDE — LOGICA ANTIGA
============================================================================ */

static bool net_bootstrap(void) {
    Log_Line("[NET] Bootstrap (ARP + DHCP)...\n");
    Flush_Grafico_Janela();
    uint8_t mac[6]={0};
    if (sys_net_get_mac(mac)!=0) { Log_Line("[NET] sem MAC.\n"); return false; }
    ip_set_config(MAKE_IP(10,0,2,15),MAKE_IP(255,255,255,0),MAKE_IP(10,0,2,2));
    arp_send_request(MAKE_IP(10,0,2,2));
    uint8_t gw[6];
    for (int i=0;i<50;i++) {
        net_poll();
        if (arp_lookup(MAKE_IP(10,0,2,2),gw)) break;
        sys_sleep(20);
    }
    dhcp_config_t cfg;
    if (dhcp_request_ip(mac,&cfg)==0) {
        ip_set_config(cfg.ip,cfg.netmask,cfg.gateway);
        if (cfg.dns_server!=0) g_dns_server=cfg.dns_server;
        Log_Line("[NET] DHCP OK.\n");
    } else Log_Line("[NET] DHCP falhou.\n");
    Log_Tempo("[NET] fim");
    return true;
}

static int net_fetch(const char* host, const char* path, bool is_tls) {
    g_t_marca = agora_ms();
    g_rx_len = 0;

    uint32_t ip = parse_ip(host);
    if (ip==0) {
        Log_Line("[DNS] ");
        Log_Line(host);
        Log_Line("\n");
        Flush_Grafico_Janela();
        ip = dns_resolve(host,g_dns_server);
        if (ip==0) { Log_Line("[DNS] FALHOU.\n"); return -1; }
        Log_Tempo("[DNS] ok");
    } else Log_Line("[DNS] IP literal.\n");

    int fd = socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    if (fd<0) { Log_Num("[TCP] socket rc=",fd); return -2; }
    Log_Num("[TCP] fd=",fd);

    struct sockaddr_in sa;
    memset(&sa,0,sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(is_tls?443:80);
    sa.sin_addr.s_addr = ip;

    Log_Line("[TCP] conectando...\n");
    Flush_Grafico_Janela();
    if (connect(fd,(struct sockaddr*)&sa,sizeof(sa))<0) {
        Log_Line("[TCP] ERRO connect.\n");
        close(fd);
        return -3;
    }
    Log_Tempo("[TCP] conectado");
    Flush_Grafico_Janela();

    int tls = 0;
    if (is_tls) {
        Log_Line("[TLS] Iniciando Handshake TLS 1.3...\n");
        Flush_Grafico_Janela();
        tls = (int)tls13_syscall(SYS_TLS13_CONNECT,(uint64_t)fd,
                                 (uint64_t)host,0,0,0,0,0);
        Log_Num("[TLS] handle=",tls);
        Flush_Grafico_Janela();
        if (tls<=0) {
            Log_Line("[TLS] ERRO handshake.\n");
            close(fd);
            return -4;
        }
        Log_Tempo("[TLS] estabelecida");
        Flush_Grafico_Janela();
    }

    char req[512];
    size_t l = safe_strcpy(req,"GET ",sizeof(req));
    l = safe_strcat(req,path,sizeof(req),l);
    l = safe_strcat(req," HTTP/1.1\r\nHost: ",sizeof(req),l);
    l = safe_strcat(req,host,sizeof(req),l);
    l = safe_strcat(req,
        "\r\nUser-Agent: LBF-Browser/6.5\r\n"
        "Accept-Encoding: identity\r\n"
        "Connection: close\r\n\r\n",sizeof(req),l);

    Log_Line("[TX] GET ");
    Log_Line(path);
    Log_Line("\n");
    Flush_Grafico_Janela();
    if (is_tls)
        tls13_syscall(SYS_TLS13_WRITE,(uint64_t)tls,(uint64_t)req,l,0,0,0,0);
    else
        send(fd,req,l,0);
    Log_Tempo("[TX] enviado");

    int total=0, timeout=300;
    int expected_len=-1;
    bool headers_parsed=false;
    bool hex_mostrado=false;
    int zeros=0, voltas=0;

    while (timeout>0 && total<RX_CAP-1) {
        if (g_cancelar) { Log_Line("[RX] cancelado.\n"); break; }

        int n;
        if (is_tls)
            n = (int)tls13_syscall(SYS_TLS13_READ,(uint64_t)tls,
                                   (uint64_t)g_chunk,CHUNK_CAP-1,0,0,0,0);
        else
            n = recv(fd,g_chunk,CHUNK_CAP-1,0);

        voltas++;

        if (n>0) {
            zeros=0;
            if (total+n>RX_CAP-1) n=RX_CAP-1-total;
            for (int i=0;i<n;i++) g_rx[total+i]=g_chunk[i];
            total += n;
            g_rx[total]='\0';
            g_rx_len = total;

            if (!hex_mostrado && total>=32) {
                hex_mostrado=true;
                Log_Hex("[RX] hex 32:",g_rx,32);
                Flush_Grafico_Janela();
            }

            if (!headers_parsed) {
                const char* body = find_http_body(g_rx);
                if (body) {
                    headers_parsed=true;
                    Log_Num("[RX] headers em ",(int)(body-g_rx));
                    const char* cl = local_strstr(g_rx,"Content-Length:");
                    if (!cl) cl = local_strstr(g_rx,"content-length:");
                    if (cl && cl<body) {
                        cl += 15;
                        while (*cl==' ') cl++;
                        expected_len=0;
                        while (*cl>='0'&&*cl<='9') {
                            expected_len=expected_len*10+(*cl-'0'); cl++;
                        }
                        Log_Num("[RX] Content-Length=",expected_len);
                        expected_len += (int)(body-g_rx);
                    } else Log_Line("[RX] sem Content-Length.\n");

                    char prim[80]; int k=0;
                    for (int i=0;g_rx[i]&&i<60&&k<78;i++) {
                        char c=g_rx[i];
                        if (c=='\r'||c=='\n') c=' ';
                        prim[k++]=c;
                    }
                    prim[k]='\0';
                    Log_Line("[RX] inicio: ");
                    Log_Line(prim);
                    Log_Line("\n");
                    Flush_Grafico_Janela();
                }
            }

            if (headers_parsed && expected_len>0 && total>=expected_len) {
                Log_Line("[RX] completo pelo Content-Length.\n");
                break;
            }
            timeout=150;
        } else {
            if (n==0) {
                zeros++;
                if (zeros==1) Log_Line("[RX] n=0, a aguardar...\n");
            }
            sys_sleep(10);
            timeout--;
            if (voltas%100==0) {
                Log_Num("[RX] volta ",voltas);
                Log_Num("[RX] timeout resta ",timeout);
                Log_Num("[RX] total ",total);
                Flush_Grafico_Janela();
            }
        }
    }

    Log_Num("[RX] voltas=",voltas);
    Log_Num("[RX] zeros=",zeros);
    Log_Num("[RX] total recebido=",total);
    Log_Tempo("[RX] fim");

    /* [1] se nao achou headers, analisa o buffer a fundo */
    if (!headers_parsed && total>0) {
        Log_Line("[RX] HEADERS NAO ENCONTRADOS. A analisar...\n");
        Analisar_Buffer(g_rx,total);
    }

    if (is_tls) tls13_syscall(SYS_TLS13_CLOSE,(uint64_t)tls,0,0,0,0,0,0);
    close(fd);
    g_rx[total]='\0';
    g_rx_len=total;
    Flush_Grafico_Janela();
    return total;
}

static int fetch_any(const char* url, char* out_host, size_t hmax,
                     bool* out_tls, bool allow_tls) {
    char cur[256];
    safe_strcpy(cur,url,sizeof(cur));
    for (int r=0;r<3;r++) {
        char host[128], path[128];
        bool is_tls=false;
        if (!parse_url(cur,host,sizeof(host),path,sizeof(path),&is_tls)) {
            Log_Line("[URL] parse falhou.\n");
            return -1;
        }
        if (!allow_tls && is_tls) is_tls=false;

        Log_Line("[HOP] ");
        Log_Line(host);
        Log_Line(path);
        Log_Line(is_tls?" (TLS)\n":" (HTTP)\n");
        Flush_Grafico_Janela();

        int total = net_fetch(host,path,is_tls);
        if (total<=0) return total;

        int st = http_status_of(g_rx);
        Log_Num("[HTTP] status=",st);

        if (st==301||st==302||st==307) {
            const char* loc = local_strstr(g_rx,"Location:");
            if (!loc) loc = local_strstr(g_rx,"location:");
            if (loc) {
                loc += 9; while (*loc==' ') loc++;
                char nu[192]; size_t k=0;
                while (*loc&&*loc!='\r'&&*loc!='\n'&&k<sizeof(nu)-1) nu[k++]=*loc++;
                nu[k]='\0';
                Log_Line("[REDIR] -> ");
                Log_Line(nu);
                Log_Line("\n");
                if (!allow_tls && starts_with_ci(nu,"https://")) {
                    char t[192];
                    safe_strcpy(t,"http://",sizeof(t));
                    safe_strcat(t,nu+8,sizeof(t),7);
                    safe_strcpy(nu,t,sizeof(nu));
                }
                if (starts_with_ci(nu,"http://")||starts_with_ci(nu,"https://")) {
                    safe_strcpy(cur,nu,sizeof(cur));
                } else {
                    char tmp[256];
                    safe_strcpy(tmp,is_tls?"https://":"http://",sizeof(tmp));
                    size_t tl = safe_strcat(tmp,host,sizeof(tmp),strlen(tmp));
                    if (nu[0]!='/') tl=safe_strcat(tmp,"/",sizeof(tmp),tl);
                    safe_strcat(tmp,nu,sizeof(tmp),tl);
                    safe_strcpy(cur,tmp,sizeof(cur));
                }
                Flush_Grafico_Janela();
                continue;
            }
        }
        if (out_host) safe_strcpy(out_host,host,hmax);
        if (out_tls) *out_tls=is_tls;
        return total;
    }
    Log_Line("[REDIR] demasiados saltos.\n");
    return -1;
}

/* ============================================================================
   [8] PARSER HTML — original intacto
============================================================================ */

static void flush_cur(WebDoc* doc, char* cur, int* len, uint8_t style, int link_id) {
    while (*len>0 && cur[*len-1]==' ') (*len)--;
    if (*len>0) {
        cur[*len]='\0';
        webdoc_add_line(doc,cur,style,link_id,-1);
    }
    *len=0; cur[0]='\0';
}

static void html_to_webdoc(const char* html, WebDoc* doc) {
    static char cur[160];
    int len=0;
    const char* p = html;

    bool in_script=false,in_style=false,in_title=false,in_svg=false;
    bool in_link=false,in_heading=false;
    int link_id=-1;
    char pend[4]; int npend=0;

    while (*p || npend>0) {
        if (npend>0) {
            char cb=pend[0];
            for (int i=0;i<npend-1;i++) pend[i]=pend[i+1];
            npend--;
            if (len<140) cur[len++]=cb;
            else flush_cur(doc,cur,&len,
                           in_link?WEB_STYLE_LINK:
                           (in_heading?WEB_STYLE_TITLE:WEB_STYLE_TEXT),link_id);
            continue;
        }
        if (*p=='<') {
            if (p[1]=='!'&&p[2]=='-'&&p[3]=='-') {
                const char* e = local_strstr(p,"-->");
                p = e ? (e+3) : (p+4);
                continue;
            }
            if (starts_with_ci(p,"<script")) in_script=true;
            else if (starts_with_ci(p,"</script")) in_script=false;
            else if (starts_with_ci(p,"<style")) in_style=true;
            else if (starts_with_ci(p,"</style")) in_style=false;
            else if (starts_with_ci(p,"<title")) in_title=true;
            else if (starts_with_ci(p,"</title")) in_title=false;
            else if (starts_with_ci(p,"<svg")) in_svg=true;
            else if (starts_with_ci(p,"</svg")) in_svg=false;

            else if (!in_script&&!in_style&&!in_title&&!in_svg) {
                uint8_t st = in_link?WEB_STYLE_LINK:
                             (in_heading?WEB_STYLE_TITLE:WEB_STYLE_TEXT);
                if (starts_with_ci(p,"<br")||starts_with_ci(p,"<p")||
                    starts_with_ci(p,"</p")||starts_with_ci(p,"</div")||
                    starts_with_ci(p,"<li")||starts_with_ci(p,"<tr")) {
                    flush_cur(doc,cur,&len,st,link_id);
                }
                else if (starts_with_ci(p,"<h1")||starts_with_ci(p,"<h2")||
                         starts_with_ci(p,"<h3")) {
                    flush_cur(doc,cur,&len,st,link_id);
                    in_heading=true;
                }
                else if (starts_with_ci(p,"</h1")||starts_with_ci(p,"</h2")||
                         starts_with_ci(p,"</h3")) {
                    flush_cur(doc,cur,&len,WEB_STYLE_TITLE,-1);
                    in_heading=false;
                }
                else if (starts_with_ci(p,"<a")) {
                    flush_cur(doc,cur,&len,st,link_id);
                    const char* gt=p;
                    while (*gt&&*gt!='>') gt++;
                    const char* h = local_strstr(p,"href=");
                    if (h&&h<gt&&doc->kc<64) {
                        h+=5; char q=0;
                        if (*h=='"'||*h=='\'') { q=*h; h++; }
                        char href[160]; int i=0;
                        while (*h&&*h!='>'&&i<159) {
                            if (q&&*h==q) break;
                            if (!q&&(*h==' '||*h=='\t')) break;
                            href[i++]=*h++;
                        }
                        href[i]='\0';
                        if (i>0) {
                            link_id=webdoc_add_link(doc,href);
                            in_link=(link_id>=0);
                        }
                    }
                }
                else if (starts_with_ci(p,"</a")) {
                    flush_cur(doc,cur,&len,WEB_STYLE_LINK,link_id);
                    in_link=false; link_id=-1;
                }
                else if (starts_with_ci(p,"<img")) {
                    flush_cur(doc,cur,&len,st,link_id);
                    const char* gt=p;
                    while (*gt&&*gt!='>') gt++;
                    const char* s = local_strstr(p,"src=");
                    if (s&&s<gt&&doc->ic<8) {
                        s+=4; char q=0;
                        if (*s=='"'||*s=='\'') { q=*s; s++; }
                        char src[160]; int i=0;
                        while (*s&&*s!='>'&&i<159) {
                            if (q&&*s==q) break;
                            src[i++]=*s++;
                        }
                        src[i]='\0';
                        if (i>0) {
                            int slot=webdoc_add_image(doc,src);
                            if (slot>=0) {
                                char tmp[180];
                                safe_strcpy(tmp,"[IMG] ",sizeof(tmp));
                                safe_strcat(tmp,src,sizeof(tmp),strlen(tmp));
                                webdoc_add_line(doc,tmp,WEB_STYLE_IMG,-1,slot);
                            }
                        }
                    }
                }
            }
            while (*p&&*p!='>') p++;
            if (*p=='>') p++;
            continue;
        }

        if (in_script||in_style||in_title||in_svg) { p++; continue; }

        char c=0;
        if (*p=='&') {
            if      (starts_with_ci(p,"&amp;"))   { c='&'; p+=5; }
            else if (starts_with_ci(p,"&lt;"))    { c='<'; p+=4; }
            else if (starts_with_ci(p,"&gt;"))    { c='>'; p+=4; }
            else if (starts_with_ci(p,"&quot;"))  { c='"'; p+=6; }
            else if (starts_with_ci(p,"&#39;"))   { c='\''; p+=5; }
            else if (starts_with_ci(p,"&nbsp;"))  { c=' '; p+=6; }
            else if (starts_with_ci(p,"&ccedil;")){ c=(char)0x87; p+=8; }
            else if (starts_with_ci(p,"&Ccedil;")){ c=(char)0x80; p+=8; }
            else if (starts_with_ci(p,"&aacute;")){ c=(char)0xA0; p+=8; }
            else if (starts_with_ci(p,"&eacute;")){ c=(char)0x82; p+=8; }
            else if (starts_with_ci(p,"&iacute;")){ c=(char)0xA1; p+=8; }
            else if (starts_with_ci(p,"&oacute;")){ c=(char)0xA2; p+=8; }
            else if (starts_with_ci(p,"&uacute;")){ c=(char)0xA3; p+=8; }
            else if (starts_with_ci(p,"&Aacute;")){ c=(char)0xC1; p+=8; }
            else if (starts_with_ci(p,"&Eacute;")){ c=(char)0x90; p+=8; }
            else if (starts_with_ci(p,"&Iacute;")){ c=(char)0xCD; p+=8; }
            else if (starts_with_ci(p,"&Oacute;")){ c=(char)0xD3; p+=8; }
            else if (starts_with_ci(p,"&Uacute;")){ c=(char)0xDA; p+=8; }
            else if (starts_with_ci(p,"&atilde;")){ c=(char)0xE3; p+=8; }
            else if (starts_with_ci(p,"&otilde;")){ c=(char)0xF5; p+=8; }
            else if (starts_with_ci(p,"&Atilde;")){ c=(char)0xC3; p+=8; }
            else if (starts_with_ci(p,"&Otilde;")){ c=(char)0xD5; p+=8; }
            else if (starts_with_ci(p,"&acirc;")) { c=(char)0x83; p+=7; }
            else if (starts_with_ci(p,"&ecirc;")) { c=(char)0x88; p+=7; }
            else if (starts_with_ci(p,"&ocirc;")) { c=(char)0x93; p+=7; }
            else if (starts_with_ci(p,"&agrave;")){ c=(char)0x85; p+=8; }
            else if (starts_with_ci(p,"&uuml;"))  { c=(char)0x81; p+=6; }
            else if (starts_with_ci(p,"&Uuml;"))  { c=(char)0x9A; p+=6; }
            else if (starts_with_ci(p,"&ntilde;")){ c=(char)0xA4; p+=8; }
            else if (starts_with_ci(p,"&Ntilde;")){ c=(char)0xA5; p+=8; }
            else if (starts_with_ci(p,"&euml;"))  { c=(char)0x89; p+=6; }
            else if (starts_with_ci(p,"&iuml;"))  { c=(char)0x8B; p+=6; }
            else if (starts_with_ci(p,"&auml;"))  { c=(char)0x84; p+=6; }
            else if (starts_with_ci(p,"&ouml;"))  { c=(char)0x94; p+=6; }
            else if (starts_with_ci(p,"&copy;"))  { c=(char)0xA9; p+=6; }
            else if (starts_with_ci(p,"&reg;"))   { pend[0]='R';pend[1]=')';npend=2;c='(';p+=5; }
            else if (starts_with_ci(p,"&deg;"))   { c='o'; p+=5; }
            else if (starts_with_ci(p,"&plusmn;")){ pend[0]='-';pend[1]='/';npend=2;c='+';p+=8; }
            else if (starts_with_ci(p,"&sup2;"))  { c='2'; p+=6; }
            else if (starts_with_ci(p,"&sup3;"))  { c='3'; p+=6; }
            else if (starts_with_ci(p,"&micro;")) { c='u'; p+=7; }
            else if (starts_with_ci(p,"&mdash;")) { pend[0]='-';npend=1;c='-';p+=7; }
            else if (starts_with_ci(p,"&ndash;")) { c='-'; p+=7; }
            else if (starts_with_ci(p,"&hellip;")){ pend[0]='.';pend[1]='.';npend=2;c='.';p+=8; }
            else if (starts_with_ci(p,"&ldquo;")) { c='"'; p+=7; }
            else if (starts_with_ci(p,"&rdquo;")) { c='"'; p+=7; }
            else if (starts_with_ci(p,"&lsquo;")) { c='\''; p+=7; }
            else if (starts_with_ci(p,"&rsquo;")) { c='\''; p+=7; }
            else if (starts_with_ci(p,"&bull;"))  { c='*'; p+=6; }
            else if (starts_with_ci(p,"&trade;")) { c='T'; p+=7; }
            else if (starts_with_ci(p,"&euro;"))  { c='E'; p+=6; }
            else if (starts_with_ci(p,"&iexcl;")) { c='!'; p+=7; }
            else if (starts_with_ci(p,"&iquest;")){ c='?'; p+=8; }
            else if (p[1]=='#') {
                int hex=(p[2]=='x'||p[2]=='X');
                const char* q=p+2+(hex?1:0);
                int v=0;
                while (*q&&*q!=';') {
                    int d;
                    if (*q>='0'&&*q<='9') d=*q-'0';
                    else if (hex&&*q>='a'&&*q<='f') d=10+*q-'a';
                    else if (hex&&*q>='A'&&*q<='F') d=10+*q-'A';
                    else break;
                    v=v*(hex?16:10)+d;
                    q++;
                }
                if (*q==';') q++;
                p=q;
                c=(char)pack_cp((uint32_t)v);
            }
            else { c='&'; p++; }
        } else {
            unsigned char ub=(unsigned char)*p;
            if (ub<0x80) c=*p++;
            else {
                uint32_t cp;
                if (ub>=0xC2&&ub<=0xDF&&((unsigned char)p[1]&0xC0)==0x80) {
                    cp=((uint32_t)(ub&0x1F)<<6)|(p[1]&0x3F);
                    p+=2;
                } else if (ub>=0xE0&&ub<=0xEF&&
                           ((unsigned char)p[1]&0xC0)==0x80&&
                           ((unsigned char)p[2]&0xC0)==0x80) {
                    cp=((uint32_t)(ub&0x0F)<<12)|
                       ((uint32_t)(p[1]&0x3F)<<6)|(p[2]&0x3F);
                    p+=3;
                } else { cp=ub; p+=1; }
                c=(char)pack_cp(cp);
            }
        }
        if (c=='\n'||c=='\r'||c=='\t') c=' ';
        if (c==' '&&(len==0||cur[len-1]==' ')) continue;
        cur[len++]=c;
        if (len>=140) {
            uint8_t st = in_link?WEB_STYLE_LINK:
                         (in_heading?WEB_STYLE_TITLE:WEB_STYLE_TEXT);
            flush_cur(doc,cur,&len,st,link_id);
        }
    }
    flush_cur(doc,cur,&len,
              in_link?WEB_STYLE_LINK:
              (in_heading?WEB_STYLE_TITLE:WEB_STYLE_TEXT),link_id);
    webdoc_finalize(doc);
}

/* ============================================================================
   [9] IMAGENS
============================================================================ */

static int try_load_images(WebDoc* doc) {
    int loaded=0;
    for (int i=0;i<doc->ic&&loaded<3;i++) {
        WebImgSlot* sl=&doc->imgs[i];
        char full[256];
        resolve_url(sl->url,full,sizeof(full));

        if (local_strstr(full,".svg")||local_strstr(full,".webp")||
            local_strstr(full,".ico")||local_strstr(full,".jpg")||
            local_strstr(full,".jpeg")) continue;

        Log_Line("[IMG] ");
        Log_Line(full);
        Log_Line("\n");
        Flush_Grafico_Janela();

        char ihost[128]; bool itls=false;
        int total = fetch_any(full,ihost,sizeof(ihost),&itls,true);
        if (total<=0) continue;

        const char* hdr = find_http_body(g_rx);
        char* body = hdr ? (char*)hdr : g_rx;
        int blen = total-(int)(body-g_rx);
        if (blen<0) blen=0;

        int hlen = hdr ? (int)(hdr-g_rx) : total;
        char sv = g_rx[hlen];
        g_rx[hlen]='\0';
        bool chk = (local_strstr(g_rx,"chunked")!=NULL);
        g_rx[hlen]=sv;

        if (chk) blen=http_dechunk_inplace(body,blen);
        if (blen<8) continue;

        uint32_t* px=NULL; int w=0,h=0;
        int rc = webimg_decode((uint8_t*)body,blen,&px,&w,&h);
        if (rc!=0||!px||w<=0||h<=0||w*h>256*256) {
            Log_Num("[IMG] decode rc=",rc);
            if (px) free(px);
            continue;
        }
        sl->px=px; sl->w=w; sl->h=h; sl->loaded=true;
        loaded++;
        Log_Num("[IMG] ok largura=",w);
    }
    for (int i=0;i<doc->lc;i++) {
        WebLine* ln=&doc->lines[i];
        if (ln->style==WEB_STYLE_IMG&&
            ln->img_slot>=0&&ln->img_slot<doc->ic&&
            !doc->imgs[ln->img_slot].loaded)
            ln->style=WEB_STYLE_TEXT;
    }
    return loaded;
}

/* ============================================================================
   [10] NAVEGACAO
============================================================================ */

static void history_push(const char* url) {
    if (g_history_top<MAX_HISTORY) {
        safe_strcpy(g_history[g_history_top],url,192);
        g_history_top++;
    } else {
        for (int i=0;i<MAX_HISTORY-1;i++)
            safe_strcpy(g_history[i],g_history[i+1],192);
        safe_strcpy(g_history[MAX_HISTORY-1],url,192);
    }
}

static void free_doc(void) {
    if (!g_doc) return;
    for (int i=0;i<g_doc->ic;i++)
        if (g_doc->imgs[i].px) free(g_doc->imgs[i].px);
    webdoc_destroy(g_doc);
    g_doc=NULL;
}

static void load_url(const char* url_in) {
    g_cancelar=false;
    GUI_WebPage_Clear(WebPage);
    free_doc();

    char target[256];
    if (!starts_with_ci(url_in,"http://")&&!starts_with_ci(url_in,"https://")) {
        safe_strcpy(target,"http://",sizeof(target));
        safe_strcat(target,url_in,sizeof(target),7);
    } else safe_strcpy(target,url_in,sizeof(target));

    Label_SetText(LblStatus,"Conectando...");
    GUI_Memo_Clear(LogMemo);
    Log_Line("\n===== NAVEGACAO =====\n");
    Log_Line("URL: ");
    Log_Line(target);
    Log_Line("\n");
    g_t_marca=agora_ms();
    Flush_Grafico_Janela();

    if (!g_net_ready) {
        g_net_ready=net_bootstrap();
        if (!g_net_ready) { Label_SetText(LblStatus,"Erro de rede"); return; }
    }

    char host[128];
    bool final_tls=false;
    int total = fetch_any(target,host,sizeof(host),&final_tls,true);

    if (total<=0 && starts_with_ci(target,"https://")) {
        Log_Line("[FALLBACK] TLS falhou. Tentando HTTP...\n");
        Flush_Grafico_Janela();
        char fb[256];
        safe_strcpy(fb,"http://",sizeof(fb));
        safe_strcat(fb,target+8,sizeof(fb),7);
        safe_strcpy(target,fb,sizeof(target));
        GUI_Edit_SetText(EditURL,target);
        total = fetch_any(target,host,sizeof(host),&final_tls,false);
    }

    if (total<=0) {
        Label_SetText(LblStatus,"Erro de conexao");
        Log_Num("[ERRO] fetch rc=",total);
        Flush_Grafico_Janela();
        return;
    }

    int status = http_status_of(g_rx);
    Log_Num("[PARSE] status lido=",status);

    safe_strcpy(g_host,final_tls?"https://":"http://",sizeof(g_host));
    safe_strcat(g_host,host,sizeof(g_host),strlen(g_host));

    const char* hdr_end = find_http_body(g_rx);
    char* body = hdr_end ? (char*)hdr_end : g_rx;
    int body_len = total-(int)(body-g_rx);
    if (body_len<0) body_len=0;

    int hdr_len = hdr_end ? (int)(hdr_end-g_rx) : total;
    Log_Num("[PARSE] hdr_len=",hdr_len);
    Log_Num("[PARSE] body_len=",body_len);

    char saved = g_rx[hdr_len];
    g_rx[hdr_len]='\0';
    bool chunked = (local_strstr(g_rx,"chunked")!=NULL);
    g_rx[hdr_len]=saved;
    Log_Line(chunked?"[PARSE] chunked SIM\n":"[PARSE] chunked NAO\n");

    if (chunked) {
        body_len=http_dechunk_inplace(body,body_len);
        Log_Num("[PARSE] dechunked=",body_len);
    }

    static char* body_copy=NULL;
    if (body_copy) { free(body_copy); body_copy=NULL; }
    body_copy=(char*)malloc(body_len>0?body_len+1:1);
    if (body_copy) {
        for (int i=0;i<body_len;i++) body_copy[i]=body[i];
        body_copy[body_len]='\0';
        g_body=body_copy;
    } else g_body=NULL;
    g_body_len=body_len;

    g_doc=webdoc_create();
    if (g_doc) {
        html_to_webdoc(g_body?g_body:"",g_doc);
        Log_Num("[PARSE] linhas=",g_doc->lc);
        Log_Num("[PARSE] links=",g_doc->kc);
        Log_Num("[PARSE] imgs pedidas=",g_doc->ic);
        Flush_Grafico_Janela();

        int imgs = try_load_images(g_doc);
        GUI_WebPage_SetDoc(WebPage,g_doc);

        char st[110],n1[8],n2[8];
        IntToStr(status,st);
        strcat(st,final_tls?" OK (HTTPS/TLS) | ":" OK (HTTP) | ");
        IntToStr(g_doc->kc,n1); strcat(st,n1); strcat(st," links | ");
        IntToStr(imgs,n2);      strcat(st,n2); strcat(st," imgs");
        Label_SetText(LblStatus,st);
        Log_Line("[OK] Pagina carregada.\n");
    }
    Flush_Grafico_Janela();
}

/* ============================================================================
   [11] ACCOES
============================================================================ */

void OnPageNavigate(void* sender, const char* url) {
    (void)sender;
    if (!url||url[0]=='\0') return;
    char full[256];
    resolve_url(url,full,sizeof(full));
    Log_Line("[CLICK] ");
    Log_Line(url);
    Log_Line(" -> ");
    Log_Line(full);
    Log_Line("\n");
    GUI_Edit_SetText(EditURL,full);
    history_push(full);
    load_url(full);
}

void OnBtnGoClick(void* s) {
    (void)s;
    char url[192];
    safe_strcpy(url,GUI_Edit_GetText(EditURL),sizeof(url));
    if (url[0]=='\0') safe_strcpy(url,"http://www.google.com/",sizeof(url));
    GUI_Edit_SetText(EditURL,url);
    history_push(url);
    load_url(url);
}

void OnBtnBackClick(void* s) {
    (void)s;
    if (g_history_top>1) {
        g_history_top--;
        char prev[192];
        safe_strcpy(prev,g_history[g_history_top-1],192);
        GUI_Edit_SetText(EditURL,prev);
        load_url(prev);
    }
}

void OnBtnRefreshClick(void* s) {
    (void)s;
    char url[192];
    safe_strcpy(url,GUI_Edit_GetText(EditURL),sizeof(url));
    if (url[0]!='\0') load_url(url);
}

void OnBtnSaveClick(void* s) {
    (void)s;
    if (!g_body||g_body_len<=0) {
        Label_SetText(LblStatus,"Nada para salvar.");
        return;
    }
    int rc = sys_fat_write(FILE_HTML,(void*)g_body,(uint32_t)g_body_len);
    Log_Num("[SAVE] HTML bytes=",g_body_len);
    Log_Num("[SAVE] rc=",rc);
    Label_SetText(LblStatus,rc==0?"Salvo C:/PAGINA.HTM":"ERRO ao salvar.");
    Flush_Grafico_Janela();
}

void OnBtnDumpClick(void* s) {
    (void)s;
    if (g_logbuf_len<=0) { Label_SetText(LblStatus,"Log vazio."); return; }
    int rc = sys_fat_write(FILE_LOG,(void*)g_logbuf,(uint32_t)g_logbuf_len);
    char m[110],n[16];
    if (rc==0) {
        safe_strcpy(m,"Log C:/BROWSER.TXT (",sizeof(m));
        IntToStr(g_logbuf_len,n);
        safe_strcat(m,n,sizeof(m),strlen(m));
        safe_strcat(m," B)",sizeof(m),strlen(m));
    } else {
        safe_strcpy(m,"ERRO log rc=",sizeof(m));
        IntToStr(rc,n);
        safe_strcat(m,n,sizeof(m),strlen(m));
    }
    Label_SetText(LblStatus,m);
    Flush_Grafico_Janela();
}

/* [6] grava o buffer cru, sem parse — para analise byte a byte */
void OnBtnRawClick(void* s) {
    (void)s;
    if (g_rx_len<=0) { Label_SetText(LblStatus,"Buffer vazio."); return; }
    int rc = sys_fat_write(FILE_RAW,(void*)g_rx,(uint32_t)g_rx_len);
    Log_Num("[RAW] bytes=",g_rx_len);
    Log_Num("[RAW] rc=",rc);
    Label_SetText(LblStatus,rc==0?"Salvo C:/BRRAW.BIN":"ERRO ao salvar raw.");
    Flush_Grafico_Janela();
}

void OnBtnStopClick(void* s) {
    (void)s;
    g_cancelar=true;
    Label_SetText(LblStatus,"A cancelar...");
    Log_Line("[USER] PARAR.\n");
    Flush_Grafico_Janela();
}

static void Alternar_Log(void) {
    g_log_visivel=!g_log_visivel;
    if (BtnLog&&BtnLog->KernelHandle)
        gui_set_prop((void*)BtnLog->KernelHandle,PROP_CAPTION,
                     (uintptr_t)(g_log_visivel?"OCULTAR LOG":"VER LOG"));
    Aplicar_Layout();
    if (g_doc&&g_body&&g_body_len>0) {
        GUI_WebPage_Clear(WebPage);
        free_doc();
        g_doc=webdoc_create();
        if (g_doc) {
            html_to_webdoc(g_body,g_doc);
            try_load_images(g_doc);
            GUI_WebPage_SetDoc(WebPage,g_doc);
        }
    }
}

void OnBtnLogClick(void* s) {
    (void)s;
    Alternar_Log();
    Flush_Grafico_Janela();
}

/* ============================================================================
   [12] LAYOUT, JANELA E MAIN
============================================================================ */

static void Aplicar_Layout(void) {
    int pw = winWidth-MX*2;
    int ph = g_log_visivel ? PAGE_H_LOG : PAGE_H_FULL;

    if (WebPage&&WebPage->KernelHandle) {
        WebPage->Width=pw; WebPage->Height=ph;
        gui_set_prop((void*)WebPage->KernelHandle,PROP_WIDTH,pw);
        gui_set_prop((void*)WebPage->KernelHandle,PROP_HEIGHT,ph);
    }
    if (LogMemo&&LogMemo->KernelHandle) {
        gui_set_prop((void*)LogMemo->KernelHandle,PROP_VISIBLE,g_log_visivel?1:0);
        if (g_log_visivel) {
            int ly = LY_PAGE+ph+6;
            LogMemo->Left=MX; LogMemo->Top=ly;
            LogMemo->Width=pw; LogMemo->Height=LOG_H;
            gui_set_prop((void*)LogMemo->KernelHandle,PROP_LEFT,MX);
            gui_set_prop((void*)LogMemo->KernelHandle,PROP_TOP,ly);
            gui_set_prop((void*)LogMemo->KernelHandle,PROP_WIDTH,pw);
            gui_set_prop((void*)LogMemo->KernelHandle,PROP_HEIGHT,LOG_H);
        }
    }
    webdoc_set_wrap((pw-28)/8);
}

void Flush_Grafico_Janela(void) {
    if (my_app_slot<0||!MyApp.MainWindow) return;
    gui_draw_form((TForm*)MyApp.MainWindow);
    gui_render_form((TForm*)MyApp.MainWindow);
    OS_IPC_FlipBuffers(my_app_slot,winWidth,winHeight);
}

static void Tratar_Fechamento_Software(void) {
    if (my_app_slot<0) return;
    g_cancelar=true;
    if (MyApp.MainWindow) gui_set_prop(MyApp.MainWindow,PROP_VISIBLE,0);
    uint32_t* b0=(uint32_t*)(uintptr_t)IPC_WINDOW_LIST[my_app_slot].buffer_ptr_0;
    uint32_t* b1=(uint32_t*)(uintptr_t)IPC_WINDOW_LIST[my_app_slot].buffer_ptr_1;
    if (b0) memset(b0,0,winWidth*winHeight*4);
    if (b1) memset(b1,0,winWidth*winHeight*4);
    IPC_WINDOW_LIST[my_app_slot].is_active=0;
    sys_sleep(50);
}

static char Obter_Tecla_Entrada(void) {
    if (my_app_slot<0) return 0;
    AppWindowInfoExtended* e=(AppWindowInfoExtended*)&IPC_WINDOW_LIST[my_app_slot];
    if (e->tem_evento_teclado==1) {
        char k=(char)e->fila_teclado_virtual;
        e->tem_evento_teclado=0;
        return k;
    }
    return 0;
}

#define N_BTNS 8
static TGUIControl* Todos[N_BTNS];

static void Buttons_Release(void) {
    for (int i=0;i<N_BTNS;i++)
        if (Todos[i]&&Todos[i]->KernelHandle)
            gui_set_prop((void*)Todos[i]->KernelHandle,PROP_STATE,0);
}

static void Criar_Layout(void) {
    EditURL = GUI_CreateEdit(&MyApp,MX,LY_URL,winWidth-MX*2-90,URL_H,
                             "http://www.google.com/",NULL);
    BtnGo = GUI_CreateButton(&MyApp,winWidth-MX-80,LY_URL,80,URL_H,"IR",OnBtnGoClick);

    int bx=MX;
    BtnBack    = GUI_CreateButton(&MyApp,bx,LY_BTNS,72, BTN_H,"VOLTAR",   OnBtnBackClick);    bx+=78;
    BtnRefresh = GUI_CreateButton(&MyApp,bx,LY_BTNS,92, BTN_H,"ATUALIZAR",OnBtnRefreshClick); bx+=98;
    BtnStop    = GUI_CreateButton(&MyApp,bx,LY_BTNS,62, BTN_H,"PARAR",    OnBtnStopClick);    bx+=68;
    BtnSave    = GUI_CreateButton(&MyApp,bx,LY_BTNS,72, BTN_H,"SALVAR",   OnBtnSaveClick);    bx+=78;
    BtnRaw     = GUI_CreateButton(&MyApp,bx,LY_BTNS,82, BTN_H,"SALVAR RAW",OnBtnRawClick);    bx+=88;
    BtnDump    = GUI_CreateButton(&MyApp,bx,LY_BTNS,100,BTN_H,"SALVAR LOG",OnBtnDumpClick);   bx+=106;
    BtnLog     = GUI_CreateButton(&MyApp,bx,LY_BTNS,110,BTN_H,"OCULTAR LOG",OnBtnLogClick);

    LblStatus = GUI_CreateLabel(&MyApp,bx+124,LY_BTNS+8,"Pronto.");

    WebPage = GUI_CreateWebPage(&MyApp,MX,LY_PAGE,winWidth-MX*2,
                                PAGE_H_LOG,OnPageNavigate);
    LogMemo = GUI_CreateMemo(&MyApp,MX,LY_PAGE+PAGE_H_LOG+6,winWidth-MX*2,LOG_H);
    if (LogMemo&&LogMemo->KernelHandle)
        gui_set_prop((void*)LogMemo->KernelHandle,PROP_COLOR,0xFFFFFF);

    Todos[0]=BtnGo;   Todos[1]=BtnBack; Todos[2]=BtnRefresh; Todos[3]=BtnStop;
    Todos[4]=BtnSave; Todos[5]=BtnRaw;  Todos[6]=BtnDump;    Todos[7]=BtnLog;

    Log_Line("=== Browser v7.2 ===\n");
    Log_Line("Janela grande, logica de rede ANTIGA.\n");
    Log_Line("SALVAR LOG -> C:/BROWSER.TXT\n");
    Log_Line("SALVAR RAW -> C:/BRRAW.BIN (bytes crus)\n");
}

int main(int argc, char* argv[]) {
    (void)argc; (void)argv;
    graphics_init_app(winWidth,winHeight);
    wm_init();
    my_app_slot = OS_IPC_RegisterApp("LBF Browser",winWidth,winHeight);
    if (my_app_slot==-1) return -1;
    graphics_set_slot(my_app_slot);
    GUI_InitApplication(&MyApp,my_app_slot,APP_TITLE,winWidth,winHeight);
    if (MyApp.MainWindow) gui_set_prop(MyApp.MainWindow,PROP_COLOR,0xC0C0C0);

    Criar_Layout();
    Aplicar_Layout();
    Flush_Grafico_Janela();

    g_focused_control=(void*)EditURL;
    ultimo_controle_focado=(void*)EditURL;
    gui_set_prop(EditURL,PROP_SET_FOCUS,1);

    while (1) {
        if (IPC_WINDOW_LIST[my_app_slot].is_active==0) {
            Tratar_Fechamento_Software();
            break;
        }

        bool focado = (IPC_CONTROL->active_focus_slot==my_app_slot);
        if (focado!=ultimo_estado_foco) {
            ultimo_estado_foco=focado;
            if (MyApp.MainWindow)
                ((TForm*)MyApp.MainWindow)->ActiveFocus=focado;
            Flush_Grafico_Janela();
        }
        if (g_focused_control!=NULL) ultimo_controle_focado=g_focused_control;
        else if (ultimo_controle_focado!=NULL) {
            g_focused_control=ultimo_controle_focado;
            gui_set_prop((TGUIControl*)ultimo_controle_focado,PROP_SET_FOCUS,1);
        }

        char key = Obter_Tecla_Entrada();
        if (key!=0) {
            GUI_ProcessKeyboard(&MyApp,key);
            Flush_Grafico_Janela();
        }

        /* ROTEO ORIGINAL: debounce simples */
        if (IPC_WINDOW_LIST[my_app_slot].has_click_event==1) {
            IPC_WINDOW_LIST[my_app_slot].has_click_event=0;
            click_quiet=0;

            int rx = IPC_WINDOW_LIST[my_app_slot].local_click_x;
            int ry = IPC_WINDOW_LIST[my_app_slot].local_click_y;
            ultimo_x=rx; ultimo_y=ry;

            if (Clique_Em_Texto(rx,ry)) {
                mouse_down=1;
                mouse_hold_timer=0;
                events_process_mouse(rx,ry,1,0);
                if (GUI_ProcessMouseClick(&MyApp,rx,ry)) {
                    Flush_Grafico_Janela();
                    if (g_focused_control!=NULL)
                        ultimo_controle_focado=g_focused_control;
                }
            }
            else if (mouse_hold_timer==0) {
                mouse_hold_timer=2;
                mouse_down=1;
                for (int i=0;i<N_BTNS;i++)
                    if (Todos[i]&&dentro(Todos[i],rx,ry)) {
                        gui_set_prop((void*)Todos[i]->KernelHandle,PROP_STATE,2);
                        break;
                    }
                events_process_mouse(rx,ry,1,0);
                if (GUI_ProcessMouseClick(&MyApp,rx,ry)) {
                    Flush_Grafico_Janela();
                    if (g_focused_control!=NULL)
                        ultimo_controle_focado=g_focused_control;
                }
            }
        } else {
            if (click_quiet<3) click_quiet++;
        }

        if (mouse_hold_timer>0) {
            mouse_hold_timer--;
            if (mouse_hold_timer==0) { Buttons_Release(); Flush_Grafico_Janela(); }
        }

        if (click_quiet>=3 && mouse_down) {
            events_process_mouse(ultimo_x,ultimo_y,0,0);
            GUI_MouseRelease(&MyApp);
            mouse_down=0;
            Flush_Grafico_Janela();
        }
        sys_sleep(focado?16:32);
    }
    free_doc();
    sys_exit();
    return 0;
}
