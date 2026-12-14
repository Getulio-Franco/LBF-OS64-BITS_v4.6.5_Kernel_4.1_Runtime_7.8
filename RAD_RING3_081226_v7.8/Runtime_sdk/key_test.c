/* ============================================================================
   KEYTEST LBF v1.4 — Diagnostico de Entrada do Teclado
   
   ---------------------------------------------------------------------------
   PROPOSITO
   ---------------------------------------------------------------------------
   Distinguir PERDA DE EVENTOS de LATENCIA DE RESPOSTA no caminho do teclado.
   
     PERDA    o caractere nunca chega ao app. Aumentar throughput resolve.
     LATENCIA o caractere chega mas demora. Throughput nao resolve.
   
   ---------------------------------------------------------------------------
   NOVIDADES v1.4
   
   [FIX G] DIGITOS FALSEAVAM A TAXA.
       O keyboard_get_mask() nao tem bits para 0-9 nem para a maioria
       da pontuacao. Essas teclas geram caractere mas nao ligam bit
       nenhum — entravam no numerador sem entrar no denominador, ou
       vice-versa conforme a ordem, tornando a taxa inutil.
       
       Agora chars_sem_bit conta esses caracteres separadamente e a
       taxa usa apenas os que TEM bit correspondente. Assim podes
       carregar em qualquer tecla e o numero diz a verdade.
   
   [FIX H] FPS SEMPRE BAIXO.
       g_frames era zerado a cada janela de 1 s e o desenho mostrava
       esse valor, quase sempre 0 ou 1. Agora g_frames_total e separado
       e o fps vem da janela deslizante com dt real.
   
   [NOVO] PAINEL DE AUTO-REPEAT.
       Mantem uma tecla pressionada: mostra quantos caracteres por
       segundo o hardware gera e o intervalo entre eles. E o dado que
       faltava para saber se um jogo perde repeticoes.
   
   [NOVO] RELATORIO EXPORTAVEL.
       Grava as metricas em C:/KEYTEST_<pid>.TXT, como o Heap Manager
       e o MemMap fazem.
   
   [FIX I] MEDIA COM POUCAS AMOSTRAS.
       Com menos de 5 amostras a media nao e significativa. Aviso visivel.
   
   ---------------------------------------------------------------------------
   LIMITACAO CONHECIDA — ALIAS DE SCANCODE
   
   No set 1 do PS/2 estes scancodes sao partilhados:
     0x47 HOME/KP_7   0x48 UP/KP_8    0x49 PGUP/KP_9   0x4B LEFT/KP_4
     0x4D RIGHT/KP_6  0x4F END/KP_1   0x50 DOWN/KP_2   0x51 PGDN/KP_3
     0x52 INSERT/KP_0 0x53 DELETE/KP_DOT
   
   O handler marca g_key_state[sc] antes de saber se veio com E0,
   portanto uma tecla fisica liga varios bits. A contagem usa UM
   representante por scancode (os direccionais) para nao duplicar.
   
   ---------------------------------------------------------------------------
   FONTES — nenhuma syscall nova
     sys_key_state()      (85)  bitmask fisico
     get_key()            (61)  caractere do buffer circular
     get_system_ticks()   (43)  PIT 100 Hz, 1 tick = 10 ms
   
   RESOLUCAO: latencia em multiplos de 10 ms. Basta para distinguir
   imediato (0-10) de demorado (>40).
   
   ---------------------------------------------------------------------------
   ATALHOS
     F1 zerar   F2/F3/F4/F5 drenar 1/2/4/8
     F6 auto    F7 pausa    F8 limpa log    F9 relatorio
   ============================================================================ */

#include "sdk/libgui.h"
#include "../system/graphics.h"
#include "../gui/wm.h"
#include "../system/string.h"
#include "../system/liblib.h"
#include "../system/sysutils.h"
#include "components/TOS_IPC.h"

void gui_draw_form(TForm* form);
void gui_render_form(TForm* form);
extern void events_process_mouse(int x, int y, int pressed, int button);

/* ============================================================================
   [1] IDENTIDADE E LAYOUT
============================================================================ */

#define APP_NAME   "KeyTest LBF"
#define APP_VER    "v1.4"
#define APP_TITLE  "KeyTest LBF v1.4 - Diagnostico de Entrada do Teclado"
#define APP_SHORT  "KeyTest v1.4"
#define BUILD_TAG  "KEYTEST-85"

#define WIN_W      940
#define WIN_H      820

#define MSG_LEN    256
#define MEMO_CAP   18000

#define CLICK_COOLDOWN 8
#define CLICK_QUIET    3

#define LY_TOOLBAR  38
#define TOOLBAR_H   28

#define LY_SEC_MAP  78
#define LY_MAP      96
#define MAP_H       200

#define LY_SEC_TAX  310
#define LY_CARDS    328
#define CARDS_H     66

#define LY_SEC_LAT  408
#define LY_LAT      426
#define LAT_H       126

#define LY_SEC_REP  566
#define LY_REP      584
#define REP_H       52

#define LY_SEC_LOG  650
#define LY_LOG      668
#define LOG_H       116
#define LY_STATUS   794

#define MX          14
#define CONTENT_W   (WIN_W - MX*2)

#define LAT_MAX_VALIDO_MS   2000
#define HOLD_MAX_VALIDO_MS  5000
#define AMOSTRAS_MINIMAS    5

/* --- Paleta --- */
#define C_JANELA       0xD8D8D8
#define C_FUNDO_SEC    0xECECEC
#define C_CARD         0xF4F4F4
#define C_BRANCO       0xFFFFFF
#define C_TEXTO        0x202020
#define C_TEXTO_FRACO  0x606060
#define C_TEXTO_MUTED  0x888888
#define C_BORDA_CLARA  0xFFFFFF
#define C_BORDA_ESCURA 0x909090
#define C_BORDA_MEDIA  0xB0B0B0

#define C_AZUL         0x1B4F8A
#define C_VERDE        0x1D7A3E
#define C_VERDE_CLARO  0x35B05F
#define C_AMBAR        0xC07800
#define C_VERMELHO     0xA32020
#define C_ROXO         0x6B3FA0
#define C_GRAF_FUNDO   0xFAFAFA
#define C_TECLA_OFF    0xE8E8E8
#define C_TECLA_ON     0x35B05F
#define C_TECLA_HOLD   0x1B4F8A

int my_app_slot = -1;
TGUIEnvironment MyApp;

static TGUIControl *BtnReset, *BtnAuto, *BtnClear, *BtnPausa, *BtnDren, *BtnRelat;
static TGUIControl *MemoLog, *LblStatus;

/* ============================================================================
   [2] BITS DO MASK — espelho de drivers/keyboard.h v3.6
============================================================================ */

#define KB_KP_5     (1ULL << 33)
#define KB_KP_MULT  (1ULL << 34)
#define KB_KP_MINUS (1ULL << 35)
#define KB_KP_PLUS  (1ULL << 36)

#define KB_F1       (1ULL << 37)
#define KB_F2       (1ULL << 38)
#define KB_F3       (1ULL << 39)
#define KB_F4       (1ULL << 40)
#define KB_F5       (1ULL << 41)
#define KB_F6       (1ULL << 42)
#define KB_F7       (1ULL << 43)
#define KB_F8       (1ULL << 44)
#define KB_F9       (1ULL << 45)
#define KB_F10      (1ULL << 46)

#define KB_ARROW_UP    (1ULL << 47)
#define KB_ARROW_DOWN  (1ULL << 48)
#define KB_ARROW_LEFT  (1ULL << 49)
#define KB_ARROW_RIGHT (1ULL << 50)
#define KB_HOME        (1ULL << 51)
#define KB_END         (1ULL << 52)
#define KB_PGUP        (1ULL << 53)
#define KB_PGDN        (1ULL << 54)
#define KB_INSERT      (1ULL << 55)
#define KB_DELETE      (1ULL << 56)

/* Teclas que geram caractere E tem bit no mask */
#define MASK_TEXTO ( \
    KB_Q|KB_E|KB_R|KB_T|KB_Y|KB_U|KB_I|KB_O|KB_P| \
    KB_F|KB_G|KB_H|KB_J|KB_K|KB_L| \
    KB_Z|KB_X|KB_C|KB_V|KB_B|KB_N|KB_M| \
    KB_UP|KB_DOWN|KB_LEFT|KB_RIGHT| \
    KB_SPACE|KB_ENTER|KB_TAB|KB_ESC| \
    KB_KP_5|KB_KP_MULT|KB_KP_MINUS|KB_KP_PLUS )

