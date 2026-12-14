/* ============================================================================
   GERENCIADOR DE ARQUIVOS v6.3 - LBF-OS64BITS
   Estilo Windows 95 Explorer
   
   ---------------------------------------------------------------------------
   CORRECCAO v6.3 — PADRAO DE PRESSAO
   
   A v6.2 tinha bloqueio de area e portao unico, mas faltava detectar o
   REENVIO do Explorer. Enquanto o botao esta down, has_click_event chega
   a cada frame. Cada reenvio chamava Menu_TratarClique outra vez:
     frame 1: abre o menu
     frame 2: o rato ja esta sobre um item -> executa-o
     e o Motor_Cancelar_Estado enviava release que disparava o botao
     por baixo.
   
   Tres correccoes:
   
   [1] g_press_ativa. true desde o primeiro clique ate ao release.
       Enquanto activa, os reenvios sao IGNORADOS para accoes; so os
       arrastos legitimos (thumb da arvore, campos de texto) continuam.
   
   [2] Motor_Cancelar_Estado NAO envia events_process_mouse. Esse envio
       era o que accionava o controlo por baixo do menu.
   
   [3] g_clique_nosso decidido no primeiro clique e mantido ate ao
       release. O release consulta-o antes de enviar qualquer evento.
   
   Os mecanismos da v6.2 (bloqueio de area, eco, portao unico) ficam
   como defesa adicional — nao fazem mal e cobrem casos limite.
   
   ---------------------------------------------------------------------------
   NUCLEO DE FILESYSTEM — INTOCADO
     NAVEGAR: set_drive -> bind -> chdir("/") -> chdir(comp) relativos
     OPERAR:  syscall com caminho COMPLETO, o kernel resolve a unidade
============================================================================ */

#include "sdk/libgui.h"
#include "../system/graphics.h"
#include "../gui/wm.h"
#include "../system/string.h"
#include "../system/sysutils.h"
#include "../system/liblib.h"
#include "components/TOS_IPC.h"

void gui_draw_form(TForm* form);
void gui_render_form(TForm* form);
extern void events_process_mouse(int x, int y, int pressed, int button);
extern int64_t sys_gui_get_prop(void* handle, int prop);

/* ============================================================================
   [1] CONFIGURACAO E LAYOUT
============================================================================ */

#define APP_TITLE  "Gerenciador de Arquivos v6.3"

#define WIN_W      880
#define WIN_H      660

#define ATTR_DIR   0x10
#define PATH_CAP   256
#define KEY_UP     17
#define KEY_DOWN   18
#define KEY_LEFT   19
#define KEY_RIGHT  20
#define KEY_PGUP   23
#define KEY_PGDN   24
#define KEY_F5     133
#define KEY_DEL    127
#define MOUSE_QUIET_RELEASE 3

#define DBLCLICK_MS      600
#define TICKS_PARA_MS(t) (t)

#define MENU_TOGGLE_MS   220
#define MENU_BLOQUEIO_FRAMES 14

#define LY_MENU     28
#define MENU_H      20
#define LY_TOOLBAR  50
#define TOOLBAR_H   28
#define LY_ADDR     84
#define ADDR_H      24
#define LY_CONTENT  116
#define CONTENT_H   400
#define LY_ACTION   524
#define LY_BTNS     552
#define LY_EXEC     584
#define LY_STATUS   616

#define MX          8
#define TREE_W      200
#define SPLIT_X     (MX + TREE_W + 6)
#define FILES_X     (SPLIT_X + 4)
#define FILES_W     (WIN_W - FILES_X - MX)

#define IC_SIZE     32
#define IC_CELL_W   86
#define IC_CELL_H   56
#define IC_COLS     (FILES_W / IC_CELL_W)

#define N_MENUS     5
#define MENU_ITEM_H 22
#define MENU_W      180

#define HIST_CAP    32
#define TREE_MAX    128
#define TREE_INDENT 14
#define TREE_LINE_H 18

int my_app_slot = -1;
TGUIEnvironment MyApp;

TGUIControl *PathEdit, *FilterEdit, *FileList, *ActionEdit, *ExecEdit;
TGUIControl *LabelStatus, *DebugMemo;
TGUIControl *BtnNewDir, *BtnRename, *BtnCopy, *BtnDel, *BtnExecutar;

static char     g_sel_name[64] = {0};
static uint8_t  g_sel_attr = 0;
static int      g_last_idx = -1;
static uint64_t g_last_click_ms = 0;
static bool     g_click_liberado = true;

static void Carregar_Diretorio(const char* path);
static void Flush_Grafico_Janela(void);
void Log_Debug(const char* msg);

/* ============================================================================
   [2] PALETA WIN95
============================================================================ */

#define C_CINZA      0xC0C0C0
#define C_CINZA_CL   0xDFDFDF
#define C_BRANCO     0xFFFFFF
#define C_PRETO      0x000000
#define C_SOMBRA     0x808080
#define C_SOMBRA_ESC 0x404040
#define C_AZUL_SEL   0x000080
#define C_TEXTO      0x000000
#define C_TEXTO_MUT  0x606060
#define C_PASTA      0xFFD860
#define C_PASTA_ESC  0xC8A030
#define C_TREE_BG    0xFFFFFF
#define C_LINHA_TREE 0x808080

/* ============================================================================
   [3] HELPERS BASICOS
============================================================================ */

static bool is_sep(char c) { return c == '/' || c == '\\'; }

static void Label_SetText(TGUIControl* lbl, const char* text) {
    if (lbl && lbl->KernelHandle && text)
        gui_set_prop((void*)lbl->KernelHandle, PROP_CAPTION, (uintptr_t)text);
}

static const char* edit_text(TGUIControl* e) {
    const char* t = e ? GUI_Edit_GetText(e) : NULL;
    return t ? t : "";
}

static void copy_edit(char* out, size_t n, TGUIControl* e) {
    if (!out || n == 0) return;
    strncpy(out, edit_text(e), n - 1);
    out[n - 1] = '\0';
}

void Log_Debug(const char* msg) {
    if (DebugMemo && msg) {
        GUI_Memo_AddStr(DebugMemo, msg);
        GUI_Memo_AddStr(DebugMemo, "\n");
        GUI_Memo_SetScroll(DebugMemo, 9999);
    }
}

static void Log_Rc(const char* prefixo, int rc) {
    char m[160], n[16];
    strcpy(m, prefixo);
    strcat(m, ": falha (rc=");
    IntToStr(rc, n);
    strcat(m, n);
    strcat(m, ")");
    Log_Debug(m);
}

static bool ends_ci(const char* s, const char* suf) {
    if (!s || !suf) return false;
    size_t ls = strlen(s), lf = strlen(suf);
    if (lf > ls) return false;
    const char* t = s + ls - lf;
    for (size_t i = 0; i < lf; i++) {
        char c1 = t[i], c2 = suf[i];
        if (c1 >= 'a' && c1 <= 'z') c1 -= 32;
        if (c2 >= 'a' && c2 <= 'z') c2 -= 32;
        if (c1 != c2) return false;
    }
    return true;
}

static bool has_ci(const char* hay, const char* needle) {
    if (!needle || !needle[0]) return true;
    if (!hay) return false;
    int lh = strlen(hay), ln = strlen(needle);
    if (ln > lh) return false;
    for (int i = 0; i <= lh - ln; i++) {
        bool ok = true;
        for (int j = 0; j < ln; j++) {
            char c1 = hay[i+j], c2 = needle[j];
            if (c1 >= 'a' && c1 <= 'z') c1 -= 32;
            if (c2 >= 'a' && c2 <= 'z') c2 -= 32;
            if (c1 != c2) { ok = false; break; }
        }
        if (ok) return true;
    }
    return false;
}

static void format_bytes(char* out, size_t n, uint64_t bytes) {
    char num[32]; const char* unit = " B";
    if (bytes >= 1073741824ULL) { UIntToStr((uint32_t)(bytes/1073741824ULL), num); unit=" GB"; }
    else if (bytes >= 1048576)  { UIntToStr((uint32_t)(bytes/1048576), num); unit=" MB"; }
    else if (bytes >= 1024)     { UIntToStr((uint32_t)(bytes/1024), num); unit=" KB"; }
    else                        { UIntToStr((uint32_t)bytes, num); }
    strncpy(out, num, n - 1); out[n - 1] = '\0';
    strncat(out, unit, n - strlen(out) - 1);
}

static uint64_t agora_ms(void) { return TICKS_PARA_MS(get_system_ticks()); }

/* ============================================================================
   [4] UNIDADES
============================================================================ */

static char g_drive = 'C';
static int  g_ultimo_rc_drive = 0;

static int letra_para_drive(char L) {
    if (L == 'c' || L == 'C' || L == '0') return 0;
    if (L == 'd' || L == 'D' || L == '1') return 1;
    if (L == 'e' || L == 'E' || L == '2') return 2;
    return -1;
}

static char drive_para_letra(int d) {
    if (d == 0) return 'C';
    if (d == 1) return 'D';
    if (d == 2) return 'E';
    return '?';
}

static void drive_root_str(char* out, size_t n, char letra) {
    if (!out || n < 4) return;
    out[0] = letra; out[1] = ':'; out[2] = '/'; out[3] = '\0';
}

static const char* drive_motivo(void) {
    switch (g_ultimo_rc_drive) {
        case DRIVE_BUSY:   return "unidade ocupada por outro processo";
        case DRIVE_ABSENT: return "pendrive ausente ou formato nao-FAT32";
        case  0:           return "unidade invalida";
        default:           return "falha ao aceder a unidade";
    }
}

static bool trocar_unidade(int drv) {
    if (drv < 0 || drv > 2) { g_ultimo_rc_drive = 0; return false; }
    int rc = sys_set_drive((uint8_t)drv);
    if (rc == DRIVE_ABSENT && (drv == DEV_USB1 || drv == DEV_USB2)) {
        sys_ehci_bus_retry();
        if (sys_ehci_bus_ready() == 1) rc = sys_set_drive((uint8_t)drv);
    }
    g_ultimo_rc_drive = rc;
    if (rc != DRIVE_OK) return false;
    sys_fs_release();
    g_drive = drive_para_letra(drv);
    return true;
}

static char letra_do_caminho(const char* s) {
    if (s && s[0] && s[1] == ':') {
        int d = letra_para_drive(s[0]);
        if (d >= 0) return drive_para_letra(d);
    }
    return g_drive;
}

/* ============================================================================
   [5] CAMINHOS
============================================================================ */

static void path_join(char* out, size_t n, const char* base, const char* name) {
    char raiz[8];
    drive_root_str(raiz, sizeof(raiz), letra_do_caminho(base));
    strncpy(out, base ? base : raiz, n - 1);
    out[n - 1] = '\0';
    size_t len = strlen(out);
    if (len > 0 && !is_sep(out[len - 1])) strncat(out, "/", n - len - 1);
    if (name) {
        while (*name && is_sep(*name)) name++;
        strncat(out, name, n - strlen(out) - 1);
    }
}

static void path_parent(char* out, size_t n, const char* cur) {
    char letra = letra_do_caminho(cur);
    char raiz[8];
    drive_root_str(raiz, sizeof(raiz), letra);
    strncpy(out, cur ? cur : raiz, n - 1);
    out[n - 1] = '\0';
    int len = strlen(out);
    while (len > 0 && is_sep(out[len - 1])) out[--len] = '\0';
    while (len > 0 && !is_sep(out[len - 1])) len--;
    if (len <= 2) { strncpy(out, raiz, n - 1); out[n - 1] = '\0'; }
    else out[len] = '\0';
    out[n - 1] = '\0';
}

