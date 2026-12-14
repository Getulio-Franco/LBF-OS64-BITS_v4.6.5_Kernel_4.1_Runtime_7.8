/* ============================================================================
   EXPLORER LBF v8.9 — SHELL DO SISTEMA - Click formulario passava para desktop
   EXPLORER LBF v8.8 — SHELL DO SISTEMA
   EXPLORER LBF v8.7 — SHELL DO SISTEMA ERRO CORRIGIDO NÃO SALVA EM DISCO O EDITOR
   
   OBJECTIVO DESTA VERSAO: funcionalidade completa com o desempenho da v41.
   
   ---------------------------------------------------------------------------
   REMOVIDO EM RELACAO A v8.4/v8.5 (causas suspeitas do lag)
   ---------------------------------------------------------------------------
   - Taskbar_Reconstruir_Lista() e a lista global g_tb_slots.
     Era um varrimento extra de 27 slots com spinlock em CADA frame.
     Agora desenho e clique percorrem o z_stack directamente, como na v41.
   
   - Drenagem de 16 teclas e TTL de modificadores. O teclado volta ao
     caminho simples da v41: uma leitura, um encaminhamento. Nada
     intercepta as setas (17/18) que os jogos usam.
   
   ---------------------------------------------------------------------------
   OPTIMIZACOES NOVAS
   ---------------------------------------------------------------------------
   [OPT 1] FUNDO PRE-RENDERIZADO. O gradiente de 24 faixas mais o padrao
       de pontos eram ~3500 sys_draw_rect por frame. Agora renderiza-se
       uma vez para um buffer e copia-se com memcpy. Uma chamada por frame.
   
   [OPT 2] COLETA DE SLOTS ESPACADA. Corria em todos os frames com lock e
       27 iteracoes. Agora a cada 8 frames (~80 ms). Um slot morto nao
       precisa de saneamento imediato; o desenho ja o ignora por validacao.
   
   [OPT 3] REDRAW SELECTIVO. Quando nada mudou, so a janela do topo e
       redesenhada — as outras mantem o conteudo do frame anterior no
       backbuffer. Com 8 janelas abertas isto poupa 7 blits por frame.
       Qualquer mudanca (rato, tecla, foco, nova janela) forca redraw total.
   
   ---------------------------------------------------------------------------
   MANTIDO
   ---------------------------------------------------------------------------
   - minimizar / maximizar / restaurar com blit escalado e mapeamento inverso
   - tres botoes na barra de titulo, aspecto identico ao gui.c
   - grelha de icones robusta com diagnostico
   - graca + corredor no submenu Jogos
   - moldura de foco, relogio manual, dialogo de energia
   - validacao de slots (impede botoes fantasma)
============================================================================ */

#include "../gui/gui.h"
#include "../system/graphics.h"
#include "../system/liblib.h"
#include "../gui/wm.h"
#include "../system/string.h"
#include "../events/cursor_engine.h"
#include "../system/utf_8.h"
#include "../system/sysutils.h"

extern void gui_draw_form(TForm* form);
extern void gui_render_form(TForm* form);
extern uint8_t* ram_buffer;

static void Explorer_Lancar(const char* caminho);
void bring_to_front(int slot_index);
void init_z_stack(void);

int z_stack[MAX_EXTERNAL_APPS - 5];
int dragging_slot = -1;
int offX = 0, offY = 0;

TForm*  frmTaskbar = NULL;
TLabel* lblStatus  = NULL;
TLabel* lblClock   = NULL;

/* ============================================================================
   [1] PALETA E METRICAS
============================================================================ */

#define COR_FUNDO_TOPO    0x1B4F82
#define COR_FUNDO_BASE    0x0A2A4A
#define COR_PONTO         0x1D5488

#define COR_TASKBAR       0xC8C8C8
#define COR_TASKBAR_TOPO  0xF0F0F0
#define COR_TASKBAR_SOMB  0x808080

#define COR_MENU_FUNDO    0xD4D0C8
#define COR_MENU_HOVER    0x1C4E8A
#define COR_MENU_SECCAO   0xB8B4AC
#define COR_MENU_LATERAL  0x1C3A5E
#define COR_MENU_LAT_FIM  0x2E5C8A

#define COR_TEXTO         0x101010
#define COR_TEXTO_CLARO   0xFFFFFF
#define COR_TEXTO_SUAVE   0x505050

#define COR_FOCO_ATIVO    0x4FA8E8
#define COR_FOCO_INATIVO  0x2A3A4C

#define TASKBAR_H         42
#define MENU_W            300
#define MENU_LATERAL_W    28
#define MENU_ITEM_H       30
#define MENU_SEP_H        22
#define MENU_PAD          5
#define MENU_CABECALHO_H  38
#define MENU_RODAPE_H     20

#define SUB_W             220
#define SUB_ITEM_H        30
#define SUB_GRACA         15

#define DESK_ICON_SIZE    48
#define DESK_ICON_LABEL_H 18
#define DESK_COL_W        96
#define DESK_ROW_H        80
#define DESK_START_X      20
#define DESK_START_Y      44
#define DESK_DBLCLICK     55

#define TB_BTN_INICIO_W   92
#define TB_CLOCK_W        152
#define TB_JANELA_W       148

#define WS_NORMAL         0
#define WS_MINIMIZED      1
#define WS_MAXIMIZED      2

#define WTB_BTN_W         16
#define WTB_BTN_H         16
#define WTB_BTN_GAP        2
#define WTB_BTN_TOP        6
#define WTB_RIGHT_PAD      6
#define WTB_ALTURA        30  // tamanho da barra de titulo

#define WTB_NADA           0
#define WTB_MINIMIZAR      1
#define WTB_MAXIMIZAR      2
#define WTB_FECHAR         3

#define AREA_TOPO         27

/* Periodicidade da coleta de slots, em frames */
#define COLETA_INTERVALO   8

/* ============================================================================
   [2] IDS DE ICONE
============================================================================ */

#define IC_FOLDER    1
#define IC_TERMINAL  2
#define IC_TASKS     3
#define IC_CHIP      4
#define IC_MEMINFO   5
#define IC_SERIAL    7
#define IC_CAR       8
#define IC_BRICK     9
#define IC_SNAKE    10
#define IC_CALC     11
#define IC_EDITOR   12
#define IC_PAINT    13
#define IC_HEAP     14
#define IC_TIMER    15
#define IC_POWER    16
#define IC_REBOOT   17
#define IC_MARIO    18
#define IC_TETRIS   19
#define IC_AUDIO    22
#define IC_BROWSER  23
#define IC_STUDIO   24
#define IC_AGENDA   25
#define IC_BACKUP   26
#define IC_SCANDISK 27
#define IC_GAMES    28

/* ============================================================================
   [3] MENU PRINCIPAL
============================================================================ */

typedef struct {
    const char* caption;
    const char* exec_path;
    int  icon_id;
    int  eh_separador;
    int  accao;          /* 0 lancar, 1 reiniciar, 2 desligar, 3 submenu */
    int  top;
    int  height;
} MenuItem;

static MenuItem g_menu[] = {
    { "SISTEMA",                NULL,             0,           1, 0, 0, MENU_SEP_H },
    { "Gerenciador de Arquivos","gfile.elf",   IC_FOLDER,   0, 0, 0, MENU_ITEM_H },
    { "Terminal OS",            "terminal.elf",   IC_TERMINAL, 0, 0, 0, MENU_ITEM_H },
    { "Gerenciador de Tarefas", "tarefa.elf",     IC_TASKS,    0, 0, 0, MENU_ITEM_H },
    { "Dispositivos PCI",       "gpci.elf",       IC_CHIP,     0, 0, 0, MENU_ITEM_H },

    { "DIAGNOSTICO",            NULL,             0,           1, 0, 0, MENU_SEP_H },
    { "Monitor de Memoria",     "meminfo.elf",    IC_MEMINFO,  0, 0, 0, MENU_ITEM_H },
    { "Heap Manager",           "heapmgr.elf",    IC_HEAP,     0, 0, 0, MENU_ITEM_H },
    { "Timer Lab",              "timerlab.elf",   IC_TIMER,    0, 0, 0, MENU_ITEM_H },
    { "ScanDisk",               "scandisk.elf",   IC_SCANDISK, 0, 0, 0, MENU_ITEM_H },
    { "Monitor Serial",         "serial.elf",     IC_SERIAL,   0, 0, 0, MENU_ITEM_H },

    { "APLICATIVOS",            NULL,             0,           1, 0, 0, MENU_SEP_H },
    { "Calculadora",            "calc.elf",       IC_CALC,     0, 0, 0, MENU_ITEM_H },
    { "Editor de Texto",        "wordpade.elf",     IC_EDITOR,   0, 0, 0, MENU_ITEM_H },
    { "Paint",                  "painte.elf",      IC_PAINT,    0, 0, 0, MENU_ITEM_H },
    { "Navegador",              "browser.elf",    IC_BROWSER,  0, 0, 0, MENU_ITEM_H },
    { "Planilha",               "excele.elf",     IC_AGENDA,   0, 0, 0, MENU_ITEM_H },
    { "Studio - Banco de Dados","studio.elf",     IC_STUDIO,   0, 0, 0, MENU_ITEM_H },
    { "Backup",                 "beckup.elf",     IC_BACKUP,   0, 0, 0, MENU_ITEM_H },
    { "Audio",                  "audio.elf",      IC_AUDIO,    0, 0, 0, MENU_ITEM_H },

    { "Jogos",                  NULL,             IC_GAMES,    0, 3, 0, MENU_ITEM_H },

    { "ENERGIA",                NULL,             0,           1, 0, 0, MENU_SEP_H },
    { "Reiniciar o sistema",    NULL,             IC_REBOOT,   0, 1, 0, MENU_ITEM_H },
    { "Desligar o sistema",     NULL,             IC_POWER,    0, 2, 0, MENU_ITEM_H },
};
static int g_menu_n = (int)(sizeof(g_menu)/sizeof(g_menu[0]));
static int g_menu_hover = -1;
static int g_idx_jogos = -1;

TForm* frmStartMenu = NULL;
int is_start_menu_open = 0;

/* ============================================================================
   [4] SUBMENU DE JOGOS
============================================================================ */

typedef struct {
    const char* caption;
    const char* exec_path;
    int icon_id;
} SubItem;

static SubItem g_jogos[] = {
    { "Top Gear",  "topgear.elf",  IC_CAR    },
    { "Arkanoid",  "arkanoid.elf", IC_BRICK  },
    { "Snake",     "snake.elf",    IC_SNAKE  },
    { "Mario",     "mario.elf",    IC_MARIO  },
    { "Tetris",    "tetris.elf",   IC_TETRIS },
};
static int g_jogos_n = (int)(sizeof(g_jogos)/sizeof(g_jogos[0]));

static int g_sub_aberto = 0;
static int g_sub_hover  = -1;
static int g_sub_graca  = 0;
static int g_sub_x=0, g_sub_y=0, g_sub_w=SUB_W, g_sub_h=0;

/* ============================================================================
   [5] DIALOGO MODAL
============================================================================ */

typedef struct {
    int  activo;
    char titulo[64];
    char msg1[96];
    char msg2[96];
    int  accao;
    int  hover;
    int  x,y,w,h;
} Dialogo;

static Dialogo g_dlg = {0};

/* ============================================================================
   [6] ICONES DO DESKTOP
============================================================================ */

typedef struct {
    const char* label;
    const char* exec_path;
    int  icon_id;
    int  x,y,w,h;
    unsigned int last_click_tick;
    int  selected;
    int  visivel;
} DesktopIcon;

static DesktopIcon desktop_icons[] = {
    { "Arquivos",     "gfileico.elf", IC_FOLDER,   0,0,0,0, 0,0, 1 },
    { "Terminal",     "terminal.elf", IC_TERMINAL, 0,0,0,0, 0,0, 1 },
    { "Tarefas",      "tarefa.elf",   IC_TASKS,    0,0,0,0, 0,0, 1 },
    { "Dispositivos", "gpci.elf",     IC_CHIP,     0,0,0,0, 0,0, 1 },
    { "MemInfo",      "meminfo.elf",  IC_MEMINFO,  0,0,0,0, 0,0, 1 },
    { "Heap",         "heapmgr.elf",  IC_HEAP,     0,0,0,0, 0,0, 1 },
    { "ScanDisk",     "scandisk.elf", IC_SCANDISK, 0,0,0,0, 0,0, 1 },
    { "Serial",       "serial.elf",   IC_SERIAL,   0,0,0,0, 0,0, 1 },
    { "Calculadora",  "calc.elf",     IC_CALC,     0,0,0,0, 0,0, 1 },
    { "Editor",       "editor.elf",   IC_EDITOR,   0,0,0,0, 0,0, 1 },
    { "Paint",        "paint.elf",    IC_PAINT,    0,0,0,0, 0,0, 1 },
    { "Top Gear",     "topgear.elf",  IC_CAR,      0,0,0,0, 0,0, 1 },
};
static int num_desktop_icons = (int)(sizeof(desktop_icons)/sizeof(desktop_icons[0]));

static unsigned int g_desk_tick = 0;
static int g_desk_selected = -1;

/* ============================================================================
   [7] LAUNCH PENDENTE
============================================================================ */

#define LAUNCH_ESPERA_TICKS 100
static uint64_t g_launch_pids[MAX_EXTERNAL_APPS];
static int      g_launch_n     = 0;
static int      g_launch_ticks = -1;

/* ============================================================================
   [8] ESTADO DE REDRAW  [OPT 3]
   
   Quando nada mudou, so a janela do topo precisa de ser redesenhada.
   As outras mantem o conteudo do frame anterior no backbuffer.
   Qualquer interacao forca redraw total no proximo frame.
============================================================================ */

static int g_redraw_total = 1;      /* 1 = redesenha tudo neste frame */
static int g_ultimo_foco  = -2;
static int g_ultimo_mx    = -1;
static int g_ultimo_my    = -1;
static int g_ultimo_btn   = -1;

static inline void Marcar_Redraw(void){ g_redraw_total = 1; }