/* ============================================================================
   [3] MAPA VISUAL
============================================================================ */

typedef struct {
    const char* rot;
    uint64_t    bit;
    int         col, lin;
    int         larg;
} TeclaVis;

static TeclaVis g_teclas[] = {
    { "F1",  KB_F1,   0, 0, 2 }, { "F2",  KB_F2,   2, 0, 2 },
    { "F3",  KB_F3,   4, 0, 2 }, { "F4",  KB_F4,   6, 0, 2 },
    { "F5",  KB_F5,   9, 0, 2 }, { "F6",  KB_F6,  11, 0, 2 },
    { "F7",  KB_F7,  13, 0, 2 }, { "F8",  KB_F8,  15, 0, 2 },
    { "F9",  KB_F9,  18, 0, 2 }, { "F10", KB_F10, 20, 0, 2 },

    { "Q",   KB_Q,    0, 1, 2 }, { "W/^", KB_UP,   2, 1, 2 },
    { "E",   KB_E,    4, 1, 2 }, { "R",   KB_R,    6, 1, 2 },
    { "T",   KB_T,    8, 1, 2 }, { "Y",   KB_Y,   10, 1, 2 },
    { "U",   KB_U,   12, 1, 2 }, { "I",   KB_I,   14, 1, 2 },
    { "O",   KB_O,   16, 1, 2 }, { "P",   KB_P,   18, 1, 2 },

    { "A/<", KB_LEFT, 1, 2, 2 }, { "S/v", KB_DOWN, 3, 2, 2 },
    { "D/>", KB_RIGHT,5, 2, 2 }, { "F",   KB_F,    7, 2, 2 },
    { "G",   KB_G,    9, 2, 2 }, { "H",   KB_H,   11, 2, 2 },
    { "J",   KB_J,   13, 2, 2 }, { "K",   KB_K,   15, 2, 2 },
    { "L",   KB_L,   17, 2, 2 },

    { "Z", KB_Z,  2, 3, 2 }, { "X", KB_X,  4, 3, 2 }, { "C", KB_C,  6, 3, 2 },
    { "V", KB_V,  8, 3, 2 }, { "B", KB_B, 10, 3, 2 }, { "N", KB_N, 12, 3, 2 },
    { "M", KB_M, 14, 3, 2 },

    { "SHIFT",  KB_SHIFT, 0, 4, 3 },
    { "CTRL",   KB_CTRL,  3, 4, 3 },
    { "ALT",    KB_ALT,   6, 4, 3 },
    { "ESPACO", KB_SPACE, 9, 4, 8 },
    { "TAB",    KB_TAB,  17, 4, 3 },
    { "ENTER",  KB_ENTER,20, 4, 3 },
    { "ESC",    KB_ESC,  23, 4, 3 },

    { "^", KB_ARROW_UP,    2, 5, 2 },
    { "<", KB_ARROW_LEFT,  0, 5, 2 },
    { "v", KB_ARROW_DOWN,  4, 5, 2 },
    { ">", KB_ARROW_RIGHT, 6, 5, 2 },

    { "HOME", KB_HOME,   9, 5, 3 },
    { "END",  KB_END,   12, 5, 3 },
    { "PGUP", KB_PGUP,  15, 5, 3 },
    { "PGDN", KB_PGDN,  18, 5, 3 },
    { "INS",  KB_INSERT,21, 5, 3 },
    { "DEL",  KB_DELETE,24, 5, 3 },

    { "KP5", KB_KP_5,     0, 6, 2 },
    { "KP*", KB_KP_MULT,  2, 6, 2 },
    { "KP-", KB_KP_MINUS, 4, 6, 2 },
    { "KP+", KB_KP_PLUS,  6, 6, 2 },
};
#define N_TECLAS ((int)(sizeof(g_teclas)/sizeof(g_teclas[0])))

/* ============================================================================
   [3b] TABELA DE CONTAGEM — UM REPRESENTANTE POR SCANCODE
   
   Os bits de navegacao e ARROW_* isolados ficam fora: partilham
   scancode com WASD/keypad e duplicariam a contagem.
============================================================================ */

static const uint64_t g_bits_contagem[] = {
    KB_UP, KB_DOWN, KB_LEFT, KB_RIGHT,
    KB_Q, KB_E, KB_R, KB_T, KB_Y, KB_U, KB_I, KB_O, KB_P,
    KB_F, KB_G, KB_H, KB_J, KB_K, KB_L,
    KB_Z, KB_X, KB_C, KB_V, KB_B, KB_N, KB_M,
    KB_SPACE, KB_ENTER, KB_SHIFT, KB_CTRL, KB_ALT, KB_ESC, KB_TAB,
    KB_KP_5, KB_KP_MULT, KB_KP_MINUS, KB_KP_PLUS,
    KB_F1, KB_F2, KB_F3, KB_F4, KB_F5,
    KB_F6, KB_F7, KB_F8, KB_F9, KB_F10
};
#define N_BITS_CONTAGEM ((int)(sizeof(g_bits_contagem)/sizeof(g_bits_contagem[0])))

static int Popcount64(uint64_t v){
    int n=0; while(v){ n++; v &= v-1; } return n;
}

static void Contar_Transicoes(uint64_t subiu, uint64_t desceu,
                              int* np, int* nr, bool so_texto){
    *np = 0; *nr = 0;
    for(int i=0;i<N_BITS_CONTAGEM;i++){
        uint64_t b = g_bits_contagem[i];
        if(so_texto && !(MASK_TEXTO & b)) continue;
        if(subiu  & b) (*np)++;
        if(desceu & b) (*nr)++;
    }
}

/* ============================================================================
   [3c] O CARACTERE TEM BIT CORRESPONDENTE?
   
   [FIX G] Digitos, pontuacao e acentos nao tem bit no mask. Se os
   contarmos na taxa, o numero fica sem significado. Esta funcao
   diz se um codigo de tecla pode ser correlacionado com um press.
============================================================================ */
static bool Char_Tem_Bit(unsigned char k){
    /* letras minusculas e maiusculas */
    if(k>='a'&&k<='z') return true;
    if(k>='A'&&k<='Z') return true;
    /* espaco, enter, tab, esc */
    if(k==' '||k==13||k==10||k==9||k==27) return true;
    /* setas e navegacao: 17..26 */
    if(k>=17&&k<=26) return true;
    /* keypad numerico quando NumLock: digitos vindos do KP5 etc.
       Nao distinguimos a origem, portanto tratamos digitos como
       SEM bit — mais conservador e evita falso positivo. */
    return false;
}

/* ============================================================================
   [4] ESTADO
============================================================================ */

static uint64_t g_mask     = 0;
static uint64_t g_mask_ant = 0;
static bool     g_pausado  = false;

static uint64_t g_chars_total    = 0;
static uint64_t g_chars_com_bit  = 0;   /* [FIX G] so os correlacionaveis */
static uint64_t g_chars_sem_bit  = 0;   /* digitos, pontuacao, acentos */
static uint64_t g_press_total    = 0;
static uint64_t g_press_texto    = 0;
static uint64_t g_release_total  = 0;

static uint64_t g_frames_total   = 0;   /* [FIX H] nunca zerado */
static uint64_t g_frames_janela  = 0;
static uint64_t g_frames_com_char= 0;

static uint64_t g_bits_subiram  = 0;
static uint64_t g_bits_desceram = 0;

static uint64_t g_janela_ini   = 0;
static uint64_t g_chars_janela = 0;
static uint64_t g_press_janela = 0;
static uint32_t g_cps = 0, g_pps = 0, g_fps = 0;

/* latencia */
static uint64_t g_press_tick   = 0;
static bool     g_esperando    = false;
static uint32_t g_lat_ult_ms   = 0;
static uint32_t g_lat_min_ms   = 0xFFFFFFFF;
static uint32_t g_lat_max_ms   = 0;
static uint64_t g_lat_soma_ms  = 0;
static uint32_t g_lat_n        = 0;
static uint32_t g_lat_descartadas = 0;