static void path_canon(char* out, size_t n, const char* in) {
    char raiz[8];
    drive_root_str(raiz, sizeof(raiz), g_drive);

    if (!in || !in[0]) {
        strncpy(out, raiz, n - 1); out[n - 1] = '\0'; return;
    }

    char tmp[PATH_CAP];

    if (in[0] && in[1] == ':') {
        strncpy(tmp, in, PATH_CAP - 1);
        tmp[PATH_CAP - 1] = '\0';
        int d = letra_para_drive(tmp[0]);
        tmp[0] = (d >= 0) ? drive_para_letra(d) : g_drive;
        if (tmp[2] && !is_sep(tmp[2])) {
            size_t l = strlen(tmp);
            if (l < PATH_CAP - 2) {
                for (size_t k = l + 1; k > 2; k--) tmp[k] = tmp[k - 1];
                tmp[2] = '/';
            }
        } else if (!tmp[2]) { tmp[2] = '/'; tmp[3] = '\0'; }
    }
    else if (is_sep(in[0])) {
        strncpy(tmp, raiz, PATH_CAP - 1);
        tmp[PATH_CAP - 1] = '\0';
        strncat(tmp, in + 1, PATH_CAP - 1 - strlen(tmp));
    }
    else {
        strncpy(tmp, raiz, PATH_CAP - 1);
        tmp[PATH_CAP - 1] = '\0';
        strncat(tmp, in, PATH_CAP - 1 - strlen(tmp));
    }

    tmp[PATH_CAP - 1] = '\0';
    for (char* p = tmp; *p; p++) if (*p == '\\') *p = '/';
    size_t len = strlen(tmp);
    while (len > 3 && tmp[len - 1] == '/') tmp[--len] = '\0';
    strncpy(out, tmp, n - 1);
    out[n - 1] = '\0';
}

static void resolve_path(char* out, size_t n, const char* cur, const char* input) {
    if (!input || !input[0]) { path_canon(out, n, cur); return; }
    if ((input[0] && input[1] == ':') || is_sep(input[0])) {
        path_canon(out, n, input); return;
    }
    char tmp[PATH_CAP];
    path_join(tmp, sizeof(tmp), cur, input);
    path_canon(out, n, tmp);
}

static const char* leaf_of(const char* path) {
    const char* last = NULL;
    for (const char* p = path; *p; p++) if (is_sep(*p)) last = p;
    return last ? last + 1 : path;
}

/* ============================================================================
   [6] SESSAO DE FILESYSTEM — NUCLEO COMPROVADO
============================================================================ */

static bool g_fs_sessao_aberta = false;

static void fs_close(void) {
    if (g_fs_sessao_aberta) {
        sys_fs_release();
        g_fs_sessao_aberta = false;
    }
}

static bool fs_open(const char* clean) {
    if (!clean) return false;
    fs_close();

    int drv = letra_para_drive(clean[0]);
    if (clean[1] != ':' || drv < 0) {
        drv = letra_para_drive(g_drive);
        if (drv < 0) return false;
    }

    if (drv != letra_para_drive(g_drive)) {
        if (!trocar_unidade(drv)) return false;
    } else {
        int rc = sys_set_drive((uint8_t)drv);
        if (rc != DRIVE_OK) {
            if (rc == DRIVE_ABSENT && (drv == DEV_USB1 || drv == DEV_USB2)) {
                sys_ehci_bus_retry();
                if (sys_ehci_bus_ready() == 1) rc = sys_set_drive((uint8_t)drv);
            }
            if (rc != DRIVE_OK) { g_ultimo_rc_drive = rc; return false; }
        }
    }

    if (sys_fs_bind((uint8_t)drv)) g_fs_sessao_aberta = true;

    if (sys_fat_chdir("/") != 0) {
        if (sys_fat_chdir("0:/") != 0) { fs_close(); return false; }
    }

    const char* p = clean;
    if (p[0] && p[1] == ':') p += 2;
    while (*p && is_sep(*p)) p++;

    while (*p) {
        char comp[64]; int i = 0;
        while (*p && !is_sep(*p) && i < 63) comp[i++] = *p++;
        comp[i] = '\0';
        while (*p && is_sep(*p)) p++;
        if (!comp[0] || strcmp(comp, ".") == 0) continue;
        if (strcmp(comp, "..") == 0) { fs_close(); return false; }
        if (sys_fat_chdir(comp) != 0) { fs_close(); return false; }
    }
    return true;
}

static void Clear_Selection(void) {
    g_sel_name[0] = '\0'; g_sel_attr = 0;
    if (FileList) GUI_ListView_SetIndex(FileList, -1);
}

/* ============================================================================
   [7] ESTADO DA INTERFACE
============================================================================ */

#define VISTA_ICONES   0
#define VISTA_DETALHES 1
static int g_vista = VISTA_ICONES;

typedef struct {
    char     nome[64];
    uint32_t tamanho;
    uint8_t  attr;
} Entrada;
#define MAX_ENTRADAS 512
static Entrada g_ent[MAX_ENTRADAS];
static int g_ent_n = 0;
static int g_ent_sel = -1;
static int g_scroll_ic = 0;

static char g_hist[HIST_CAP][PATH_CAP];
static int  g_hist_n = 0, g_hist_pos = -1;
static bool g_hist_navegando = false;

typedef struct {
    char caminho[PATH_CAP];
    char nome[64];
    int  nivel;
    bool expandido;
    bool tem_filhos;
    bool eh_unidade;
} NoArvore;
static NoArvore g_tree[TREE_MAX];
static int g_tree_n = 0;
static int g_tree_sel = -1;
static int g_tree_scroll = 0;
static int g_tree_vis = 0;

static int  g_sb_tree_x = 0, g_sb_tree_y = 0, g_sb_tree_h = 0;
static int  g_sb_thumb_y = 0, g_sb_thumb_h = 0;
static bool g_sb_tree_activo = false;
static bool g_arrastando_sb = false;
static int  g_arrasto_offset = 0;

static int  g_ic_linhas_vis = 0, g_ic_total_linhas = 0;
static int  g_sb_ic_x = 0;
static bool g_sb_ic_activo = false;

static const char* g_menu_tit[N_MENUS] = { "File", "Edit", "View", "Go", "Help" };
static int g_menu_x[N_MENUS];
static int g_menu_w[N_MENUS];
static int g_menu_aberto = -1;
static int g_menu_hover = -1;
static uint64_t g_menu_aberto_ms = 0;

typedef struct { const char* texto; int accao; } ItemMenu;

#define AC_NEWDIR    1
#define AC_DELETE    2
#define AC_RENAME    3
#define AC_COPY      4
#define AC_EXEC      5
#define AC_REFRESH   6
#define AC_VISTA_IC  7
#define AC_VISTA_DET 8
#define AC_BACK      9
#define AC_FWD      10
#define AC_UP       11
#define AC_ROOT     12
#define AC_HELP     13
#define AC_CLEARLOG 15
#define AC_FECHAR   -1

static const ItemMenu m_file[] = {
    { "Nova Pasta",     AC_NEWDIR },
    { "Executar...",    AC_EXEC },
    { "-",              0 },
    { "Deletar",        AC_DELETE },
    { "-",              0 },
    { "Fechar Janela",  AC_FECHAR }
};
static const ItemMenu m_edit[] = {
    { "Copiar",         AC_COPY },
    { "Renomear/Mover", AC_RENAME },
    { "-",              0 },
    { "Limpar Log",     AC_CLEARLOG }
};
static const ItemMenu m_view[] = {
    { "Icones Grandes", AC_VISTA_IC },
    { "Detalhes",       AC_VISTA_DET },
    { "-",              0 },
    { "Atualizar",      AC_REFRESH }
};
static const ItemMenu m_go[] = {
    { "Voltar",         AC_BACK },
    { "Avancar",        AC_FWD },
    { "Subir Nivel",    AC_UP },
    { "-",              0 },
    { "Raiz da Unidade",AC_ROOT }
};
static const ItemMenu m_help[] = {
    { "Como Usar",      AC_HELP }
};

static const ItemMenu* g_menus[N_MENUS] = { m_file, m_edit, m_view, m_go, m_help };
static const int g_menu_n[N_MENUS] = { 6, 4, 4, 5, 1 };

typedef struct { int x,w; const char* rot; int accao; bool activo; } TbBtn;
static TbBtn g_tb[9];
static int g_tb_n=0;
static int g_tb_press=-1;

static int g_mx = 0, g_my = 0;
static int g_ultimo_x = 0, g_ultimo_y = 0;
static int g_mouse_hold_timer = 0;
static int g_quiet_frames = MOUSE_QUIET_RELEASE;

/* ---------------------------------------------------------------------------
   [FIX 1 e 3] CONTROLO DE PRESSAO
   
   g_press_ativa   true desde o primeiro clique ate ao release. Os reenvios
                   do Explorer sao ignorados para accoes.
   
   g_clique_nosso  decidido no PRIMEIRO clique: true se foi num elemento
                   desenhado por nos (menu, toolbar, arvore, icones, scroll).
                   O release consulta-o antes de enviar eventos ao motor.
   
   g_campo_down    true quando o primeiro clique foi num campo de texto
                   do SDK. Esses recebem os reenvios para arrasto.
--------------------------------------------------------------------------- */
static bool g_press_ativa = false;
static bool g_clique_nosso = false;
static bool g_campo_down = false;

/* ============================================================================
   [7b] DEFESAS ADICIONAIS (mantidas da v6.2)
============================================================================ */

static int      g_bloq_frames = 0;
static int      g_bloq_x = 0, g_bloq_y = 0, g_bloq_w = 0, g_bloq_h = 0;

static int      g_proc_x = -1, g_proc_y = -1;
static uint64_t g_proc_ms = 0;

static void Bloquear_Area(int x,int y,int w,int h){
    g_bloq_x=x; g_bloq_y=y; g_bloq_w=w; g_bloq_h=h;
    g_bloq_frames=MENU_BLOQUEIO_FRAMES;
}

static bool Area_Bloqueada(int mx,int my){
    if(g_bloq_frames<=0) return false;
    return (mx>=g_bloq_x && mx<g_bloq_x+g_bloq_w &&
            my>=g_bloq_y && my<g_bloq_y+g_bloq_h);
}

static bool Clique_Eco(int mx,int my){
    if(g_proc_x<0) return false;
    if(mx!=g_proc_x || my!=g_proc_y) return false;
    return (agora_ms()-g_proc_ms) < 60;
}

static void Registar_Processado(int mx,int my){
    g_proc_x=mx; g_proc_y=my; g_proc_ms=agora_ms();
}

/* ---------------------------------------------------------------------------
   [FIX 2] Motor_Cancelar_Estado NAO envia events_process_mouse.
   
   Esse envio era o que accionava o controlo do SDK por baixo do menu.
   So GUI_MouseRelease, para limpar estado interno, e reset dos botoes.
--------------------------------------------------------------------------- */
static void Motor_Cancelar_Estado(void){
    GUI_MouseRelease(&MyApp);

    TGUIControl* btns[]={ BtnNewDir,BtnRename,BtnCopy,BtnDel,BtnExecutar };
    for(size_t i=0;i<sizeof(btns)/sizeof(btns[0]);i++)
        if(btns[i]&&btns[i]->KernelHandle)
            gui_set_prop((void*)btns[i]->KernelHandle,PROP_STATE,0);

    g_tb_press=-1;
    g_mouse_hold_timer=0;
}

/* ============================================================================
   [8] HISTORICO
============================================================================ */