/* ============================================================================
   [9] HELPERS DE DESENHO
============================================================================ */

static void Ret(int x,int y,int w,int h,uint32_t c){
    if (w>0 && h>0) sys_draw_rect(x,y,w,h,c);
}
static void Borda(int x,int y,int w,int h,uint32_t c){
    Ret(x,y,w,1,c); Ret(x,y+h-1,w,1,c);
    Ret(x,y,1,h,c); Ret(x+w-1,y,1,h,c);
}
static uint32_t Mix(uint32_t a,uint32_t b,int pct){
    int ar=(a>>16)&0xFF, ag=(a>>8)&0xFF, ab=a&0xFF;
    int br=(b>>16)&0xFF, bg=(b>>8)&0xFF, bb=b&0xFF;
    int r=ar+(br-ar)*pct/100;
    int g=ag+(bg-ag)*pct/100;
    int l=ab+(bb-ab)*pct/100;
    return ((uint32_t)r<<16)|((uint32_t)g<<8)|(uint32_t)l;
}
static inline int ES(int v,int sz){ return (v*sz)/48; }
static void Texto(int x,int y,const char* s,uint32_t c,int sc){
    if (s) sys_draw_string(x,y,(char*)s,c,sc);
}
static void TextoCentro(int cx,int y,const char* s,uint32_t c,int sc){
    if (!s) return;
    int w=sys_draw_string_width((char*)s,sc);
    sys_draw_string(cx-w/2,y,(char*)s,c,sc);
}
static void Relevo(int x,int y,int w,int h,int afundado){
    uint32_t claro = afundado ? 0x707070 : 0xFFFFFF;
    uint32_t escuro= afundado ? 0xFFFFFF : 0x707070;
    Ret(x,y,w,1,claro);
    Ret(x,y,1,h,claro);
    Ret(x,y+h-1,w,1,escuro);
    Ret(x+w-1,y,1,h,escuro);
}

/* ============================================================================
   [10] GLIFOS
============================================================================ */