/* duracao */
static uint32_t g_hold_ult_ms  = 0;
static uint32_t g_hold_min_ms  = 0xFFFFFFFF;
static uint32_t g_hold_max_ms  = 0;
static uint32_t g_hold_n       = 0;

/* [NOVO] auto-repeat: caracteres enquanto uma tecla esta mantida */
static uint32_t g_rep_chars      = 0;   /* chars no hold actual */
static uint32_t g_rep_max_chars  = 0;   /* melhor sequencia observada */
static uint32_t g_rep_cps        = 0;   /* chars/s durante o hold */
static uint32_t g_rep_intervalo  = 0;   /* ms entre chars repetidos */
static uint64_t g_rep_ultimo_tick= 0;
static bool     g_em_hold        = false;

static int  g_dren_max  = 1;
static bool g_auto_dren = true;

#define HIST_LEN 60
static uint32_t g_hist[HIST_LEN];
static int g_hist_n = 0, g_hist_head = 0;

static uint64_t g_tick_base = 0;
static char g_status[MSG_LEN] = "Pronto.";

static void Flush_Grafico(void);
static void Set_Status(const char* m);
static void log_line(const char* m);

/* ============================================================================
   [5] HELPERS
============================================================================ */

static void s_copy(char* o, size_t n, const char* i){
    if(!o||n==0)return; if(!i)i="";
    strncpy(o,i,n-1); o[n-1]='\0';
}
static void s_cat(char* o, size_t n, const char* i){
    if(!o||n==0||!i)return;
    size_t u=strlen(o); if(u>=n-1)return;
    strncat(o,i,n-u-1); o[n-1]='\0';
}
static void u64_cat(char* o,size_t n,uint64_t v){ char b[24]; itoa(v,b,10); s_cat(o,n,b); }

static uint32_t Ticks_Ms(uint64_t t){ return (uint32_t)(t*10); }

static void Label_Set(TGUIControl* l,const char* t){
    if(!l||!l->KernelHandle||!t)return;
    gui_set_prop((void*)l->KernelHandle,PROP_CAPTION,(uintptr_t)t);
}
static void Set_Status(const char* m){
    s_copy(g_status,sizeof(g_status),m);
    Label_Set(LblStatus,g_status);
}
static int dentro(TGUIControl* c,int x,int y){
    return c && x>=c->Left && x<(c->Left+c->Width) &&
                y>=c->Top  && y<(c->Top+c->Height);
}

static void Memo_Append(const char* s){
    if(!MemoLog||!s)return;
    if(MemoLog->TextLength+(int)strlen(s)+2>MEMO_CAP){
        GUI_Memo_Clear(MemoLog);
        GUI_Memo_AddStr(MemoLog,"(log truncado)\n");
    }
    GUI_Memo_AddStr(MemoLog,s);
}
static void log_raw(const char* m){
    char b[400]; s_copy(b,sizeof(b),m); s_cat(b,sizeof(b),"\n");
    Memo_Append(b);
}
static void log_line(const char* m){
    uint32_t ms=Ticks_Ms(get_system_ticks()-g_tick_base);
    char b[400];
    s_copy(b,sizeof(b),"[");
    u64_cat(b,sizeof(b),ms/1000); s_cat(b,sizeof(b),".");
    u64_cat(b,sizeof(b),(ms%1000)/100);
    s_cat(b,sizeof(b),"s] ");
    s_cat(b,sizeof(b),m);
    log_raw(b);
}

static void Hist_Push(uint32_t v){
    g_hist[g_hist_head]=v;
    g_hist_head=(g_hist_head+1)%HIST_LEN;
    if(g_hist_n<HIST_LEN)g_hist_n++;
}
static uint32_t Hist_Get(int i){
    if(i<0||i>=g_hist_n)return 0;
    int st=(g_hist_n<HIST_LEN)?0:g_hist_head;
    return g_hist[(st+i)%HIST_LEN];
}

static void Nome_Char(char c, char* out, size_t n){
    unsigned char k=(unsigned char)c;
    out[0]='\0';

    if(k==17){ s_copy(out,n,"SETA-CIMA");   return; }
    if(k==18){ s_copy(out,n,"SETA-BAIXO");  return; }
    if(k==19){ s_copy(out,n,"SETA-ESQ");    return; }
    if(k==20){ s_copy(out,n,"SETA-DIR");    return; }
    if(k==21){ s_copy(out,n,"HOME");        return; }
    if(k==22){ s_copy(out,n,"END");         return; }
    if(k==23){ s_copy(out,n,"PGUP");        return; }
    if(k==24){ s_copy(out,n,"PGDN");        return; }
    if(k==25){ s_copy(out,n,"INSERT");      return; }
    if(k==26){ s_copy(out,n,"DELETE");      return; }

    if(k==8) { s_copy(out,n,"BACKSPACE");   return; }
    if(k==9) { s_copy(out,n,"TAB");         return; }
    if(k==10){ s_copy(out,n,"LF");          return; }
    if(k==13){ s_copy(out,n,"ENTER");       return; }
    if(k==27){ s_copy(out,n,"ESC");         return; }

    if(k>=1 && k<=7){ s_copy(out,n,"F"); u64_cat(out,n,k); return; }
    if(k==11){ s_copy(out,n,"F9");  return; }
    if(k==12){ s_copy(out,n,"F10"); return; }

    if(k>=32 && k<=126){
        char t[2]={ (char)k, 0 };
        s_copy(out,n,"'"); s_cat(out,n,t); s_cat(out,n,"'");
        return;
    }

    if(k>=0x80){
        static const char hx[]="0123456789ABCDEF";
        char h[3]={ hx[(k>>4)&0xF], hx[k&0xF], 0 };
        s_copy(out,n,"ACENTO-0x"); s_cat(out,n,h);
        return;
    }

    s_copy(out,n,"COD-"); u64_cat(out,n,k);
}

/* ============================================================================
   [6] AMOSTRAGEM
============================================================================ */

static void Amostrar(void){
    if(g_pausado) return;

    g_frames_total++;
    g_frames_janela++;
    uint64_t agora = get_system_ticks();

    g_mask_ant = g_mask;
    g_mask = sys_key_state();

    uint64_t subiu  = g_mask & ~g_mask_ant;
    uint64_t desceu = g_mask_ant & ~g_mask;

    g_bits_subiram  += Popcount64(subiu);
    g_bits_desceram += Popcount64(desceu);

    int np_all=0, nr_all=0, np_txt=0, nr_txt=0;
    Contar_Transicoes(subiu, desceu, &np_all, &nr_all, false);
    Contar_Transicoes(subiu, desceu, &np_txt, &nr_txt, true);

    g_press_total   += np_all;
    g_release_total += nr_all;
    g_press_texto   += np_txt;
    g_press_janela  += np_txt;

    /* inicio de hold */
    if(np_txt > 0){
        if(!g_esperando){
            g_press_tick = agora;
            g_esperando  = true;
        }
        if(!g_em_hold){
            g_em_hold         = true;
            g_rep_chars       = 0;
            g_rep_ultimo_tick = agora;
        }
    }

    /* fim de hold: guarda o resultado do auto-repeat */
    if(nr_txt > 0){
        if(g_press_tick){
            uint32_t ms = Ticks_Ms(agora - g_press_tick);
            if(ms <= HOLD_MAX_VALIDO_MS){
                g_hold_ult_ms = ms;
                if(ms < g_hold_min_ms) g_hold_min_ms = ms;
                if(ms > g_hold_max_ms) g_hold_max_ms = ms;
                g_hold_n++;

                /* [NOVO] taxa de repeticao durante este hold */
                if(g_rep_chars > 1 && ms > 0){
                    g_rep_cps = (g_rep_chars * 1000) / ms;
                    g_rep_intervalo = ms / g_rep_chars;
                }
                if(g_rep_chars > g_rep_max_chars) g_rep_max_chars = g_rep_chars;
            }
            g_press_tick = 0;
            g_esperando  = false;
        }
        g_em_hold = false;
    }

    /* ---- caracteres ---- */
    int lidos = 0;
    int limite = g_auto_dren ? g_dren_max : 1;
    for(int i=0;i<limite;i++){
        char c = get_key();
        if(c==0) break;
        lidos++;
        g_chars_total++;
        g_chars_janela++;

        /* [FIX G] separa os que tem bit dos que nao tem */
        if(Char_Tem_Bit((unsigned char)c)) g_chars_com_bit++;
        else                               g_chars_sem_bit++;

        /* auto-repeat: conta chars enquanto a tecla esta mantida */
        if(g_em_hold){
            g_rep_chars++;
            if(g_rep_ultimo_tick && agora > g_rep_ultimo_tick){
                uint32_t d = Ticks_Ms(agora - g_rep_ultimo_tick);
                if(d>0 && d<1000) g_rep_intervalo = d;
            }
            g_rep_ultimo_tick = agora;
        }

        if(g_esperando){
            uint32_t ms = Ticks_Ms(agora - g_press_tick);
            if(ms <= LAT_MAX_VALIDO_MS){
                g_lat_ult_ms = ms;
                if(ms < g_lat_min_ms) g_lat_min_ms = ms;
                if(ms > g_lat_max_ms) g_lat_max_ms = ms;
                g_lat_soma_ms += ms;
                g_lat_n++;
            } else {
                g_lat_descartadas++;
            }
            g_esperando  = false;
            g_press_tick = 0;
        }

        char nm[32], m[128];
        Nome_Char(c,nm,sizeof(nm));
        s_copy(m,sizeof(m),"char ");
        s_cat(m,sizeof(m),nm);
        log_line(m);
    }
    if(lidos>0) g_frames_com_char++;

    /* ---- janela de 1 segundo ---- */
    if(g_janela_ini==0) g_janela_ini = agora;
    uint64_t dt = agora - g_janela_ini;
    if(dt >= 100){
        uint64_t dc = (dt > 200) ? 200 : dt;
        g_cps = (uint32_t)((g_chars_janela*100)/dc);
        g_pps = (uint32_t)((g_press_janela*100)/dc);
        g_fps = (uint32_t)((g_frames_janela*100)/dc);
        Hist_Push(g_cps);
        g_chars_janela = 0;
        g_press_janela = 0;
        g_frames_janela = 0;
        g_janela_ini = agora;
    }
}