static void Hist_Push(const char* path) {
    if (g_hist_navegando) return;
    if (g_hist_pos >= 0 && strcmp(g_hist[g_hist_pos], path) == 0) return;

    g_hist_pos++;
    if (g_hist_pos >= HIST_CAP) {
        for (int i = 1; i < HIST_CAP; i++)
            strncpy(g_hist[i-1], g_hist[i], PATH_CAP);
        g_hist_pos = HIST_CAP - 1;
    }
    strncpy(g_hist[g_hist_pos], path, PATH_CAP - 1);
    g_hist[g_hist_pos][PATH_CAP-1] = '\0';
    g_hist_n = g_hist_pos + 1;
}

static bool Hist_PodeVoltar(void)  { return g_hist_pos > 0; }
static bool Hist_PodeAvancar(void) { return g_hist_pos < g_hist_n - 1; }

static void Hist_Back(void) {
    if (!Hist_PodeVoltar()) return;
    g_hist_navegando = true;
    g_hist_pos--;
    Carregar_Diretorio(g_hist[g_hist_pos]);
    g_hist_navegando = false;
}

static void Hist_Forward(void) {
    if (!Hist_PodeAvancar()) return;
    g_hist_navegando = true;
    g_hist_pos++;
    Carregar_Diretorio(g_hist[g_hist_pos]);
    g_hist_navegando = false;
}

/* ============================================================================
   [9] ARVORE — DADOS
============================================================================ */

static void Tree_Clear(void) {
    g_tree_n = 0; g_tree_sel = -1; g_tree_scroll = 0;
}

static void Tree_Add(const char* caminho, const char* nome, int nivel,
                     bool eh_unidade, bool tem_filhos) {
    if (g_tree_n >= TREE_MAX) return;
    NoArvore* n = &g_tree[g_tree_n];
    strncpy(n->caminho, caminho, PATH_CAP-1); n->caminho[PATH_CAP-1]='\0';
    strncpy(n->nome, nome, 63); n->nome[63]='\0';
    n->nivel = nivel;
    n->expandido = false;
    n->tem_filhos = tem_filhos;
    n->eh_unidade = eh_unidade;
    g_tree_n++;
}

static int Tree_ContarPastas(const char* path) {
    if (!fs_open(path)) return -1;
    char nome[64];
    file_info_t md;
    int idx = 0, n = 0;
    while (idx < 512 && sys_fat_readdir(idx, nome, &md) == 1) {
        if ((md.attributes & ATTR_DIR) &&
            strcmp(nome,".")!=0 && strcmp(nome,"..")!=0) n++;
        idx++;
    }
    fs_close();
    return n;
}

static void Tree_Init(void) {
    Tree_Clear();
    Tree_Add("C:/", "C: Sistema", 0, true, true);
    Tree_Add("D:/", "D: USB 1",   0, true, false);
    Tree_Add("E:/", "E: USB 2",   0, true, false);

    if (g_tree_n > 0) {
        int filhos = Tree_ContarPastas("C:/");
        if (filhos > 0) {
            g_tree[0].expandido = true;
            g_tree[0].tem_filhos = true;
            if (fs_open("C:/")) {
                char nome[64];
                file_info_t md;
                int idx = 0;
                while (idx < 512 && sys_fat_readdir(idx, nome, &md) == 1) {
                    if ((md.attributes & ATTR_DIR) &&
                        strcmp(nome,".")!=0 && strcmp(nome,"..")!=0) {
                        char full[PATH_CAP];
                        path_join(full, sizeof(full), "C:/", nome);
                        Tree_Add(full, nome, 1, false, false);
                    }
                    idx++;
                }
                fs_close();
            }
        }
    }
}

static void Tree_Expandir(int i) {
    if (i < 0 || i >= g_tree_n) return;
    NoArvore* n = &g_tree[i];
    if (n->expandido) return;

    if (!fs_open(n->caminho)) { n->tem_filhos = false; return; }

    char nomes[64][64];
    int nn = 0;
    char nome[64];
    file_info_t md;
    int idx = 0;
    while (idx < 512 && sys_fat_readdir(idx, nome, &md) == 1 && nn < 64) {
        if ((md.attributes & ATTR_DIR) &&
            strcmp(nome,".")!=0 && strcmp(nome,"..")!=0) {
            strncpy(nomes[nn], nome, 63); nomes[nn][63]='\0';
            nn++;
        }
        idx++;
    }
    fs_close();

    if (nn == 0) { n->tem_filhos = false; return; }

    int inserir = i + 1;
    if (g_tree_n + nn > TREE_MAX) nn = TREE_MAX - g_tree_n;
    for (int k = g_tree_n - 1; k >= inserir; k--)
        g_tree[k + nn] = g_tree[k];
    g_tree_n += nn;

    for (int k = 0; k < nn; k++) {
        NoArvore* f = &g_tree[inserir + k];
        path_join(f->caminho, PATH_CAP, n->caminho, nomes[k]);
        strncpy(f->nome, nomes[k], 63); f->nome[63]='\0';
        f->nivel = n->nivel + 1;
        f->expandido = false;
        f->tem_filhos = false;
        f->eh_unidade = false;
    }
    n->expandido = true;
}

static void Tree_Recolher(int i) {
    if (i < 0 || i >= g_tree_n) return;
    if (!g_tree[i].expandido) return;

    int nivel = g_tree[i].nivel;
    int ini = i + 1, fim = ini;
    while (fim < g_tree_n && g_tree[fim].nivel > nivel) fim++;

    int rem = fim - ini;
    for (int k = ini; k + rem < g_tree_n; k++)
        g_tree[k] = g_tree[k + rem];
    g_tree_n -= rem;
    g_tree[i].expandido = false;
}

static void Tree_Sincronizar(const char* path) {
    g_tree_sel = -1;
    for (int i = 0; i < g_tree_n; i++)
        if (strcmp(g_tree[i].caminho, path) == 0) { g_tree_sel = i; break; }
}

/* ============================================================================
   [10] SCROLL
============================================================================ */

static void Tree_ClampScroll(void){
    int vis=g_tree_vis; if(vis<1) vis=1;
    int max=g_tree_n-vis; if(max<0) max=0;
    if(g_tree_scroll>max) g_tree_scroll=max;
    if(g_tree_scroll<0) g_tree_scroll=0;
}

static void Tree_Scroll(int delta){
    g_tree_scroll+=delta;
    Tree_ClampScroll();
}

static void Tree_VisivelSel(void){
    if(g_tree_sel<0) return;
    if(g_tree_sel<g_tree_scroll) g_tree_scroll=g_tree_sel;
    else if(g_tree_sel>=g_tree_scroll+g_tree_vis)
        g_tree_scroll=g_tree_sel-g_tree_vis+1;
    Tree_ClampScroll();
}

static void Ic_ClampScroll(void){
    int max=g_ic_total_linhas-g_ic_linhas_vis; if(max<0) max=0;
    if(g_scroll_ic>max) g_scroll_ic=max;
    if(g_scroll_ic<0) g_scroll_ic=0;
}

static void Ic_Scroll(int delta){
    g_scroll_ic+=delta;
    Ic_ClampScroll();
}

/* ============================================================================
   [11] CARREGAMENTO
============================================================================ */

static void Atualizar_Status(const char* canon, int itens, int pastas,
                             uint64_t total) {
    char st[384], sz[32], ni[16], np[16];
    format_bytes(sz, sizeof(sz), total);
    IntToStr(itens, ni);
    IntToStr(pastas, np);

    st[0] = '\0';
    strcat(st, ni);  strcat(st, " objecto(s)  |  ");
    strcat(st, np);  strcat(st, " pasta(s)  |  ");
    strcat(st, sz);

    int drv = letra_para_drive(canon[0]);
    if (drv >= 0) {
        disk_info_t di;
        if (sys_disk_info((uint8_t)drv, &di) == 0 && di.montada) {
            if (di.free_clusters != 0xFFFFFFFFu && di.cluster_bytes > 0) {
                uint64_t livre = di.free_clusters * (uint64_t)di.cluster_bytes;
                char lv[32];
                format_bytes(lv, sizeof(lv), livre);
                strcat(st, "  |  ");
                strncat(st, lv, sizeof(st)-strlen(st)-1);
                strcat(st, " livres");
            }
        }
    }
    Label_SetText(LabelStatus, st);
}

static void Carregar_Diretorio(const char* path) {
    if (!FileList) return;

    char canon[PATH_CAP];
    path_canon(canon, sizeof(canon), path);

    GUI_ListView_Clear(FileList);
    Clear_Selection();
    g_ent_n = 0; g_ent_sel = -1; g_scroll_ic = 0;

    if (!fs_open(canon)) {
        char err[320];
        strcpy(err, "Erro: ");
        strncat(err, drive_motivo(), sizeof(err)-strlen(err)-1);
        strncat(err, " - ", sizeof(err)-strlen(err)-1);
        strncat(err, canon, sizeof(err)-strlen(err)-1);
        Label_SetText(LabelStatus, err);
        Log_Debug(err);
        char real[PATH_CAP];
        copy_edit(real, sizeof(real), PathEdit);
        GUI_Edit_SetText(PathEdit, real);
        Flush_Grafico_Janela();
        return;
    }

    g_drive = letra_do_caminho(canon);
    g_ultimo_rc_drive = DRIVE_OK;

    char raiz[8];
    drive_root_str(raiz, sizeof(raiz), g_drive);
    bool is_root = (strcmp(canon, raiz) == 0);

    if (!is_root) {
        GUI_ListView_AddItem(FileList, "..", 0, ATTR_DIR);
        if (g_ent_n < MAX_ENTRADAS) {
            strncpy(g_ent[g_ent_n].nome, "..", 63);
            g_ent[g_ent_n].tamanho = 0;
            g_ent[g_ent_n].attr = ATTR_DIR;
            g_ent_n++;
        }
    }

    char filter[64];
    copy_edit(filter, sizeof(filter), FilterEdit);
    while (filter[0] == ' ') {
        char* p = filter;
        while (*p) { *p = *(p+1); p++; }
    }

    char nome[64];
    file_info_t md;
    int idx = 0, itens = 0, pastas = 0;
    uint64_t total = 0;

    while (idx < 2048 && sys_fat_readdir(idx, nome, &md) == 1) {
        if (strcmp(nome,".")!=0 && strcmp(nome,"..")!=0) {
            if (filter[0]=='\0' || has_ci(nome, filter)) {
                GUI_ListView_AddItem(FileList, nome, md.size, md.attributes);
                if (g_ent_n < MAX_ENTRADAS) {
                    strncpy(g_ent[g_ent_n].nome, nome, 63);
                    g_ent[g_ent_n].nome[63]='\0';
                    g_ent[g_ent_n].tamanho = md.size;
                    g_ent[g_ent_n].attr = md.attributes;
                    g_ent_n++;
                }
                itens++;
                if (md.attributes & ATTR_DIR) pastas++;
                else total += md.size;
            }
        }
        idx++;
    }

    fs_close();

    Atualizar_Status(canon, itens, pastas, total);
    GUI_Edit_SetText(PathEdit, canon);
    Hist_Push(canon);
    Tree_Sincronizar(canon);
    Tree_VisivelSel();
}

static void Go_Up(void) {
    char novo[PATH_CAP];
    path_parent(novo, sizeof(novo), edit_text(PathEdit));
    Carregar_Diretorio(novo);
}

static void OnGo(void* s)      { (void)s; Carregar_Diretorio(edit_text(PathEdit)); }
static void OnRefresh(void* s) { (void)s; Carregar_Diretorio(edit_text(PathEdit)); }
static void OnUp(void* s)      { (void)s; Go_Up(); }

/* ============================================================================
   [12] OPERACOES
============================================================================ */