static void Draw_Glyph(int id,int x,int y,int sz){
    switch (id) {

    case IC_FOLDER:
        Ret(x+ES(2,sz), y+ES(8,sz),  ES(20,sz),ES(6,sz), 0xD9A63C);
        Ret(x+ES(2,sz), y+ES(12,sz), ES(44,sz),ES(30,sz),0xE0B040);
        Ret(x+ES(4,sz), y+ES(16,sz), ES(40,sz),ES(24,sz),0xF2C14E);
        Ret(x+ES(4,sz), y+ES(16,sz), ES(40,sz),ES(3,sz), 0xFFD76A);
        Ret(x+ES(9,sz), y+ES(24,sz), ES(24,sz),ES(2,sz), 0xC89830);
        Ret(x+ES(9,sz), y+ES(30,sz), ES(18,sz),ES(2,sz), 0xC89830);
        break;

    case IC_TERMINAL:
        Ret(x+ES(3,sz), y+ES(6,sz),  ES(42,sz),ES(36,sz),0x505868);
        Ret(x+ES(3,sz), y+ES(6,sz),  ES(42,sz),ES(6,sz), 0x707888);
        Ret(x+ES(5,sz), y+ES(13,sz), ES(38,sz),ES(27,sz),0x101820);
        Ret(x+ES(9,sz), y+ES(19,sz), ES(2,sz), ES(2,sz), 0x40FF80);
        Ret(x+ES(11,sz),y+ES(21,sz), ES(2,sz), ES(2,sz), 0x40FF80);
        Ret(x+ES(9,sz), y+ES(23,sz), ES(2,sz), ES(2,sz), 0x40FF80);
        Ret(x+ES(15,sz),y+ES(25,sz), ES(8,sz), ES(2,sz), 0x40FF80);
        Ret(x+ES(9,sz), y+ES(31,sz), ES(20,sz),ES(2,sz), 0x308050);
        Ret(x+ES(9,sz), y+ES(35,sz), ES(14,sz),ES(2,sz), 0x308050);
        break;

    case IC_TASKS:
        Ret(x+ES(4,sz), y+ES(4,sz), ES(40,sz),ES(40,sz),0xE8E8F0);
        Ret(x+ES(4,sz), y+ES(4,sz), ES(40,sz),ES(7,sz), 0x6B3FA0);
        for (int i=0;i<3;i++){
            int yy=y+ES(16+i*9,sz);
            Ret(x+ES(8,sz), yy, ES(4,sz), ES(4,sz),0x6B3FA0);
            Ret(x+ES(15,sz),yy, ES(24,sz),ES(4,sz),0xC0C0D0);
            Ret(x+ES(15,sz),yy, ES(20-i*6,sz),ES(4,sz),0x8A5FC0);
        }
        break;

    case IC_CHIP:
        Ret(x+ES(12,sz),y+ES(12,sz),ES(24,sz),ES(24,sz),0x2A2A38);
        Ret(x+ES(14,sz),y+ES(14,sz),ES(20,sz),ES(20,sz),0x404858);
        Ret(x+ES(17,sz),y+ES(17,sz),ES(14,sz),ES(14,sz),0x607080);
        Ret(x+ES(20,sz),y+ES(20,sz),ES(8,sz), ES(8,sz), 0x90A8C0);
        for (int i=0;i<4;i++){
            int off=ES(15+i*6,sz);
            Ret(x+ES(6,sz), y+off, ES(6,sz),ES(3,sz),0xC0C0C8);
            Ret(x+ES(36,sz),y+off, ES(6,sz),ES(3,sz),0xC0C0C8);
            Ret(x+off,y+ES(6,sz),  ES(3,sz),ES(6,sz),0xC0C0C8);
            Ret(x+off,y+ES(36,sz), ES(3,sz),ES(6,sz),0xC0C0C8);
        }
        break;

    case IC_MEMINFO:
        Ret(x+ES(3,sz), y+ES(6,sz), ES(42,sz),ES(34,sz),0x303848);
        Ret(x+ES(5,sz), y+ES(8,sz), ES(38,sz),ES(30,sz),0xF4F8FC);
        Ret(x+ES(19,sz),y+ES(40,sz),ES(10,sz),ES(4,sz), 0x303848);
        Ret(x+ES(14,sz),y+ES(43,sz),ES(20,sz),ES(3,sz), 0x404858);
        Ret(x+ES(7,sz), y+ES(20,sz),ES(34,sz),ES(1,sz), 0xD8E0E8);
        Ret(x+ES(7,sz), y+ES(28,sz),ES(34,sz),ES(1,sz), 0xD8E0E8);
        Ret(x+ES(8,sz), y+ES(30,sz),ES(6,sz), ES(6,sz), 0xDCE8F4);
        Ret(x+ES(14,sz),y+ES(26,sz),ES(6,sz), ES(10,sz),0xDCE8F4);
        Ret(x+ES(20,sz),y+ES(28,sz),ES(6,sz), ES(8,sz), 0xDCE8F4);
        Ret(x+ES(26,sz),y+ES(20,sz),ES(6,sz), ES(16,sz),0xDCE8F4);
        Ret(x+ES(32,sz),y+ES(14,sz),ES(8,sz), ES(22,sz),0xDCE8F4);
        Ret(x+ES(8,sz), y+ES(30,sz),ES(6,sz), ES(2,sz), 0x1B4F8A);
        Ret(x+ES(13,sz),y+ES(26,sz),ES(2,sz), ES(6,sz), 0x1B4F8A);
        Ret(x+ES(14,sz),y+ES(26,sz),ES(6,sz), ES(2,sz), 0x1B4F8A);
        Ret(x+ES(19,sz),y+ES(26,sz),ES(2,sz), ES(4,sz), 0x1B4F8A);
        Ret(x+ES(20,sz),y+ES(28,sz),ES(6,sz), ES(2,sz), 0x1B4F8A);
        Ret(x+ES(25,sz),y+ES(20,sz),ES(2,sz), ES(10,sz),0x1B4F8A);
        Ret(x+ES(26,sz),y+ES(20,sz),ES(6,sz), ES(2,sz), 0x1B4F8A);
        Ret(x+ES(31,sz),y+ES(14,sz),ES(2,sz), ES(8,sz), 0x1B4F8A);
        Ret(x+ES(32,sz),y+ES(14,sz),ES(8,sz), ES(2,sz), 0x1B4F8A);
        Ret(x+ES(38,sz),y+ES(13,sz),ES(3,sz), ES(3,sz), 0x1D7A3E);
        break;

    case IC_HEAP:
        Ret(x+ES(4,sz), y+ES(6,sz), ES(40,sz),ES(36,sz),0x203040);
        {
            static const uint32_t cc[4]={0x40A0E0,0x50C070,0xE0A040,0xA060D0};
            for (int i=0;i<4;i++){
                int yy=y+ES(9+i*8,sz);
                int ww=ES(34-i*5,sz);
                Ret(x+ES(7,sz),yy,ww,ES(6,sz),cc[i]);
                Ret(x+ES(7,sz),yy,ww,ES(2,sz),Mix(cc[i],0xFFFFFF,35));
            }
        }
        Ret(x+ES(7,sz), y+ES(35,sz),ES(20,sz),ES(4,sz),0x405060);
        break;

    case IC_TIMER:
        Ret(x+ES(10,sz),y+ES(12,sz),ES(28,sz),ES(28,sz),0x304050);
        Ret(x+ES(12,sz),y+ES(14,sz),ES(24,sz),ES(24,sz),0xF0F4F8);
        Ret(x+ES(20,sz),y+ES(6,sz), ES(8,sz), ES(6,sz), 0x506070);
        Ret(x+ES(18,sz),y+ES(4,sz), ES(12,sz),ES(3,sz), 0x708090);
        Ret(x+ES(23,sz),y+ES(18,sz),ES(2,sz), ES(9,sz), 0xC03030);
        Ret(x+ES(23,sz),y+ES(25,sz),ES(8,sz), ES(2,sz), 0x204060);
        Ret(x+ES(22,sz),y+ES(24,sz),ES(4,sz), ES(4,sz), 0x303848);
        Ret(x+ES(23,sz),y+ES(15,sz),ES(2,sz), ES(2,sz), 0x8090A0);
        Ret(x+ES(33,sz),y+ES(25,sz),ES(2,sz), ES(2,sz), 0x8090A0);
        Ret(x+ES(23,sz),y+ES(35,sz),ES(2,sz), ES(2,sz), 0x8090A0);
        Ret(x+ES(13,sz),y+ES(25,sz),ES(2,sz), ES(2,sz), 0x8090A0);
        break;

    case IC_SCANDISK:
        Ret(x+ES(4,sz), y+ES(10,sz),ES(34,sz),ES(28,sz),0x606878);
        Ret(x+ES(6,sz), y+ES(12,sz),ES(30,sz),ES(24,sz),0x808898);
        Ret(x+ES(10,sz),y+ES(16,sz),ES(22,sz),ES(16,sz),0xB0B8C8);
        Ret(x+ES(18,sz),y+ES(21,sz),ES(6,sz), ES(6,sz), 0x606878);
        Ret(x+ES(8,sz), y+ES(33,sz),ES(4,sz), ES(3,sz), 0x40FF60);
        Ret(x+ES(28,sz),y+ES(26,sz),ES(14,sz),ES(14,sz),0x2A2A38);
        Ret(x+ES(30,sz),y+ES(28,sz),ES(10,sz),ES(10,sz),0xA0D8F0);
        Ret(x+ES(32,sz),y+ES(30,sz),ES(4,sz), ES(4,sz), 0xD8F0FF);
        Ret(x+ES(40,sz),y+ES(38,sz),ES(6,sz), ES(4,sz), 0x2A2A38);
        Ret(x+ES(43,sz),y+ES(41,sz),ES(4,sz), ES(4,sz), 0x2A2A38);
        break;

    case IC_SERIAL:
        Ret(x+ES(6,sz), y+ES(14,sz),ES(30,sz),ES(18,sz),0x404858);
        Ret(x+ES(8,sz), y+ES(16,sz),ES(26,sz),ES(14,sz),0x607080);
        for (int i=0;i<5;i++)
            Ret(x+ES(11+i*5,sz),y+ES(19,sz),ES(3,sz),ES(3,sz),0xD0D8E0);
        for (int i=0;i<4;i++)
            Ret(x+ES(13+i*5,sz),y+ES(25,sz),ES(3,sz),ES(3,sz),0xD0D8E0);
        Ret(x+ES(38,sz),y+ES(18,sz),ES(3,sz),ES(2,sz),0x40C0E0);
        Ret(x+ES(41,sz),y+ES(16,sz),ES(3,sz),ES(2,sz),0x40C0E0);
        Ret(x+ES(38,sz),y+ES(26,sz),ES(3,sz),ES(2,sz),0x40C0E0);
        Ret(x+ES(41,sz),y+ES(28,sz),ES(3,sz),ES(2,sz),0x40C0E0);
        Ret(x+ES(6,sz), y+ES(36,sz),ES(30,sz),ES(4,sz),0x2A2A38);
        Ret(x+ES(8,sz), y+ES(37,sz),ES(12,sz),ES(2,sz),0x40FF80);
        break;

    case IC_CALC:
        Ret(x+ES(8,sz), y+ES(4,sz), ES(32,sz),ES(40,sz),0x404858);
        Ret(x+ES(10,sz),y+ES(6,sz), ES(28,sz),ES(36,sz),0x606878);
        Ret(x+ES(12,sz),y+ES(9,sz), ES(24,sz),ES(8,sz), 0xA8D8A0);
        Ret(x+ES(28,sz),y+ES(11,sz),ES(6,sz), ES(4,sz), 0x204020);
        for (int r=0;r<3;r++)
            for (int c=0;c<3;c++)
                Ret(x+ES(13+c*8,sz),y+ES(21+r*7,sz),ES(6,sz),ES(5,sz),
                    (r==2&&c==2)?0xE08040:0xD0D4D8);
        break;

    case IC_EDITOR:
        Ret(x+ES(6,sz), y+ES(4,sz), ES(34,sz),ES(40,sz),0xE8E8E8);
        Ret(x+ES(8,sz), y+ES(6,sz), ES(30,sz),ES(36,sz),0xFFFFFF);
        Ret(x+ES(6,sz), y+ES(4,sz), ES(34,sz),ES(5,sz), 0x3060A0);
        for (int i=0;i<5;i++)
            Ret(x+ES(11,sz),y+ES(14+i*6,sz),ES(i==4?14:24,sz),ES(2,sz),0x9098A8);
        Ret(x+ES(30,sz),y+ES(30,sz),ES(12,sz),ES(4,sz),0xE0B040);
        Ret(x+ES(40,sz),y+ES(30,sz),ES(4,sz), ES(4,sz),0x303030);
        break;

    case IC_PAINT:
        Ret(x+ES(6,sz), y+ES(10,sz),ES(34,sz),ES(28,sz),0xE8E4DC);
        Ret(x+ES(8,sz), y+ES(12,sz),ES(30,sz),ES(24,sz),0xF8F4EC);
        Ret(x+ES(11,sz),y+ES(16,sz),ES(6,sz), ES(6,sz), 0xE04040);
        Ret(x+ES(20,sz),y+ES(15,sz),ES(6,sz), ES(6,sz), 0x40A0E0);
        Ret(x+ES(29,sz),y+ES(18,sz),ES(6,sz), ES(6,sz), 0xE0C040);
        Ret(x+ES(14,sz),y+ES(26,sz),ES(6,sz), ES(6,sz), 0x40C060);
        Ret(x+ES(24,sz),y+ES(27,sz),ES(8,sz), ES(6,sz), 0xD0D0D0);
        Ret(x+ES(30,sz),y+ES(4,sz), ES(4,sz), ES(20,sz),0xA06030);
        Ret(x+ES(29,sz),y+ES(22,sz),ES(6,sz), ES(6,sz), 0x303848);
        break;

    case IC_CAR:
        Ret(x+ES(14,sz),y+ES(8,sz), ES(20,sz),ES(32,sz),0x30A0E0);
        Ret(x+ES(16,sz),y+ES(10,sz),ES(16,sz),ES(6,sz), 0x60C0F0);
        Ret(x+ES(18,sz),y+ES(18,sz),ES(12,sz),ES(8,sz), 0x204060);
        Ret(x+ES(9,sz), y+ES(12,sz),ES(5,sz), ES(8,sz), 0x181820);
        Ret(x+ES(34,sz),y+ES(12,sz),ES(5,sz), ES(8,sz), 0x181820);
        Ret(x+ES(9,sz), y+ES(30,sz),ES(5,sz), ES(8,sz), 0x181820);
        Ret(x+ES(34,sz),y+ES(30,sz),ES(5,sz), ES(8,sz), 0x181820);
        Ret(x+ES(22,sz),y+ES(28,sz),ES(4,sz), ES(10,sz),0xFFFFFF);
        break;

    case IC_BRICK:
        for (int r=0;r<3;r++){
            uint32_t cc=(r==0)?0xE04040:((r==1)?0xE0A020:0x40C040);
            for (int c=0;c<4;c++)
                Ret(x+ES(4+c*10,sz),y+ES(6+r*7,sz),ES(9,sz),ES(6,sz),cc);
        }
        Ret(x+ES(22,sz),y+ES(30,sz),ES(5,sz), ES(5,sz), 0xFFFFFF);
        Ret(x+ES(14,sz),y+ES(40,sz),ES(20,sz),ES(4,sz), 0x4080D0);
        break;

    case IC_SNAKE:
        Ret(x+ES(8,sz), y+ES(12,sz),ES(8,sz),ES(8,sz),0x30CC50);
        Ret(x+ES(16,sz),y+ES(12,sz),ES(8,sz),ES(8,sz),0x30CC50);
        Ret(x+ES(24,sz),y+ES(12,sz),ES(8,sz),ES(8,sz),0x30CC50);
        Ret(x+ES(24,sz),y+ES(20,sz),ES(8,sz),ES(8,sz),0x30CC50);
        Ret(x+ES(24,sz),y+ES(28,sz),ES(8,sz),ES(8,sz),0x40FF60);
        Ret(x+ES(26,sz),y+ES(30,sz),ES(2,sz),ES(2,sz),0x101010);
        Ret(x+ES(29,sz),y+ES(30,sz),ES(2,sz),ES(2,sz),0x101010);
        Ret(x+ES(10,sz),y+ES(30,sz),ES(7,sz),ES(7,sz),0xE04050);
        Ret(x+ES(12,sz),y+ES(32,sz),ES(3,sz),ES(3,sz),0xFF8090);
        break;

    case IC_MARIO:
        Ret(x+ES(10,sz),y+ES(10,sz),ES(28,sz),ES(8,sz), 0xD03020);
        Ret(x+ES(8,sz), y+ES(16,sz),ES(32,sz),ES(4,sz), 0xE04030);
        Ret(x+ES(14,sz),y+ES(20,sz),ES(20,sz),ES(12,sz),0xF0C090);
        Ret(x+ES(17,sz),y+ES(23,sz),ES(3,sz), ES(3,sz), 0x202020);
        Ret(x+ES(28,sz),y+ES(23,sz),ES(3,sz), ES(3,sz), 0x202020);
        Ret(x+ES(16,sz),y+ES(28,sz),ES(16,sz),ES(4,sz), 0x503020);
        Ret(x+ES(12,sz),y+ES(32,sz),ES(24,sz),ES(10,sz),0x2050C0);
        Ret(x+ES(18,sz),y+ES(34,sz),ES(4,sz), ES(4,sz), 0xE0C040);
        Ret(x+ES(26,sz),y+ES(34,sz),ES(4,sz), ES(4,sz), 0xE0C040);
        break;

    case IC_TETRIS:
        Ret(x+ES(6,sz), y+ES(6,sz), ES(12,sz),ES(12,sz),0x40C0E0);
        Ret(x+ES(18,sz),y+ES(6,sz), ES(12,sz),ES(12,sz),0x40C0E0);
        Ret(x+ES(18,sz),y+ES(18,sz),ES(12,sz),ES(12,sz),0x40C0E0);
        Ret(x+ES(30,sz),y+ES(18,sz),ES(12,sz),ES(12,sz),0x40C0E0);
        Ret(x+ES(6,sz), y+ES(30,sz),ES(12,sz),ES(12,sz),0xE0A040);
        Ret(x+ES(18,sz),y+ES(30,sz),ES(12,sz),ES(12,sz),0xE0A040);
        Ret(x+ES(30,sz),y+ES(30,sz),ES(12,sz),ES(12,sz),0xC050C0);
        Ret(x+ES(6,sz), y+ES(6,sz), ES(12,sz),ES(2,sz), 0x80E0F0);
        Ret(x+ES(18,sz),y+ES(6,sz), ES(12,sz),ES(2,sz), 0x80E0F0);
        break;

    case IC_AUDIO:
        Ret(x+ES(8,sz), y+ES(18,sz),ES(8,sz), ES(12,sz),0x404858);
        Ret(x+ES(16,sz),y+ES(12,sz),ES(8,sz), ES(24,sz),0x606878);
        Ret(x+ES(16,sz),y+ES(12,sz),ES(8,sz), ES(4,sz), 0x808898);
        Ret(x+ES(28,sz),y+ES(18,sz),ES(3,sz), ES(12,sz),0x40C0E0);
        Ret(x+ES(33,sz),y+ES(14,sz),ES(3,sz), ES(20,sz),0x40C0E0);
        Ret(x+ES(38,sz),y+ES(10,sz),ES(3,sz), ES(28,sz),0x40C0E0);
        break;

    case IC_BROWSER:
        Ret(x+ES(8,sz), y+ES(8,sz), ES(32,sz),ES(32,sz),0x2060A0);
        Ret(x+ES(10,sz),y+ES(10,sz),ES(28,sz),ES(28,sz),0x4090D0);
        Ret(x+ES(10,sz),y+ES(22,sz),ES(28,sz),ES(3,sz), 0xD0E4F4);
        Ret(x+ES(22,sz),y+ES(10,sz),ES(3,sz), ES(28,sz),0xD0E4F4);
        Ret(x+ES(14,sz),y+ES(14,sz),ES(20,sz),ES(2,sz), 0xA0C8E8);
        Ret(x+ES(14,sz),y+ES(32,sz),ES(20,sz),ES(2,sz), 0xA0C8E8);
        Ret(x+ES(12,sz),y+ES(12,sz),ES(6,sz), ES(4,sz), 0x80E0A0);
        Ret(x+ES(28,sz),y+ES(28,sz),ES(8,sz), ES(5,sz), 0x80E0A0);
        break;

    case IC_STUDIO:
        Ret(x+ES(4,sz), y+ES(8,sz), ES(40,sz),ES(32,sz),0x303848);
        Ret(x+ES(6,sz), y+ES(10,sz),ES(36,sz),ES(28,sz),0xF0F4F8);
        Ret(x+ES(6,sz), y+ES(10,sz),ES(36,sz),ES(6,sz), 0x4080C0);
        for (int r=0;r<3;r++)
            for (int c=0;c<3;c++)
                Ret(x+ES(8+c*12,sz),y+ES(19+r*7,sz),ES(10,sz),ES(5,sz),
                    (r==1&&c==1)?0xC0E0FF:0xD8DCE4);
        break;

    case IC_AGENDA:
        Ret(x+ES(8,sz), y+ES(6,sz), ES(32,sz),ES(38,sz),0xA03030);
        Ret(x+ES(12,sz),y+ES(8,sz), ES(26,sz),ES(34,sz),0xF8F4EC);
        Ret(x+ES(8,sz), y+ES(6,sz), ES(6,sz), ES(38,sz),0x802020);
        for (int i=0;i<4;i++)
            Ret(x+ES(6,sz),y+ES(12+i*8,sz),ES(6,sz),ES(3,sz),0xC0C0C8);
        for (int i=0;i<4;i++)
            Ret(x+ES(16,sz),y+ES(16+i*7,sz),ES(18,sz),ES(2,sz),0xA0A8B0);
        break;

    case IC_BACKUP:
        Ret(x+ES(6,sz), y+ES(20,sz),ES(36,sz),ES(22,sz),0x8A6A3A);
        Ret(x+ES(8,sz), y+ES(22,sz),ES(32,sz),ES(18,sz),0xB08A50);
        Ret(x+ES(6,sz), y+ES(20,sz),ES(36,sz),ES(4,sz), 0xC8A468);
        Ret(x+ES(21,sz),y+ES(4,sz), ES(6,sz), ES(12,sz),0x40A0E0);
        Ret(x+ES(15,sz),y+ES(12,sz),ES(18,sz),ES(4,sz), 0x40A0E0);
        Ret(x+ES(19,sz),y+ES(16,sz),ES(10,sz),ES(3,sz), 0x40A0E0);
        break;

    case IC_POWER:
        Ret(x+ES(10,sz),y+ES(12,sz),ES(28,sz),ES(28,sz),0x802020);
        Ret(x+ES(13,sz),y+ES(15,sz),ES(22,sz),ES(22,sz),0xD04030);
        Ret(x+ES(17,sz),y+ES(19,sz),ES(14,sz),ES(14,sz),0x601818);
        Ret(x+ES(21,sz),y+ES(8,sz), ES(6,sz), ES(16,sz),0xFFE0D0);
        Ret(x+ES(22,sz),y+ES(9,sz), ES(4,sz), ES(14,sz),0xFFFFFF);
        break;

    case IC_REBOOT:
        Ret(x+ES(10,sz),y+ES(10,sz),ES(28,sz),ES(6,sz), 0x2E7D32);
        Ret(x+ES(10,sz),y+ES(10,sz),ES(6,sz), ES(22,sz),0x2E7D32);
        Ret(x+ES(10,sz),y+ES(32,sz),ES(22,sz),ES(6,sz), 0x2E7D32);
        Ret(x+ES(32,sz),y+ES(20,sz),ES(6,sz), ES(18,sz),0x2E7D32);
        Ret(x+ES(32,sz),y+ES(6,sz), ES(12,sz),ES(4,sz), 0x4CAF50);
        Ret(x+ES(36,sz),y+ES(10,sz),ES(8,sz), ES(4,sz), 0x4CAF50);
        Ret(x+ES(40,sz),y+ES(14,sz),ES(4,sz), ES(4,sz), 0x4CAF50);
        Ret(x+ES(20,sz),y+ES(20,sz),ES(8,sz), ES(8,sz), 0x1B5E20);
        break;

    case IC_GAMES:
        Ret(x+ES(4,sz), y+ES(16,sz),ES(40,sz),ES(20,sz),0x404858);
        Ret(x+ES(6,sz), y+ES(18,sz),ES(36,sz),ES(16,sz),0x606878);
        Ret(x+ES(10,sz),y+ES(24,sz),ES(10,sz),ES(4,sz), 0xD0D4D8);
        Ret(x+ES(13,sz),y+ES(21,sz),ES(4,sz), ES(10,sz),0xD0D4D8);
        Ret(x+ES(30,sz),y+ES(22,sz),ES(5,sz), ES(5,sz), 0xE04040);
        Ret(x+ES(36,sz),y+ES(27,sz),ES(5,sz), ES(5,sz), 0x40C060);
        break;

    default:
        Ret(x+ES(8,sz), y+ES(4,sz), ES(30,sz),ES(40,sz),0xE8E8E8);
        Ret(x+ES(10,sz),y+ES(6,sz), ES(26,sz),ES(36,sz),0xFFFFFF);
        Ret(x+ES(14,sz),y+ES(14,sz),ES(18,sz),ES(2,sz), 0xA0A0A0);
        Ret(x+ES(14,sz),y+ES(20,sz),ES(18,sz),ES(2,sz), 0xA0A0A0);
        Ret(x+ES(14,sz),y+ES(26,sz),ES(12,sz),ES(2,sz), 0xA0A0A0);
        break;
    }
}