/* ============================================================================
   [7] DESENHO — helpers
============================================================================ */

static void Ret(int x,int y,int w,int h,uint32_t c){ if(w>0&&h>0)sys_draw_rect(x,y,w,h,c); }
static void Moldura(int x,int y,int w,int h){
    Ret(x,y,w,1,C_BORDA_CLARA); Ret(x,y,1,h,C_BORDA_CLARA);
    Ret(x,y+h-1,w,1,C_BORDA_ESCURA); Ret(x+w-1,y,1,h,C_BORDA_ESCURA);
}
static void Contorno(int x,int y,int w,int h,uint32_t c){
    Ret(x,y,w,1,c); Ret(x,y+h-1,w,1,c); Ret(x,y,1,h,c); Ret(x+w-1,y,1,h,c);
}
static void Texto(int x,int y,const char* s,uint32_t c,int sc){ sys_draw_string(x,y,(char*)s,c,sc); }
static int  TextoW(const char* s,int sc){ return (int)strlen(s)*8*sc; }
static void TextoCentro(int cx,int y,const char* s,uint32_t c,int sc){ Texto(cx-TextoW(s,sc)/2,y,s,c,sc); }
static void TextoDir(int rx,int y,const char* s,uint32_t c,int sc){ Texto(rx-TextoW(s,sc),y,s,c,sc); }

static void Secao(int y,const char* tit,const char* nota){
    Ret(MX,y,CONTENT_W,16,C_FUNDO_SEC);
    Texto(MX+4,y+4,tit,C_TEXTO,1);
    if(nota&&nota[0]) TextoDir(MX+CONTENT_W-4,y+4,nota,C_TEXTO_MUTED,1);
    Ret(MX,y+16,CONTENT_W,1,C_BORDA_MEDIA);
}
static void Card(int x,int y,int w,int h,const char* tit,const char* val,
                 const char* sub,uint32_t cv,uint32_t cf){
    Ret(x,y,w,h,C_CARD); Moldura(x,y,w,h);
    Ret(x+1,y+1,w-2,3,cf);
    Texto(x+10,y+11,tit,C_TEXTO_FRACO,1);
    Texto(x+10,y+27,val,cv,2);
    if(sub&&sub[0]) Texto(x+10,y+h-15,sub,C_TEXTO_MUTED,1);
}
static void Linha(int x,int y,int w,const char* r,const char* v,uint32_t c){
    Texto(x,y,r,C_TEXTO_FRACO,1);
    TextoDir(x+w,y,v,c,1);
}

/* ============================================================================
   [8] MAPA DE TECLAS
============================================================================ */

#define TK_UN   16
#define TK_ALT  22
#define TK_GAP   2

static void Desenhar_Mapa(void){
    int x=MX,y=LY_MAP,w=CONTENT_W,h=MAP_H;
    Ret(x,y,w,h,C_GRAF_FUNDO);
    Contorno(x,y,w,h,C_BORDA_ESCURA);

    Texto(x+8,y+5,"acende no press, apaga no release",C_TEXTO_FRACO,1);

    static const char hx[]="0123456789ABCDEF";
    char hb[17]; uint64_t v=g_mask;
    for(int i=15;i>=0;i--){ hb[i]=hx[v&0xF]; v>>=4; }
    hb[16]=0;
    char lb[64];
    s_copy(lb,sizeof(lb),"mask 0x"); s_cat(lb,sizeof(lb),hb);
    TextoDir(x+w-8,y+5,lb,C_AZUL,1);

    int ox=x+14, oy=y+22;

    for(int i=0;i<N_TECLAS;i++){
        int tx=ox+g_teclas[i].col*TK_UN;
        int ty=oy+g_teclas[i].lin*(TK_ALT+TK_GAP);
        int tw=g_teclas[i].larg*TK_UN-TK_GAP;

        bool on  = (g_mask & g_teclas[i].bit)!=0;
        bool was = (g_mask_ant & g_teclas[i].bit)!=0;

        uint32_t bg = (on&&was)?C_TECLA_HOLD:(on?C_TECLA_ON:C_TECLA_OFF);

        Ret(tx,ty,tw,TK_ALT,bg);
        Contorno(tx,ty,tw,TK_ALT,on?C_VERDE:C_BORDA_MEDIA);
        TextoCentro(tx+tw/2,ty+TK_ALT/2-4,g_teclas[i].rot,
                    on?C_BRANCO:C_TEXTO_FRACO,1);
    }

    int ly=y+h-16;
    Ret(x+10,ly+2,10,8,C_TECLA_ON);    Texto(x+24,ly,"ligou agora",C_TEXTO_MUTED,1);
    Ret(x+120,ly+2,10,8,C_TECLA_HOLD); Texto(x+134,ly,"mantida",C_TEXTO_MUTED,1);
    Ret(x+200,ly+2,10,8,C_TECLA_OFF);  Texto(x+214,ly,"solta",C_TEXTO_MUTED,1);
    TextoDir(x+w-10,ly,"digitos e pontuacao nao tem bit: excluidos da taxa",C_TEXTO_MUTED,1);
}

/* ============================================================================
   [9] CARDS DE TAXAS
   
   [FIX G] A taxa usa chars_com_bit / press_texto. Ambos os lados
   referem-se apenas a teclas representadas no mask.
============================================================================ */