static void Op_NewDir(void) {
    char input[PATH_CAP]; copy_edit(input, sizeof(input), ActionEdit);
    while (input[0]==' ') { char* p=input; while(*p){*p=*(p+1);p++;} }
    if (!input[0]) { Log_Debug("indique o nome da pasta no campo Acao."); return; }

    char cur[PATH_CAP], full[PATH_CAP];
    copy_edit(cur, sizeof(cur), PathEdit);
    resolve_path(full, sizeof(full), cur, input);

    int res = sys_fat_mkdir(full);
    Carregar_Diretorio(cur);
    if (res == FS_SUCCESS) {
        GUI_Edit_SetText(ActionEdit, "");
        Log_Debug("pasta criada.");
    } else {
        Log_Rc("MKDIR", res);
        if (res == FS_ALREADY_EXISTS) Log_Debug("  ja existe.");
        if (res == FS_NOT_FOUND)      Log_Debug("  directorio pai nao existe.");
    }
    Flush_Grafico_Janela();
}
static void OnNewDir(void* s) { (void)s; Op_NewDir(); }

static void Op_Delete(void) {
    char target[PATH_CAP]; copy_edit(target, sizeof(target), ActionEdit);
    if (!target[0]) {
        if (!g_sel_name[0]) { Log_Debug("seleccione um item primeiro."); return; }
        strncpy(target, g_sel_name, PATH_CAP-1); target[PATH_CAP-1]='\0';
    }
    if (strcmp(target,"..")==0) return;

    char cur[PATH_CAP], full[PATH_CAP];
    copy_edit(cur, sizeof(cur), PathEdit);
    resolve_path(full, sizeof(full), cur, target);

    int res = sys_fat_rm(full);
    Carregar_Diretorio(cur);
    if (res == FS_SUCCESS) { GUI_Edit_SetText(ActionEdit,""); Clear_Selection(); }
    else Log_Rc("DEL", res);
    Flush_Grafico_Janela();
}
static void OnDelete(void* s) { (void)s; Op_Delete(); }

static void split_args(const char* in, char* a1, char* a2, size_t n) {
    a1[0]=a2[0]='\0'; if(!in) return;
    while(*in==' '||*in=='\t') in++;
    size_t i=0;
    while(*in && *in!=' ' && *in!='\t' && i<n-1) a1[i++]=*in++;
    a1[i]='\0';
    while(*in==' '||*in=='\t') in++;
    strncpy(a2,in,n-1); a2[n-1]='\0';
}

static void Op_CopyOrRename(bool is_rename) {
    char input[PATH_CAP]; copy_edit(input,sizeof(input),ActionEdit);
    if (!input[0]) {
        Log_Debug(is_rename ? "indique o novo nome no campo Acao."
                            : "use: cp origem destino");
        return;
    }

    if (strncmp(input,"cp ",3)==0) strncpy(input,input+3,PATH_CAP-1);
    else if (strncmp(input,"mv ",3)==0) strncpy(input,input+3,PATH_CAP-1);
    else if (strncmp(input,"copy ",5)==0) strncpy(input,input+5,PATH_CAP-1);
    else if (strncmp(input,"ren ",4)==0) strncpy(input,input+4,PATH_CAP-1);
    input[PATH_CAP-1]='\0';

    char arg1[PATH_CAP], arg2[PATH_CAP];
    split_args(input,arg1,arg2,sizeof(arg1));
    if (!arg2[0]) {
        if (!g_sel_name[0]) {
            Log_Debug("seleccione um ficheiro ou indique origem e destino.");
            Flush_Grafico_Janela();
            return;
        }
        strncpy(arg2,arg1,PATH_CAP-1); arg2[PATH_CAP-1]='\0';
        strncpy(arg1,g_sel_name,PATH_CAP-1); arg1[PATH_CAP-1]='\0';
    }
    if (!arg1[0]||!arg2[0]) return;

    char cur[PATH_CAP], f1[PATH_CAP], f2[PATH_CAP];
    copy_edit(cur,sizeof(cur),PathEdit);
    resolve_path(f1,sizeof(f1),cur,arg1);

    size_t l2=strlen(arg2);
    if (l2>0 && is_sep(arg2[l2-1])) {
        char base[PATH_CAP];
        resolve_path(base,sizeof(base),cur,arg2);
        path_join(f2,sizeof(f2),base,leaf_of(arg1));
    } else resolve_path(f2,sizeof(f2),cur,arg2);

    if (strcmp(f1,f2)==0) { GUI_Edit_SetText(ActionEdit,""); return; }

    int cross = (letra_do_caminho(f1)!=letra_do_caminho(f2));
    if (cross) {
        char m[128], u[3];
        strcpy(m, is_rename?"Movendo ":"Copiando ");
        u[0]=letra_do_caminho(f1); u[1]=':'; u[2]=0;
        strcat(m,u); strcat(m," -> ");
        u[0]=letra_do_caminho(f2); strcat(m,u); strcat(m,"...");
        Log_Debug(m);
        Flush_Grafico_Janela();
    }

    int res;
    if (is_rename) {
        res = sys_fat_rename(f1,f2);
        if (res!=0 && !cross) {
            if (sys_fat_copy(f1,f2)==FS_SUCCESS)
                if (sys_fat_rm(f1)==FS_SUCCESS) res=0;
        }
    } else res = sys_fat_copy(f1,f2);

    Carregar_Diretorio(cur);
    if (res==FS_SUCCESS) {
        GUI_Edit_SetText(ActionEdit,"");
        if (cross) Log_Debug("  concluido entre unidades.");
    } else {
        Log_Rc(is_rename?"Renomear/mover":"Copiar", res);
        if (res==XC_ERR_ORIG_DIR) Log_Debug("  origem eh diretorio.");
        if (res==XC_ERR_MESMO)    Log_Debug("  origem e destino iguais.");
        if (res==XC_ERR_DEV)      Log_Debug("  unidade nao montada.");
        if (res==XC_ERR_DELETE)   Log_Debug("  copia ok, delete falhou.");
        if (res==-2 && !cross)    Log_Debug("  destino ja existe.");
    }
    Flush_Grafico_Janela();
}
static void OnRename(void* s){(void)s;Op_CopyOrRename(true);}
static void OnCopy(void* s)  {(void)s;Op_CopyOrRename(false);}

static void Op_Exec(void) {
    char input[PATH_CAP]; copy_edit(input,sizeof(input),ExecEdit);
    if (!input[0]) {
        if (g_sel_name[0] && ends_ci(g_sel_name,".ELF"))
            strncpy(input,g_sel_name,PATH_CAP-1);
        else { Log_Debug("indique o .ELF no campo Exec."); return; }
    }

    char cur[PATH_CAP], full[PATH_CAP];
    copy_edit(cur,sizeof(cur),PathEdit);
    resolve_path(full,sizeof(full),cur,input);

    uint64_t pids_antes[MAX_EXTERNAL_APPS];
    int n_antes=0;
    ipc_lock(&IPC_CONTROL->lock);
    for (int s=5;s<MAX_EXTERNAL_APPS;s++)
        if (IPC_WINDOW_LIST[s].pid!=0 && n_antes<MAX_EXTERNAL_APPS)
            pids_antes[n_antes++]=IPC_WINDOW_LIST[s].pid;
    ipc_unlock(&IPC_CONTROL->lock);

    int res = sys_exec(full);
    if (res!=0) {
        Log_Rc("EXEC",res);
        if (res==-2) Log_Debug("  ja ha um exec em andamento.");
        if (res==-3) Log_Debug("  unidade ocupada ou indisponivel.");
        Flush_Grafico_Janela();
        return;
    }

    GUI_Edit_SetText(ExecEdit,"");
    {
        char m[288];
        strcpy(m,"EXEC ok: ");
        strncat(m,full,sizeof(m)-strlen(m)-1);
        strcat(m," - aguardando janela...");
        Log_Debug(m);
        Flush_Grafico_Janela();
    }

    int slot_novo=-1;
    for (int t=0;t<60;t++) {
        sys_sleep(16);
        ipc_lock(&IPC_CONTROL->lock);
        for (int s=5;s<MAX_EXTERNAL_APPS;s++) {
            if (IPC_WINDOW_LIST[s].pid==0) continue;
            if (!IPC_WINDOW_LIST[s].is_active) continue;
            bool ja=false;
            for (int i=0;i<n_antes;i++)
                if (pids_antes[i]==IPC_WINDOW_LIST[s].pid){ja=true;break;}
            if (ja) continue;
            slot_novo=s; break;
        }
        if (slot_novo>=0) {
            IPC_CONTROL->raise_request=slot_novo;
            IPC_CONTROL->active_focus_slot=slot_novo;
            ipc_unlock(&IPC_CONTROL->lock);
            break;
        }
        ipc_unlock(&IPC_CONTROL->lock);
    }

    {
        char m[128],num[16];
        if (slot_novo>=0) {
            strcpy(m,"Janela na frente, slot ");
            IntToStr(slot_novo,num);
            strncat(m,num,sizeof(m)-strlen(m)-1);
        } else strcpy(m,"Janela nao apareceu no prazo.");
        Log_Debug(m);
        Flush_Grafico_Janela();
    }
}
static void OnExec(void* s){(void)s;Op_Exec();}

/* ============================================================================
   [13] SELECCAO E ACCOES
============================================================================ */

static void Apply_Selection(int idx, bool allow_open) {
    if (!FileList) return;
    if (idx<0 || idx>=GUI_ListView_GetCount(FileList)) { Clear_Selection(); return; }

    char nome[64]; uint32_t tam=0; uint8_t attr=0;
    GUI_ListView_GetItem(FileList,idx,nome,&tam,&attr);
    strncpy(g_sel_name,nome,63); g_sel_name[63]='\0';
    g_sel_attr=attr;
    g_ent_sel=idx;

    uint64_t agora=agora_ms();
    uint64_t delta=agora-g_last_click_ms;
    bool dbl=false;
    if (allow_open && idx==g_last_idx && g_click_liberado)
        if (delta>0 && delta<=DBLCLICK_MS) dbl=true;

    g_last_idx=idx;
    g_last_click_ms=agora;
    g_click_liberado=false;

    if (attr & ATTR_DIR) {
        GUI_Edit_SetText(ActionEdit,nome);
        if (dbl) {
            if (strcmp(nome,"..")==0) Go_Up();
            else {
                char novo[PATH_CAP];
                path_join(novo,sizeof(novo),edit_text(PathEdit),nome);
                Carregar_Diretorio(novo);
            }
        }
        return;
    }

    GUI_Edit_SetText(ActionEdit,nome);
    if (ends_ci(nome,".ELF")) GUI_Edit_SetText(ExecEdit,nome);
    if (dbl && ends_ci(nome,".ELF")) Op_Exec();
}

static void OnListClick(void* sender,int index){(void)sender;Apply_Selection(index,true);}

static void Open_Selected(void) {
    if (!g_sel_name[0]) return;
    if (g_sel_attr & ATTR_DIR) {
        if (strcmp(g_sel_name,"..")==0) Go_Up();
        else {
            char novo[PATH_CAP];
            path_join(novo,sizeof(novo),edit_text(PathEdit),g_sel_name);
            Carregar_Diretorio(novo);
        }
        return;
    }
    if (ends_ci(g_sel_name,".ELF")) {
        GUI_Edit_SetText(ExecEdit,g_sel_name);
        Op_Exec();
    }
}

static void List_Move(int delta) {
    if (!FileList) return;
    int count=GUI_ListView_GetCount(FileList);
    if (count<=0) return;
    int idx=FileList->LVItemIndex;
    if (idx<0) idx=(delta>0)?0:count-1;
    else idx+=delta;
    GUI_ListView_SetIndex(FileList,idx);
    Apply_Selection(FileList->LVItemIndex,false);
}