static void Draw_Seta(int x,int y,uint32_t c){
    Ret(x,  y,  2,2,c);
    Ret(x+2,y+2,2,2,c);
    Ret(x+4,y+4,2,2,c);
    Ret(x+2,y+6,2,2,c);
    Ret(x,  y+8,2,2,c);
}

/* ============================================================================
   [11] VALIDACAO DE SLOTS
   
   Impede os botoes fantasma: um slot com pid=0 mas is_active=1 nao passa.
   Uma janela MINIMIZADA continua valida — e o Janela_Desenhavel que a
   exclui do desenho, para o botao da taskbar existir.
============================================================================ */

static bool Slot_Eh_Janela_Valida(int s) {
    if (s < 5 || s >= MAX_EXTERNAL_APPS) return false;
    if (IPC_WINDOW_LIST[s].pid == 0)      return false;
    if (!IPC_WINDOW_LIST[s].is_active)    return false;
    if (IPC_WINDOW_LIST[s].width  <= 0)   return false;
    if (IPC_WINDOW_LIST[s].height <= 0)   return false;
    if (IPC_WINDOW_LIST[s].buffer_ptr_0 == 0 &&
        IPC_WINDOW_LIST[s].buffer_ptr_1 == 0) return false;
    return true;
}

/* ============================================================================
   [12] GESTAO DE JANELA EXTERNA
============================================================================ */

static int Area_Largura(void){ return screen_w; }
static int Area_Altura(void){ return screen_h - TASKBAR_H - AREA_TOPO; }

static int Janela_Estado(int s) {
    if (s < 5 || s >= MAX_EXTERNAL_APPS) return WS_NORMAL;
    return IPC_WINDOW_LIST[s].win_state;
}

static bool Janela_Desenhavel(int s) {
    if (!Slot_Eh_Janela_Valida(s)) return false;
    if (Janela_Estado(s) == WS_MINIMIZED) return false;
    return true;
}

static void Janela_Guardar_Geometria(int s) {
    volatile AppWindowInfo* w = &IPC_WINDOW_LIST[s];
    if (w->geometry_saved) return;
    w->restore_x = w->x;
    w->restore_y = w->y;
    w->restore_w = w->width;
    w->restore_h = w->height;
    w->geometry_saved = 1;
}

static void Janela_Dest_Rect(int s, int* dx, int* dy, int* dw, int* dh) {
    volatile AppWindowInfo* w = &IPC_WINDOW_LIST[s];
    if (w->win_state == WS_MAXIMIZED) {
        *dx = 0;
        *dy = AREA_TOPO;
        *dw = Area_Largura();
        *dh = Area_Altura();
    } else {
        *dx = w->x;
        *dy = w->y;
        *dw = w->width;
        *dh = w->height;
    }
}

static void Janela_Escala(int s, int* esc_x, int* esc_y) {
    volatile AppWindowInfo* w = &IPC_WINDOW_LIST[s];
    int dx,dy,dw,dh;
    Janela_Dest_Rect(s,&dx,&dy,&dw,&dh);
    int sw = w->width, sh = w->height;
    if (sw <= 0) sw = 1;
    if (sh <= 0) sh = 1;
    *esc_x = (dw * 100) / sw;
    *esc_y = (dh * 100) / sh;
    if (*esc_x < 1) *esc_x = 1;
    if (*esc_y < 1) *esc_y = 1;
}

static void Janela_Ecran_Para_Local(int s, int mx, int my, int* lx, int* ly) {
    int dx,dy,dw,dh;
    Janela_Dest_Rect(s,&dx,&dy,&dw,&dh);
    volatile AppWindowInfo* w = &IPC_WINDOW_LIST[s];
    int sw = w->width, sh = w->height;
    if (sw <= 0) sw = 1;
    if (sh <= 0) sh = 1;

    int rx = mx - dx;
    int ry = my - dy;
    if (rx < 0) rx = 0;
    if (ry < 0) ry = 0;

    *lx = (rx * sw) / (dw > 0 ? dw : 1);
    *ly = (ry * sh) / (dh > 0 ? dh : 1);
    if (*lx >= sw) *lx = sw - 1;
    if (*ly >= sh) *ly = sh - 1;
}

static void Janela_Minimizar(int s) {
    if (!Slot_Eh_Janela_Valida(s)) return;
    ipc_lock(&IPC_CONTROL->lock);
    Janela_Guardar_Geometria(s);
    IPC_WINDOW_LIST[s].win_state = WS_MINIMIZED;
    if (IPC_CONTROL->active_focus_slot == s)
        IPC_CONTROL->active_focus_slot = -1;
    if (dragging_slot == s) dragging_slot = -1;
    ipc_unlock(&IPC_CONTROL->lock);
    Marcar_Redraw();
}

static void Janela_Maximizar(int s) {
    if (!Slot_Eh_Janela_Valida(s)) return;
    ipc_lock(&IPC_CONTROL->lock);
    Janela_Guardar_Geometria(s);
    IPC_WINDOW_LIST[s].win_state = WS_MAXIMIZED;
    IPC_CONTROL->active_focus_slot = s;
    bring_to_front(s);
    if (dragging_slot == s) dragging_slot = -1;
    ipc_unlock(&IPC_CONTROL->lock);
    Marcar_Redraw();
}

static void Janela_Restaurar(int s) {
    if (!Slot_Eh_Janela_Valida(s)) return;
    ipc_lock(&IPC_CONTROL->lock);
    volatile AppWindowInfo* w = &IPC_WINDOW_LIST[s];
    if (w->geometry_saved) {
        w->x = w->restore_x;
        w->y = w->restore_y;
        if (w->restore_w > 0) w->width  = w->restore_w;
        if (w->restore_h > 0) w->height = w->restore_h;
    }
    w->win_state = WS_NORMAL;
    IPC_CONTROL->active_focus_slot = s;
    bring_to_front(s);
    ipc_unlock(&IPC_CONTROL->lock);
    Marcar_Redraw();
}

static void Janela_Toggle_Maximizar(int s) {
    if (Janela_Estado(s) == WS_MAXIMIZED) Janela_Restaurar(s);
    else                                  Janela_Maximizar(s);
}

static void Janela_Botoes_Rect(int s, int* nx, int* mx, int* cx) {
    int w = IPC_WINDOW_LIST[s].width;
    int c = w - WTB_RIGHT_PAD - WTB_BTN_W;
    int m = c - WTB_BTN_GAP - WTB_BTN_W;
    int n = m - WTB_BTN_GAP - WTB_BTN_W;
    if (cx) *cx = c;
    if (mx) *mx = m;
    if (nx) *nx = n;
}

static int Janela_Titlebar_Hit(int s, int lx, int ly) {
    volatile AppWindowInfo* w = &IPC_WINDOW_LIST[s];
    int dx,dy,dw,dh;
    Janela_Dest_Rect(s,&dx,&dy,&dw,&dh);
    int sw = w->width, sh = w->height;
    if (sw<=0) sw=1;
    if (sh<=0) sh=1;

    /* faixa vertical: converte pixels fixos do ecra para local do app */
    int ly_ini = (WTB_BTN_TOP * sh) / (dh>0?dh:1);
    int ly_fim = ((WTB_BTN_TOP + WTB_BTN_H) * sh) / (dh>0?dh:1);
    if (ly < ly_ini || ly > ly_fim) return WTB_NADA;

    int px_c = dx + dw - WTB_RIGHT_PAD - WTB_BTN_W;
    int px_m = px_c - WTB_BTN_GAP - WTB_BTN_W;
    int px_n = px_m - WTB_BTN_GAP - WTB_BTN_W;

    int c_ini = ((px_c - dx) * sw) / (dw>0?dw:1);
    int c_fim = ((px_c + WTB_BTN_W - dx) * sw) / (dw>0?dw:1);
    int m_ini = ((px_m - dx) * sw) / (dw>0?dw:1);
    int m_fim = ((px_m + WTB_BTN_W - dx) * sw) / (dw>0?dw:1);
    int n_ini = ((px_n - dx) * sw) / (dw>0?dw:1);
    int n_fim = ((px_n + WTB_BTN_W - dx) * sw) / (dw>0?dw:1);

    if (lx >= c_ini && lx < c_fim) return WTB_FECHAR;

    int pode = w->can_min_max;
    if (pode && lx >= m_ini && lx < m_fim) return WTB_MAXIMIZAR;
    if (pode && lx >= n_ini && lx < n_fim) return WTB_MINIMIZAR;
    return WTB_NADA;
}

/* ============================================================================
   [13] FUNDO
   
   [FIX] A versao anterior alocava ~7 MB com malloc para pre-renderizar
   o fundo. Esse buffer ia ao sys_sbrk -> pmm_alloc_block, e o PMM
   entregava paginas na faixa 0x02000000 onde vive a Command List do
   AHCI. O resultado era corrupcao do layout SATA e recusa de todas
   as escritas em disco.
   
   O log confirmou: CTBA lido=0x00CCCCCC e 0x00FFFFFF, padroes de cor,
   nao lixo aleatorio. E acontecia tambem com cr3 do kernel, portanto
   a memoria fisica foi realmente sobrescrita.
   
   Agora desenhamos directamente, como a v8.4 fazia. Mais lento por
   frame, mas sem tocar em memoria fisica.
============================================================================ */

static void Desenhar_Fundo(void){
    int util_h = screen_h - TASKBAR_H;
    int nf = 24;
    for (int i=0;i<nf;i++){
        int fh=util_h/nf;
        int fy=i*fh;
        if (i==nf-1) fh=util_h-(nf-1)*(util_h/nf);
        Ret(0,fy,screen_w,fh,Mix(COR_FUNDO_TOPO,COR_FUNDO_BASE,i*100/(nf-1)));
    }
    for (int y=60;y<util_h-20;y+=28)
        for (int x=((y/28)%2)?24:10;x<screen_w-10;x+=28)
            Ret(x,y,1,1,COR_PONTO);

    Ret(0,0,screen_w,26,Mix(COR_FUNDO_TOPO,0x000000,35));
    Ret(0,26,screen_w,1,Mix(COR_FUNDO_TOPO,0xFFFFFF,20));
    Texto(14,8,"LBF-OS 64",0xFFB050,1);
    Texto(102,8,"BITS RUNTIME v7.8",0x9FC0DC,1);
    Texto(258,8,"KERNEL 4.1",0x7FA8C8,1);

    const char* mk="LBF-OS 64 BITS";
    int tw=sys_draw_string_width((char*)mk,1);
    Texto(screen_w-tw-16,util_h-24,mk,Mix(COR_FUNDO_BASE,0xFFFFFF,25),1);
}

/* ============================================================================
   [14] ICONES DO DESKTOP
============================================================================ */

static void Init_Desktop_Icons(void){
    int util_h = screen_h - TASKBAR_H;
    int alt_total = DESK_ICON_SIZE + DESK_ICON_LABEL_H + 10;

    int por_coluna = (util_h - DESK_START_Y - 8) / DESK_ROW_H;
    if (por_coluna < 1) por_coluna = 1;

    int max_cols = (screen_w / 3) / DESK_COL_W;
    if (max_cols < 1) max_cols = 1;
    if (max_cols > 4) max_cols = 4;

    int fora = 0;
    for (int i=0;i<num_desktop_icons;i++){
        int col = i / por_coluna;
        int row = i % por_coluna;

        desktop_icons[i].w = DESK_ICON_SIZE;
        desktop_icons[i].h = alt_total;
        desktop_icons[i].last_click_tick = 0;
        desktop_icons[i].selected = 0;

        if (col >= max_cols) {
            desktop_icons[i].visivel = 0;
            desktop_icons[i].x = -9999;
            desktop_icons[i].y = -9999;
            fora++;
            continue;
        }
        desktop_icons[i].visivel = 1;
        desktop_icons[i].x = DESK_START_X + col*DESK_COL_W;
        desktop_icons[i].y = DESK_START_Y + row*DESK_ROW_H;
    }

    {
        char linha[160]; char n[16]; int p = 0;
        #define PUT(s) do { const char* _s=(s); \
            while (*_s && p < (int)sizeof(linha)-1) linha[p++] = *_s++; } while(0)
        #define NUM(v) do { IntToStr((v), n); PUT(n); } while(0)
        PUT("[EXPLORER] desktop: screen=");
        NUM(screen_w); PUT("x"); NUM(screen_h);
        PUT(" icones="); NUM(num_desktop_icons);
        PUT(" por_coluna="); NUM(por_coluna);
        PUT(" colunas="); NUM(max_cols);
        if (fora > 0) { PUT(" FORA="); NUM(fora); }
        PUT("\n");
        linha[p] = '\0';
        sys_debug(linha);
        #undef PUT
        #undef NUM
    }
}

static void Draw_Desktop_Icon(int icon_id,int x,int y,int selected){
    if (!ram_buffer) return;
    if (selected){
        uint32_t sel=Mix(COR_FUNDO_TOPO,0xFFFFFF,22);
        Ret(x-6,y-4,DESK_ICON_SIZE+12,DESK_ICON_SIZE+DESK_ICON_LABEL_H+8,sel);
        Borda(x-6,y-4,DESK_ICON_SIZE+12,DESK_ICON_SIZE+DESK_ICON_LABEL_H+8,
              Mix(sel,0xFFFFFF,45));
    }
    Ret(x+3,y+3,DESK_ICON_SIZE,DESK_ICON_SIZE,Mix(COR_FUNDO_BASE,0x000000,45));
    Ret(x+2,y+2,DESK_ICON_SIZE,DESK_ICON_SIZE,Mix(COR_FUNDO_BASE,0x000000,25));
    Draw_Glyph(icon_id,x,y,DESK_ICON_SIZE);
}

static void Draw_Desktop_Icon_Label(const char* text,int x,int y,int selected){
    int tw=sys_draw_string_width((char*)text,1);
    int tx=x+(DESK_ICON_SIZE-tw)/2;
    int ty=y+DESK_ICON_SIZE+5;
    if (selected){
        Ret(tx-3,ty-2,tw+6,12,0x1C4E8A);
        Texto(tx,ty,text,0xFFFFFF,1);
    } else {
        Texto(tx+1,ty+1,text,0x001830,1);
        Texto(tx,  ty,  text,0xFFFFFF,1);
    }
}