static void Desenhar_Taxas(void){
    int gap=10, cw=(CONTENT_W-gap*3)/4;
    char v[40], sub[112];

    s_copy(v,sizeof(v),""); u64_cat(v,sizeof(v),g_cps);
    s_copy(sub,sizeof(sub),"total ");
    u64_cat(sub,sizeof(sub),g_chars_total);
    s_cat(sub,sizeof(sub),"  sem bit ");
    u64_cat(sub,sizeof(sub),g_chars_sem_bit);
    Card(MX,LY_CARDS,cw,CARDS_H,"CHARS / SEGUNDO",v,sub,C_AZUL,C_AZUL);

    s_copy(v,sizeof(v),""); u64_cat(v,sizeof(v),g_pps);
    s_copy(sub,sizeof(sub),"texto ");
    u64_cat(sub,sizeof(sub),g_press_texto);
    s_cat(sub,sizeof(sub),"  todas ");
    u64_cat(sub,sizeof(sub),g_press_total);
    Card(MX+cw+gap,LY_CARDS,cw,CARDS_H,"PRESSES DE TEXTO / S",v,sub,C_VERDE,C_VERDE);

    {
        uint32_t pct = g_press_texto
            ? (uint32_t)((g_chars_com_bit*100ULL)/g_press_texto) : 0;
        s_copy(v,sizeof(v),""); u64_cat(v,sizeof(v),pct); s_cat(v,sizeof(v),"%");
        s_copy(sub,sizeof(sub),"");
        u64_cat(sub,sizeof(sub),g_chars_com_bit);
        s_cat(sub,sizeof(sub)," com bit / ");
        u64_cat(sub,sizeof(sub),g_press_texto);
        s_cat(sub,sizeof(sub)," press");
        uint32_t c = (pct<70)?C_VERMELHO:((pct<90)?C_AMBAR:C_VERDE);
        Card(MX+(cw+gap)*2,LY_CARDS,cw,CARDS_H,"TAXA DE ENTREGA",v,sub,c,c);
    }

    s_copy(v,sizeof(v),""); u64_cat(v,sizeof(v),g_fps);
    s_copy(sub,sizeof(sub),"dren ");
    u64_cat(sub,sizeof(sub),g_auto_dren?g_dren_max:1);
    s_cat(sub,sizeof(sub),"  total ");
    u64_cat(sub,sizeof(sub),g_frames_total);
    Card(MX+(cw+gap)*3,LY_CARDS,cw,CARDS_H,"FRAMES / SEGUNDO",v,sub,C_ROXO,C_ROXO);
}

/* ============================================================================
   [10] LATENCIA E VEREDITO
============================================================================ */

static void Desenhar_Latencia(void){
    int x=MX,y=LY_LAT,w=CONTENT_W,h=LAT_H;
    Ret(x,y,w,h,C_BRANCO);
    Contorno(x,y,w,h,C_BORDA_ESCURA);

    int col=(w-40)/3;
    char v[80];

    /* ---- latencia ---- */
    int cx=x+10, yy=y+8;
    Texto(cx,yy,"LATENCIA PRESS -> CHAR",C_TEXTO,1); yy+=18;
    if(g_lat_n>0){
        s_copy(v,sizeof(v),""); u64_cat(v,sizeof(v),g_lat_ult_ms); s_cat(v,sizeof(v)," ms");
        Linha(cx,yy,col,"ultima",v,C_AZUL); yy+=15;
        s_copy(v,sizeof(v),""); u64_cat(v,sizeof(v),g_lat_min_ms); s_cat(v,sizeof(v)," ms");
        Linha(cx,yy,col,"minima",v,C_VERDE); yy+=15;
        s_copy(v,sizeof(v),""); u64_cat(v,sizeof(v),g_lat_max_ms); s_cat(v,sizeof(v)," ms");
        Linha(cx,yy,col,"maxima",v,g_lat_max_ms>50?C_AMBAR:C_VERDE); yy+=15;
        uint32_t med = (uint32_t)(g_lat_soma_ms/g_lat_n);
        s_copy(v,sizeof(v),""); u64_cat(v,sizeof(v),med); s_cat(v,sizeof(v)," ms");
        Linha(cx,yy,col,"media",v,C_TEXTO_FRACO); yy+=15;
        s_copy(v,sizeof(v),""); u64_cat(v,sizeof(v),g_lat_n);
        s_cat(v,sizeof(v)," amostras, ");
        u64_cat(v,sizeof(v),g_lat_descartadas);
        s_cat(v,sizeof(v)," descart.");
        Texto(cx,yy,v,C_TEXTO_MUTED,1); yy+=14;
        /* [FIX I] aviso de amostra insuficiente */
        if(g_lat_n < AMOSTRAS_MINIMAS)
            Texto(cx,yy,"amostra pequena: pouco conclusiva",C_AMBAR,1);
    } else {
        Texto(cx,yy,"carrega numa tecla de texto",C_TEXTO_MUTED,1);
        if(g_lat_descartadas>0){
            s_copy(v,sizeof(v),""); u64_cat(v,sizeof(v),g_lat_descartadas);
            s_cat(v,sizeof(v)," descartadas");
            Texto(cx,yy+15,v,C_TEXTO_MUTED,1);
        }
    }

    /* ---- duracao ---- */
    cx=x+col+25; yy=y+8;
    Texto(cx,yy,"DURACAO DO PRESS",C_TEXTO,1); yy+=18;
    if(g_hold_n>0){
        s_copy(v,sizeof(v),""); u64_cat(v,sizeof(v),g_hold_ult_ms); s_cat(v,sizeof(v)," ms");
        Linha(cx,yy,col,"ultimo",v,C_AZUL); yy+=15;
        s_copy(v,sizeof(v),""); u64_cat(v,sizeof(v),g_hold_min_ms); s_cat(v,sizeof(v)," ms");
        Linha(cx,yy,col,"minimo",v,C_VERDE); yy+=15;
        s_copy(v,sizeof(v),""); u64_cat(v,sizeof(v),g_hold_max_ms); s_cat(v,sizeof(v)," ms");
        Linha(cx,yy,col,"maximo",v,C_TEXTO_FRACO); yy+=15;
        s_copy(v,sizeof(v),""); u64_cat(v,sizeof(v),g_hold_n);
        s_cat(v,sizeof(v)," amostras");
        Texto(cx,yy,v,C_TEXTO_MUTED,1); yy+=14;
        s_copy(v,sizeof(v),"bits: ");
        u64_cat(v,sizeof(v),g_bits_subiram);
        s_cat(v,sizeof(v)," sobem / ");
        u64_cat(v,sizeof(v),g_bits_desceram);
        s_cat(v,sizeof(v)," descem");
        Texto(cx,yy,v,C_TEXTO_MUTED,1);
    } else Texto(cx,yy,"carrega e solta",C_TEXTO_MUTED,1);

    /* ---- veredito ---- */
    cx=x+(col+25)*2; yy=y+8;
    Texto(cx,yy,"DIAGNOSTICO",C_TEXTO,1); yy+=18;

    if(g_press_texto<3 || g_lat_n<2){
        Texto(cx,yy,"carrega varias vezes numa tecla",C_TEXTO_MUTED,1);
        Texto(cx,yy+15,"de texto para gerar dados",C_TEXTO_MUTED,1);
    } else {
        uint32_t pct=(uint32_t)((g_chars_com_bit*100ULL)/g_press_texto);
        uint32_t lat_med = (uint32_t)(g_lat_soma_ms/g_lat_n);

        if(pct < 70){
            Texto(cx,yy,"PERDA DE EVENTOS",C_VERMELHO,1);
            Texto(cx,yy+15,"chars < presses de texto.",C_TEXTO_FRACO,1);
            Texto(cx,yy+30,"Testa F3/F4/F5 (drenar 2/4/8).",C_TEXTO_MUTED,1);
            Texto(cx,yy+45,"Se a taxa subir, era throughput.",C_TEXTO_MUTED,1);
        } else if(lat_med > 40){
            Texto(cx,yy,"LATENCIA ALTA",C_AMBAR,1);
            Texto(cx,yy+15,"o char demora a chegar.",C_TEXTO_FRACO,1);
            Texto(cx,yy+30,"Ver o caminho kernel -> app.",C_TEXTO_MUTED,1);
        } else {
            Texto(cx,yy,"ENTREGA OK",C_VERDE,1);
            Texto(cx,yy+15,"chars ~= presses, latencia baixa.",C_TEXTO_FRACO,1);
            Texto(cx,yy+30,"Se o jogo parecer lento, o problema",C_TEXTO_MUTED,1);
            Texto(cx,yy+45,"esta no consumo do app, nao aqui.",C_TEXTO_MUTED,1);
            Texto(cx,yy+60,"Solucao: ler sys_key_state em vez",C_TEXTO_MUTED,1);
            Texto(cx,yy+74,"de eventos, como o Mario faz.",C_TEXTO_MUTED,1);
        }
    }
}

/* ============================================================================
   [11] PAINEL DE AUTO-REPEAT  [NOVO]
   
   Mantem uma tecla pressionada. O hardware envia make codes repetidos
   e o driver enfileira um caractere por cada. Este painel mostra a
   taxa, que e o dado relevante para jogos que dependem de repeticao.
============================================================================ */