static void Mostrar_Ajuda(void) {
    Log_Debug("--- COMO USAR ---");
    Log_Debug("Arvore: [+] expande, nome navega. Scrollbar arrastavel.");
    Log_Debug("Icones: clique selecciona, duplo clique abre.");
    Log_Debug("Acao: nome para Nova Pasta / Renomear / Deletar.");
    Log_Debug("Copiar: cp origem destino   (aceita C: e D:)");
    Log_Debug("Mover:  mv origem destino");
    Log_Debug("Teclas: F5 reler, Backspace subir, Del apagar, Enter abrir.");
}

static void Executar_Accao(int ac) {
    switch(ac) {
        case AC_NEWDIR:   Op_NewDir(); break;
        case AC_DELETE:   Op_Delete(); break;
        case AC_RENAME:   Op_CopyOrRename(true); break;
        case AC_COPY:     Op_CopyOrRename(false); break;
        case AC_EXEC:     Op_Exec(); break;
        case AC_REFRESH:  Carregar_Diretorio(edit_text(PathEdit)); break;
        case AC_VISTA_IC: g_vista=VISTA_ICONES; break;
        case AC_VISTA_DET:g_vista=VISTA_DETALHES; break;
        case AC_BACK:     Hist_Back(); break;
        case AC_FWD:      Hist_Forward(); break;
        case AC_UP:       Go_Up(); break;
        case AC_ROOT: {
            char r[8]; drive_root_str(r,sizeof(r),g_drive);
            Carregar_Diretorio(r);
            break; }
        case AC_HELP:     Mostrar_Ajuda(); break;
        case AC_CLEARLOG: if(DebugMemo) GUI_Memo_Clear(DebugMemo); break;
        case AC_FECHAR:
            if (my_app_slot>=0) IPC_WINDOW_LIST[my_app_slot].is_active=0;
            break;
    }
}

/* ============================================================================
   [14] HELPERS GRAFICOS
============================================================================ */

static void Ret(int x,int y,int w,int h,uint32_t c){
    if(w>0&&h>0) graphics_fill_rect(x,y,w,h,c);
}
static void Moldura95(int x,int y,int w,int h,bool afundado){
    uint32_t cl = afundado ? C_SOMBRA : C_BRANCO;
    uint32_t es = afundado ? C_BRANCO : C_SOMBRA;
    uint32_t ce = C_SOMBRA_ESC;
    Ret(x,y,w,1,cl); Ret(x,y,1,h,cl);
    Ret(x,y+h-1,w,1,es); Ret(x+w-1,y,1,h,es);
    Ret(x+1,y+1,w-2,1,afundado?ce:C_CINZA_CL);
    Ret(x+1,y+1,1,h-2,afundado?ce:C_CINZA_CL);
}
static void Texto(int x,int y,const char* s,uint32_t c){
    if(s) sys_draw_string(x,y,(char*)s,c,1);
}
static int TextoW(const char* s){ return (int)strlen(s)*8; }

static void Icone_Pasta(int x,int y,int sz,bool aberta){
    int u=sz/16; if(u<1)u=1;
    Ret(x+1*u, y+3*u, 6*u, 2*u, C_PASTA_ESC);
    Ret(x+1*u, y+5*u, 14*u, 9*u, C_PASTA);
    Ret(x+1*u, y+5*u, 14*u, 1*u, 0xFFF0A0);
    Ret(x+1*u, y+13*u,14*u, 1*u, C_PASTA_ESC);
    Ret(x+14*u,y+5*u, 1*u, 9*u, C_PASTA_ESC);
    if(aberta){
        Ret(x+3*u,y+7*u,12*u,6*u,0xFFE890);
        Ret(x+3*u,y+7*u,12*u,1*u,0xFFF8D0);
    }
    Ret(x+1*u,y+4*u,14*u,1*u,C_PRETO);
    Ret(x,y+5*u,1*u,9*u,C_PRETO);
    Ret(x+15*u,y+5*u,1*u,9*u,C_PRETO);
    Ret(x+1*u,y+14*u,14*u,1*u,C_PRETO);
}

static void Icone_Unidade(int x,int y,int sz){
    int u=sz/16; if(u<1)u=1;
    Ret(x+1*u,y+4*u,14*u,8*u,0xC8C8C8);
    Ret(x+1*u,y+4*u,14*u,1*u,C_BRANCO);
    Ret(x+1*u,y+11*u,14*u,1*u,C_SOMBRA);
    Ret(x,y+4*u,1*u,8*u,C_PRETO);
    Ret(x+15*u,y+4*u,1*u,8*u,C_PRETO);
    Ret(x+1*u,y+3*u,14*u,1*u,C_PRETO);
    Ret(x+1*u,y+12*u,14*u,1*u,C_PRETO);
    Ret(x+12*u,y+8*u,2*u,2*u,0x40FF60);
    Ret(x+3*u,y+7*u,7*u,1*u,C_SOMBRA);
}

static void Icone_Ficheiro(int x,int y,int sz,uint32_t cor_selo){
    int u=sz/16; if(u<1)u=1;
    Ret(x+3*u,y+1*u,8*u,14*u,C_BRANCO);
    Ret(x+11*u,y+3*u,3*u,12*u,C_BRANCO);
    Ret(x+3*u,y+1*u,8*u,1*u,C_PRETO);
    Ret(x+2*u,y+1*u,1*u,14*u,C_PRETO);
    Ret(x+3*u,y+15*u,11*u,1*u,C_PRETO);
    Ret(x+14*u,y+3*u,1*u,12*u,C_PRETO);
    Ret(x+11*u,y+1*u,1*u,2*u,C_PRETO);
    Ret(x+12*u,y+2*u,1*u,1*u,C_PRETO);
    Ret(x+13*u,y+3*u,1*u,1*u,C_PRETO);
    Ret(x+11*u,y+2*u,2*u,1*u,C_SOMBRA);
    for(int k=0;k<4;k++)
        Ret(x+4*u,y+(5+k*2)*u,8*u,1*u,0xB0B0B0);
    Ret(x+4*u,y+11*u,6*u,3*u,cor_selo);
}

static uint32_t Cor_Do_Tipo(const char* nome){
    if(ends_ci(nome,".ELF")) return 0x4080E0;
    if(ends_ci(nome,".TXT")) return 0x808080;
    if(ends_ci(nome,".BMP")) return 0xE04080;
    if(ends_ci(nome,".DAT")) return 0xE0A030;
    if(ends_ci(nome,".WAV")) return 0x40C060;
    return 0xA0A0A0;
}

static void Scrollbar95(int x,int y,int h,int total,int vis,int pos,
                        int* out_thumb_y,int* out_thumb_h){
    Ret(x,y,8,h,C_CINZA_CL);

    Ret(x,y,8,12,C_CINZA);
    Moldura95(x,y,8,12,false);
    for(int k=0;k<3;k++) Ret(x+2+k,y+6-k,5-k*2,1,C_PRETO);

    Ret(x,y+h-12,8,12,C_CINZA);
    Moldura95(x,y+h-12,8,12,false);
    for(int k=0;k<3;k++) Ret(x+2+k,y+h-7+k,5-k*2,1,C_PRETO);

    int pista_y=y+12, pista_h=h-24;
    if(pista_h<8) return;
    int th=pista_h*vis/(total>0?total:1);
    if(th<14)th=14;
    if(th>pista_h)th=pista_h;
    int curso=pista_h-th;
    int max=total-vis; if(max<1)max=1;
    int ty=pista_y+(curso*pos)/max;

    if(out_thumb_y)*out_thumb_y=ty;
    if(out_thumb_h)*out_thumb_h=th;

    Ret(x,ty,8,th,C_CINZA);
    Moldura95(x,ty,8,th,false);
    for(int k=0;k<3;k++){
        Ret(x+2,ty+th/2-2+k*2,4,1,C_BRANCO);
        Ret(x+2,ty+th/2-1+k*2,4,1,C_SOMBRA);
    }
}

/* ============================================================================
   [15] MENU
============================================================================ */

static void Menu_Rect(int mi,int* x,int* y,int* w,int* h){
    if(mi<0||mi>=N_MENUS){ *x=*y=*w=*h=0; return; }
    *x=g_menu_x[mi];
    *y=LY_MENU+MENU_H;
    *w=MENU_W;
    *h=g_menu_n[mi]*MENU_ITEM_H+6;
}

static void Menu_Calcular_Geometria(void){
    int x=8;
    for(int i=0;i<N_MENUS;i++){
        int w=TextoW(g_menu_tit[i])+14;
        g_menu_x[i]=x;
        g_menu_w[i]=w;
        x+=w+2;
    }
}

static void Desenhar_MenuBar(void){
    Ret(0,LY_MENU,WIN_W,MENU_H,C_CINZA);
    Ret(0,LY_MENU+MENU_H-1,WIN_W,1,C_SOMBRA);

    Menu_Calcular_Geometria();
    for(int i=0;i<N_MENUS;i++){
        int x=g_menu_x[i], w=g_menu_w[i];
        if(g_menu_aberto==i){
            Ret(x,LY_MENU+2,w,MENU_H-4,C_AZUL_SEL);
            Texto(x+7,LY_MENU+6,g_menu_tit[i],C_BRANCO);
        } else {
            Texto(x+7,LY_MENU+6,g_menu_tit[i],C_TEXTO);
        }
    }
}

static void Desenhar_MenuAberto(void){
    if(g_menu_aberto<0) return;
    int mi=g_menu_aberto;
    const ItemMenu* itens=g_menus[mi];
    int n=g_menu_n[mi];

    int mx,my,mw,mh;
    Menu_Rect(mi,&mx,&my,&mw,&mh);

    Ret(mx+3,my+3,mw,mh,C_SOMBRA_ESC);
    Ret(mx,my,mw,mh,C_CINZA);
    Moldura95(mx,my,mw,mh,false);

    for(int i=0;i<n;i++){
        int iy=my+3+i*MENU_ITEM_H;
        if(strcmp(itens[i].texto,"-")==0){
            Ret(mx+6,iy+MENU_ITEM_H/2,mw-12,1,C_SOMBRA);
            Ret(mx+6,iy+MENU_ITEM_H/2+1,mw-12,1,C_BRANCO);
            continue;
        }
        if(g_menu_hover==i){
            Ret(mx+3,iy,mw-6,MENU_ITEM_H,C_AZUL_SEL);
            Texto(mx+12,iy+7,itens[i].texto,C_BRANCO);
        } else {
            Texto(mx+12,iy+7,itens[i].texto,C_TEXTO);
        }
    }
}

static int Hit_MenuBar(int mx,int my){
    if(my<LY_MENU||my>=LY_MENU+MENU_H) return -1;
    for(int i=0;i<N_MENUS;i++)
        if(mx>=g_menu_x[i] && mx<g_menu_x[i]+g_menu_w[i]) return i;
    return -1;
}

static int Hit_MenuItem(int mx,int my){
    if(g_menu_aberto<0) return -1;
    int x,y,w,h;
    Menu_Rect(g_menu_aberto,&x,&y,&w,&h);
    if(mx<x||mx>=x+w||my<y||my>=y+h) return -1;
    int n=g_menu_n[g_menu_aberto];
    int i=(my-y-3)/MENU_ITEM_H;
    if(i<0||i>=n) return -1;
    if(strcmp(g_menus[g_menu_aberto][i].texto,"-")==0) return -1;
    return i;
}

static bool Ponto_No_MenuAberto(int mx,int my){
    if(g_menu_aberto<0) return false;
    int x,y,w,h;
    Menu_Rect(g_menu_aberto,&x,&y,&w,&h);
    return (mx>=x && mx<x+w && my>=y && my<y+h);
}