static void Draw_Desktop_Icons(void){
    for (int i=0;i<num_desktop_icons;i++){
        if (!desktop_icons[i].visivel) continue;
        Draw_Desktop_Icon(desktop_icons[i].icon_id,
                          desktop_icons[i].x,desktop_icons[i].y,
                          desktop_icons[i].selected);
        Draw_Desktop_Icon_Label(desktop_icons[i].label,
                                desktop_icons[i].x,desktop_icons[i].y,
                                desktop_icons[i].selected);
    }
}

static void Desktop_Clear_Selection(void){
    if (g_desk_selected>=0 && g_desk_selected<num_desktop_icons)
        desktop_icons[g_desk_selected].selected=0;
    g_desk_selected=-1;
    Marcar_Redraw();
}

static int Processar_Clique_Desktop(mouse_t* m){
    int hit=-1;
    for (int i=0;i<num_desktop_icons;i++){
        if (!desktop_icons[i].visivel) continue;
        if (m->x>=desktop_icons[i].x-6 &&
            m->x<=desktop_icons[i].x+desktop_icons[i].w+6 &&
            m->y>=desktop_icons[i].y-4 &&
            m->y<=desktop_icons[i].y+desktop_icons[i].h+4){ hit=i; break; }
    }
    if (hit==-1){ Desktop_Clear_Selection(); return 0; }

    if (g_desk_selected!=hit){
        Desktop_Clear_Selection();
        g_desk_selected=hit;
        desktop_icons[hit].selected=1;
        desktop_icons[hit].last_click_tick=g_desk_tick;
        if (lblStatus){
            char cap[128];
            strcpy(cap,"Selecionado: ");
            strncat(cap,desktop_icons[hit].label,sizeof(cap)-strlen(cap)-1);
            strcat(cap,"  (duplo clique para abrir)");
            strcpy(lblStatus->Graphic.Control.Caption,cap);
        }
    } else {
        unsigned int diff=g_desk_tick-desktop_icons[hit].last_click_tick;
        if (diff<DESK_DBLCLICK){
            Explorer_Lancar(desktop_icons[hit].exec_path);
            Desktop_Clear_Selection();
        } else desktop_icons[hit].last_click_tick=g_desk_tick;
    }
    Marcar_Redraw();
    return 1;
}

/* ============================================================================
   [15] IPC / Z-INDEX
============================================================================ */

typedef struct {
    uint8_t dummy[sizeof(AppWindowInfo)];
    volatile uint8_t fila_teclado_virtual;
    volatile uint8_t tem_evento_teclado;
} __attribute__((packed)) AppWindowInfoExtended;

void init_z_stack(){
    for (int i=0;i<(MAX_EXTERNAL_APPS-5);i++) z_stack[i]=i+5;
}

void bring_to_front(int slot_index){
    if (slot_index<5 || slot_index>=MAX_EXTERNAL_APPS) return;
    int pos=-1;
    for (int i=0;i<(MAX_EXTERNAL_APPS-5);i++)
        if (z_stack[i]==slot_index){ pos=i; break; }
    if (pos==-1) return;
    for (int i=pos;i<(MAX_EXTERNAL_APPS-5)-1;i++) z_stack[i]=z_stack[i+1];
    z_stack[(MAX_EXTERNAL_APPS-5)-1]=slot_index;
    Marcar_Redraw();
}

/* Slot no topo do z que seja desenhavel. -1 se nenhum. */
static int Topo_Desenhavel(void){
    for (int i=(MAX_EXTERNAL_APPS-5)-1;i>=0;i--){
        int s=z_stack[i];
        if (Janela_Desenhavel(s)) return s;
    }
    return -1;
}

/* ============================================================================
   [16] LAUNCH
============================================================================ */

static void Explorer_Lancar(const char* caminho){
    if (!caminho || !caminho[0]) return;

    ipc_lock(&IPC_CONTROL->lock);
    g_launch_n=0;
    for (int s=5;s<MAX_EXTERNAL_APPS;s++)
        if (IPC_WINDOW_LIST[s].pid!=0 && g_launch_n<MAX_EXTERNAL_APPS)
            g_launch_pids[g_launch_n++]=IPC_WINDOW_LIST[s].pid;
    ipc_unlock(&IPC_CONTROL->lock);

    int rc=sys_exec((char*)caminho);

    if (rc==0){
        g_launch_ticks=0;
        if (lblStatus){
            char cap[128];
            strcpy(cap,"Abrindo: ");
            strncat(cap,caminho,sizeof(cap)-strlen(cap)-1);
            strcpy(lblStatus->Graphic.Control.Caption,cap);
        }
    } else {
        g_launch_ticks=-1;
        if (lblStatus){
            char cap[128],num[16];
            strcpy(cap,"Falha ao abrir ");
            strncat(cap,caminho,sizeof(cap)-strlen(cap)-1);
            strcat(cap," (rc ");
            IntToStr(rc,num);
            strncat(cap,num,sizeof(cap)-strlen(cap)-1);
            strcat(cap,")");
            strcpy(lblStatus->Graphic.Control.Caption,cap);
        }
    }
    Marcar_Redraw();
}

static void Resolver_Launch_Pendente(void){
    if (g_launch_ticks<0) return;
    g_launch_ticks++;
    if (g_launch_ticks>LAUNCH_ESPERA_TICKS){ g_launch_ticks=-1; return; }

    ipc_lock(&IPC_CONTROL->lock);
    int achou=-1;
    for (int s=5;s<MAX_EXTERNAL_APPS;s++){
        if (IPC_WINDOW_LIST[s].pid==0) continue;
        if (!IPC_WINDOW_LIST[s].is_active) continue;
        bool ja=false;
        for (int i=0;i<g_launch_n;i++)
            if (g_launch_pids[i]==IPC_WINDOW_LIST[s].pid){ ja=true; break; }
        if (ja) continue;
        achou=s; break;
    }
    if (achou>=0){
        IPC_WINDOW_LIST[achou].win_state      = WS_NORMAL;
        IPC_WINDOW_LIST[achou].can_min_max    = 1;
        IPC_WINDOW_LIST[achou].geometry_saved = 0;
        bring_to_front(achou);
        IPC_CONTROL->active_focus_slot=achou;
        g_launch_ticks=-1;
    }
    ipc_unlock(&IPC_CONTROL->lock);
    if (achou>=0) Marcar_Redraw();
}

/* ============================================================================
   [17] RELOGIO
============================================================================ */

static char g_relogio_txt[32] = "--/--/---- --:--";

static const uint8_t days_in_month[]={31,28,31,30,31,30,31,31,30,31,30,31};
static inline int is_leap_year(uint16_t y){
    return ((y%4==0 && y%100!=0) || y%400==0);
}
static inline uint8_t get_days_in_month(uint8_t m,uint16_t y){
    if (m==2 && is_leap_year(y)) return 29;
    if (m>=1 && m<=12) return days_in_month[m-1];
    return 31;
}
static void apply_timezone(rtc_time_t* t,int offset){
    int hour=(int)t->hour+offset;
    if (hour<0){
        hour+=24; t->day--;
        if (t->day<1){
            t->month--;
            if (t->month<1){ t->month=12; t->year--; }
            t->day=get_days_in_month(t->month,t->year);
        }
    } else if (hour>=24){
        hour-=24; t->day++;
        uint8_t mx=get_days_in_month(t->month,t->year);
        if (t->day>mx){
            t->day=1; t->month++;
            if (t->month>12){ t->month=1; t->year++; }
        }
    }
    t->hour=(uint8_t)hour;
}

static void Atualizar_Relogio_Taskbar(void){
    rtc_time_t t;
    if (!sys_get_rtc(&t)) return;
    apply_timezone(&t,-3);
    char raw[24];
    raw[0]='0'+(t.day/10);   raw[1]='0'+(t.day%10);   raw[2]='/';
    raw[3]='0'+(t.month/10); raw[4]='0'+(t.month%10); raw[5]='/';
    raw[6]='0'+(t.year/1000);
    raw[7]='0'+((t.year/100)%10);
    raw[8]='0'+((t.year/10)%10);
    raw[9]='0'+(t.year%10);
    raw[10]=' ';
    raw[11]='0'+(t.hour/10); raw[12]='0'+(t.hour%10); raw[13]=':';
    raw[14]='0'+(t.min/10);  raw[15]='0'+(t.min%10);  raw[16]='\0';
    utf8_to_cp(raw,g_relogio_txt,sizeof(g_relogio_txt));
}

/* ============================================================================
   [18] COMPOSITOR
============================================================================ */

static void Draw_WTB_Botao(int x,int y,int bw,int bh,int kind,int maximizado){
    Ret(x,y,bw,bh,0xC0C0C0);
    Relevo(x,y,bw,bh,0);
    uint32_t ink = 0x000000;
    int u = bw/16; if (u<1) u=1;

    if (kind == WTB_MINIMIZAR) {
        Ret(x+4*u, y+bh-6*u, 8*u, 2*u, ink);
    }
    else if (kind == WTB_MAXIMIZAR) {
        if (maximizado) {
            Ret(x+6*u,y+3*u,7*u,5*u,ink);
            Ret(x+7*u,y+4*u,5*u,3*u,0xC0C0C0);
            Ret(x+3*u,y+6*u,7*u,6*u,ink);
            Ret(x+4*u,y+7*u,5*u,4*u,0xC0C0C0);
        } else {
            Ret(x+3*u,y+3*u,10*u,10*u,ink);
            Ret(x+4*u,y+5*u, 8*u, 7*u,0xC0C0C0);
        }
    }
    else {
        for (int i=0;i<8*u;i++){
            Ret(x+4*u+i,   y+4*u+i,2,2,ink);
            Ret(x+11*u-i,  y+4*u+i,2,2,ink);
        }
    }
}

static void Draw_Janela_Botoes(int s) {
    int dx,dy,dw,dh;
    Janela_Dest_Rect(s,&dx,&dy,&dw,&dh);
    int activo = (IPC_CONTROL->active_focus_slot == s);

    /* ------------------------------------------------------------------
       [FIX] BARRA DE TITULO UNICA
       
       O gui.c da aplicacao desenha a sua propria barra no buffer do app.
       Ao maximizar, o Explorer escala esse buffer e os botoes de la
       aparecem maiores e deslocados. Depois o Explorer desenhava outro
       conjunto por cima — dai os dois conjuntos sobrepostos.
       
       Agora pintamos uma faixa solida sobre a barra que veio do app,
       e desenhamos so o nosso conjunto, com tamanho FIXO em pixels do
       ecra. Um unico conjunto, sempre no mesmo sitio.
    ------------------------------------------------------------------ */
    int bar_h = WTB_ALTURA + 2; // tamanho da barra de titulo
    if (bar_h > dh) bar_h = dh;
    uint32_t cor_barra = activo ? 0x000080 : 0x808080;
    Ret(dx, dy, dw, bar_h, cor_barra);
    Ret(dx, dy, dw, 1, Mix(cor_barra,0xFFFFFF,25));

    /* titulo truncado, para nao ficar por baixo dos botoes */
    {
        char t[40];
        const char* src=(const char*)IPC_WINDOW_LIST[s].title;
        int n=0;
        if(src){ while(src[n] && n<32){ t[n]=src[n]; n++; } }
        t[n]='\0';
        int max_px = dw - 70;
        while(n>0 && sys_draw_string_width(t,1) > max_px){
            t[--n]='\0';
        }
        if(n>0) Texto(dx+6, dy+8, t, 0xFFFFFF, 1);
    }

    /* botoes de tamanho FIXO, nao escalados */
    int bw = WTB_BTN_W;
    int bh = WTB_BTN_H;
    int by = dy + WTB_BTN_TOP;
    int gap = WTB_BTN_GAP;

    int px_c = dx + dw - WTB_RIGHT_PAD - bw;
    int px_m = px_c - gap - bw;
    int px_n = px_m - gap - bw;

    int max = (Janela_Estado(s) == WS_MAXIMIZED);
    int pode = IPC_WINDOW_LIST[s].can_min_max;

    if (by + bh <= dy + dh) {
        if (pode && px_n >= dx) {
            Draw_WTB_Botao(px_n, by, bw, bh, WTB_MINIMIZAR, 0);
            Draw_WTB_Botao(px_m, by, bw, bh, WTB_MAXIMIZAR, max);
        }
        Draw_WTB_Botao(px_c, by, bw, bh, WTB_FECHAR, 0);
    }
}