static void Desenhar_Repeat(void){
    int x=MX,y=LY_REP,w=CONTENT_W,h=REP_H;
    Ret(x,y,w,h,C_BRANCO);
    Contorno(x,y,w,h,C_BORDA_ESCURA);

    char v[96];
    int col=(w-40)/3;

    int cx=x+10, yy=y+8;
    Texto(cx,yy,"AUTO-REPEAT (mantem a tecla)",C_TEXTO,1); yy+=18;
    if(g_em_hold){
        s_copy(v,sizeof(v),""); u64_cat(v,sizeof(v),g_rep_chars);
        s_cat(v,sizeof(v)," chars neste hold");
        Texto(cx,yy,v,C_VERDE,1);
    } else if(g_rep_max_chars>0){
        s_copy(v,sizeof(v),"melhor sequencia: ");
        u64_cat(v,sizeof(v),g_rep_max_chars);
        s_cat(v,sizeof(v)," chars");
        Texto(cx,yy,v,C_TEXTO_FRACO,1);
    } else {
        Texto(cx,yy,"mantem uma letra pressionada",C_TEXTO_MUTED,1);
    }

    cx=x+col+25; yy=y+8;
    Texto(cx,yy,"TAXA DE REPETICAO",C_TEXTO,1); yy+=18;
    if(g_rep_cps>0){
        s_copy(v,sizeof(v),""); u64_cat(v,sizeof(v),g_rep_cps);
        s_cat(v,sizeof(v)," chars/s");
        Texto(cx,yy,v,C_AZUL,1);
    } else Texto(cx,yy,"sem dados",C_TEXTO_MUTED,1);

    cx=x+(col+25)*2; yy=y+8;
    Texto(cx,yy,"INTERVALO ENTRE CHARS",C_TEXTO,1); yy+=18;
    if(g_rep_intervalo>0){
        s_copy(v,sizeof(v),""); u64_cat(v,sizeof(v),g_rep_intervalo);
        s_cat(v,sizeof(v)," ms");
        Texto(cx,yy,v,C_AZUL,1);
    } else Texto(cx,yy,"sem dados",C_TEXTO_MUTED,1);
}

/* ============================================================================
   [12] FLUSH
============================================================================ */

static void Desenhar_Tudo(void){
    char nota[160];
    s_copy(nota,sizeof(nota),"frames ");
    u64_cat(nota,sizeof(nota),g_frames_total);
    s_cat(nota,sizeof(nota),"  |  "); s_cat(nota,sizeof(nota),BUILD_TAG);
    if(g_pausado) s_cat(nota,sizeof(nota),"  PAUSADO");

    Secao(LY_SEC_MAP,"MAPA FISICO DAS TECLAS",nota);
    Desenhar_Mapa();

    Secao(LY_SEC_TAX,"TAXAS DE ENTRADA","janela de 1 segundo");
    Desenhar_Taxas();

    Secao(LY_SEC_LAT,"LATENCIA, DURACAO E VEREDITO","F2/F3/F4/F5 muda a drenagem");
    Desenhar_Latencia();

    Secao(LY_SEC_REP,"REPETICAO DO HARDWARE","mantem uma tecla para medir");
    Desenhar_Repeat();

    Secao(LY_SEC_LOG,"EVENTOS","F1 zera | F6 auto | F7 pausa | F8 limpa | F9 relatorio");
}

static void Flush_Grafico(void){
    if(my_app_slot<0||!MyApp.MainWindow)return;
    gui_draw_form((TForm*)MyApp.MainWindow);
    gui_render_form((TForm*)MyApp.MainWindow);
    Desenhar_Tudo();
    OS_IPC_FlipBuffers(my_app_slot,WIN_W,WIN_H);
}

/* ============================================================================
   [13] ACCOES
============================================================================ */

static void Zerar(void){
    g_chars_total=0; g_chars_com_bit=0; g_chars_sem_bit=0;
    g_press_total=0; g_press_texto=0; g_release_total=0;
    g_bits_subiram=0; g_bits_desceram=0;
    g_frames_total=0; g_frames_janela=0; g_frames_com_char=0;
    g_chars_janela=0; g_press_janela=0;
    g_cps=0; g_pps=0; g_fps=0;
    g_lat_ult_ms=0; g_lat_min_ms=0xFFFFFFFF; g_lat_max_ms=0;
    g_lat_soma_ms=0; g_lat_n=0; g_lat_descartadas=0;
    g_hold_ult_ms=0; g_hold_min_ms=0xFFFFFFFF; g_hold_max_ms=0; g_hold_n=0;
    g_rep_chars=0; g_rep_max_chars=0; g_rep_cps=0; g_rep_intervalo=0;
    g_rep_ultimo_tick=0; g_em_hold=false;
    g_esperando=false; g_press_tick=0;
    g_hist_n=0; g_hist_head=0;
    g_janela_ini=get_system_ticks();
    g_tick_base=g_janela_ini;
    log_line("Contadores zerados.");
    Set_Status("Zerado. Carrega nas teclas para medir.");
}

static void Ciclar_Auto(void){
    g_auto_dren=!g_auto_dren;
    if(BtnAuto&&BtnAuto->KernelHandle)
        gui_set_prop((void*)BtnAuto->KernelHandle,PROP_CAPTION,
                     (uintptr_t)(g_auto_dren?"AUTO: ON":"AUTO: OFF"));
    Set_Status(g_auto_dren?"Drenagem configuravel activa.":"Fixo em 1 char por frame.");
}

static void Limpar_Log(void){
    if(MemoLog)GUI_Memo_Clear(MemoLog);
    g_tick_base=get_system_ticks();
    log_line("Log limpo.");
}

static void Pausar(void){
    g_pausado=!g_pausado;
    if(BtnPausa&&BtnPausa->KernelHandle)
        gui_set_prop((void*)BtnPausa->KernelHandle,PROP_CAPTION,
                     (uintptr_t)(g_pausado?"RETOMAR":"PAUSAR"));
    Set_Status(g_pausado?"Amostragem pausada.":"A amostrar.");
}

static void Set_Dren(int n){
    g_dren_max=n;
    char m[96];
    s_copy(m,sizeof(m),"Drenagem: ");
    u64_cat(m,sizeof(m),n);
    s_cat(m,sizeof(m)," char(s) por frame.");
    log_line(m);
    Set_Status(m);
    if(BtnDren&&BtnDren->KernelHandle){
        char cap[32];
        s_copy(cap,sizeof(cap),"DREN: ");
        u64_cat(cap,sizeof(cap),n);
        gui_set_prop((void*)BtnDren->KernelHandle,PROP_CAPTION,(uintptr_t)cap);
    }
}

static void Ciclar_Dren(void){
    int prox = (g_dren_max==1)?2:((g_dren_max==2)?4:((g_dren_max==4)?8:1));
    Set_Dren(prox);
}