static void Menu_Abrir(int i){
    if(g_menu_aberto<0) Motor_Cancelar_Estado();
    g_menu_aberto=i;
    g_menu_hover=-1;
    g_menu_aberto_ms=agora_ms();
}

static void Menu_Fechar(void){
    g_menu_aberto=-1;
    g_menu_hover=-1;
}

static bool Menu_TratarClique(int rx,int ry){
    if(g_menu_aberto>=0){
        int it=Hit_MenuItem(rx,ry);
        if(it>=0){
            int mx,my,mw,mh;
            Menu_Rect(g_menu_aberto,&mx,&my,&mw,&mh);
            int ac=g_menus[g_menu_aberto][it].accao;

            Bloquear_Area(mx,my,mw,mh);
            Menu_Fechar();
            Motor_Cancelar_Estado();
            Executar_Accao(ac);
            return true;
        }
    }

    int mb=Hit_MenuBar(rx,ry);
    if(mb>=0){
        if(mb==g_menu_aberto){
            if(agora_ms()-g_menu_aberto_ms > MENU_TOGGLE_MS){
                int mx,my,mw,mh;
                Menu_Rect(g_menu_aberto,&mx,&my,&mw,&mh);
                Bloquear_Area(mx,my,mw,mh);
                Menu_Fechar();
            }
        } else {
            Menu_Abrir(mb);
        }
        return true;
    }

    if(Ponto_No_MenuAberto(rx,ry)){
        int mx,my,mw,mh;
        Menu_Rect(g_menu_aberto,&mx,&my,&mw,&mh);
        Bloquear_Area(mx,my,mw,mh);
        return true;
    }

    if(g_menu_aberto>=0){
        int mx,my,mw,mh;
        Menu_Rect(g_menu_aberto,&mx,&my,&mw,&mh);
        Bloquear_Area(mx,my,mw,mh);
        Menu_Fechar();
        return true;
    }
    return false;
}

/* ============================================================================
   [16] TOOLBAR
============================================================================ */

static void Montar_Toolbar(void){
    g_tb_n=0;
    int x=MX;
    struct { const char* r; int ac; int w; bool en; } defs[] = {
        { "Voltar",   AC_BACK,     62, Hist_PodeVoltar() },
        { "Avancar",  AC_FWD,      68, Hist_PodeAvancar() },
        { "Subir",    AC_UP,       56, true },
        { "Reler",    AC_REFRESH,  56, true },
        { "Icones",   AC_VISTA_IC, 62, true },
        { "Detalhes", AC_VISTA_DET,72, true },
        { "Nova",     AC_NEWDIR,   54, true },
        { "Copiar",   AC_COPY,     62, true },
        { "Apagar",   AC_DELETE,   62, true }
    };
    for(int i=0;i<9;i++){
        g_tb[g_tb_n].x=x;
        g_tb[g_tb_n].w=defs[i].w;
        g_tb[g_tb_n].rot=defs[i].r;
        g_tb[g_tb_n].accao=defs[i].ac;
        g_tb[g_tb_n].activo=defs[i].en;
        x+=defs[i].w+3;
        g_tb_n++;
    }
}

static void Desenhar_Toolbar(void){
    Ret(0,LY_TOOLBAR,WIN_W,TOOLBAR_H,C_CINZA);
    Ret(0,LY_TOOLBAR,WIN_W,1,C_BRANCO);
    Ret(0,LY_TOOLBAR+TOOLBAR_H-1,WIN_W,1,C_SOMBRA);

    Montar_Toolbar();
    for(int i=0;i<g_tb_n;i++){
        int bx=g_tb[i].x, bw=g_tb[i].w;
        bool press=(g_tb_press==i);
        Ret(bx,LY_TOOLBAR+3,bw,TOOLBAR_H-6,press?C_CINZA_CL:C_CINZA);
        Moldura95(bx,LY_TOOLBAR+3,bw,TOOLBAR_H-6,press);
        uint32_t tc = g_tb[i].activo ? C_TEXTO : C_SOMBRA;
        int tx=bx+(bw-TextoW(g_tb[i].rot))/2+(press?1:0);
        Texto(tx,LY_TOOLBAR+11+(press?1:0),g_tb[i].rot,tc);
    }
}

static int Hit_Toolbar(int mx,int my){
    if(my<LY_TOOLBAR+3||my>=LY_TOOLBAR+TOOLBAR_H-3) return -1;
    for(int i=0;i<g_tb_n;i++)
        if(mx>=g_tb[i].x && mx<g_tb[i].x+g_tb[i].w) return i;
    return -1;
}

/* ============================================================================
   [17] ARVORE — DESENHO E HIT
============================================================================ */

static void Desenhar_Arvore(void){
    int x=MX,y=LY_CONTENT,w=TREE_W,h=CONTENT_H;
    Ret(x,y,w,h,C_TREE_BG);
    Moldura95(x,y,w,h,true);

    Ret(x+2,y+2,w-4,16,C_CINZA);
    Texto(x+6,y+5,"Pastas",C_TEXTO);

    int y0=y+20;
    int vis=(h-24)/TREE_LINE_H;
    if(vis<1) vis=1;
    g_tree_vis=vis;
    Tree_ClampScroll();

    bool precisa_sb=(g_tree_n>vis);
    int area_w = precisa_sb ? (w-12) : (w-4);

    for(int k=0;k<vis;k++){
        int i=g_tree_scroll+k;
        if(i>=g_tree_n) break;
        NoArvore* n=&g_tree[i];
        int iy=y0+k*TREE_LINE_H;
        int ix=x+4+n->nivel*TREE_INDENT;

        bool sel=(i==g_tree_sel);
        if(sel) Ret(x+2,iy,area_w,TREE_LINE_H,C_AZUL_SEL);

        if(n->nivel>0){
            for(int d=0;d<n->nivel;d++){
                int lx=x+4+d*TREE_INDENT+5;
                Ret(lx,iy,1,TREE_LINE_H,C_LINHA_TREE);
            }
            Ret(ix-9,iy+TREE_LINE_H/2,9,1,C_LINHA_TREE);
        }

        if(n->tem_filhos || n->eh_unidade){
            int bx=ix-1, by=iy+TREE_LINE_H/2-4;
            Ret(bx,by,9,9,C_BRANCO);
            Ret(bx,by,9,1,C_SOMBRA); Ret(bx,by,1,9,C_SOMBRA);
            Ret(bx,by+8,9,1,C_SOMBRA); Ret(bx+8,by,1,9,C_SOMBRA);
            Ret(bx+2,by+4,5,1,C_PRETO);
            if(!n->expandido) Ret(bx+4,by+2,1,5,C_PRETO);
        }

        int icx=ix+12;
        if(n->eh_unidade) Icone_Unidade(icx,iy+1,16);
        else Icone_Pasta(icx,iy+1,16,n->expandido);

        Texto(icx+20,iy+5,n->nome,sel?C_BRANCO:C_TEXTO);
    }

    g_sb_tree_activo=precisa_sb;
    if(precisa_sb){
        g_sb_tree_x=x+w-10;
        g_sb_tree_y=y0;
        g_sb_tree_h=h-24;
        Scrollbar95(g_sb_tree_x,g_sb_tree_y,g_sb_tree_h,
                    g_tree_n,vis,g_tree_scroll,
                    &g_sb_thumb_y,&g_sb_thumb_h);
    }
}

static int Hit_Tree(int mx,int my){
    if(mx<MX||mx>=MX+TREE_W) return -1;
    if(g_sb_tree_activo && mx>=g_sb_tree_x) return -1;
    if(my<LY_CONTENT+20||my>=LY_CONTENT+CONTENT_H) return -1;
    int k=(my-(LY_CONTENT+20))/TREE_LINE_H;
    int i=g_tree_scroll+k;
    if(i<0||i>=g_tree_n) return -1;
    return i;
}

static int Hit_TreeSB(int mx,int my){
    if(!g_sb_tree_activo) return 0;
    if(mx<g_sb_tree_x||mx>=g_sb_tree_x+8) return 0;
    if(my<g_sb_tree_y||my>=g_sb_tree_y+g_sb_tree_h) return 0;
    if(my<g_sb_tree_y+12) return 1;
    if(my>=g_sb_tree_y+g_sb_tree_h-12) return 2;
    if(my>=g_sb_thumb_y&&my<g_sb_thumb_y+g_sb_thumb_h) return 5;
    if(my<g_sb_thumb_y) return 3;
    return 4;
}

static bool Hit_Tree_Box(int mx,int i){
    if(i<0||i>=g_tree_n) return false;
    int ix=MX+4+g_tree[i].nivel*TREE_INDENT;
    return (mx>=ix-2 && mx<ix+10);
}

/* ============================================================================
   [18] ICONES — DESENHO E HIT
============================================================================ */

static void Desenhar_Files_Icones(void){
    int x=FILES_X,y=LY_CONTENT,w=FILES_W,h=CONTENT_H;
    Ret(x,y,w,h,C_BRANCO);
    Moldura95(x,y,w,h,true);

    int cols=IC_COLS; if(cols<1)cols=1;
    int linhas_vis=(h-6)/IC_CELL_H;
    if(linhas_vis<1) linhas_vis=1;
    int total_linhas=(g_ent_n+cols-1)/cols;

    g_ic_linhas_vis=linhas_vis;
    g_ic_total_linhas=total_linhas;
    Ic_ClampScroll();

    bool precisa_sb=(total_linhas>linhas_vis);
    g_sb_ic_activo=precisa_sb;
    int area_w = precisa_sb ? (w-12) : (w-4);

    for(int k=0;k<linhas_vis*cols;k++){
        int idx=(g_scroll_ic*cols)+k;
        if(idx>=g_ent_n) break;
        int lin=k/cols, col=k%cols;
        int cx=x+4+col*IC_CELL_W;
        int cy=y+4+lin*IC_CELL_H;
        if(cx+IC_CELL_W > x+area_w+2) continue;

        Entrada* e=&g_ent[idx];
        bool sel=(idx==g_ent_sel);

        int ix=cx+(IC_CELL_W-IC_SIZE)/2;
        int iy=cy+2;
        if(e->attr & ATTR_DIR){
            if(strcmp(e->nome,"..")==0) Icone_Pasta(ix,iy,IC_SIZE,true);
            else Icone_Pasta(ix,iy,IC_SIZE,false);
        } else {
            Icone_Ficheiro(ix,iy,IC_SIZE,Cor_Do_Tipo(e->nome));
        }

        char rot[24];
        int maxch=(IC_CELL_W-6)/8;
        int ln=(int)strlen(e->nome);
        if(ln>maxch){
            strncpy(rot,e->nome,maxch-2);
            rot[maxch-2]='.'; rot[maxch-1]='.';
            rot[maxch]='\0';
        } else {
            strncpy(rot,e->nome,sizeof(rot)-1);
            rot[sizeof(rot)-1]='\0';
        }
        int tw=TextoW(rot);
        int tx=cx+(IC_CELL_W-tw)/2;
        int ty=cy+IC_SIZE+6;
        if(sel){
            Ret(tx-2,ty-1,tw+4,11,C_AZUL_SEL);
            Texto(tx,ty,rot,C_BRANCO);
        } else {
            Texto(tx,ty,rot,C_TEXTO);
        }
    }

    if(precisa_sb){
        g_sb_ic_x=x+w-10;
        Scrollbar95(g_sb_ic_x,y+2,h-4,
                    total_linhas,linhas_vis,g_scroll_ic,NULL,NULL);
    }
}