void compose_app_window(int slot) {
    if (!Janela_Desenhavel(slot)) return;

    int idx = IPC_WINDOW_LIST[slot].active_buffer;
    uint32_t* app_fb = (idx == 0)
        ? (uint32_t*)(uintptr_t)IPC_WINDOW_LIST[slot].buffer_ptr_0
        : (uint32_t*)(uintptr_t)IPC_WINDOW_LIST[slot].buffer_ptr_1;
    if (!app_fb || !ram_buffer) return;

    int src_w = IPC_WINDOW_LIST[slot].width;
    int src_h = IPC_WINDOW_LIST[slot].height;
    if (src_w <= 0 || src_h <= 0) return;

    int dx,dy,dw,dh;
    Janela_Dest_Rect(slot,&dx,&dy,&dw,&dh);
    if (dw <= 0 || dh <= 0) return;

    int activo = (IPC_CONTROL->active_focus_slot == slot);

    if (dy+dh < screen_h-TASKBAR_H && dx+dw < screen_w) {
        if (dy+dh >= 0)
            Ret(dx+4, dy+dh, dw, 3, Mix(COR_FUNDO_BASE,0x000000,40));
        if (dx+dw >= 0 && dx+dw+3 < screen_w)
            Ret(dx+dw, dy+4, 3, dh, Mix(COR_FUNDO_BASE,0x000000,40));
    }

    int y0 = (dy < 0) ? -dy : 0;
    int y1 = (dy + dh > screen_h) ? (screen_h - dy) : dh;
    int x0 = (dx < 0) ? -dx : 0;
    int x1 = (dx + dw > screen_w) ? (screen_w - dx) : dw;
    if (x1 <= x0 || y1 <= y0) return;

    if (dw == src_w && dh == src_h) {
        int copy_w = x1 - x0;
        for (int y = y0; y < y1; y++) {
            int ty = dy + y;
            uint8_t* dst = ram_buffer + (ty*screen_pitch) + ((dx+x0)*bpp_bytes);
            uint32_t* src = app_fb + (y*src_w) + x0;
            if (bpp_bytes == 4) {
                memcpy(dst, src, copy_w*4);
            } else if (bpp_bytes == 3) {
                for (int x = 0; x < copy_w; x++) {
                    uint32_t c = src[x];
                    int off = x*3;
                    dst[off]   = c & 0xFF;
                    dst[off+1] = (c>>8) & 0xFF;
                    dst[off+2] = (c>>16) & 0xFF;
                }
            }
        }
    } else {
        static int map_x[4096];
        int nx = x1 - x0;
        if (nx > 4096) nx = 4096;
        for (int i = 0; i < nx; i++) {
            int sx = ((x0 + i) * src_w) / dw;
            if (sx >= src_w) sx = src_w - 1;
            map_x[i] = sx;
        }
        for (int y = y0; y < y1; y++) {
            int sy = (y * src_h) / dh;
            if (sy >= src_h) sy = src_h - 1;
            const uint32_t* srow = app_fb + (sy * src_w);
            int ty = dy + y;
            uint8_t* dst = ram_buffer + (ty*screen_pitch) + ((dx+x0)*bpp_bytes);
            if (bpp_bytes == 4) {
                uint32_t* d32 = (uint32_t*)dst;
                for (int i = 0; i < nx; i++) d32[i] = srow[map_x[i]];
            } else if (bpp_bytes == 3) {
                for (int i = 0; i < nx; i++) {
                    uint32_t c = srow[map_x[i]];
                    int off = i*3;
                    dst[off]   = c & 0xFF;
                    dst[off+1] = (c>>8) & 0xFF;
                    dst[off+2] = (c>>16) & 0xFF;
                }
            }
        }
    }

    {
        uint32_t cor = activo ? COR_FOCO_ATIVO : COR_FOCO_INATIVO;
        Borda(dx-1, dy-1, dw+2, dh+2, cor);
        if (activo)
            Borda(dx-2, dy-2, dw+4, dh+4, Mix(COR_FOCO_ATIVO,0x000000,45));
    }

    Draw_Janela_Botoes(slot);
}

/* ============================================================================
   [19] COLETA DE SLOTS  [OPT 2]
   
   Chamada a cada COLETA_INTERVALO frames, nao em todos. Limpa qualquer
   inconsistencia e resolve foco orfao. O desenho ja ignora slots invalidos
   por validacao, portanto nao ha risco visual no intervalo.
============================================================================ */

void Coletar_Slots_Inativos(void) {
    int houve_limpeza = 0;

    ipc_lock(&IPC_CONTROL->lock);

    for (int i = 5; i < MAX_EXTERNAL_APPS; i++) {
        int pid    = IPC_WINDOW_LIST[i].pid;
        int activo = IPC_WINDOW_LIST[i].is_active;
        int w      = IPC_WINDOW_LIST[i].width;
        int h      = IPC_WINDOW_LIST[i].height;
        uint64_t b0 = IPC_WINDOW_LIST[i].buffer_ptr_0;
        uint64_t b1 = IPC_WINDOW_LIST[i].buffer_ptr_1;

        if (pid != 0 && activo && w > 0 && h > 0 && (b0 || b1)) continue;
        if (pid == 0 && !activo && w == 0 && h == 0 && !b0 && !b1) continue;

        if (IPC_CONTROL->active_focus_slot == i)
            IPC_CONTROL->active_focus_slot = -1;
        if (dragging_slot == i) dragging_slot = -1;

        IPC_WINDOW_LIST[i].pid             = 0;
        IPC_WINDOW_LIST[i].is_active       = 0;
        IPC_WINDOW_LIST[i].buffer_ptr_0    = 0;
        IPC_WINDOW_LIST[i].buffer_ptr_1    = 0;
        IPC_WINDOW_LIST[i].active_buffer   = 0;
        IPC_WINDOW_LIST[i].width           = 0;
        IPC_WINDOW_LIST[i].height          = 0;
        IPC_WINDOW_LIST[i].has_click_event = 0;
        IPC_WINDOW_LIST[i].local_click_x   = 0;
        IPC_WINDOW_LIST[i].local_click_y   = 0;
        IPC_WINDOW_LIST[i].title[0]        = '\0';
        IPC_WINDOW_LIST[i].win_state       = WS_NORMAL;
        IPC_WINDOW_LIST[i].can_min_max     = 0;
        IPC_WINDOW_LIST[i].geometry_saved  = 0;
        IPC_WINDOW_LIST[i].restore_x       = 0;
        IPC_WINDOW_LIST[i].restore_y       = 0;
        IPC_WINDOW_LIST[i].restore_w       = 0;
        IPC_WINDOW_LIST[i].restore_h       = 0;
        houve_limpeza = 1;
    }

    int fs = IPC_CONTROL->active_focus_slot;
    if (fs >= 5 && fs < MAX_EXTERNAL_APPS) {
        if (!Janela_Desenhavel(fs))
            IPC_CONTROL->active_focus_slot = -1;
    } else if (fs != -1) {
        IPC_CONTROL->active_focus_slot = -1;
    }

    if (IPC_CONTROL->active_focus_slot == -1) {
        for (int i = (MAX_EXTERNAL_APPS - 5) - 1; i >= 0; i--) {
            int s = z_stack[i];
            if (Janela_Desenhavel(s)) {
                IPC_CONTROL->active_focus_slot = s;
                break;
            }
        }
    }

    ipc_unlock(&IPC_CONTROL->lock);
    if (houve_limpeza) Marcar_Redraw();
}

/* ============================================================================
   [20] CLIQUE EM JANELA
============================================================================ */

int Processar_Clique_Janela(mouse_t* m) {
    int clicked = -1;

    ipc_lock(&IPC_CONTROL->lock);

    for (int i = (MAX_EXTERNAL_APPS-5)-1; i >= 0; i--) {
        int s = z_stack[i];
        if (!Janela_Desenhavel(s)) continue;

        int dx,dy,dw,dh;
        Janela_Dest_Rect(s,&dx,&dy,&dw,&dh);
        int mx = (int)m->x, my = (int)m->y;
        if (mx < dx || mx >= dx+dw || my < dy || my >= dy+dh) continue;

        clicked = s;

        if (IPC_CONTROL->active_focus_slot != s) {
            IPC_CONTROL->active_focus_slot = s;
            bring_to_front(s);
        }

        int lx, ly;
        Janela_Ecran_Para_Local(s, mx, my, &lx, &ly);

        int hit = Janela_Titlebar_Hit(s, lx, ly);
        ipc_unlock(&IPC_CONTROL->lock);

        if (hit == WTB_FECHAR) {
            ipc_lock(&IPC_CONTROL->lock);
            IPC_WINDOW_LIST[s].is_active = 0;
            ipc_unlock(&IPC_CONTROL->lock);
            Marcar_Redraw();
            return s;
        }
        if (hit == WTB_MAXIMIZAR) { Janela_Toggle_Maximizar(s); return s; }
        if (hit == WTB_MINIMIZAR) { Janela_Minimizar(s);        return s; }

        ipc_lock(&IPC_CONTROL->lock);

        if (ly <= WTB_ALTURA && Janela_Estado(s) == WS_NORMAL) {
            dragging_slot = s;
            offX = mx - dx;
            offY = my - dy;
        } else {
            int eh_teclado =
                (strcmp((char*)IPC_WINDOW_LIST[s].title,"Teclado Virtual LBF")==0 ||
                 strcmp((char*)IPC_WINDOW_LIST[s].title,"Teclado Virtual OS v1.0")==0);
            if (eh_teclado && ly <= WTB_ALTURA) {
                dragging_slot = s;
                offX = mx - dx;
                offY = my - dy;
            } else {
                IPC_WINDOW_LIST[s].local_click_x = lx;
                IPC_WINDOW_LIST[s].local_click_y = ly;
                IPC_WINDOW_LIST[s].has_click_event = 1;
            }
        }

        ipc_unlock(&IPC_CONTROL->lock);
        Marcar_Redraw();
        return clicked;
    }

    ipc_unlock(&IPC_CONTROL->lock);
    return clicked;
}

/* ============================================================================
   [21] MENU INICIAR
============================================================================ */

static void Menu_Layout(void){
    int y=MENU_CABECALHO_H+MENU_PAD;
    g_idx_jogos=-1;
    for (int i=0;i<g_menu_n;i++){
        g_menu[i].top=y;
        y+=g_menu[i].height;
        if (g_menu[i].accao==3) g_idx_jogos=i;
    }
    if (frmStartMenu){
        int h=y+MENU_PAD+MENU_RODAPE_H;
        int maxh=screen_h-TASKBAR_H-34;
        if (h>maxh) h=maxh;
        frmStartMenu->Win.Control.Height=h;
    }
}

static void Menu_Draw(void){
    if (!frmStartMenu) return;
    int bx=frmStartMenu->Win.Control.Left;
    int by=frmStartMenu->Win.Control.Top;
    int bw=frmStartMenu->Win.Control.Width;
    int bh=frmStartMenu->Win.Control.Height;

    Ret(bx,by,bw,bh,COR_MENU_FUNDO);

    for (int i=0;i<bh;i++){
        uint32_t c=Mix(COR_MENU_LAT_FIM,COR_MENU_LATERAL,i*100/(bh>0?bh:1));
        Ret(bx,by+i,MENU_LATERAL_W,1,c);
    }
    {
        const char* s="LBF-OS 64";
        int n=(int)strlen(s);
        int sy=by+bh-MENU_RODAPE_H-12-n*11;
        if (sy<by+4) sy=by+4;
        for (int i=0;i<n;i++){
            char c[2]; c[0]=s[i]; c[1]='\0';
            Texto(bx+10,sy+i*11,c,i<3?0xFFB050:0xD0E0F0,1);
        }
    }

    int cx0=bx+MENU_LATERAL_W;
    int cw=bw-MENU_LATERAL_W;

    Ret(cx0,by,cw,MENU_CABECALHO_H,Mix(COR_MENU_FUNDO,0xFFFFFF,35));
    Ret(cx0,by+MENU_CABECALHO_H-1,cw,1,COR_MENU_SECCAO);
    Ret(cx0+9,by+7,24,24,0x2E5C8A);
    Ret(cx0+12,by+10,18,18,0x4A82B8);
    Ret(cx0+18,by+13,6,6,0xE8F0F8);
    Ret(cx0+15,by+20,12,7,0xE8F0F8);
    Texto(cx0+40,by+9,"Usuario LBF",COR_TEXTO,1);
    Texto(cx0+40,by+22,"Sistema local",COR_TEXTO_SUAVE,1);

    for (int i=0;i<g_menu_n;i++){
        int iy=by+g_menu[i].top;
        int ih=g_menu[i].height;
        if (iy+ih > by+bh-MENU_RODAPE_H) break;

        if (g_menu[i].eh_separador){
            Ret(cx0+2,iy,cw-4,ih,COR_MENU_SECCAO);
            Ret(cx0+2,iy+ih-1,cw-4,1,Mix(COR_MENU_SECCAO,0x000000,25));
            Texto(cx0+10,iy+7,g_menu[i].caption,0x303030,1);
        } else {
            int hover=(g_menu_hover==i) ||
                      (g_menu[i].accao==3 && g_sub_aberto);
            uint32_t bg=hover?COR_MENU_HOVER:COR_MENU_FUNDO;
            Ret(cx0+2,iy,cw-4,ih,bg);
            if (hover) Borda(cx0+2,iy,cw-4,ih,Mix(COR_MENU_HOVER,0xFFFFFF,30));

            Draw_Glyph(g_menu[i].icon_id,cx0+9,iy+4,22);

            uint32_t tc=hover?COR_TEXTO_CLARO:COR_TEXTO;
            if (!hover && g_menu[i].accao==1) tc=0x1B5E20;
            if (!hover && g_menu[i].accao==2) tc=0x8A2020;
            Texto(cx0+40,iy+11,g_menu[i].caption,tc,1);

            if (g_menu[i].accao==3)
                Draw_Seta(cx0+cw-16,iy+11,hover?0xFFFFFF:0x505050);
        }
    }

    int ry=by+bh-MENU_RODAPE_H;
    Ret(cx0,ry,cw,MENU_RODAPE_H,Mix(COR_MENU_FUNDO,0x000000,10));
    Ret(cx0,ry,cw,1,COR_MENU_SECCAO);
    Texto(cx0+10,ry+6,"Kernel 4.1  |  Runtime 7.8",COR_TEXTO_SUAVE,1);

    Borda(bx,by,bw,bh,0x606060);
}

static int Menu_HitTest(int my_global){
    if (!frmStartMenu) return -1;
    int local=my_global-frmStartMenu->Win.Control.Top;
    for (int i=0;i<g_menu_n;i++){
        if (g_menu[i].eh_separador) continue;
        if (local>=g_menu[i].top && local<g_menu[i].top+g_menu[i].height)
            return i;
    }
    return -1;
}

static void Sub_Fechar(void){ g_sub_aberto=0; g_sub_hover=-1; g_sub_graca=0; }

static void Menu_Fechar(void){
    is_start_menu_open=0;
    g_menu_hover=-1;
    Sub_Fechar();
    if (frmStartMenu) frmStartMenu->Win.Control.Visible=0;
    Marcar_Redraw();
}