/* [NOVO] Relatorio exportavel */
static void Relatorio(void){
    char b[2400], v[32], nome[32];

    s_copy(b,sizeof(b),APP_NAME); s_cat(b,sizeof(b)," ");
    s_cat(b,sizeof(b),APP_VER); s_cat(b,sizeof(b)," - DIAGNOSTICO DE TECLADO\n");
    s_cat(b,sizeof(b),"BUILD: "); s_cat(b,sizeof(b),BUILD_TAG);
    s_cat(b,sizeof(b),"\nPID: "); u64_cat(b,sizeof(b),sys_get_pid());
    s_cat(b,sizeof(b),"\nDrenagem: ");
    u64_cat(b,sizeof(b),g_auto_dren?g_dren_max:1);
    s_cat(b,sizeof(b)," char(s) por frame\n");

    s_cat(b,sizeof(b),"\n--- CONTADORES ---\nChars totais: ");
    u64_cat(b,sizeof(b),g_chars_total);
    s_cat(b,sizeof(b),"\nChars com bit: "); u64_cat(b,sizeof(b),g_chars_com_bit);
    s_cat(b,sizeof(b),"\nChars sem bit (digitos/pontuacao): ");
    u64_cat(b,sizeof(b),g_chars_sem_bit);
    s_cat(b,sizeof(b),"\nPresses de texto: "); u64_cat(b,sizeof(b),g_press_texto);
    s_cat(b,sizeof(b),"\nPresses totais: "); u64_cat(b,sizeof(b),g_press_total);
    s_cat(b,sizeof(b),"\nReleases: "); u64_cat(b,sizeof(b),g_release_total);
    s_cat(b,sizeof(b),"\nBits subiram: "); u64_cat(b,sizeof(b),g_bits_subiram);
    s_cat(b,sizeof(b),"\nBits desceram: "); u64_cat(b,sizeof(b),g_bits_desceram);
    s_cat(b,sizeof(b),"\nFrames: "); u64_cat(b,sizeof(b),g_frames_total);
    s_cat(b,sizeof(b),"\n");

    if(g_press_texto){
        s_cat(b,sizeof(b),"\nTaxa de entrega: ");
        u64_cat(b,sizeof(b),(g_chars_com_bit*100ULL)/g_press_texto);
        s_cat(b,sizeof(b),"%\n");
    }

    s_cat(b,sizeof(b),"\n--- LATENCIA PRESS -> CHAR ---\n");
    if(g_lat_n){
        s_cat(b,sizeof(b),"Amostras: "); u64_cat(b,sizeof(b),g_lat_n);
        s_cat(b,sizeof(b),"\nDescartadas: "); u64_cat(b,sizeof(b),g_lat_descartadas);
        s_cat(b,sizeof(b),"\nUltima: "); u64_cat(b,sizeof(b),g_lat_ult_ms);
        s_cat(b,sizeof(b)," ms\nMinima: "); u64_cat(b,sizeof(b),g_lat_min_ms);
        s_cat(b,sizeof(b)," ms\nMaxima: "); u64_cat(b,sizeof(b),g_lat_max_ms);
        s_cat(b,sizeof(b)," ms\nMedia: ");
        u64_cat(b,sizeof(b),g_lat_soma_ms/g_lat_n);
        s_cat(b,sizeof(b)," ms\n");
        if(g_lat_n<AMOSTRAS_MINIMAS)
            s_cat(b,sizeof(b),"AVISO: amostra pequena, pouco conclusiva.\n");
    } else s_cat(b,sizeof(b),"sem amostras\n");

    s_cat(b,sizeof(b),"\n--- DURACAO DO PRESS ---\n");
    if(g_hold_n){
        s_cat(b,sizeof(b),"Amostras: "); u64_cat(b,sizeof(b),g_hold_n);
        s_cat(b,sizeof(b),"\nUltimo: "); u64_cat(b,sizeof(b),g_hold_ult_ms);
        s_cat(b,sizeof(b)," ms\nMinimo: "); u64_cat(b,sizeof(b),g_hold_min_ms);
        s_cat(b,sizeof(b)," ms\nMaximo: "); u64_cat(b,sizeof(b),g_hold_max_ms);
        s_cat(b,sizeof(b)," ms\n");
    } else s_cat(b,sizeof(b),"sem amostras\n");

    s_cat(b,sizeof(b),"\n--- AUTO-REPEAT ---\nMelhor sequencia: ");
    u64_cat(b,sizeof(b),g_rep_max_chars);
    s_cat(b,sizeof(b)," chars\nTaxa: ");
    u64_cat(b,sizeof(b),g_rep_cps);
    s_cat(b,sizeof(b)," chars/s\nIntervalo: ");
    u64_cat(b,sizeof(b),g_rep_intervalo);
    s_cat(b,sizeof(b)," ms\n");

    s_cat(b,sizeof(b),"\n--- VEREDITO ---\n");
    if(g_press_texto>=3 && g_lat_n>=2){
        uint32_t pct=(uint32_t)((g_chars_com_bit*100ULL)/g_press_texto);
        uint32_t med=(uint32_t)(g_lat_soma_ms/g_lat_n);
        if(pct<70)
            s_cat(b,sizeof(b),"PERDA DE EVENTOS: chars < presses de texto.\n");
        else if(med>40)
            s_cat(b,sizeof(b),"LATENCIA ALTA: o char demora a chegar.\n");
        else
            s_cat(b,sizeof(b),"ENTREGA OK: o kernel entrega no instante.\n"
                             "Se o jogo parecer lento, o problema esta no\n"
                             "consumo do app. Solucao: ler sys_key_state\n"
                             "em vez de eventos, como o Mario faz.\n");
    } else s_cat(b,sizeof(b),"dados insuficientes\n");

    s_cat(b,sizeof(b),"\n--- NOTA ---\n");
    s_cat(b,sizeof(b),"Digitos e pontuacao nao tem bit no mask: excluidos da taxa.\n");
    s_cat(b,sizeof(b),"HOME/PGUP/etc sao alias de scancode do keypad: um\n");
    s_cat(b,sizeof(b),"representante por scancode na contagem.\n");
    s_cat(b,sizeof(b),"PIT a 100 Hz: latencia em multiplos de 10 ms.\n");

    s_cat(b,sizeof(b),"\n--- EVENTOS ---\n");
    const char* txt = MemoLog ? GUI_Memo_GetText(MemoLog) : NULL;

    /* [FIX] Nome fixo em formato 8.3. "KEYTEST_12.TXT" tinha 10 chars
       no nome base e o FAT32 rejeitava. O PID vai dentro do ficheiro,
       nao no nome — como o Timer Lab faz. */
   /* sys_fat_chdir("/");
    int r1=sys_fat_write("KEYTEST.TXT",(void*)b,(uint32_t)strlen(b));
    int r2=(txt&&txt[0])?sys_fat_append("KEYTEST.TXT",(char*)txt,(uint32_t)strlen(txt)):0;

    if(r1==0&&r2==0){
        log_line("Exportado: C:/KEYTEST.TXT");
        Set_Status("Relatorio salvo.");
    } else {
        char m[MSG_LEN];
        s_copy(m,sizeof(m),"Falha ao exportar (write=");
        u64_cat(m,sizeof(m),(uint64_t)(int64_t)r1);
        s_cat(m,sizeof(m)," append=");
        u64_cat(m,sizeof(m),(uint64_t)(int64_t)r2);
        s_cat(m,sizeof(m),")");
        log_line(m);
        Set_Status("Falha ao exportar.");
    }*/
    
    disk_info_t d;
if (sys_disk_info(0, &d) == 0) {
    char m[128];
    s_copy(m,sizeof(m),"C: reservada_por=");
    u64_cat(m,sizeof(m),d.reservada_por);
    s_cat(m,sizeof(m)," meu_pid=");
    u64_cat(m,sizeof(m),sys_get_pid());
    sys_debug(m);
}
    
    sys_fat_chdir("/");
    int r1=sys_fat_write("KEYTEST.TXT",(void*)b,(uint32_t)strlen(b));
    int r2=(txt&&txt[0])?sys_fat_append("KEYTEST.TXT",(char*)txt,(uint32_t)strlen(txt)):0;

    if(r1==0&&r2==0){
        log_line("Exportado: C:/KEYTEST.TXT");
        Set_Status("Relatorio salvo.");
    } else {
        char m[MSG_LEN];
        s_copy(m,sizeof(m),"Falha ao exportar (write=");
        u64_cat(m,sizeof(m),(uint64_t)(int64_t)r1);
        s_cat(m,sizeof(m)," append=");
        u64_cat(m,sizeof(m),(uint64_t)(int64_t)r2);
        s_cat(m,sizeof(m),")");
        log_line(m);
        Set_Status("Falha ao exportar.");
    }
    
}

/* ============================================================================
   [14] JANELA
============================================================================ */

static void Fechar_Software(void){
    if(my_app_slot<0)return;
    if(MyApp.MainWindow)gui_set_prop(MyApp.MainWindow,PROP_VISIBLE,0);
    uint32_t* b0=(uint32_t*)(uintptr_t)IPC_WINDOW_LIST[my_app_slot].buffer_ptr_0;
    uint32_t* b1=(uint32_t*)(uintptr_t)IPC_WINDOW_LIST[my_app_slot].buffer_ptr_1;
    if(b0)memset(b0,0,WIN_W*WIN_H*4);
    if(b1)memset(b1,0,WIN_W*WIN_H*4);
    IPC_WINDOW_LIST[my_app_slot].is_active=0;
    sys_sleep(50);
}

/* ============================================================================
   [15] CALLBACKS E LAYOUT
============================================================================ */