static int Hit_Icone(int mx,int my){
    if(g_vista!=VISTA_ICONES) return -1;
    if(mx<FILES_X+2||mx>=FILES_X+FILES_W-2) return -1;
    if(g_sb_ic_activo && mx>=g_sb_ic_x) return -1;
    if(my<LY_CONTENT+2||my>=LY_CONTENT+CONTENT_H-2) return -1;
    int col=(mx-(FILES_X+4))/IC_CELL_W;
    int lin=(my-(LY_CONTENT+4))/IC_CELL_H;
    int cols=IC_COLS; if(cols<1)cols=1;
    if(col<0||col>=cols) return -1;
    int idx=(g_scroll_ic+lin)*cols+col;
    if(idx<0||idx>=g_ent_n) return -1;
    return idx;
}

static int Hit_IcSB(int mx,int my){
    if(!g_sb_ic_activo) return 0;
    if(mx<g_sb_ic_x||mx>=g_sb_ic_x+8) return 0;
    if(my<LY_CONTENT||my>=LY_CONTENT+CONTENT_H) return 0;
    if(my<LY_CONTENT+14) return 1;
    if(my>=LY_CONTENT+CONTENT_H-14) return 2;
    return 3;
}

/* ============================================================================
   [19] BARRA DE ESTADO
============================================================================ */

static void Desenhar_Status(void){
    int y=LY_STATUS;
    Ret(0,y,WIN_W,WIN_H-y-2,C_CINZA);
    Ret(0,y,WIN_W,1,C_SOMBRA);
    Ret(0,y+1,WIN_W,1,C_BRANCO);

    int p1=MX, w1=300;
    int p2=p1+w1+4, w2=200;
    int p3=p2+w2+4, w3=WIN_W-p3-MX;

    Moldura95(p1,y+4,w1,18,true);
    Moldura95(p2,y+4,w2,18,true);
    Moldura95(p3,y+4,w3,18,true);

    char b[128];
    IntToStr(g_ent_n,b);
    strcat(b," objecto(s)");
    Texto(p1+6,y+9,b,C_TEXTO);

    if(g_sel_name[0]){
        strncpy(b,g_sel_name,60); b[60]='\0';
        Texto(p2+6,y+9,b,C_TEXTO);
    } else Texto(p2+6,y+9,"(nada seleccionado)",C_TEXTO_MUT);

    char r[8]; drive_root_str(r,sizeof(r),g_drive);
    strncpy(b,r,60); b[60]='\0';
    strcat(b,"  ");
    strcat(b, g_vista==VISTA_ICONES ? "Icones" : "Detalhes");
    Texto(p3+6,y+9,b,C_TEXTO);
}

/* ============================================================================
   [20] TECLADO
============================================================================ */

static bool Foco_Em_Edit(void){
    return (MyApp.ActiveFocus==PathEdit   ||
            MyApp.ActiveFocus==FilterEdit ||
            MyApp.ActiveFocus==ActionEdit ||
            MyApp.ActiveFocus==ExecEdit);
}

static bool Handle_App_Key(char key){
    if(key==0) return false;
    unsigned char uk=(unsigned char)key;

    if(uk==KEY_F5){ Carregar_Diretorio(edit_text(PathEdit)); return true; }

    if(uk==27 && g_menu_aberto>=0){ Menu_Fechar(); return true; }

    if(g_menu_aberto>=0){
        int n=g_menu_n[g_menu_aberto];
        if(uk==KEY_DOWN){
            int i=g_menu_hover;
            for(int k=0;k<n;k++){
                i=(i+1)%n;
                if(strcmp(g_menus[g_menu_aberto][i].texto,"-")!=0) break;
            }
            g_menu_hover=i; return true;
        }
        if(uk==KEY_UP){
            int i=g_menu_hover<0?0:g_menu_hover;
            for(int k=0;k<n;k++){
                i=(i-1+n)%n;
                if(strcmp(g_menus[g_menu_aberto][i].texto,"-")!=0) break;
            }
            g_menu_hover=i; return true;
        }
        if(uk==KEY_LEFT){
            Menu_Abrir((g_menu_aberto-1+N_MENUS)%N_MENUS); return true;
        }
        if(uk==KEY_RIGHT){
            Menu_Abrir((g_menu_aberto+1)%N_MENUS); return true;
        }
        if(key=='\n'||key=='\r'){
            if(g_menu_hover>=0){
                int ac=g_menus[g_menu_aberto][g_menu_hover].accao;
                Menu_Fechar();
                Executar_Accao(ac);
            }
            return true;
        }
        return true;
    }

    if(key=='\n'||key=='\r'){
        if(MyApp.ActiveFocus==PathEdit)  { Carregar_Diretorio(edit_text(PathEdit)); return true; }
        if(MyApp.ActiveFocus==FilterEdit){ Carregar_Diretorio(edit_text(PathEdit)); return true; }
        if(MyApp.ActiveFocus==ExecEdit)  { Op_Exec(); return true; }
        if(MyApp.ActiveFocus==ActionEdit){ Op_NewDir(); return true; }
        if(MyApp.ActiveFocus==FileList)  { Open_Selected(); return true; }
        return false;
    }

    if(Foco_Em_Edit()) return false;

    if(uk==KEY_UP)   { List_Move(-1); return true; }
    if(uk==KEY_DOWN) { List_Move(+1); return true; }
    if(uk==KEY_LEFT) { List_Move(-1); return true; }
    if(uk==KEY_RIGHT){ List_Move(+1); return true; }
    if(uk==KEY_DEL)  { Op_Delete(); return true; }
    if(key=='\b')    { Go_Up(); return true; }

    if(MyApp.ActiveFocus!=FileList){
        if(uk==KEY_PGUP){ Tree_Scroll(-g_tree_vis); return true; }
        if(uk==KEY_PGDN){ Tree_Scroll(+g_tree_vis); return true; }
    }
    return false;
}

/* ============================================================================
   [21] IPC, FLUSH E O PORTAO DO MOTOR
============================================================================ */

typedef struct {
    uint8_t dummy[sizeof(IPC_WINDOW_LIST[0])];
    volatile uint8_t fila_teclado_virtual;
    volatile uint8_t tem_evento_teclado;
} __attribute__((packed)) AppWindowInfoExtended;

static char Obter_Tecla_Entrada(void){
    if(my_app_slot<0) return 0;
    AppWindowInfoExtended* ext=(AppWindowInfoExtended*)&IPC_WINDOW_LIST[my_app_slot];
    if(ext->tem_evento_teclado==1){
        char key=(char)ext->fila_teclado_virtual;
        ext->tem_evento_teclado=0;
        return key;
    }
    return get_key();
}

static void Flush_Grafico_Janela(void){
    if(my_app_slot<0||!MyApp.MainWindow) return;
    gui_draw_form((TForm*)MyApp.MainWindow);
    gui_render_form((TForm*)MyApp.MainWindow);

    Desenhar_MenuBar();
    Desenhar_Toolbar();
    Desenhar_Arvore();
    if(g_vista==VISTA_ICONES) Desenhar_Files_Icones();
    Desenhar_Status();
    Desenhar_MenuAberto();

    OS_IPC_FlipBuffers(my_app_slot,WIN_W,WIN_H);
}

static void Tratar_Fechamento_Software(void){
    if(my_app_slot<0) return;
    fs_close();
    sys_fs_release();
    if(MyApp.MainWindow) gui_set_prop(MyApp.MainWindow,PROP_VISIBLE,0);
    uint32_t* b0=(uint32_t*)(uintptr_t)IPC_WINDOW_LIST[my_app_slot].buffer_ptr_0;
    uint32_t* b1=(uint32_t*)(uintptr_t)IPC_WINDOW_LIST[my_app_slot].buffer_ptr_1;
    if(b0) memset(b0,0,WIN_W*WIN_H*4);
    if(b1) memset(b1,0,WIN_W*WIN_H*4);
    IPC_WINDOW_LIST[my_app_slot].is_active=0;
    sys_sleep(50);
}

static bool Clique_Em_Texto(int rx,int ry){
    TGUIControl* alvos[]={ PathEdit, FilterEdit, ActionEdit, ExecEdit, DebugMemo };
    for(size_t i=0;i<sizeof(alvos)/sizeof(alvos[0]);i++){
        TGUIControl* c=alvos[i];
        if(c && rx>=c->Left && rx<c->Left+c->Width &&
                ry>=c->Top && ry<c->Top+c->Height) return true;
    }
    if(g_vista==VISTA_DETALHES && FileList){
        if(rx>=FileList->Left && rx<FileList->Left+FileList->Width &&
           ry>=FileList->Top && ry<FileList->Top+FileList->Height) return true;
    }
    return false;
}

static void Buttons_Release(void){
    TGUIControl* btns[]={ BtnNewDir,BtnRename,BtnCopy,BtnDel,BtnExecutar };
    for(size_t i=0;i<sizeof(btns)/sizeof(btns[0]);i++)
        if(btns[i]&&btns[i]->KernelHandle)
            gui_set_prop((void*)btns[i]->KernelHandle,PROP_STATE,0);
    g_tb_press=-1;
}

/* portao unico: as guardas dentro, nenhum ramo escapa */
static bool Motor_Recebe_Clique(int rx,int ry){
    if(g_clique_nosso) return false;
    if(g_menu_aberto>=0) return false;
    if(Area_Bloqueada(rx,ry)) return false;
    if(Clique_Eco(rx,ry)) return false;

    if(Clique_Em_Texto(rx,ry)){
        g_mouse_hold_timer=0;
        g_campo_down=true;
        events_process_mouse(rx,ry,1,0);
        GUI_ProcessMouseClick(&MyApp,rx,ry);
        return true;
    }

    g_mouse_hold_timer=3;
    TGUIControl* btns[]={BtnNewDir,BtnRename,BtnCopy,BtnDel,BtnExecutar};
    for(size_t i=0;i<sizeof(btns)/sizeof(btns[0]);i++){
        TGUIControl* b=btns[i];
        if(b && rx>=b->Left && rx<b->Left+b->Width &&
                ry>=b->Top && ry<b->Top+b->Height){
            gui_set_prop((void*)b->KernelHandle,PROP_STATE,2);
            break;
        }
    }
    events_process_mouse(rx,ry,1,0);
    GUI_ProcessMouseClick(&MyApp,rx,ry);
    return true;
}

/* ============================================================================
   [22] ARRANQUE
============================================================================ */

static void Arranque_Listar_C(void){
    if(!FileList) return;

    g_drive='C';
    g_ultimo_rc_drive=DRIVE_OK;

    sys_set_drive(DEV_SATA);
    sys_fs_release();

    GUI_ListView_Clear(FileList);
    Clear_Selection();
    g_ent_n=0; g_ent_sel=-1; g_scroll_ic=0;

    int rc=sys_fat_chdir("C:/");
    if(rc!=0) sys_fat_chdir("/");
    sys_fs_release();

    char nome[64];
    file_info_t md;
    int idx=0,itens=0,pastas=0;
    uint64_t total=0;

    while(idx<2048 && sys_fat_readdir(idx,nome,&md)==1){
        if(strcmp(nome,".")!=0 && strcmp(nome,"..")!=0){
            GUI_ListView_AddItem(FileList,nome,md.size,md.attributes);
            if(g_ent_n<MAX_ENTRADAS){
                strncpy(g_ent[g_ent_n].nome,nome,63);
                g_ent[g_ent_n].nome[63]='\0';
                g_ent[g_ent_n].tamanho=md.size;
                g_ent[g_ent_n].attr=md.attributes;
                g_ent_n++;
            }
            itens++;
            if(md.attributes&ATTR_DIR) pastas++;
            else total+=md.size;
        }
        idx++;
    }
    sys_fs_release();

    Atualizar_Status("C:/",itens,pastas,total);
    GUI_Edit_SetText(PathEdit,"C:/");
    Hist_Push("C:/");

    Tree_Init();
    Tree_Sincronizar("C:/");
}