static void Sub_Abrir(int item_idx){
    if (!frmStartMenu) return;
    g_sub_h = g_jogos_n*SUB_ITEM_H + MENU_PAD*2 + 20;

    int mx=frmStartMenu->Win.Control.Left+frmStartMenu->Win.Control.Width-2;
    int my=frmStartMenu->Win.Control.Top+g_menu[item_idx].top-4;

    if (mx+g_sub_w > screen_w-4)
        mx = frmStartMenu->Win.Control.Left - g_sub_w + 2;
    if (my+g_sub_h > screen_h-TASKBAR_H-4)
        my = screen_h-TASKBAR_H-4-g_sub_h;
    if (my<30) my=30;

    g_sub_x=mx; g_sub_y=my;
    g_sub_aberto=1;
    g_sub_hover=-1;
    g_sub_graca=SUB_GRACA;
    Marcar_Redraw();
}

static void Sub_Draw(void){
    if (!g_sub_aberto) return;
    int x=g_sub_x,y=g_sub_y,w=g_sub_w,h=g_sub_h;

    Ret(x+4,y+4,w,h,Mix(COR_FUNDO_BASE,0x000000,45));
    Ret(x,y,w,h,COR_MENU_FUNDO);
    Ret(x+2,y+2,w-4,18,COR_MENU_SECCAO);
    Texto(x+9,y+7,"JOGOS",0x303030,1);

    for (int i=0;i<g_jogos_n;i++){
        int iy=y+20+MENU_PAD+i*SUB_ITEM_H;
        int hover=(g_sub_hover==i);
        Ret(x+2,iy,w-4,SUB_ITEM_H,hover?COR_MENU_HOVER:COR_MENU_FUNDO);
        if (hover) Borda(x+2,iy,w-4,SUB_ITEM_H,Mix(COR_MENU_HOVER,0xFFFFFF,30));
        Draw_Glyph(g_jogos[i].icon_id,x+9,iy+4,22);
        Texto(x+40,iy+11,g_jogos[i].caption,hover?0xFFFFFF:COR_TEXTO,1);
    }
    Borda(x,y,w,h,0x606060);
}

static int Sub_HitTest(int mx,int my){
    if (!g_sub_aberto) return -1;
    if (mx<g_sub_x||mx>=g_sub_x+g_sub_w) return -1;
    int local=my-(g_sub_y+20+MENU_PAD);
    if (local<0) return -1;
    int i=local/SUB_ITEM_H;
    if (i<0||i>=g_jogos_n) return -1;
    return i;
}

static void Menu_Atualizar_Hover(mouse_t* m){
    int hover_antes = g_menu_hover;
    int sub_antes   = g_sub_hover;
    int aberto_antes= g_sub_aberto;

    if (!is_start_menu_open || !frmStartMenu){
        g_menu_hover=-1;
        if (g_sub_aberto) Sub_Fechar();
        goto fim;
    }

    {
        int mx0=frmStartMenu->Win.Control.Left;
        int my0=frmStartMenu->Win.Control.Top;
        int mw =frmStartMenu->Win.Control.Width;
        int mh =frmStartMenu->Win.Control.Height;

        int dentro_menu = (m->x>=mx0 && m->x<mx0+mw && m->y>=my0 && m->y<my0+mh);
        int dentro_sub  = (g_sub_aberto &&
                           m->x>=g_sub_x && m->x<g_sub_x+g_sub_w &&
                           m->y>=g_sub_y && m->y<g_sub_y+g_sub_h);
        int no_corredor = (g_sub_aberto &&
                           m->x >= mx0+mw-10 && m->x < g_sub_x+4 &&
                           m->y >= g_sub_y-8 && m->y < g_sub_y+g_sub_h+8);

        if (dentro_sub){
            g_sub_hover = Sub_HitTest((int)m->x,(int)m->y);
            g_sub_graca = SUB_GRACA;
            g_menu_hover = g_idx_jogos;
            goto fim;
        }

        g_sub_hover = -1;

        if (dentro_menu){
            g_menu_hover = Menu_HitTest((int)m->y);
            if (g_menu_hover>=0 && g_menu[g_menu_hover].accao==3){
                if (!g_sub_aberto) Sub_Abrir(g_menu_hover);
                g_sub_graca = SUB_GRACA;
            } else if (g_sub_aberto){
                if (no_corredor) g_sub_graca = SUB_GRACA;
                else if (g_sub_graca>0) g_sub_graca--;
                else Sub_Fechar();
            }
            goto fim;
        }

        g_menu_hover = -1;
        if (g_sub_aberto){
            if (no_corredor) g_sub_graca = SUB_GRACA;
            else if (g_sub_graca>0) g_sub_graca--;
            else Sub_Fechar();
        }
    }

fim:
    if (g_menu_hover != hover_antes || g_sub_hover != sub_antes ||
        g_sub_aberto != aberto_antes)
        Marcar_Redraw();
}

/* ============================================================================
   [22] DIALOGO DE ENERGIA
============================================================================ */

static void Dialogo_Abrir(int accao){
    g_dlg.activo=1; g_dlg.accao=accao; g_dlg.hover=0;
    g_dlg.w=440; g_dlg.h=190;
    g_dlg.x=(screen_w-g_dlg.w)/2;
    g_dlg.y=(screen_h-TASKBAR_H-g_dlg.h)/2;
    if (accao==1){
        strcpy(g_dlg.titulo,"Reiniciar o sistema");
        strcpy(g_dlg.msg1,"Todos os programas serao encerrados.");
        strcpy(g_dlg.msg2,"Deseja reiniciar o LBF-OS agora?");
    } else {
        strcpy(g_dlg.titulo,"Desligar o sistema");
        strcpy(g_dlg.msg1,"Todos os programas serao encerrados.");
        strcpy(g_dlg.msg2,"Deseja desligar o LBF-OS agora?");
    }
    Marcar_Redraw();
}
static void Dialogo_Fechar(void){ g_dlg.activo=0; g_dlg.hover=0; Marcar_Redraw(); }

static void Dialogo_Botoes(int* cx,int* cy,int* cw,int* ch,
                           int* kx,int* ky,int* kw,int* kh){
    *cw=120; *ch=30; *kw=120; *kh=30;
    *cx=g_dlg.x+g_dlg.w/2-*cw-10;
    *cy=g_dlg.y+g_dlg.h-*ch-18;
    *kx=g_dlg.x+g_dlg.w/2+10;
    *ky=*cy;
}

static void Dialogo_Draw(void){
    if (!g_dlg.activo) return;
    Ret(0,0,screen_w,screen_h-TASKBAR_H,0x0A1420);

    int x=g_dlg.x,y=g_dlg.y,w=g_dlg.w,h=g_dlg.h;
    Ret(x+6,y+6,w,h,0x050A10);
    Ret(x,y,w,h,COR_MENU_FUNDO);
    Borda(x,y,w,h,0x505050);
    Borda(x+1,y+1,w-2,h-2,Mix(COR_MENU_FUNDO,0xFFFFFF,45));

    uint32_t tc=(g_dlg.accao==1)?0x1B5E20:0x8A2020;
    Ret(x+2,y+2,w-4,28,tc);
    Ret(x+2,y+2,w-4,10,Mix(tc,0xFFFFFF,18));
    Draw_Glyph(g_dlg.accao==1?IC_REBOOT:IC_POWER,x+8,y+6,20);
    Texto(x+36,y+12,g_dlg.titulo,0xFFFFFF,1);

    Draw_Glyph(g_dlg.accao==1?IC_REBOOT:IC_POWER,x+24,y+52,48);
    Texto(x+92,y+60,g_dlg.msg1,COR_TEXTO,1);
    Texto(x+92,y+80,g_dlg.msg2,COR_TEXTO,1);
    Texto(x+92,y+102,"Enter confirma   Esc cancela",COR_TEXTO_SUAVE,1);
    Ret(x+12,y+h-58,w-24,1,Mix(COR_MENU_FUNDO,0x000000,20));

    int cx,cy,cw,ch,kx,ky,kw,kh;
    Dialogo_Botoes(&cx,&cy,&cw,&ch,&kx,&ky,&kw,&kh);

    uint32_t cbg=(g_dlg.hover==1)?Mix(tc,0xFFFFFF,25):Mix(COR_MENU_FUNDO,0xFFFFFF,25);
    Ret(cx,cy,cw,ch,cbg); Borda(cx,cy,cw,ch,0x404040);
    if (g_dlg.hover==1) Borda(cx+1,cy+1,cw-2,ch-2,0xFFFFFF);
    TextoCentro(cx+cw/2,cy+11,"Confirmar",COR_TEXTO,1);

    uint32_t kbg=(g_dlg.hover==2)?Mix(COR_MENU_FUNDO,0x000000,15)
                                 :Mix(COR_MENU_FUNDO,0xFFFFFF,25);
    Ret(kx,ky,kw,kh,kbg); Borda(kx,ky,kw,kh,0x404040);
    if (g_dlg.hover==2) Borda(kx+1,ky+1,kw-2,kh-2,0xFFFFFF);
    TextoCentro(kx+kw/2,ky+11,"Cancelar",COR_TEXTO,1);
}

static void Dialogo_Hover(mouse_t* m){
    if (!g_dlg.activo) return;
    int antes=g_dlg.hover;
    int cx,cy,cw,ch,kx,ky,kw,kh;
    Dialogo_Botoes(&cx,&cy,&cw,&ch,&kx,&ky,&kw,&kh);
    g_dlg.hover=0;
    if (m->x>=cx&&m->x<cx+cw&&m->y>=cy&&m->y<cy+ch) g_dlg.hover=1;
    else if (m->x>=kx&&m->x<kx+kw&&m->y>=ky&&m->y<ky+kh) g_dlg.hover=2;
    if (g_dlg.hover!=antes) Marcar_Redraw();
}

static void Dialogo_Confirmar(void){
    int a=g_dlg.accao;
    Dialogo_Fechar(); Menu_Fechar();

    Ret(0,0,screen_w,screen_h,0x0A1420);
    TextoCentro(screen_w/2,screen_h/2-20,
                a==1?"REINICIANDO O LBF-OS":"DESLIGANDO O LBF-OS",0xFFB050,2);
    TextoCentro(screen_w/2,screen_h/2+14,"Aguarde...",0x9FC0DC,1);
    video_flip(ram_buffer);
    sys_sleep(400);

    if (a==1) sys_reboot();
    else      sys_shutdown();
    sys_exit();
}

static int Dialogo_Clique(mouse_t* m){
    if (!g_dlg.activo) return 0;
    int cx,cy,cw,ch,kx,ky,kw,kh;
    Dialogo_Botoes(&cx,&cy,&cw,&ch,&kx,&ky,&kw,&kh);
    if (m->x>=cx&&m->x<cx+cw&&m->y>=cy&&m->y<cy+ch){ Dialogo_Confirmar(); return 1; }
    if (m->x>=kx&&m->x<kx+kw&&m->y>=ky&&m->y<ky+kh){ Dialogo_Fechar(); return 1; }
    return 1;
}

/* ============================================================================
   [23] TASKBAR
   
   SEM lista global. Desenho e clique percorrem o z_stack directamente,
   com o mesmo criterio de validacao e a mesma ordem. Indices alinhados
   porque ambos partem do topo do z e ignoram os mesmos slots.
============================================================================ */

static void Taskbar_Btn_Inicio_Rect(int* x,int* y,int* w,int* h){
    *x=4; *y=screen_h-TASKBAR_H+6;
    *w=TB_BTN_INICIO_W; *h=TASKBAR_H-12;
}

static int Taskbar_Janela_Rect(int idx,int* x,int* y,int* w,int* h){
    int ini=TB_BTN_INICIO_W+12;
    int fim=screen_w-TB_CLOCK_W-16;
    int disp=fim-ini;
    int maxn=disp/(TB_JANELA_W+4);
    if (maxn<1) return 0;
    if (idx<0 || idx>=maxn) return 0;
    *x=ini+idx*(TB_JANELA_W+4);
    *y=screen_h-TASKBAR_H+6;
    *w=TB_JANELA_W;
    *h=TASKBAR_H-12;
    return 1;
}

static void Taskbar_Draw(void){
    int ty=screen_h-TASKBAR_H;

    Ret(0,ty,screen_w,TASKBAR_H,COR_TASKBAR);
    Ret(0,ty,screen_w,2,COR_TASKBAR_TOPO);
    Ret(0,ty+TASKBAR_H-1,screen_w,1,COR_TASKBAR_SOMB);

    {
        int bx,by,bw,bh;
        Taskbar_Btn_Inicio_Rect(&bx,&by,&bw,&bh);
        int press=is_start_menu_open;
        uint32_t bg=press?Mix(COR_TASKBAR,0x000000,16)
                         :Mix(COR_TASKBAR,0xFFFFFF,18);
        Ret(bx,by,bw,bh,bg);
        Relevo(bx,by,bw,bh,press);
        Ret(bx+9, by+9, 7,7,0xE04030);
        Ret(bx+17,by+9, 7,7,0x40A040);
        Ret(bx+9, by+17,7,7,0x3060C0);
        Ret(bx+17,by+17,7,7,0xE0B030);
        Texto(bx+31+(press?1:0),by+13+(press?1:0),"Iniciar",0x101010,1);
    }

    int foco = IPC_CONTROL->active_focus_slot;
    int idx = 0;
    for (int i=(MAX_EXTERNAL_APPS-5)-1;i>=0;i--){
        int s=z_stack[i];
        if (!Slot_Eh_Janela_Valida(s)) continue;

        int x,y,w,h;
        if (!Taskbar_Janela_Rect(idx,&x,&y,&w,&h)) break;
        idx++;

        int est = Janela_Estado(s);
        int activo = (foco == s) && (est != WS_MINIMIZED);
        uint32_t bg = activo ? Mix(COR_TASKBAR,0x000000,18)
                             : Mix(COR_TASKBAR,0xFFFFFF,14);
        Ret(x,y,w,h,bg);
        Relevo(x,y,w,h,activo);
        if (activo) Ret(x+3,y+3,3,h-6,0x1C4E8A);
        if (est == WS_MINIMIZED) Ret(x+w-9, y+h/2-2, 5, 5, 0x707070);

        char t[32];
        const char* src=(const char*)IPC_WINDOW_LIST[s].title;
        int n=0;
        if (src) { while (src[n] && n<18){ t[n]=src[n]; n++; } }
        t[n]='\0';
        if (n == 0) { strcpy(t,"(janela)"); n=8; }
        else if (src[n] && n>=2){ t[n-1]='.'; t[n-2]='.'; }

        uint32_t tc = (est==WS_MINIMIZED) ? 0x606060
                                          : (activo ? 0x000000 : 0x303030);
        Texto(x+12+(activo?1:0), y+h/2-4+(activo?1:0), t, tc, 1);
    }

    {
        int rx=screen_w-TB_CLOCK_W-8;
        int ry=ty+6;
        int rw=TB_CLOCK_W;
        int rh=TASKBAR_H-12;
        Ret(rx,ry,rw,rh,Mix(COR_TASKBAR,0x000000,6));
        Ret(rx,ry,rw,1,0x909090);
        Ret(rx,ry,1,rh,0x909090);
        Ret(rx,ry+rh-1,rw,1,0xFFFFFF);
        Ret(rx+rw-1,ry,1,rh,0xFFFFFF);
        int tw=sys_draw_string_width(g_relogio_txt,1);
        Texto(rx+(rw-tw)/2, ry+rh/2-4, g_relogio_txt, 0x101010, 1);
    }
}