static void OnReset(void* s){(void)s;Zerar();}
static void OnAuto(void* s){(void)s;Ciclar_Auto();}
static void OnClear(void* s){(void)s;Limpar_Log();}
static void OnPausa(void* s){(void)s;Pausar();}
static void OnDren(void* s){(void)s;Ciclar_Dren();}
static void OnRelat(void* s){(void)s;Relatorio();}

static TGUIControl* Botoes[8];
static int n_botoes=0;
static void Reg(TGUIControl* b){if(b&&n_botoes<8)Botoes[n_botoes++]=b;}
static void Buttons_Release(void){
    for(int i=0;i<n_botoes;i++)
        if(Botoes[i]&&Botoes[i]->KernelHandle)
            gui_set_prop((void*)Botoes[i]->KernelHandle,PROP_STATE,0);
}

static void Criar_Layout(void){
    int y=LY_TOOLBAR,h=TOOLBAR_H,x=MX,gap=4;

    BtnReset = GUI_CreateButton(&MyApp,x,y,96,h,"ZERAR",    OnReset); x+=96+gap;
    BtnDren  = GUI_CreateButton(&MyApp,x,y,96,h,"DREN: 1",  OnDren);  x+=96+gap;
    BtnAuto  = GUI_CreateButton(&MyApp,x,y,100,h,"AUTO: ON",OnAuto);  x+=100+gap;
    BtnPausa = GUI_CreateButton(&MyApp,x,y,96,h,"PAUSAR",   OnPausa); x+=96+gap;
    BtnRelat = GUI_CreateButton(&MyApp,x,y,104,h,"RELATORIO",OnRelat);x+=104+gap;
    BtnClear = GUI_CreateButton(&MyApp,x,y,96,h,"LIMPAR",   OnClear);

    MemoLog=GUI_CreateMemo(&MyApp,MX,LY_LOG,CONTENT_W,LOG_H);
    if(MemoLog&&MemoLog->KernelHandle)
        gui_set_prop((void*)MemoLog->KernelHandle,PROP_COLOR,C_BRANCO);

    LblStatus=GUI_CreateLabel(&MyApp,MX,LY_STATUS,"Pronto.");

    Reg(BtnReset);Reg(BtnDren);Reg(BtnAuto);Reg(BtnPausa);Reg(BtnRelat);Reg(BtnClear);
}

/* ============================================================================
   [16] MAIN
============================================================================ */

int main(int argc,char* argv[]){
    (void)argc;(void)argv;
    static int ultimo_x=0,ultimo_y=0,mouse_hold=0;
    static int click_cool=0,click_quiet=CLICK_QUIET,mouse_down=0;
    bool primeiro=true,ultimo_foco=false;

    graphics_init_app(WIN_W,WIN_H);
    wm_init();
    my_app_slot=OS_IPC_RegisterApp(APP_SHORT,WIN_W,WIN_H);
    if(my_app_slot==-1)return -1;
    graphics_set_slot(my_app_slot);
    GUI_InitApplication(&MyApp,my_app_slot,APP_TITLE,WIN_W,WIN_H);
    if(MyApp.MainWindow)gui_set_prop(MyApp.MainWindow,PROP_COLOR,C_JANELA);

    Criar_Layout();

    log_raw("==========================================================");
    log_raw(APP_NAME " " APP_VER);
    log_raw("Diagnostico de Entrada do Teclado");
    log_raw("==========================================================");
    log_raw("");
    log_raw("Fontes: sys_key_state (85), get_key (61), get_system_ticks.");
    log_raw("Leitura directa do kernel, sem camada do Explorer.");
    log_raw("");
    log_raw("COMO USAR:");
    log_raw("  1. F1 para zerar");
    log_raw("  2. Carrega 20x numa LETRA ao ritmo de jogo");
    log_raw("  3. Le a TAXA DE ENTREGA e a LATENCIA media");
    log_raw("  4. F4 (drenar 4), F1, repete, compara");
    log_raw("  5. Mantem uma tecla para ver o AUTO-REPEAT");
    log_raw("");
    log_raw("A taxa exclui digitos e pontuacao: essas teclas nao tem bit");
    log_raw("no mask, portanto nao podem ser correlacionadas com presses.");
    log_raw("");
    log_raw("INTERPRETACAO:");
    log_raw("  taxa < 70%                  -> perda no buffer");
    log_raw("  taxa ~100% e latencia >40ms -> demora no caminho");
    log_raw("  taxa ~100% e latencia <20ms -> o app consome devagar");
    log_raw("");
    log_raw("Atalhos: F1 zera | F2/F3/F4/F5 dren 1/2/4/8 | F6 auto");
    log_raw("         F7 pausa | F8 limpa | F9 relatorio");
    log_raw("");

    g_tick_base=get_system_ticks();
    g_janela_ini=g_tick_base;

    {
        char m[MSG_LEN];
        s_copy(m,sizeof(m),"Build "); s_cat(m,sizeof(m),BUILD_TAG);
        s_cat(m,sizeof(m),"  |  pid "); u64_cat(m,sizeof(m),sys_get_pid());
        log_raw(m);
    }
    log_raw("");

    Set_Status("Carrega em letras. F2..F5 muda a drenagem, F9 exporta.");
    Flush_Grafico();

    while(1){
        if(IPC_WINDOW_LIST[my_app_slot].is_active==0){Fechar_Software();break;}
        bool focado=(IPC_CONTROL->active_focus_slot==my_app_slot);
        bool redraw=false;

        if(primeiro){primeiro=false;redraw=true;}
        if(focado!=ultimo_foco){
            ultimo_foco=focado;
            if(MyApp.MainWindow)((TForm*)MyApp.MainWindow)->ActiveFocus=focado;
            redraw=true;
        }

        uint64_t mask_antes = g_mask;
        Amostrar();
        if(g_mask != mask_antes) redraw=true;
        if(!g_pausado) redraw=true;

        /* atalhos pelo mask: nao consomem o buffer de caracteres */
        {
            static uint64_t mask_cmd_ant=0;
            uint64_t novo = g_mask & ~mask_cmd_ant;
            mask_cmd_ant = g_mask;

            if(novo & KB_F1) Zerar();
            if(novo & KB_F2) Set_Dren(1);
            if(novo & KB_F3) Set_Dren(2);
            if(novo & KB_F4) Set_Dren(4);
            if(novo & KB_F5) Set_Dren(8);
            if(novo & KB_F6) Ciclar_Auto();
            if(novo & KB_F7) Pausar();
            if(novo & KB_F8) Limpar_Log();
            if(novo & KB_F9) Relatorio();
        }

        if(click_cool>0)click_cool--;
        if(IPC_WINDOW_LIST[my_app_slot].has_click_event==1){
            IPC_WINDOW_LIST[my_app_slot].has_click_event=0;
            click_quiet=0;
            if(focado){
                int rx=IPC_WINDOW_LIST[my_app_slot].local_click_x;
                int ry=IPC_WINDOW_LIST[my_app_slot].local_click_y;
                ultimo_x=rx;ultimo_y=ry;

                if(dentro(MemoLog,rx,ry)){
                    mouse_down=1;mouse_hold=0;
                    events_process_mouse(rx,ry,1,0);
                    if(GUI_ProcessMouseClick(&MyApp,rx,ry))redraw=true;
                }
                else if(click_cool==0){
                    click_cool=CLICK_COOLDOWN;mouse_hold=3;mouse_down=1;
                    for(int i=0;i<n_botoes;i++)
                        if(dentro(Botoes[i],rx,ry)){
                            gui_set_prop((void*)Botoes[i]->KernelHandle,PROP_STATE,2);
                            break;
                        }
                    events_process_mouse(rx,ry,1,0);
                    if(GUI_ProcessMouseClick(&MyApp,rx,ry))redraw=true;
                }
            }
        } else { if(click_quiet<CLICK_QUIET)click_quiet++; }

        if(mouse_hold>0){mouse_hold--;if(mouse_hold==0){Buttons_Release();redraw=true;}}
        if(click_quiet>=CLICK_QUIET&&mouse_down){
            events_process_mouse(ultimo_x,ultimo_y,0,0);
            GUI_MouseRelease(&MyApp);mouse_down=0;redraw=true;
        }

        if(redraw)Flush_Grafico();
        sys_sleep(focado?10:32);
    }
    sys_exit();
    return 0;
}