/* ============================================================================
   [23] MAIN
============================================================================ */

int main(int argc,char* argv[]){
    (void)argc;(void)argv;
    bool primeiro_desenho=true,ultimo_estado_foco=false;

    graphics_init_app(WIN_W,WIN_H);
    wm_init();
    my_app_slot=OS_IPC_RegisterApp(APP_TITLE,WIN_W,WIN_H);
    if(my_app_slot==-1) return -1;
    graphics_set_slot(my_app_slot);
    GUI_InitApplication(&MyApp,my_app_slot,APP_TITLE,WIN_W,WIN_H);
    if(MyApp.MainWindow) gui_set_prop(MyApp.MainWindow,PROP_COLOR,C_CINZA);

    Menu_Calcular_Geometria();

    GUI_CreateLabel(&MyApp,MX,LY_ADDR+5,"Endereco:");
    PathEdit=GUI_CreateEdit(&MyApp,MX+76,LY_ADDR,300,ADDR_H,"C:/",NULL);
    GUI_CreateLabel(&MyApp,MX+386,LY_ADDR+5,"Filtro:");
    FilterEdit=GUI_CreateEdit(&MyApp,MX+436,LY_ADDR,120,ADDR_H,"",NULL);
    GUI_CreateButton(&MyApp,MX+564,LY_ADDR,70,ADDR_H,"Ir",OnGo);
    GUI_CreateButton(&MyApp,MX+640,LY_ADDR,70,ADDR_H,"Subir",OnUp);
    GUI_CreateButton(&MyApp,MX+716,LY_ADDR,70,ADDR_H,"Reler",OnRefresh);

    FileList=GUI_CreateListViewEx(&MyApp,FILES_X,LY_CONTENT,FILES_W,CONTENT_H,OnListClick);

    GUI_CreateLabel(&MyApp,MX,LY_ACTION+5,"Acao:");
    ActionEdit=GUI_CreateEdit(&MyApp,MX+50,LY_ACTION,WIN_W-MX*2-50,24,"",NULL);

    BtnNewDir=GUI_CreateButton(&MyApp,MX,      LY_BTNS,160,26,"Nova Pasta",OnNewDir);
    BtnRename=GUI_CreateButton(&MyApp,MX+168,  LY_BTNS,160,26,"Renomear/Mover",OnRename);
    BtnCopy  =GUI_CreateButton(&MyApp,MX+336,  LY_BTNS,160,26,"Copiar",OnCopy);
    BtnDel   =GUI_CreateButton(&MyApp,MX+504,  LY_BTNS,160,26,"Deletar",OnDelete);
    BtnExecutar=GUI_CreateButton(&MyApp,MX+672,LY_BTNS,192,26,"Executar",OnExec);

    GUI_CreateLabel(&MyApp,MX,LY_EXEC+5,"Exec:");
    ExecEdit=GUI_CreateEdit(&MyApp,MX+50,LY_EXEC,WIN_W-MX*2-50,24,"",NULL);

    LabelStatus=GUI_CreateLabel(&MyApp,MX,LY_STATUS+9,"0 objecto(s)");
    DebugMemo=NULL;

    MyApp.ActiveFocus=PathEdit;
    g_focused_control=(void*)PathEdit->KernelHandle;
    GUI_Edit_SetFocus(PathEdit);

    Arranque_Listar_C();
    Flush_Grafico_Janela();

    while(1){
        if(IPC_WINDOW_LIST[my_app_slot].is_active==0){
            Tratar_Fechamento_Software();
            break;
        }

        bool redraw=false;
        if(primeiro_desenho){primeiro_desenho=false;redraw=true;}

        bool focado=(IPC_CONTROL->active_focus_slot==my_app_slot);
        if(focado!=ultimo_estado_foco){
            ultimo_estado_foco=focado;
            if(MyApp.MainWindow)((TForm*)MyApp.MainWindow)->ActiveFocus=focado;
            if(!focado){
                Menu_Fechar();
                Motor_Cancelar_Estado();
                g_arrastando_sb=false;
                g_press_ativa=false;
                g_clique_nosso=false;
                g_campo_down=false;
            }
            redraw=true;
        }

        /* arrasto do thumb da arvore */
        if(g_arrastando_sb){
            mouse_t mm; get_mouse(&mm);
            if(mm.buttons & 1){
                int ly=(int)mm.y - IPC_WINDOW_LIST[my_app_slot].y;
                int alvo=ly-g_arrasto_offset;
                int pista_y=g_sb_tree_y+12;
                int pista_h=g_sb_tree_h-24;
                int curso=pista_h-g_sb_thumb_h;
                if(curso>0){
                    int rel=alvo-pista_y;
                    if(rel<0)rel=0;
                    if(rel>curso)rel=curso;
                    int max=g_tree_n-g_tree_vis; if(max<1)max=1;
                    int novo=(rel*max)/curso;
                    if(novo!=g_tree_scroll){
                        g_tree_scroll=novo;
                        Tree_ClampScroll();
                        redraw=true;
                    }
                }
            } else {
                g_arrastando_sb=false;
            }
        }

        /* hover do menu enquanto a pressao dura */
        if(g_menu_aberto>=0 && g_press_ativa){
            int h=Hit_MenuItem(g_mx,g_my);
            if(h!=g_menu_hover){ g_menu_hover=h; redraw=true; }
        }

        /* teclado */
        if(focado){
            char key=Obter_Tecla_Entrada();
            if(key!=0){
                if(!Handle_App_Key(key)) GUI_ProcessKeyboard(&MyApp,key);
                redraw=true;
            }
        }

        /* ==============================================================
           RATO
           
           [FIX 1] g_press_ativa detecta o reenvio do Explorer.
           So o PRIMEIRO clique age; os seguintes alimentam arrastos.
        ============================================================== */
        if(IPC_WINDOW_LIST[my_app_slot].has_click_event==1){
            IPC_WINDOW_LIST[my_app_slot].has_click_event=0;
            g_quiet_frames=0;

            if(focado){
                int rx=IPC_WINDOW_LIST[my_app_slot].local_click_x;
                int ry=IPC_WINDOW_LIST[my_app_slot].local_click_y;
                g_ultimo_x=rx; g_ultimo_y=ry;
                g_mx=rx; g_my=ry;

                /* --- REENVIO: so arrastos legitimos --- */
                if(g_press_ativa){
                    if(g_campo_down && Clique_Em_Texto(rx,ry)){
                        events_process_mouse(rx,ry,1,0);
                        GUI_ProcessMouseClick(&MyApp,rx,ry);
                        redraw=true;
                    }
                    /* o thumb da arvore e tratado fora, pelo get_mouse */
                }
                /* --- PRIMEIRO clique desta pressao --- */
                else{
                    g_press_ativa=true;

                    /* 1. MENU — prioridade maxima */
                    if(Menu_TratarClique(rx,ry)){
                        g_clique_nosso=true;
                        g_mouse_hold_timer=0;
                        redraw=true;
                    }
                    else{
                        int zt=Hit_TreeSB(rx,ry);
                        int zi=(g_vista==VISTA_ICONES)?Hit_IcSB(rx,ry):0;
                        int tb=Hit_Toolbar(rx,ry);
                        int ti=Hit_Tree(rx,ry);
                        int ii=(g_vista==VISTA_ICONES)?Hit_Icone(rx,ry):-1;

                        /* 2. scrollbar da arvore */
                        if(zt){
                            g_clique_nosso=true;
                            switch(zt){
                                case 1: Tree_Scroll(-1); g_mouse_hold_timer=0; break;
                                case 2: Tree_Scroll(+1); g_mouse_hold_timer=0; break;
                                case 3: Tree_Scroll(-g_tree_vis); g_mouse_hold_timer=0; break;
                                case 4: Tree_Scroll(+g_tree_vis); g_mouse_hold_timer=0; break;
                                case 5:
                                    g_arrastando_sb=true;
                                    g_arrasto_offset=ry-g_sb_thumb_y;
                                    g_mouse_hold_timer=0;
                                    break;
                            }
                            redraw=true;
                        }
                        /* 3. scrollbar dos icones */
                        else if(zi){
                            g_clique_nosso=true;
                            g_mouse_hold_timer=0;
                            if(zi==1) Ic_Scroll(-1);
                            else if(zi==2) Ic_Scroll(+1);
                            else {
                                int pista_y=LY_CONTENT+14;
                                int pista_h=CONTENT_H-28;
                                int rel=ry-pista_y;
                                int max=g_ic_total_linhas-g_ic_linhas_vis;
                                if(max<1)max=1;
                                if(rel<0)rel=0;
                                if(rel>pista_h)rel=pista_h;
                                g_scroll_ic=(rel*max)/pista_h;
                                Ic_ClampScroll();
                            }
                            redraw=true;
                        }
                        /* 4. toolbar */
                        else if(tb>=0){
                            g_clique_nosso=true;
                            if(g_tb[tb].activo){
                                g_tb_press=tb;
                                g_mouse_hold_timer=3;
                                Executar_Accao(g_tb[tb].accao);
                            }
                            redraw=true;
                        }
                        /* 5. arvore */
                        else if(ti>=0){
                            g_clique_nosso=true;
                            g_mouse_hold_timer=0;
                            if(Hit_Tree_Box(rx,ti)){
                                if(g_tree[ti].expandido) Tree_Recolher(ti);
                                else Tree_Expandir(ti);
                                Tree_ClampScroll();
                            } else {
                                g_tree_sel=ti;
                                Carregar_Diretorio(g_tree[ti].caminho);
                            }
                            redraw=true;
                        }
                        /* 6. icones */
                        else if(ii>=0){
                            g_clique_nosso=true;
                            g_mouse_hold_timer=0;
                            g_ent_sel=ii;
                            GUI_ListView_SetIndex(FileList,ii);
                            Apply_Selection(ii,true);
                            redraw=true;
                        }
                        /* 7. portao do motor */
                        else{
                            g_clique_nosso=false;
                            if(Motor_Recebe_Clique(rx,ry)) redraw=true;
                        }
                    }

                    Registar_Processado(rx,ry);
                }
            }
        } else {
            if(g_quiet_frames<MOUSE_QUIET_RELEASE) g_quiet_frames++;
        }

        if(g_mouse_hold_timer>0){
            g_mouse_hold_timer--;
            if(g_mouse_hold_timer==0){ Buttons_Release(); redraw=true; }
        }

        /* --------------------------------------------------------------
           RELEASE — fim da pressao
           
           [FIX 3] se o primeiro clique foi nosso, nada vai ao motor.
        -------------------------------------------------------------- */
        if(g_quiet_frames>=MOUSE_QUIET_RELEASE && g_press_ativa){
            if(!g_clique_nosso && g_menu_aberto<0 && g_bloq_frames<=0 &&
               !Area_Bloqueada(g_ultimo_x,g_ultimo_y)){
                events_process_mouse(g_ultimo_x,g_ultimo_y,0,0);
            }
            GUI_MouseRelease(&MyApp);

            g_press_ativa=false;
            g_clique_nosso=false;
            g_campo_down=false;
            g_arrastando_sb=false;
            g_click_liberado=true;
            redraw=true;
        }

        if(g_bloq_frames>0) g_bloq_frames--;

        if(redraw) Flush_Grafico_Janela();
        sys_sleep(focado?16:32);
    }

    sys_exit();
    return 0;
}