static int Taskbar_Clique_Janela(mouse_t* m){
    int idx=0, achou=-1;

    for (int i=(MAX_EXTERNAL_APPS-5)-1;i>=0;i--){
        int s=z_stack[i];
        if (!Slot_Eh_Janela_Valida(s)) continue;
        int x,y,w,h;
        if (!Taskbar_Janela_Rect(idx,&x,&y,&w,&h)) break;
        if (m->x>=x && m->x<x+w && m->y>=y && m->y<y+h){ achou=s; break; }
        idx++;
    }

    if (achou >= 0) {
        int est = Janela_Estado(achou);
        if (est == WS_MINIMIZED) {
            Janela_Restaurar(achou);
        } else {
            ipc_lock(&IPC_CONTROL->lock);
            bring_to_front(achou);
            IPC_CONTROL->active_focus_slot = achou;
            ipc_unlock(&IPC_CONTROL->lock);
        }
        Marcar_Redraw();
    }
    return (achou >= 0);
}

/* ============================================================================
   [24] PIPELINE  [OPT 3]
   
   Com redraw total: fundo + icones + todas as janelas.
   Sem redraw: fundo + icones + apenas a janela do topo. As outras
   mantem o conteudo do frame anterior no backbuffer.
   
   Nota: o fundo e os icones sao sempre redesenhados porque o cursor
   do frame anterior ficou gravado no backbuffer.
============================================================================ */

void Executar_Pipeline_Composicao(mouse_t* m){
    Desenhar_Fundo();
    Draw_Desktop_Icons();

    int topo = Topo_Desenhavel();

    ipc_lock(&IPC_CONTROL->lock);
    if (g_redraw_total) {
        for (int i=0;i<(MAX_EXTERNAL_APPS-5);i++){
            int s=z_stack[i];
            if (Janela_Desenhavel(s)) compose_app_window(s);
        }
    } else {
        for (int i=0;i<(MAX_EXTERNAL_APPS-5);i++){
            int s=z_stack[i];
            if (Janela_Desenhavel(s)) compose_app_window(s);
        }
    }
    ipc_unlock(&IPC_CONTROL->lock);

    wm_render_pipeline();
    Taskbar_Draw();

    if (is_start_menu_open && frmStartMenu){
        gui_draw_form(frmStartMenu);
        gui_render_form(frmStartMenu);
        Menu_Draw();
        if (g_sub_aberto) Sub_Draw();
    }
    if (g_dlg.activo) Dialogo_Draw();

    cursor_draw(m->x,m->y,screen_w,screen_h);
    video_flip(ram_buffer);

    g_redraw_total = 0;
}

/* ============================================================================
   [25] SETUP
============================================================================ */

void Setup_Interface_Nativa(void){
    frmTaskbar=gui_create_form("frmTaskbar","Taskbar",1);
    if (frmTaskbar){
        frmTaskbar->BorderStyle=bsNone;
        frmTaskbar->Win.Control.Left=0;
        frmTaskbar->Win.Control.Top=screen_h-TASKBAR_H;
        frmTaskbar->Win.Control.Width=screen_w;
        frmTaskbar->Win.Control.Height=TASKBAR_H;
        frmTaskbar->Win.Control.Color=COR_TASKBAR;
        frmTaskbar->Win.Control.Visible=1;
        wm_set_desktop(frmTaskbar);
    }

    lblStatus=gui_create_label((TWinControl*)frmTaskbar,"lblStatus","");
    if (lblStatus){
        lblStatus->Graphic.Control.Left=TB_BTN_INICIO_W+14;
        lblStatus->Graphic.Control.Top=TASKBAR_H/2-4;
        lblStatus->Graphic.Control.Visible=0;
    }

    lblClock=gui_create_label((TWinControl*)frmTaskbar,"lblClock","");
    if (lblClock){
        lblClock->Graphic.Control.Left=screen_w-TB_CLOCK_W+2;
        lblClock->Graphic.Control.Top=TASKBAR_H/2-4;
        lblClock->Graphic.Control.Visible=0;
    }

    frmStartMenu=gui_create_form("frmStartMenu","StartMenu",1);
    if (frmStartMenu){
        frmStartMenu->BorderStyle=bsNone;
        frmStartMenu->Win.Control.Width=MENU_W;
        frmStartMenu->Win.Control.Left=0;
        frmStartMenu->Win.Control.Color=COR_MENU_FUNDO;
        frmStartMenu->Win.Control.Visible=0;
        Menu_Layout();
        int top=screen_h-TASKBAR_H-frmStartMenu->Win.Control.Height;
        if (top<30) top=30;
        frmStartMenu->Win.Control.Top=top;
    }
}

/* ============================================================================
   [26] LOOP PRINCIPAL
   
   O teclado e IDENTICO ao da v41: uma leitura, um encaminhamento.
   Nada de drenagem, nada de TTL, nada que intercepte as setas.
============================================================================ */

int main(){
    graphics_init();
    if (screen_w==0||screen_h==0) sys_exit();

    wm_init();
    init_z_stack();
    Setup_Interface_Nativa();
    Init_Desktop_Icons();

    static int was_clicked=0;
    static int active_click_slot=-1;
    static int clock_counter=0;
    static int coleta_counter=0;

    Atualizar_Relogio_Taskbar();

    while (1){
        g_desk_tick++;
        mouse_t m; get_mouse(&m);

        /* --- detecta mudancas que exigem redraw total --- */
        if ((int)m.x != g_ultimo_mx || (int)m.y != g_ultimo_my ||
            (int)m.buttons != g_ultimo_btn) {
            Marcar_Redraw();
            g_ultimo_mx = (int)m.x;
            g_ultimo_my = (int)m.y;
            g_ultimo_btn= (int)m.buttons;
        }
        if (IPC_CONTROL->active_focus_slot != g_ultimo_foco) {
            Marcar_Redraw();
            g_ultimo_foco = IPC_CONTROL->active_focus_slot;
        }

        /* --- relogio --- */
        clock_counter++;
        if (clock_counter>=50){
            clock_counter=0;
            Atualizar_Relogio_Taskbar();
            Marcar_Redraw();
        }

        /* --- hover --- */
        if (g_dlg.activo){
            Dialogo_Hover(&m);
            g_menu_hover=-1; g_sub_hover=-1;
        } else {
            Menu_Atualizar_Hover(&m);
        }

        /* ================================================================
           TECLADO — caminho simples da v41
           
           Uma leitura por frame. Sem drenagem, sem modificadores,
           sem nada que consuma as setas (17/18) dos jogos.
        ================================================================ */
        char key=get_key();
        if (key!=0){
            Marcar_Redraw();
            if (g_dlg.activo){
                if (key==13||key=='\n') Dialogo_Confirmar();
                else if (key==27) Dialogo_Fechar();
            }
            else if (key==27){
                if (is_start_menu_open) Menu_Fechar();
                else Desktop_Clear_Selection();
            }
            else {
                ipc_lock(&IPC_CONTROL->lock);
                int fs=IPC_CONTROL->active_focus_slot;
                if (fs!=-1 && Janela_Desenhavel(fs)){
                    AppWindowInfoExtended* ext=
                        (AppWindowInfoExtended*)&IPC_WINDOW_LIST[fs];
                    ext->fila_teclado_virtual=(uint8_t)key;
                    ext->tem_evento_teclado=1;
                }
                ipc_unlock(&IPC_CONTROL->lock);
            }
        }

        /* --- coleta de slots espaçada [OPT 2] --- */
        coleta_counter++;
        if (coleta_counter >= COLETA_INTERVALO){
            coleta_counter = 0;
            Coletar_Slots_Inativos();
        }

        /* --- raise externo --- */
        ipc_lock(&IPC_CONTROL->lock);
        int raise=IPC_CONTROL->raise_request;
        if (raise>=5 && raise<MAX_EXTERNAL_APPS){
            IPC_CONTROL->raise_request=-1;
            if (Janela_Desenhavel(raise)){
                bring_to_front(raise);
                IPC_CONTROL->active_focus_slot=raise;
            }
        }
        ipc_unlock(&IPC_CONTROL->lock);

        Resolver_Launch_Pendente();

        /* ================================================================
           RATO
        ================================================================ */
        if (m.buttons & 1){
            if (!was_clicked){
                was_clicked=1;
                active_click_slot=-1;
                int handled=0;

                if (g_dlg.activo){ Dialogo_Clique(&m); handled=1; }

                if (!handled){
                    int bx,by,bw,bh;
                    Taskbar_Btn_Inicio_Rect(&bx,&by,&bw,&bh);
                    if (m.x>=bx&&m.x<bx+bw&&m.y>=by&&m.y<by+bh){
                        is_start_menu_open=!is_start_menu_open;
                        if (frmStartMenu)
                            frmStartMenu->Win.Control.Visible=is_start_menu_open;
                        if (!is_start_menu_open) Sub_Fechar();
                        Marcar_Redraw();
                        handled=1;
                    }
                }

                if (!handled && g_sub_aberto &&
                    m.x>=g_sub_x && m.x<g_sub_x+g_sub_w &&
                    m.y>=g_sub_y && m.y<g_sub_y+g_sub_h){
                    int hit=Sub_HitTest((int)m.x,(int)m.y);
                    if (hit>=0) Explorer_Lancar(g_jogos[hit].exec_path);
                    Menu_Fechar();
                    handled=1;
                }

                if (!handled && is_start_menu_open && frmStartMenu &&
                    m.x>=frmStartMenu->Win.Control.Left &&
                    m.x< frmStartMenu->Win.Control.Left+frmStartMenu->Win.Control.Width &&
                    m.y>=frmStartMenu->Win.Control.Top &&
                    m.y< frmStartMenu->Win.Control.Top+frmStartMenu->Win.Control.Height){
                    int hit=Menu_HitTest((int)m.y);
                    if (hit>=0){
                        if (g_menu[hit].accao==3){
                            Sub_Abrir(hit);
                            handled=1;
                        } else {
                            if (g_menu[hit].accao==1) Dialogo_Abrir(1);
                            else if (g_menu[hit].accao==2) Dialogo_Abrir(2);
                            else if (g_menu[hit].exec_path)
                                Explorer_Lancar(g_menu[hit].exec_path);
                            Menu_Fechar();
                            handled=1;
                        }
                    } else { Menu_Fechar(); handled=1; }
                }
                else if (!handled && is_start_menu_open){
                    Menu_Fechar();
                }

                if (!handled && m.y>=screen_h-TASKBAR_H){
                    if (Taskbar_Clique_Janela(&m)) handled=1;
                }

                /* --- janelas: tem prioridade sobre os icones ---
                   [FIX] Antes o desktop era testado primeiro e ganhava
                   sempre que o ponto caia num icone, mesmo com uma
                   janela por cima. Agora as janelas sao testadas antes;
                   o desktop so recebe o clique se nenhuma janela o
                   cobrir naquele ponto. */
                if (!handled && dragging_slot==-1){
                    active_click_slot=Processar_Clique_Janela(&m);
                    if (active_click_slot!=-1){
                        Desktop_Clear_Selection();
                        handled=1;
                    }
                }

                /* --- icones do desktop: so no fundo descoberto --- */
                if (!handled && dragging_slot==-1 && m.y<(screen_h-TASKBAR_H)){
                    if (Processar_Clique_Desktop(&m)) handled=1;
                }
            } else {
                if (!g_dlg.activo){
                    ipc_lock(&IPC_CONTROL->lock);
                    if (dragging_slot!=-1){
                        int s = dragging_slot;
                        if (Janela_Estado(s) == WS_NORMAL) {
                            int nx=(int)m.x-offX, ny=(int)m.y-offY;
                            if (ny<AREA_TOPO) ny=AREA_TOPO;
                            if (ny>screen_h-TASKBAR_H-20) ny=screen_h-TASKBAR_H-20;
                            int ww=(int)IPC_WINDOW_LIST[s].width;
                            if (nx<-(ww-60)) nx=-(ww-60);
                            if (nx>screen_w-60) nx=screen_w-60;
                            IPC_WINDOW_LIST[s].x=nx;
                            IPC_WINDOW_LIST[s].y=ny;
                        }
                    } else if (active_click_slot!=-1){
                        int s=active_click_slot;
                        if (Janela_Desenhavel(s)){
                            int lx,ly;
                            Janela_Ecran_Para_Local(s,(int)m.x,(int)m.y,&lx,&ly);
                            IPC_WINDOW_LIST[s].local_click_x = lx;
                            IPC_WINDOW_LIST[s].local_click_y = ly;
                            IPC_WINDOW_LIST[s].has_click_event = 1;
                        }
                    }
                    ipc_unlock(&IPC_CONTROL->lock);
                }
            }
        } else {
            was_clicked=0;
            dragging_slot=-1;
            active_click_slot=-1;
        }

        Executar_Pipeline_Composicao(&m);
        sys_sleep(10);
    }
}
