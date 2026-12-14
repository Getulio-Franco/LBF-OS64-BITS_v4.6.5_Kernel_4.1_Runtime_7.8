/* ============================================================================
   PAC-MAN LBF v2.1 — oito labirintos validados, input por estado, IA afinada
   
   ---------------------------------------------------------------------------
   NOVIDADES v2.1
   
   [1] VALIDACAO DE CONECTIVIDADE. Flood-fill a partir do spawn do Pac-Man
       conta as pastilhas alcancaveis. Se alguma ficar isolada, abre paredes
       entre a regiao alcancavel e a isolada ate ligar tudo. Nenhum labirinto
       pode ter pastilhas inalcancaveis nem casa de fantasmas fechada.
   
   [2] ANEIS ABERTOS. SERPENTE e ESPIRAL tinham corredores concentricos
       fechados — cada anel era uma prisao. Agora cada anel tem passagem
       para o seguinte, e a validacao garante o resto.
   
   [3] ORDEM DAS FUNCOES CORRIGIDA. Cel_Em e Bloqueia_* vem antes da
       validacao, que por sua vez vem antes de Montar_Labirinto.
   
   ---------------------------------------------------------------------------
   MANTIDO DA v2.0
     Oito labirintos distintos, geometria detectada do layout,
     input por estado fisico, BFS de retorno dos olhos,
     ciclos por labirinto, fruta em posicao valida.
   
   OS QUATRO FANTASMAS
     BLINKY  alvo = celula do jogador
     PINKY   alvo = 4 celulas A FRENTE
     INKY    alvo = reflexo do Blinky sobre 2 a frente
     CLYDE   persegue de longe, foge se perto (<8)
   
   CONTROLES
     WASD / setas    direcao (buffer de curva)
     Mouse           clique guia o Pac-Man
     ESPACO          iniciar / proxima fase
     ESC             pause      M mute      R reiniciar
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
extern int64_t sys_gui_get_prop(void* handle, int prop);

/* ============================================================================
   [1] CONFIGURACAO
============================================================================ */

#define APP_TITLE   "Pac-Man LBF v2.1"

#define WIN_W       900
#define WIN_H       680

#define GX          20
#define GY          60
#define GW          640
#define GH          560

#define PX          (GX + GW + 20)
#define PY          GY
#define PW          (WIN_W - PX - 20)

#define TILE        20
#define COLS        28
#define ROWS        27
#define MW          (COLS * TILE)
#define MH          (ROWS * TILE)
#define MX          (GX + (GW - MW)/2)
#define MY          (GY + (GH - MH)/2)

#define MAX_PARTS   160
#define N_FASES     8
#define N_FANT      4

#define HS_FILE     "PACMAN.DAT"

#define M_PI_F      3.14159265358979f

#define VEL_PAC_BASE    2.05f
#define VEL_FANT_BASE   1.85f
#define VEL_FANT_MEDO   1.15f
#define VEL_FANT_VOLTA  3.60f
#define VEL_TUNEL_MULT  0.60f

#define PRONTO_FRAMES   110
#define MORTE_FRAMES    80
#define MEDO_PISCA      110

#define BFS_MAX     (ROWS*COLS)

int my_app_slot = -1;
TGUIEnvironment MyApp;

/* ============================================================================
   [2] TIPOS DE CELULA
============================================================================ */

#define C_VAZIO     0
#define C_MURO      1
#define C_PASTILHA  2
#define C_PILULA    3
#define C_PORTA     4
#define C_CASA      5
#define C_TUNEL     6

static int g_mapa[ROWS][COLS];

/* ============================================================================
   [3] OS OITO LABIRINTOS
   
   Legenda:  # muro   . pastilha   o pilula   - porta   H casa   T tunel
============================================================================ */

/* --- 1. CLASSICO --- */
static const char* lab_classico[ROWS] = {
    "############################",
    "#............##............#",
    "#.####.#####.##.#####.####.#",
    "#o####.#####.##.#####.####o#",
    "#.####.#####.##.#####.####.#",
    "#..........................#",
    "#.####.##.########.##.####.#",
    "#.####.##.########.##.####.#",
    "#......##....##....##......#",
    "######.##### ## #####.######",
    "######.##### ## #####.######",
    "######.##          ##.######",
    "######.## ###--### ##.######",
    "######.## #HHHHHH# ##.######",
    "TTTTTT.   #HHHHHH#   .TTTTTT",
    "######.## #HHHHHH# ##.######",
    "######.## ######## ##.######",
    "######.##          ##.######",
    "######.## ######## ##.######",
    "######.## ######## ##.######",
    "#............##............#",
    "#.####.#####.##.#####.####.#",
    "#.####.#####.##.#####.####.#",
    "#o..##.......  .......##..o#",
    "###.##.##.########.##.##.###",
    "#......##....##....##......#",
    "############################"
};

/* --- 2. CRUZ --- */
static const char* lab_cruz[ROWS] = {
    "############################",
    "#o..........####..........o#",
    "#.###.#####.####.#####.###.#",
    "#.###.#####.####.#####.###.#",
    "#..........................#",
    "#.###.##.##########.##.###.#",
    "#.....##....####....##.....#",
    "#####.##### #### #####.#####",
    "#####.##### #### #####.#####",
    "#####.                .#####",
    "#####.## ###--### ##.#######",
    "#####.## #HHHHHH# ##.#######",
    "TTTTT.   #HHHHHH#   .TTTTTTT",
    "#####.## #HHHHHH# ##.#######",
    "#####.## ######## ##.#######",
    "#####.                .#####",
    "#####.##### #### #####.#####",
    "#####.##### #### #####.#####",
    "#.....##....####....##.....#",
    "#.###.##.##########.##.###.#",
    "#..........................#",
    "#.###.#####.####.#####.###.#",
    "#o###.#####.####.#####.###o#",
    "#...........    ...........#",
    "###.#####.##########.#####.#",
    "#..........................#",
    "############################"
};

/* --- 3. SERPENTE — aneis com passagens abertas --- */
static const char* lab_serpente[ROWS] = {
    "############################",
    "#o.........................#",
    "#.########################.#",
    "#.#......................#.#",
    "#.#.####################.#.#",
    "#.#.#..................#.#.#",
    "#.#.#.################.#.#.#",
    "#.#.#.#..............#.#.#.#",
    "#.#.#.#.############.#.#.#.#",
    "#.#.#.#.#HHHHHH#...#.#.#.#.#",
    "#.#.#.#.#HHHHHH#.###.#.#.#.#",
    "#.#.#.#.###--###.#...#.#.#.#",
    "#.#.#.#..........#.###.#.#.#",
    "#.#.#.####.#######.#...#.#.#",
    "#.#.#..............#####.#.#",
    "#.#.########.###########.#.#",
    "#.#......................#.#",
    "#.###########.############.#",
    "#..........................#",
    "#.####.####.####.####.####.#",
    "#o####.####.####.####.####o#",
    "#..........................#",
    "TTTTTT.####.####.####.TTTTTT",
    "#..........................#",
    "#.####.####.####.####.####.#",
    "#..........................#",
    "############################"
};

/* --- 4. ARENA --- */
static const char* lab_arena[ROWS] = {
    "############################",
    "#o........................o#",
    "#.##.####.##.##.##.####.##.#",
    "#.##.####.##.##.##.####.##.#",
    "#..........................#",
    "#.##.##.##########.##.##...#",
    "#....##....####....##......#",
    "#.##.##### #### #####.##...#",
    "#..........................#",
    "#.####.### ###--### ###.##.#",
    "#........#HHHHHH#..........#",
    "#.####.  #HHHHHH#  .####...#",
    "TTTTTT.  #HHHHHH#  .TTTTTTT",
    "#.####.  ########  .####...#",
    "#..........................#",
    "#.##.##### #### #####.##...#",
    "#....##....####....##......#",
    "#.##.##.##########.##.##...#",
    "#..........................#",
    "#.##.####.##.##.##.####.##.#",
    "#o##.####.##.##.##.####.##o#",
    "#..........................#",
    "#.####.####.####.####.####.#",
    "#..........................#",
    "#.##.##.##.####.##.##.##...#",
    "#..........................#",
    "############################"
};

/* --- 5. GRADE --- */
static const char* lab_grade[ROWS] = {
    "############################",
    "#o...#....#....#....#.....o#",
    "#.##.#.##.#.##.#.##.#.##.#.#",
    "#.##.#.##.#.##.#.##.#.##.#.#",
    "#..........................#",
    "#.##.##.##.####.##.##.##.#.#",
    "#....##....####....##......#",
    "#.##.##### #### #####.##.#.#",
    "#..........................#",
    "#.##.##.## ###--### ##.##..#",
    "#........#HHHHHH#..........#",
    "#.##.##. #HHHHHH# .##.##.#.#",
    "TTTTT.   #HHHHHH#   .TTTTTT",
    "#.##.##. ######## .##.##.#.#",
    "#..........................#",
    "#.##.##### #### #####.##.#.#",
    "#....##....####....##......#",
    "#.##.##.##.####.##.##.##.#.#",
    "#..........................#",
    "#.##.#.##.#.##.#.##.#.##.#.#",
    "#o##.#.##.#.##.#.##.#.##o#.#",
    "#..........................#",
    "#.##.##.##.####.##.##.##.#.#",
    "#..........................#",
    "#.##.#.##.#.##.#.##.#.##.#.#",
    "#..........................#",
    "############################"
};

/* --- 6. ESPIRAL — aneis com passagens abertas --- */
static const char* lab_espiral[ROWS] = {
    "############################",
    "#o........................o#",
    "#.######################.#.#",
    "#.#....................#.#.#",
    "#.#.##################.#.#.#",
    "#.#.#................#.#.#.#",
    "#.#.#.##############.#.#.#.#",
    "#.#.#.#............#.#.#.#.#",
    "#.#.#.#.##########.#.#.#.#.#",
    "#.#.#.#.#HHHHHH#.#.#.#.#.#.#",
    "#.#.#.#.#HHHHHH#.#.#.#.#.#.#",
    "#.#.#.#.###--###.#.#.#.#.#.#",
    "#.#.#.#..........#.#.#.#.#.#",
    "#.#.#.####.#######.#.#.#.#.#",
    "#.#.#..............#.#.#.#.#",
    "#.#.########.#########.#.#.#",
    "#.#....................#.#.#",
    "#.###########.############.#",
    "#..........................#",
    "#.####.####.####.####.####.#",
    "#o.........................#",
    "#.####.####.####.####.####.#",
    "TTTTTT................TTTTTT",
    "#.####.####.####.####.####.#",
    "#..........................#",
    "#.####.####.####.####.####.#",
    "############################"
};

/* --- 7. ILHAS --- */
static const char* lab_ilhas[ROWS] = {
    "############################",
    "#o........................o#",
    "#.###.###.######.###.###...#",
    "#.###.###.######.###.###...#",
    "#..........................#",
    "#.###.##.########.##.###...#",
    "#.....##....##....##.......#",
    "#.###.##### ## #####.###...#",
    "#..........................#",
    "#.##.###.###--###.###.##...#",
    "#........#HHHHHH#..........#",
    "#.##.###.#HHHHHH#.###.##...#",
    "TTTTT.   #HHHHHH#   .TTTTTT",
    "#.##.###.########.###.##...#",
    "#..........................#",
    "#.###.##### ## #####.###...#",
    "#.....##....##....##.......#",
    "#.###.##.########.##.###...#",
    "#..........................#",
    "#.###.###.######.###.###...#",
    "#o###.###.######.###.###o..#",
    "#..........................#",
    "#.##.##.##.####.##.##.##...#",
    "#..........................#",
    "#.###.###.######.###.###...#",
    "#..........................#",
    "############################"
};

/* --- 8. FINAL --- */
static const char* lab_final[ROWS] = {
    "############################",
    "#o..##..............##....o#",
    "#.#.##.####.##.####.##.#.#.#",
    "#.#....####.##.####....#.#.#",
    "#.####................####.#",
    "#.####.##.########.##.####.#",
    "#......##....##....##......#",
    "######.##### ## #####.######",
    "######.##### ## #####.######",
    "######.## ###--### ##.######",
    "######.## #HHHHHH# ##.######",
    "######.   #HHHHHH#   .######",
    "TTTTTT.## #HHHHHH# ##.TTTTTT",
    "######.## ######## ##.######",
    "######.##          ##.######",
    "######.## ######## ##.######",
    "######.## ######## ##.######",
    "#......##....##....##......#",
    "#.####.#####.##.#####.####.#",
    "#.####.#####.##.#####.####.#",
    "#o..##.......  .......##..o#",
    "###.##.##.########.##.##.###",
    "#......##....##....##......#",
    "#.##########.##.##########.#",
    "#..........................#",
    "#.####.####.####.####.####.#",
    "############################"
};

typedef struct {
    const char** linhas;
    const char*  nome;
    uint32_t     cor_muro;
    int          ciclos_curtos;
} Labirinto;

static const Labirinto g_labs[N_FASES] = {
    { lab_classico, "CLASSICO",  0x1030A0, 0 },
    { lab_cruz,     "CRUZ",      0x2050B0, 0 },
    { lab_serpente, "SERPENTE",  0x3040A0, 1 },
    { lab_arena,    "ARENA",     0x1060A0, 0 },
    { lab_grade,    "GRADE",     0x4030A0, 1 },
    { lab_espiral,  "ESPIRAL",   0x2030B0, 1 },
    { lab_ilhas,    "ILHAS",     0x1050B0, 0 },
    { lab_final,    "FINAL",     0x5020A0, 1 }
};

/* ============================================================================
   [4] FANTASMAS
============================================================================ */

#define F_BLINKY    0
#define F_PINKY     1
#define F_INKY      2
#define F_CLYDE     3

static const char* fant_nome[N_FANT] = { "BLINKY","PINKY","INKY","CLYDE" };
static const uint32_t fant_cor[N_FANT] = {
    0xE03030, 0xFFB8DE, 0x00E8E8, 0xFFB850
};
static int fant_canto_x[N_FANT];
static int fant_canto_y[N_FANT];

#define FE_NORMAL   0
#define FE_MEDO     1
#define FE_VOLTA    2
#define FE_CASA     3
#define FE_SAINDO   4

typedef struct {
    float x, y;
    int   dir_x, dir_y;
    int   estado;
    int   solto;
    int   espera;
    float vel;
    int   bfs_idade;
    int   alvo_c, alvo_r;
} Fantasma;

typedef struct { float x,y,dx,dy; int vida; uint32_t cor; } Particula;

static Fantasma g_fant[N_FANT];
static Particula g_parts[MAX_PARTS];

static int bfs_fila[BFS_MAX];
static int bfs_pai[BFS_MAX];
static int bfs_dist[BFS_MAX];

/* ============================================================================
   [5] ESTADO
============================================================================ */

static float p_x, p_y;
static int   p_dir_x, p_dir_y;
static int   p_quer_x, p_quer_y;
static float p_vel;
static int   p_anim;
static bool  p_parado;

static int vidas, score, fase, hiscore;
static int pastilhas_rest, total_pastilhas;
static int combo_fantasma, combo_max;

static int medo_timer, medo_total;
static int modo_timer, modo_fase;
static bool modo_dispersao;

static bool fruta_ativa;
static int  fruta_timer, fruta_gx, fruta_gy, fruta_tipo;
static int  frutas_comidas;

static int pronto_timer, morte_timer;
static int tick, msg_timer, shake, flash;
static char msg[64];

static bool pausado=false, mudo=false;
static bool game_over=false, fase_limpa=false, esperando=true;

static int casa_c0, casa_c1, casa_r0, casa_r1;
static int porta_c, porta_r;
static int pac_spawn_c, pac_spawn_r;
static int fant_spawn_c[N_FANT], fant_spawn_r[N_FANT];
static int blinky_out_c, blinky_out_r;

static int g_alcance[ROWS][COLS];

static uint32_t rng_state = 0xAC0001u;

/* ============================================================================
   [6] HELPERS
============================================================================ */

static void s_copy(char* o,size_t n,const char* i){
    if(!o||n==0) return;
    if(!i) i="";
    strncpy(o,i,n-1); o[n-1]='\0';
}
static void s_cat(char* o,size_t n,const char* i){
    if(!o||n==0||!i) return;
    size_t u=strlen(o);
    if(u>=n-1) return;
    strncat(o,i,n-u-1); o[n-1]='\0';
}
static void num_cat(char* o,size_t n,int v){
    char b[16]; itoa((uint64_t)(uint32_t)v,b,10); s_cat(o,n,b);
}
static void Msg(const char* m){ s_copy(msg,sizeof(msg),m); msg_timer=110; }

static float frand(void){
    rng_state=rng_state*1103515245u+12345u;
    return (float)((rng_state>>16)&0x7FFF)/32767.0f;
}
static int rand_int(int n){
    if(n<=0) return 0;
    return (int)(frand()*(float)n)%n;
}
static float msin(float x){
    while(x> M_PI_F) x-=2.0f*M_PI_F;
    while(x<-M_PI_F) x+=2.0f*M_PI_F;
    float x2=x*x,x3=x*x2,x5=x3*x2,x7=x5*x2;
    return x-x3/6.0f+x5/120.0f-x7/5040.0f;
}
static float mcos(float x){ return msin(x+M_PI_F*0.5f); }
static float fabsf_(float a){ return a<0?-a:a; }
static int iabs_(int a){ return a<0?-a:a; }

static uint32_t Shade(uint32_t c,int d){
    int r=(int)((c>>16)&0xFF)+d;
    int g=(int)((c>>8)&0xFF)+d;
    int b=(int)(c&0xFF)+d;
    if(r<0)r=0; if(r>255)r=255;
    if(g<0)g=0; if(g>255)g=255;
    if(b<0)b=0; if(b>255)b=255;
    return ((uint32_t)r<<16)|((uint32_t)g<<8)|(uint32_t)b;
}

static void Borda(int x,int y,int w,int h,uint32_t cor){
    if(w<=0||h<=0) return;
    graphics_fill_rect(x,y,w,1,cor);
    graphics_fill_rect(x,y+h-1,w,1,cor);
    graphics_fill_rect(x,y,1,h,cor);
    graphics_fill_rect(x+w-1,y,1,h,cor);
}

static void Spawn_Parts(float cx,float cy,uint32_t cor,int n){
    for(int k=0;k<n;k++)
        for(int i=0;i<MAX_PARTS;i++){
            if(g_parts[i].vida>0) continue;
            g_parts[i].x=cx; g_parts[i].y=cy;
            float ang=frand()*2.0f*M_PI_F;
            float spd=0.8f+frand()*3.0f;
            g_parts[i].dx=mcos(ang)*spd;
            g_parts[i].dy=msin(ang)*spd-0.6f;
            g_parts[i].vida=10+rand_int(14);
            g_parts[i].cor=cor;
            break;
        }
}

/* ============================================================================
   [7] AUDIO — MIXER EM SOFTWARE
============================================================================ */

#define MIX_FRAMES  24000
#define MIX_TICKS   30
#define SFX_MAX     15000
#define EV_SLOTS    4

enum {
    S_COME=0, S_PILULA, S_FANTASMA, S_FRUTA, S_MORTE,
    S_FASE, S_GAMEOVER, S_INICIO, S_COMBO, S_VOLTA, S_PRONTO,
    N_SFX
};

static int16_t sfx[N_SFX][SFX_MAX] __attribute__((aligned(4096)));
static uint32_t sfx_frames[N_SFX];
static int16_t g_mix[MIX_FRAMES*2] __attribute__((aligned(4096)));

typedef struct { int id; uint32_t pos; int prio; } EvSlot;
static EvSlot ev[EV_SLOTS];
static int ev_cool = 0;
static int mix_tick_count = MIX_TICKS;
static bool audio_rodando = false;

static void Gerar_SFX(void){
    const float sr=48000.0f;
    for(int s=0;s<N_SFX;s++){
        int n;
        switch(s){
            case S_COME:                        n=3200;  break;
            case S_PILULA: case S_FRUTA:
            case S_COMBO: case S_VOLTA:         n=9000;  break;
            default:                            n=15000; break;
        }
        sfx_frames[s]=(uint32_t)n;

        float acc=0.0f;
        for(int i=0;i<n;i++){
            float t=(float)i/(float)n;
            float env=1.0f-t;
            float freq,val;
            switch(s){
                case S_COME:
                    freq = ((i/(n/2))%2==0) ? 440.0f : 620.0f;
                    val = msin(acc)*13000.0f*env;
                    break;
                case S_PILULA:
                    freq=300.0f+700.0f*t;
                    val=(msin(acc)*0.6f+msin(acc*2.0f)*0.4f)*14000.0f*(1.0f-t*0.4f);
                    break;
                case S_FANTASMA:
                    freq=280.0f+1400.0f*t;
                    val=(msin(acc)*0.5f+msin(acc*3.0f)*0.5f)*15000.0f*env;
                    break;
                case S_FRUTA:{
                    int d=(int)(t*3.0f);
                    float m[]={1.0f,1.25f,1.6f};
                    freq=660.0f*m[d>2?2:d];
                    float loc=(t*3.0f)-(float)d;
                    val=msin(acc)*14000.0f*(1.0f-loc*0.4f);
                    break;}
                case S_MORTE:
                    freq=900.0f-820.0f*t;
                    if(freq<40.0f) freq=40.0f;
                    val=(msin(acc)*0.7f+msin(acc*0.5f)*0.3f)*17000.0f*env;
                    break;
                case S_FASE:{
                    int d=(int)(t*6.0f);
                    float m[]={1.0f,1.25f,1.5f,2.0f,2.5f,3.0f};
                    freq=440.0f*m[d>5?5:d];
                    float loc=(t*6.0f)-(float)d;
                    val=msin(acc)*15000.0f*(1.0f-loc*0.4f);
                    break;}
                case S_GAMEOVER:{
                    int d=(int)(t*4.0f);
                    float m[]={1.0f,0.8f,0.63f,0.5f};
                    freq=380.0f*m[d>3?3:d];
                    float loc=(t*4.0f)-(float)d;
                    val=(msin(acc)*0.7f+msin(acc*0.5f)*0.3f)*16000.0f*(1.0f-loc*0.4f);
                    break;}
                case S_COMBO:
                    freq=800.0f+500.0f*msin(t*26.0f);
                    val=(msin(acc)*0.6f+msin(acc*1.5f)*0.4f)*13000.0f*env;
                    break;
                case S_VOLTA:
                    freq=1200.0f-600.0f*t;
                    val=(msin(acc)*0.5f+msin(acc*2.5f)*0.5f)*11000.0f*env;
                    break;
                case S_PRONTO:{
                    int d=(int)(t*4.0f);
                    float m[]={1.0f,1.5f,2.0f,1.5f};
                    freq=520.0f*m[d>3?3:d];
                    float loc=(t*4.0f)-(float)d;
                    val=msin(acc)*13000.0f*(1.0f-loc*0.45f);
                    break;}
                default:{
                    int d=(int)(t*5.0f);
                    float m[]={1.0f,1.25f,1.5f,2.0f,2.5f};
                    freq=440.0f*m[d>4?4:d];
                    float loc=(t*5.0f)-(float)d;
                    val=(msin(acc)*0.7f+msin(acc*2.0f)*0.3f)*14000.0f*(1.0f-loc*0.4f);
                    break;}
            }
            acc+=(2.0f*M_PI_F*freq)/sr;
            if(acc>2.0f*M_PI_F) acc-=2.0f*M_PI_F;
            sfx[s][i]=(int16_t)val;
        }
    }
    for(int i=0;i<EV_SLOTS;i++){ ev[i].id=-1; ev[i].pos=0; ev[i].prio=0; }
}

static void Tocar(int id,int prio){
    if(mudo||id<0||id>=N_SFX) return;
    if(prio==0 && ev_cool>0) return;

    int livre=-1;
    for(int i=0;i<EV_SLOTS;i++)
        if(ev[i].id<0){ livre=i; break; }

    if(livre<0){
        int pior=0;
        for(int i=1;i<EV_SLOTS;i++)
            if(ev[i].prio<ev[pior].prio) pior=i;
        if(prio<=ev[pior].prio) return;
        livre=pior;
    }

    ev[livre].id=id; ev[livre].pos=0; ev[livre].prio=prio;
    if(prio==0) ev_cool=2;
    mix_tick_count=MIX_TICKS;
}

static void Audio_Stop(void){
    sys_audio_stop();
    audio_rodando=false;
    for(int i=0;i<EV_SLOTS;i++){ ev[i].id=-1; ev[i].pos=0; ev[i].prio=0; }
    mix_tick_count=MIX_TICKS;
}

static void Mixar_E_Tocar(void){
    bool tem=false;
    for(int s=0;s<EV_SLOTS;s++) if(ev[s].id>=0){ tem=true; break; }
    if(!tem){
        if(audio_rodando){ sys_audio_stop(); audio_rodando=false; }
        return;
    }

    for(int i=0;i<MIX_FRAMES;i++){
        float v=0.0f;
        for(int s=0;s<EV_SLOTS;s++){
            if(ev[s].id<0) continue;
            uint32_t idx=ev[s].pos+(uint32_t)i;
            if(idx<sfx_frames[ev[s].id])
                v += (float)sfx[ev[s].id][idx]*0.90f;
        }
        if(v> 32000.0f) v= 32000.0f;
        if(v<-32000.0f) v=-32000.0f;
        int16_t sv=(int16_t)v;
        g_mix[i*2]=sv; g_mix[i*2+1]=sv;
    }

    for(int s=0;s<EV_SLOTS;s++){
        if(ev[s].id<0) continue;
        ev[s].pos += MIX_FRAMES;
        if(ev[s].pos>=sfx_frames[ev[s].id]){
            ev[s].id=-1; ev[s].pos=0; ev[s].prio=0;
        }
    }

    sys_audio_stop();
    sys_audio_play(g_mix,(uint32_t)(MIX_FRAMES*4),false);
    audio_rodando=true;
    mix_tick_count=0;
}

static void Audio_Tick(void){
    if(ev_cool>0) ev_cool--;
    if(mudo){
        if(audio_rodando){ sys_audio_stop(); audio_rodando=false; }
        return;
    }
    mix_tick_count++;
    if(mix_tick_count>=MIX_TICKS) Mixar_E_Tocar();
}

/* ============================================================================
   [8] HIGH SCORE
============================================================================ */

static void Carregar_Hiscore(void){
    hiscore=0;
    file_info_t fi;
    if(sys_fat_stat(HS_FILE,&fi)!=0) return;
    if(fi.size<1||fi.size>64) return;
    char buf[64];
    int n=sys_fat_read(HS_FILE,buf,fi.size);
    if(n<1) return;
    buf[n]='\0';
    hiscore=atoi(buf);
    if(hiscore<0) hiscore=0;
}

static void Salvar_Hiscore(void){
    char buf[32];
    buf[0]='\0';
    num_cat(buf,sizeof(buf),hiscore);
    s_cat(buf,sizeof(buf),"\n");
    sys_fat_write(HS_FILE,buf,(uint32_t)strlen(buf));
}

/* ============================================================================
   [9] CONSULTA DE CELULA — antes da validacao
============================================================================ */

static int Cel_Em(int c,int r){
    if(r<0||r>=ROWS) return C_MURO;
    if(c<0) c=COLS-1;
    if(c>=COLS) c=0;
    return g_mapa[r][c];
}

static bool Bloqueia_Pac(int c,int r){
    int t=Cel_Em(c,r);
    return (t==C_MURO || t==C_PORTA || t==C_CASA);
}

static bool Bloqueia_Fant(int c,int r,int estado){
    int t=Cel_Em(c,r);
    if(t==C_MURO) return true;
    if((t==C_PORTA||t==C_CASA) &&
       estado!=FE_VOLTA && estado!=FE_CASA && estado!=FE_SAINDO) return true;
    return false;
}

/* ============================================================================
   [10] DETECCAO DE GEOMETRIA
============================================================================ */

static void Detectar_Geometria(void){
    casa_c0=COLS; casa_c1=-1; casa_r0=ROWS; casa_r1=-1;
    porta_c=13; porta_r=11;

    for(int r=0;r<ROWS;r++)
        for(int c=0;c<COLS;c++){
            if(g_mapa[r][c]==C_CASA){
                if(c<casa_c0) casa_c0=c;
                if(c>casa_c1) casa_c1=c;
                if(r<casa_r0) casa_r0=r;
                if(r>casa_r1) casa_r1=r;
            }
            if(g_mapa[r][c]==C_PORTA){
                porta_c=c; porta_r=r;
            }
        }

    if(casa_c1<0){
        casa_c0=11; casa_c1=16; casa_r0=13; casa_r1=15;
    }

    {
        int soma=0,n=0,minr=ROWS;
        for(int r=0;r<ROWS;r++)
            for(int c=0;c<COLS;c++)
                if(g_mapa[r][c]==C_PORTA){
                    soma+=c; n++;
                    if(r<minr) minr=r;
                }
        if(n>0){ porta_c=soma/n; porta_r=minr; }
    }

    blinky_out_c=porta_c;
    blinky_out_r=porta_r-2;
    if(blinky_out_r<1) blinky_out_r=1;

    while(blinky_out_r>1 && g_mapa[blinky_out_r][blinky_out_c]==C_MURO)
        blinky_out_r--;
    if(g_mapa[blinky_out_r][blinky_out_c]==C_MURO){
        for(int r=porta_r-1;r>0;r--){
            if(g_mapa[r][porta_c]!=C_MURO &&
               g_mapa[r][porta_c]!=C_CASA &&
               g_mapa[r][porta_c]!=C_PORTA){
                blinky_out_r=r; break;
            }
        }
    }

    int meio=(casa_c0+casa_c1)/2;
    int rm=(casa_r0+casa_r1)/2;
    fant_spawn_c[F_BLINKY]=blinky_out_c;
    fant_spawn_r[F_BLINKY]=blinky_out_r;
    fant_spawn_c[F_PINKY]=meio;
    fant_spawn_r[F_PINKY]=rm;
    fant_spawn_c[F_INKY]=casa_c0+1;
    fant_spawn_r[F_INKY]=rm;
    fant_spawn_c[F_CLYDE]=casa_c1-1;
    fant_spawn_r[F_CLYDE]=rm;

    pac_spawn_c=meio;
    pac_spawn_r=ROWS-4;
    for(int r=ROWS-3;r>casa_r1;r--){
        if(g_mapa[r][meio]!=C_MURO && g_mapa[r][meio]!=C_CASA &&
           g_mapa[r][meio]!=C_PORTA){
            pac_spawn_r=r; break;
        }
    }

    fant_canto_x[F_BLINKY]=COLS-2; fant_canto_y[F_BLINKY]=1;
    fant_canto_x[F_PINKY]=1;       fant_canto_y[F_PINKY]=1;
    fant_canto_x[F_INKY]=COLS-2;   fant_canto_y[F_INKY]=ROWS-2;
    fant_canto_x[F_CLYDE]=1;       fant_canto_y[F_CLYDE]=ROWS-2;
}

/* ============================================================================
   [11] VALIDACAO DE CONECTIVIDADE
   
   Flood-fill a partir do spawn do Pac-Man. Se sobrarem pastilhas fora
   do alcance, abre paredes que liguem as duas regioes. Repete ate tudo
   estar conectado. Nenhum labirinto pode ter comida inalcancavel.
============================================================================ */

static void Flood_Fill(int c0,int r0){
    for(int r=0;r<ROWS;r++)
        for(int c=0;c<COLS;c++)
            g_alcance[r][c]=0;

    if(Bloqueia_Pac(c0,r0)) return;

    static int fila[BFS_MAX];
    int head=0,tail=0;
    fila[tail++]=r0*COLS+c0;
    g_alcance[r0][c0]=1;

    int dx[]={1,-1,0,0};
    int dy[]={0,0,1,-1};

    while(head<tail){
        int cur=fila[head++];
        int cc=cur%COLS, rr=cur/COLS;
        for(int d=0;d<4;d++){
            int nc=cc+dx[d], nr=rr+dy[d];
            if(nr<0||nr>=ROWS) continue;
            if(nc<0) nc=COLS-1;
            if(nc>=COLS) nc=0;
            if(g_alcance[nr][nc]) continue;
            if(Bloqueia_Pac(nc,nr)) continue;
            g_alcance[nr][nc]=1;
            if(tail<BFS_MAX) fila[tail++]=nr*COLS+nc;
        }
    }
}

static int Pastilhas_Isoladas(void){
    int n=0;
    for(int r=0;r<ROWS;r++)
        for(int c=0;c<COLS;c++){
            int t=g_mapa[r][c];
            if((t==C_PASTILHA||t==C_PILULA) && !g_alcance[r][c]) n++;
        }
    return n;
}

static bool Abrir_Passagem(void){
    int melhor_c=-1, melhor_r=-1, melhor_pts=-1;
    int dx[]={1,-1,0,0};
    int dy[]={0,0,1,-1};

    for(int r=1;r<ROWS-1;r++)
        for(int c=1;c<COLS-1;c++){
            if(g_mapa[r][c]!=C_MURO) continue;

            int alc=0, iso=0;
            for(int d=0;d<4;d++){
                int nc=c+dx[d], nr=r+dy[d];
                if(nr<0||nr>=ROWS||nc<0||nc>=COLS) continue;
                if(g_mapa[nr][nc]==C_MURO) continue;
                if(g_alcance[nr][nc]) alc++;
                else iso++;
            }
            if(alc>0 && iso>0){
                int pts=alc*10+iso;
                if(pts>melhor_pts){ melhor_pts=pts; melhor_c=c; melhor_r=r; }
            }
        }

    if(melhor_c<0) return false;
    g_mapa[melhor_r][melhor_c]=C_VAZIO;
    return true;
}

static void Garantir_Saida_Casa(void){
    int r=porta_r-1;
    while(r>0 && g_mapa[r][porta_c]==C_MURO){
        g_mapa[r][porta_c]=C_VAZIO;
        r--;
    }
}

static void Validar_Labirinto(void){
    /* se o spawn do Pac caiu em parede, procura celula livre */
    if(Bloqueia_Pac(pac_spawn_c,pac_spawn_r)){
        bool achou=false;
        for(int r=ROWS-2;r>0 && !achou;r--)
            for(int c=1;c<COLS-1;c++)
                if(!Bloqueia_Pac(c,r)){
                    pac_spawn_c=c; pac_spawn_r=r;
                    achou=true; break;
                }
    }

    Garantir_Saida_Casa();

    for(int tentativa=0;tentativa<120;tentativa++){
        Flood_Fill(pac_spawn_c,pac_spawn_r);
        if(Pastilhas_Isoladas()==0) break;
        if(!Abrir_Passagem()) break;
    }

    /* Blinky tem de nascer em celula livre e alcancavel */
    if(Bloqueia_Pac(blinky_out_c,blinky_out_r) ||
       !g_alcance[blinky_out_r][blinky_out_c]){
        bool achou=false;
        for(int r=1;r<ROWS-1 && !achou;r++)
            for(int c=1;c<COLS-1;c++)
                if(!Bloqueia_Pac(c,r) && g_alcance[r][c]){
                    blinky_out_c=c; blinky_out_r=r;
                    fant_spawn_c[F_BLINKY]=c;
                    fant_spawn_r[F_BLINKY]=r;
                    achou=true; break;
                }
    }
}

static void Montar_Labirinto(int f){
    const char** lay=g_labs[f-1].linhas;
    pastilhas_rest=0;

    for(int r=0;r<ROWS;r++){
        const char* linha=lay[r];
        for(int c=0;c<COLS;c++){
            char ch=linha[c];
            if(!ch) ch=' ';
            switch(ch){
                case '#': g_mapa[r][c]=C_MURO;     break;
                case '.': g_mapa[r][c]=C_PASTILHA; pastilhas_rest++; break;
                case 'o': g_mapa[r][c]=C_PILULA;   pastilhas_rest++; break;
                case '-': g_mapa[r][c]=C_PORTA;    break;
                case 'H': g_mapa[r][c]=C_CASA;     break;
                case 'T': g_mapa[r][c]=C_TUNEL;    break;
                default:  g_mapa[r][c]=C_VAZIO;    break;
            }
        }
    }
    total_pastilhas=pastilhas_rest;
    Detectar_Geometria();
    Validar_Labirinto();
}

/* ============================================================================
   [12] BFS PARA O RETORNO DOS OLHOS
============================================================================ */

static inline int IDX(int c,int r){ return r*COLS+c; }

static bool BFS_Casa(int c0,int r0,int* out_c,int* out_r){
    int n=ROWS*COLS;
    for(int i=0;i<n;i++){ bfs_pai[i]=-1; bfs_dist[i]=-1; }

    int ini=IDX(c0,r0);
    int head=0,tail=0;
    bfs_fila[tail++]=ini;
    bfs_dist[ini]=0;

    int achou=-1;
    int dx[]={0,-1,0,1};
    int dy[]={-1,0,1,0};

    while(head<tail && tail<BFS_MAX){
        int cur=bfs_fila[head++];
        int cc=cur%COLS, rr=cur/COLS;

        if(Cel_Em(cc,rr)==C_CASA && cur!=ini){ achou=cur; break; }

        for(int d=0;d<4;d++){
            int nc=cc+dx[d], nr=rr+dy[d];
            if(nr<0||nr>=ROWS) continue;
            if(nc<0) nc=COLS-1;
            if(nc>=COLS) nc=0;
            int ni=IDX(nc,nr);
            if(bfs_dist[ni]>=0) continue;
            if(Bloqueia_Fant(nc,nr,FE_VOLTA)) continue;
            bfs_dist[ni]=bfs_dist[cur]+1;
            bfs_pai[ni]=cur;
            if(tail<BFS_MAX) bfs_fila[tail++]=ni;
        }
    }

    if(achou<0) return false;
    int cur=achou;
    while(bfs_pai[cur]!=ini && bfs_pai[cur]>=0) cur=bfs_pai[cur];
    if(bfs_pai[cur]!=ini) return false;
    *out_c=cur%COLS;
    *out_r=cur/COLS;
    return true;
}

/* ============================================================================
   [13] POSICIONAMENTO
============================================================================ */

static float Cel_X(int c){ return (float)(c*TILE); }
static float Cel_Y(int r){ return (float)(r*TILE); }
static int De_X(float x){ return (int)((x+TILE*0.5f)/TILE); }
static int De_Y(float y){ return (int)((y+TILE*0.5f)/TILE); }

static void Posicionar_Pac(void){
    p_x=Cel_X(pac_spawn_c);
    p_y=Cel_Y(pac_spawn_r);
    p_dir_x=-1; p_dir_y=0;
    p_quer_x=-1; p_quer_y=0;
    p_anim=0;
    p_parado=false;
}

static void Posicionar_Fantasmas(void){
    for(int i=0;i<N_FANT;i++){
        Fantasma* f=&g_fant[i];
        f->dir_x=0; f->dir_y=-1;
        f->estado=FE_NORMAL;
        f->solto=0;
        f->bfs_idade=99;
        f->vel=VEL_FANT_BASE + (float)(fase-1)*0.09f;
        if(f->vel>2.55f) f->vel=2.55f;

        f->x=Cel_X(fant_spawn_c[i]);
        f->y=Cel_Y(fant_spawn_r[i]);

        if(i==F_BLINKY){
            f->solto=1;
            f->espera=0;
            f->dir_x=-1; f->dir_y=0;
        } else {
            f->estado=FE_CASA;
            f->espera = (i==F_PINKY)?60:((i==F_INKY)?200:380);
            f->espera -= (fase-1)*20;
            if(f->espera<10) f->espera=10;
        }
    }
}

static void Limpar_Entidades(void){
    for(int i=0;i<MAX_PARTS;i++) g_parts[i].vida=0;
    fruta_ativa=false;
    fruta_timer=0;
}

static void Escolher_Ponto_Fruta(void){
    int meio=(casa_c0+casa_c1)/2;
    for(int r=casa_r1+2;r<ROWS-1;r++){
        for(int dc=0;dc<6;dc++){
            for(int s=0;s<2;s++){
                int c=meio+(s?-dc:dc);
                if(c<1||c>=COLS-1) continue;
                int t=g_mapa[r][c];
                if((t==C_VAZIO||t==C_PASTILHA) && g_alcance[r][c]){
                    fruta_gx=c; fruta_gy=r;
                    return;
                }
            }
        }
    }
    /* fallback: qualquer celula alcancavel */
    for(int r=1;r<ROWS-1;r++)
        for(int c=1;c<COLS-1;c++)
            if(g_alcance[r][c] && !Bloqueia_Pac(c,r)){
                fruta_gx=c; fruta_gy=r;
                return;
            }
    fruta_gx=pac_spawn_c; fruta_gy=pac_spawn_r;
}

/* ============================================================================
   [14] FASE E JOGO
============================================================================ */

static void Nova_Fase(int f){
    fase=f;
    Montar_Labirinto(f);
    Limpar_Entidades();
    Escolher_Ponto_Fruta();
    Posicionar_Pac();
    Posicionar_Fantasmas();

    p_vel = VEL_PAC_BASE + (float)(f-1)*0.07f;
    if(p_vel>2.65f) p_vel=2.65f;

    medo_total = 420 - (f-1)*45;
    if(medo_total<120) medo_total=120;
    medo_timer=0;
    combo_fantasma=0;

    modo_fase=0;
    modo_dispersao=true;
    modo_timer = g_labs[f-1].ciclos_curtos ? 480 : 420;

    frutas_comidas=0;
    pronto_timer=PRONTO_FRAMES;
    morte_timer=0;
    fase_limpa=false;
    esperando=false;

    char m[80];
    s_copy(m,sizeof(m),"FASE ");
    num_cat(m,sizeof(m),f);
    s_cat(m,sizeof(m)," - ");
    s_cat(m,sizeof(m),g_labs[f-1].nome);
    Msg(m);
    Tocar(S_PRONTO,1);
}

static void Novo_Jogo(void){
    vidas=3; score=0; combo_max=0;
    game_over=false; pausado=false;
    shake=0; flash=0; msg_timer=0;
    Nova_Fase(1);
    esperando=true;
    Msg("ESPACO PARA COMECAR");
}

static void Perder_Vida(void){
    if(morte_timer>0) return;
    vidas--;
    shake=16; flash=10;
    morte_timer=MORTE_FRAMES;
    Spawn_Parts(MX+p_x+TILE*0.5f, MY+p_y+TILE*0.5f, 0xFFE000, 24);
    Tocar(S_MORTE,2);
    medo_timer=0;
    combo_fantasma=0;
}

static void Apos_Morte(void){
    if(vidas<=0){
        game_over=true;
        Tocar(S_GAMEOVER,2);
        if(score>hiscore){ hiscore=score; Salvar_Hiscore(); Msg("NOVO RECORDE!"); }
        return;
    }
    Posicionar_Pac();
    Posicionar_Fantasmas();
    pronto_timer=PRONTO_FRAMES;
    modo_dispersao=true;
    modo_timer=420;
    Msg("VIDA PERDIDA");
}

/* ============================================================================
   [15] MOVIMENTO DO PAC-MAN
============================================================================ */

static bool Pac_Livre(float nx,float ny){
    const int M=3;
    int x0=(int)(nx+M)/TILE;
    int x1=(int)(nx+TILE-1-M)/TILE;
    int y0=(int)(ny+M)/TILE;
    int y1=(int)(ny+TILE-1-M)/TILE;
    for(int r=y0;r<=y1;r++)
        for(int c=x0;c<=x1;c++)
            if(Bloqueia_Pac(c,r)) return false;
    return true;
}

static void Wrap_Pac(void){
    if(p_x < -TILE*0.5f)          p_x=(float)(MW)-TILE*0.5f;
    else if(p_x > MW-TILE*0.5f)   p_x=-TILE*0.5f;
}

static void Mover_Pac(void){
    int cc=De_X(p_x), cr=De_Y(p_y);
    float cx=Cel_X(cc), cy=Cel_Y(cr);
    float dx_centro=fabsf_(p_x-cx);
    float dy_centro=fabsf_(p_y-cy);

    if(p_quer_x!=p_dir_x || p_quer_y!=p_dir_y){
        if(p_quer_x==-p_dir_x && p_quer_y==-p_dir_y &&
           (p_dir_x!=0||p_dir_y!=0)){
            p_dir_x=p_quer_x; p_dir_y=p_quer_y;
        }
        else if(p_quer_x!=0 && dy_centro<4.0f &&
                !Bloqueia_Pac(cc+p_quer_x,cr)){
            p_y=cy;
            p_dir_x=p_quer_x; p_dir_y=0;
        }
        else if(p_quer_y!=0 && dx_centro<4.0f &&
                !Bloqueia_Pac(cc,cr+p_quer_y)){
            p_x=cx;
            p_dir_x=0; p_dir_y=p_quer_y;
        }
    }

    if(p_dir_x==0 && p_dir_y==0){ p_parado=true; return; }

    float passo=p_vel;
    if(Cel_Em(cc,cr)==C_TUNEL) passo*=VEL_TUNEL_MULT;

    float nx=p_x+p_dir_x*passo;
    float ny=p_y+p_dir_y*passo;

    if(Pac_Livre(nx,ny)){
        p_x=nx; p_y=ny;
        p_parado=false;
        p_anim++;
    } else {
        const float ASSIST=2.2f;
        if(p_dir_x!=0){
            float alvo=Cel_X(cc);
            if(fabsf_(p_x-alvo)>0.6f){
                float ax=p_x+((alvo>p_x)?ASSIST:-ASSIST);
                if(Pac_Livre(ax,p_y)) p_x=ax;
            } else p_x=alvo;
        } else {
            float alvo=Cel_Y(cr);
            if(fabsf_(p_y-alvo)>0.6f){
                float ay=p_y+((alvo>p_y)?ASSIST:-ASSIST);
                if(Pac_Livre(p_x,ay)) p_y=ay;
            } else p_y=alvo;
        }
        p_parado=true;
    }

    Wrap_Pac();
}

/* ============================================================================
   [16] IA DOS FANTASMAS
============================================================================ */

static void Alvo_Fantasma(int i,int* tx,int* ty){
    Fantasma* f=&g_fant[i];
    int pc=De_X(p_x), pr=De_Y(p_y);

    if(f->estado==FE_VOLTA){
        *tx=(casa_c0+casa_c1)/2;
        *ty=(casa_r0+casa_r1)/2;
        return;
    }
    if(f->estado==FE_MEDO){
        *tx=rand_int(COLS); *ty=rand_int(ROWS);
        return;
    }
    if(modo_dispersao){
        *tx=fant_canto_x[i]; *ty=fant_canto_y[i];
        return;
    }

    switch(i){
        case F_BLINKY:
            *tx=pc; *ty=pr; break;
        case F_PINKY:
            *tx=pc+p_dir_x*4; *ty=pr+p_dir_y*4; break;
        case F_INKY:{
            int ax=pc+p_dir_x*2, ay=pr+p_dir_y*2;
            int bc=De_X(g_fant[F_BLINKY].x), br=De_Y(g_fant[F_BLINKY].y);
            *tx=ax+(ax-bc); *ty=ay+(ay-br);
            break;}
        default:{
            int ec=De_X(f->x), er=De_Y(f->y);
            int dist=iabs_(pc-ec)+iabs_(pr-er);
            if(dist>8){ *tx=pc; *ty=pr; }
            else { *tx=fant_canto_x[i]; *ty=fant_canto_y[i]; }
            break;}
    }
}

static void Escolher_Direcao(int i){
    Fantasma* f=&g_fant[i];
    int ec=De_X(f->x), er=De_Y(f->y);

    if(f->estado==FE_VOLTA){
        f->bfs_idade++;
        if(f->bfs_idade>=8){
            int sc,sr;
            if(BFS_Casa(ec,er,&sc,&sr)){
                f->alvo_c=sc; f->alvo_r=sr;
                f->bfs_idade=0;
            }
        }
        int dx=f->alvo_c-ec, dy=f->alvo_r-er;
        if(dx>1)dx=1; if(dx<-1)dx=-1;
        if(dy>1)dy=1; if(dy<-1)dy=-1;
        if(dx!=0||dy!=0){
            if(!Bloqueia_Fant(ec+dx,er+dy,f->estado)){
                f->dir_x=dx; f->dir_y=dy;
                return;
            }
        }
    }

    int tx,ty;
    Alvo_Fantasma(i,&tx,&ty);

    static const int dx[4]={0,-1,0,1};
    static const int dy[4]={-1,0,1,0};

    int melhor=-1;
    int melhor_dist=0x7FFFFFFF;

    for(int d=0;d<4;d++){
        if(dx[d]==-f->dir_x && dy[d]==-f->dir_y &&
           (f->dir_x!=0||f->dir_y!=0)) continue;
        if(Bloqueia_Fant(ec+dx[d],er+dy[d],f->estado)) continue;

        int nc=ec+dx[d], nr=er+dy[d];
        if(nc<0) nc=COLS-1;
        if(nc>=COLS) nc=0;

        int dist=iabs_(tx-nc)+iabs_(ty-nr);
        if(dist<melhor_dist){ melhor_dist=dist; melhor=d; }
    }

    if(melhor<0){
        f->dir_x=-f->dir_x;
        f->dir_y=-f->dir_y;
        return;
    }
    f->dir_x=dx[melhor];
    f->dir_y=dy[melhor];
}

static bool Fant_Livre(float nx,float ny,int estado){
    const int M=3;
    int x0=(int)(nx+M)/TILE;
    int x1=(int)(nx+TILE-1-M)/TILE;
    int y0=(int)(ny+M)/TILE;
    int y1=(int)(ny+TILE-1-M)/TILE;
    for(int r=y0;r<=y1;r++)
        for(int c=x0;c<=x1;c++)
            if(Bloqueia_Fant(c,r,estado)) return false;
    return true;
}

static void Mover_Fantasmas(void){
    for(int i=0;i<N_FANT;i++){
        Fantasma* f=&g_fant[i];

        if(f->estado==FE_CASA){
            if(f->espera>0){ f->espera--; continue; }
            f->estado=FE_SAINDO;
            f->dir_x=0; f->dir_y=-1;
            f->solto=1;
            f->bfs_idade=99;
            f->x=Cel_X(porta_c);
        }

        float passo;
        if(f->estado==FE_VOLTA)       passo=VEL_FANT_VOLTA;
        else if(f->estado==FE_SAINDO) passo=1.6f;
        else if(f->estado==FE_MEDO)   passo=VEL_FANT_MEDO;
        else                          passo=f->vel;

        int ec=De_X(f->x), er=De_Y(f->y);
        if(Cel_Em(ec,er)==C_TUNEL && f->estado!=FE_VOLTA)
            passo*=VEL_TUNEL_MULT;

        float cx=Cel_X(ec), cy=Cel_Y(er);
        bool no_centro=(fabsf_(f->x-cx)<passo*0.9f) &&
                       (fabsf_(f->y-cy)<passo*0.9f);

        if(no_centro){
            f->x=cx; f->y=cy;

            if(f->estado==FE_VOLTA &&
               er>=casa_r0 && er<=casa_r1 && ec>=casa_c0 && ec<=casa_c1){
                f->estado=FE_CASA;
                f->dir_x=0; f->dir_y=-1;
                f->espera=30;
                Tocar(S_VOLTA,0);
                continue;
            }

            if(f->estado==FE_SAINDO){
                if(er <= porta_r-1){
                    f->estado=(medo_timer>0)?FE_MEDO:FE_NORMAL;
                    f->bfs_idade=99;
                    f->dir_x = (rand_int(2)?1:-1);
                    f->dir_y = 0;
                    if(Bloqueia_Fant(ec+f->dir_x,er,f->estado)){
                        f->dir_x=-f->dir_x;
                        if(Bloqueia_Fant(ec+f->dir_x,er,f->estado)){
                            f->dir_x=0; f->dir_y=-1;
                        }
                    }
                } else {
                    f->dir_x=0; f->dir_y=-1;
                }
            }
            else if(f->estado==FE_VOLTA && er<=porta_r-1){
                f->estado=(medo_timer>0)?FE_MEDO:FE_NORMAL;
                f->bfs_idade=99;
                Escolher_Direcao(i);
            }
            else {
                Escolher_Direcao(i);
            }
        }

        float nx=f->x+f->dir_x*passo;
        float ny=f->y+f->dir_y*passo;

        if(Fant_Livre(nx,ny,f->estado)){
            f->x=nx; f->y=ny;
        } else {
            f->x=cx; f->y=cy;
            Escolher_Direcao(i);
        }

        if(f->x < -TILE*0.5f)        f->x=(float)(MW)-TILE*0.5f;
        else if(f->x > MW-TILE*0.5f) f->x=-TILE*0.5f;
    }
}

/* ============================================================================
   [17] CONSUMO E COLISOES
============================================================================ */

static void Ativar_Medo(void){
    medo_timer=medo_total;
    combo_fantasma=0;
    for(int i=0;i<N_FANT;i++){
        Fantasma* f=&g_fant[i];
        if(f->estado==FE_NORMAL){
            f->estado=FE_MEDO;
            f->dir_x=-f->dir_x;
            f->dir_y=-f->dir_y;
        }
    }
    Tocar(S_PILULA,1);
    Msg("PODER!");
}

static void Comer_Fantasma(int i){
    Fantasma* f=&g_fant[i];
    combo_fantasma++;
    if(combo_fantasma>4) combo_fantasma=4;
    if(combo_fantasma>combo_max) combo_max=combo_fantasma;

    int pts=200<<(combo_fantasma-1);
    score+=pts;

    f->estado=FE_VOLTA;
    f->solto=1;
    f->bfs_idade=99;

    Spawn_Parts(MX+f->x+TILE*0.5f, MY+f->y+TILE*0.5f, fant_cor[i], 16);
    Tocar(S_FANTASMA,2);
    if(combo_fantasma>1) Tocar(S_COMBO,1);

    char m[64];
    s_copy(m,sizeof(m),fant_nome[i]);
    s_cat(m,sizeof(m)," +");
    num_cat(m,sizeof(m),pts);
    Msg(m);

    if(score>hiscore){ hiscore=score; Salvar_Hiscore(); }
}

static void Consumir_Celula(void){
    int cc=De_X(p_x), cr=De_Y(p_y);
    if(cc<0||cc>=COLS||cr<0||cr>=ROWS) return;

    int t=g_mapa[cr][cc];
    if(t==C_PASTILHA){
        g_mapa[cr][cc]=C_VAZIO;
        pastilhas_rest--;
        score+=10;
        Tocar(S_COME,0);
    } else if(t==C_PILULA){
        g_mapa[cr][cc]=C_VAZIO;
        pastilhas_rest--;
        score+=50;
        Ativar_Medo();
        Spawn_Parts(MX+cc*TILE+TILE*0.5f, MY+cr*TILE+TILE*0.5f, 0xFFFFFF, 8);
    }

    int comidas=total_pastilhas-pastilhas_rest;
    int marco1=total_pastilhas/4;
    int marco2=(total_pastilhas*2)/3;
    if(!fruta_ativa && frutas_comidas<2 &&
       (comidas==marco1 || comidas==marco2)){
        fruta_ativa=true;
        fruta_timer=560;
        fruta_tipo=fase-1;
        if(fruta_tipo>7) fruta_tipo=7;
    }

    if(fruta_ativa && cc==fruta_gx && cr==fruta_gy){
        static const int pts_fruta[8]={100,300,500,700,1000,2000,3000,5000};
        fruta_ativa=false;
        frutas_comidas++;
        int pts=pts_fruta[fruta_tipo];
        score+=pts;
        Tocar(S_FRUTA,1);
        Spawn_Parts(MX+fruta_gx*TILE+TILE*0.5f, MY+fruta_gy*TILE+TILE*0.5f,
                    0xFF4060, 14);
        char m[64];
        s_copy(m,sizeof(m),"FRUTA +");
        num_cat(m,sizeof(m),pts);
        Msg(m);
        if(score>hiscore){ hiscore=score; Salvar_Hiscore(); }
    }

    if(pastilhas_rest<=0){
        fase_limpa=true;
        score+=500+vidas*250;
        Tocar(S_FASE,2);
        if(score>hiscore){ hiscore=score; Salvar_Hiscore(); }
        Msg("FASE CONCLUIDA!");
    }
}

static void Checar_Colisao_Fantasmas(void){
    for(int i=0;i<N_FANT;i++){
        Fantasma* f=&g_fant[i];
        if(f->estado==FE_VOLTA || f->estado==FE_CASA || f->estado==FE_SAINDO) continue;
        float ddx=f->x-p_x, ddy=f->y-p_y;
        if(fabsf_(ddx)<TILE*0.62f && fabsf_(ddy)<TILE*0.62f){
            if(f->estado==FE_MEDO) Comer_Fantasma(i);
            else { Perder_Vida(); return; }
        }
    }
}

/* ============================================================================
   [18] UPDATE
============================================================================ */

static void Update_Parts(void){
    for(int i=0;i<MAX_PARTS;i++){
        Particula* p=&g_parts[i];
        if(p->vida<=0) continue;
        p->x+=p->dx; p->y+=p->dy;
        p->dy+=0.16f; p->dx*=0.98f;
        p->vida--;
    }
}

static void Update_Modo(void){
    if(medo_timer>0) return;

    modo_timer--;
    if(modo_timer>0) return;

    modo_fase++;
    modo_dispersao=!modo_dispersao;

    int curto = g_labs[fase-1].ciclos_curtos;
    if(modo_dispersao) modo_timer = (modo_fase<4) ? (curto?480:420) : (curto?360:300);
    else               modo_timer = (modo_fase<4) ? (curto?900:1200) : (curto?1400:1800);

    for(int i=0;i<N_FANT;i++){
        Fantasma* f=&g_fant[i];
        if(f->estado==FE_NORMAL){
            f->dir_x=-f->dir_x;
            f->dir_y=-f->dir_y;
        }
    }
}

static void Update_Game(void){
    tick++;
    Audio_Tick();
    if(msg_timer>0) msg_timer--;
    if(shake>0) shake--;
    if(flash>0) flash--;
    Update_Parts();

    if(game_over||esperando||pausado||fase_limpa) return;

    if(morte_timer>0){
        morte_timer--;
        if(morte_timer==0) Apos_Morte();
        return;
    }

    if(pronto_timer>0){ pronto_timer--; return; }

    if(medo_timer>0){
        medo_timer--;
        if(medo_timer==0){
            for(int i=0;i<N_FANT;i++)
                if(g_fant[i].estado==FE_MEDO) g_fant[i].estado=FE_NORMAL;
            combo_fantasma=0;
        }
    }

    if(fruta_ativa){
        fruta_timer--;
        if(fruta_timer<=0) fruta_ativa=false;
    }

    Update_Modo();
    Mover_Pac();
    Consumir_Celula();
    if(fase_limpa) return;
    Mover_Fantasmas();
    Checar_Colisao_Fantasmas();
}

/* ============================================================================
   [19] RENDER
============================================================================ */

static void Draw_Pac(int px,int py){
    int fase_boca = p_parado ? 1 : (p_anim/3)%4;
    int abertura=(fase_boca==0)?0:((fase_boca==2)?5:3);

    uint32_t cor=0xFFE000;
    uint32_t esc=Shade(cor,-45);

    graphics_fill_rect(px+5, py+2, 10, 16, cor);
    graphics_fill_rect(px+3, py+4, 14, 12, cor);
    graphics_fill_rect(px+2, py+6, 16, 8,  cor);
    graphics_fill_rect(px+6, py+1, 8,  2,  cor);
    graphics_fill_rect(px+6, py+17,8,  2,  cor);
    graphics_fill_rect(px+6, py+3, 6, 2, Shade(cor,45));

    if(abertura>0){
        uint32_t fundo=0x000000;
        if(p_dir_x>0){
            for(int k=0;k<abertura;k++)
                graphics_fill_rect(px+10+k, py+9-k, 9-k, 1+k*2, fundo);
        } else if(p_dir_x<0){
            for(int k=0;k<abertura;k++)
                graphics_fill_rect(px+1+k, py+9-k, 9-k, 1+k*2, fundo);
        } else if(p_dir_y<0){
            for(int k=0;k<abertura;k++)
                graphics_fill_rect(px+9-k, py+1+k, 1+k*2, 9-k, fundo);
        } else {
            for(int k=0;k<abertura;k++)
                graphics_fill_rect(px+9-k, py+10+k, 1+k*2, 9-k, fundo);
        }
    }

    int ox=(p_dir_x<0)?px+5:px+11;
    int oy=(p_dir_y<0)?py+4:py+5;
    graphics_fill_rect(ox,oy,3,3,esc);
}

static void Draw_Fantasma(int px,int py,int i){
    Fantasma* f=&g_fant[i];
    uint32_t c;

    if(f->estado==FE_VOLTA){
        graphics_fill_rect(px+4, py+7, 5, 6, 0xFFFFFF);
        graphics_fill_rect(px+11,py+7, 5, 6, 0xFFFFFF);
        int ex=f->dir_x, ey=f->dir_y;
        graphics_fill_rect(px+5+ex, py+9+ey, 3, 3, 0x2040C0);
        graphics_fill_rect(px+12+ex,py+9+ey, 3, 3, 0x2040C0);
        return;
    }

    if(f->estado==FE_MEDO){
        bool piscando=(medo_timer<MEDO_PISCA)&&((tick/6)%2==0);
        c=piscando?0xFFFFFF:0x2040E0;
    } else c=fant_cor[i];

    int bal=(tick/7)%2;

    graphics_fill_rect(px+4, py+3, 12, 14, c);
    graphics_fill_rect(px+2, py+6, 16, 11, c);
    graphics_fill_rect(px+6, py+1, 8,  3,  c);
    graphics_fill_rect(px+4, py+3, 12, 2,  Shade(c,45));

    for(int k=0;k<4;k++){
        int yy=py+16+(((k+bal)%2)?1:0);
        graphics_fill_rect(px+2+k*4, yy, 4, 3, c);
    }

    if(f->estado==FE_MEDO){
        uint32_t traco=(medo_timer<MEDO_PISCA&&(tick/6)%2==0)?0xE03030:0xFFFFFF;
        graphics_fill_rect(px+5, py+7, 3, 3, traco);
        graphics_fill_rect(px+12,py+7, 3, 3, traco);
        for(int k=0;k<4;k++)
            graphics_fill_rect(px+4+k*3, py+12+((k%2)?0:1), 2, 1, traco);
    } else {
        graphics_fill_rect(px+4, py+6, 5, 6, 0xFFFFFF);
        graphics_fill_rect(px+11,py+6, 5, 6, 0xFFFFFF);
        int ex=f->dir_x, ey=f->dir_y;
        graphics_fill_rect(px+5+ex, py+8+ey, 3, 3, 0x2040C0);
        graphics_fill_rect(px+12+ex,py+8+ey, 3, 3, 0x2040C0);
    }
}

static void Draw_Fruta(int px,int py,int tipo){
    static const uint32_t cores[8]={
        0xE02040, 0xFF4080, 0xFF9020, 0xE04020,
        0x40C040, 0x4080E0, 0xFFD020, 0xFFE060
    };
    uint32_t c=cores[tipo];
    graphics_fill_rect(px+5,py+7,10,9,c);
    graphics_fill_rect(px+4,py+9,12,5,c);
    graphics_fill_rect(px+6,py+8,4,2,Shade(c,60));
    graphics_fill_rect(px+9,py+3,2,5,0x40A040);
    graphics_fill_rect(px+11,py+3,4,2,0x60C060);
}

static void Render_Painel(void){
    graphics_fill_rect(PX,PY,PW,GH,0x101828);
    Borda(PX,PY,PW,GH,0x405070);

    int y=PY+12;
    char b[96];

    sys_draw_string(PX+12,y,"PAC-MAN",0xFFE000,1); y+=14;
    sys_draw_string(PX+12,y,"LBF v2.1",0x607090,1); y+=20;

    sys_draw_string(PX+12,y,"PONTOS",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),score);
    sys_draw_string(PX+12,y,b,0xFFFFFF,1); y+=16;

    sys_draw_string(PX+12,y,"RECORDE",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),hiscore);
    sys_draw_string(PX+12,y,b,0xFFD700,1); y+=16;

    sys_draw_string(PX+12,y,"FASE",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),fase);
    s_cat(b,sizeof(b),"/"); num_cat(b,sizeof(b),N_FASES);
    s_cat(b,sizeof(b)," ");
    s_cat(b,sizeof(b),g_labs[fase-1].nome);
    sys_draw_string(PX+12,y,b,0x40D0FF,1); y+=16;

    sys_draw_string(PX+12,y,"VIDAS",0x8090A0,1); y+=13;
    for(int i=0;i<vidas&&i<6;i++){
        int nx=PX+12+i*16;
        graphics_fill_rect(nx+2,y,10,10,0xFFE000);
        graphics_fill_rect(nx+1,y+2,12,6,0xFFE000);
        graphics_fill_rect(nx+8,y+4,5,2,0x101828);
    }
    y+=18;

    sys_draw_string(PX+12,y,"PASTILHAS",0x8090A0,1); y+=11;
    graphics_fill_rect(PX+12,y,PW-24,6,0x203040);
    if(total_pastilhas>0){
        int feitas=total_pastilhas-pastilhas_rest;
        int w=(PW-24)*feitas/total_pastilhas;
        if(w>PW-24) w=PW-24;
        graphics_fill_rect(PX+12,y,w,6,0xFFE000);
    }
    b[0]='\0'; num_cat(b,sizeof(b),pastilhas_rest);
    s_cat(b,sizeof(b)," restantes");
    sys_draw_string(PX+12,y+10,b,0x8090A0,1);
    y+=26;

    sys_draw_string(PX+12,y,"MODO",0x8090A0,1); y+=11;
    if(medo_timer>0){
        b[0]='\0'; s_copy(b,sizeof(b),"PODER ");
        num_cat(b,sizeof(b),medo_timer/60); s_cat(b,sizeof(b),"s");
        sys_draw_string(PX+12,y,b,0x40A0FF,1); y+=12;
        graphics_fill_rect(PX+12,y,PW-24,4,0x203040);
        int w=(medo_total>0)?((PW-24)*medo_timer/medo_total):0;
        graphics_fill_rect(PX+12,y,w,4,0x40A0FF);
        y+=10;
        if(combo_fantasma>0){
            b[0]='\0'; s_copy(b,sizeof(b),"COMBO x");
            num_cat(b,sizeof(b),combo_fantasma);
            sys_draw_string(PX+12,y,b,0xFF8000,1); y+=12;
        }
    } else {
        sys_draw_string(PX+12,y,
            modo_dispersao?"DISPERSAO":"PERSEGUICAO",
            modo_dispersao?0x50D060:0xE06060,1);
        y+=12;
    }
    y+=8;

    sys_draw_string(PX+12,y,"FANTASMAS",0x8090A0,1); y+=13;
    for(int i=0;i<N_FANT;i++){
        uint32_t c=fant_cor[i];
        graphics_fill_rect(PX+12,y,10,9,c);
        graphics_fill_rect(PX+13,y+2,3,3,0xFFFFFF);
        graphics_fill_rect(PX+18,y+2,3,3,0xFFFFFF);
        const char* est;
        switch(g_fant[i].estado){
            case FE_MEDO:   est="MEDO";   break;
            case FE_VOLTA:  est="VOLTA";  break;
            case FE_CASA:   est="CASA";   break;
            case FE_SAINDO: est="SAINDO"; break;
            default:        est="CACANDO"; break;
        }
        sys_draw_string(PX+28,y+1,fant_nome[i],c,1);
        sys_draw_string(PX+82,y+1,est,0x708090,1);
        y+=12;
    }
    y+=10;

    sys_draw_string(PX+12,y,"WASD / setas",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"Mouse guia",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"ESC pause M som",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"R reiniciar",0x607080,1); y+=14;
    sys_draw_string(PX+12,y,mudo?"SOM: OFF":"SOM: ON",
                    mudo?0x804040:0x40A060,1);
}

static void Render_Game(void){
    int sx=0,sy=0;
    if(shake>0){
        sx=(int)((frand()-0.5f)*(float)shake*0.6f);
        sy=(int)((frand()-0.5f)*(float)shake*0.6f);
    }

    for(int i=0;i<8;i++){
        int fh=GH/8;
        int fy=GY+i*fh;
        if(i==7) fh=GH-7*(GH/8);
        uint32_t c=0x04060C+(uint32_t)i*0x010101;
        graphics_fill_rect(GX,fy,GW,fh,c);
    }

    for(int i=0;i<8;i++){
        int fh=MH/8;
        int fy=MY+i*fh;
        if(i==7) fh=MH-7*(MH/8);
        graphics_fill_rect(MX,fy,MW,fh,0x000000);
    }

    uint32_t cm=g_labs[fase-1].cor_muro;

    for(int r=0;r<ROWS;r++)
        for(int c=0;c<COLS;c++){
            int px=MX+c*TILE+sx, py=MY+r*TILE+sy;
            int t=g_mapa[r][c];

            if(t==C_MURO){
                graphics_fill_rect(px+1,py+1,TILE-2,TILE-2,cm);
                graphics_fill_rect(px+1,py+1,TILE-2,2,Shade(cm,45));
                graphics_fill_rect(px+1,py+1,2,TILE-2,Shade(cm,25));
                graphics_fill_rect(px+1,py+TILE-3,TILE-2,2,Shade(cm,-55));
                graphics_fill_rect(px+TILE-3,py+1,2,TILE-2,Shade(cm,-35));
            } else if(t==C_PORTA){
                graphics_fill_rect(px+2,py+8,TILE-4,4,0xFFB8DE);
            } else if(t==C_PASTILHA){
                graphics_fill_rect(px+8,py+8,4,4,0xFFE8C0);
            } else if(t==C_PILULA){
                if((tick/10)%2==0){
                    graphics_fill_rect(px+5,py+5,10,10,0xFFFFFF);
                    graphics_fill_rect(px+4,py+7,12,6,0xFFFFFF);
                    graphics_fill_rect(px+7,py+4,6,12,0xFFFFFF);
                }
            }
        }

    if(fruta_ativa){
        if(fruta_timer>120||(tick/5)%2==0)
            Draw_Fruta(MX+fruta_gx*TILE+sx, MY+fruta_gy*TILE+sy, fruta_tipo);
    }

    for(int i=0;i<N_FANT;i++)
        Draw_Fantasma(MX+(int)g_fant[i].x+sx, MY+(int)g_fant[i].y+sy, i);

    if(morte_timer>0){
        int px=MX+(int)p_x+sx, py=MY+(int)p_y+sy;
        int etapa=MORTE_FRAMES-morte_timer;
        if(etapa<MORTE_FRAMES-14){
            int ab=etapa/4;
            if(ab>9) ab=9;
            graphics_fill_rect(px+5,py+2,10,16,0xFFE000);
            graphics_fill_rect(px+3,py+4,14,12,0xFFE000);
            for(int k=0;k<ab;k++)
                graphics_fill_rect(px+9-k,py+1,1+k*2,18,0x000000);
        }
    } else if(!game_over){
        Draw_Pac(MX+(int)p_x+sx, MY+(int)p_y+sy);
    }

    for(int i=0;i<MAX_PARTS;i++){
        Particula* p=&g_parts[i];
        if(p->vida<=0) continue;
        int sz=p->vida>10?3:2;
        graphics_fill_rect((int)p->x+sx,(int)p->y+sy,sz,sz,p->cor);
    }

    if(flash>0){
        uint32_t fc=(flash%2)?0xFF4040:0xFF8080;
        Borda(GX,GY,GW,GH,fc);
    }

    Borda(MX-2,MY-2,MW+4,MH+4,Shade(cm,-30));
    Borda(GX-2,GY-2,GW+4,GH+4,0x506890);
    Borda(GX-1,GY-1,GW+2,GH+2,0x283848);

    if(msg_timer>0){
        int tw=(int)strlen(msg)*8;
        int mx=GX+(GW-tw)/2;
        graphics_fill_rect(mx-8,GY+6,tw+16,16,0x000000);
        sys_draw_string(mx,GY+10,msg,0xFFD700,1);
    }

    if(pronto_timer>0 && !esperando && !game_over){
        int cx=MX+MW/2, cy=MY+(casa_r1+2)*TILE;
        sys_draw_string(cx-24,cy,"READY!",0xFFE000,1);
    }

    int cx=MX+MW/2, cy=MY+MH/2;
    if(esperando&&!game_over){
        graphics_fill_rect(cx-150,cy-56,300,112,0x101030);
        Borda(cx-150,cy-56,300,112,0x4060D0);
        sys_draw_string(cx-56,cy-38,"PAC-MAN LBF",0xFFE000,1);
        sys_draw_string(cx-104,cy-12,"8 labirintos validados",0x90A0B0,1);
        sys_draw_string(cx-104,cy+4,"Pilulas cacam fantasmas",0x6080C0,1);
        sys_draw_string(cx-76,cy+30,"ESPACO para comecar",0xFFFF00,1);
    } else if(pausado){
        graphics_fill_rect(cx-110,cy-30,220,60,0x101030);
        Borda(cx-110,cy-30,220,60,0x4060D0);
        sys_draw_string(cx-28,cy-16,"PAUSADO",0xFFFFFF,1);
        sys_draw_string(cx-72,cy+6,"ESC para continuar",0xFFD700,1);
    } else if(game_over){
        graphics_fill_rect(cx-150,cy-62,300,124,0x301010);
        Borda(cx-150,cy-62,300,124,0xA03030);
        sys_draw_string(cx-36,cy-46,"GAME OVER",0xFFFFFF,1);
        char b[64];
        s_copy(b,sizeof(b),"PONTOS: "); num_cat(b,sizeof(b),score);
        sys_draw_string(cx-60,cy-20,b,0xFFD700,1);
        s_copy(b,sizeof(b),"FASE: "); num_cat(b,sizeof(b),fase);
        sys_draw_string(cx-40,cy-4,b,0x40D0FF,1);
        s_copy(b,sizeof(b),"COMBO MAX: x"); num_cat(b,sizeof(b),combo_max);
        sys_draw_string(cx-64,cy+12,b,0xFF8000,1);
        sys_draw_string(cx-88,cy+38,"ESPACO ou R recomecar",0xFFFF00,1);
    } else if(fase_limpa){
        graphics_fill_rect(cx-150,cy-56,300,112,0x103010);
        Borda(cx-150,cy-56,300,112,0x30A030);
        char b[64];
        if(fase>=N_FASES){
            sys_draw_string(cx-56,cy-40,"JOGO COMPLETO!",0xFFFFFF,1);
            s_copy(b,sizeof(b),"TOTAL: "); num_cat(b,sizeof(b),score);
            sys_draw_string(cx-56,cy-12,b,0xFFD700,1);
            sys_draw_string(cx-100,cy+26,"ESPACO para jogar de novo",0xFFFF00,1);
        } else {
            sys_draw_string(cx-56,cy-40,"FASE CONCLUIDA",0xFFFFFF,1);
            s_copy(b,sizeof(b),"BONUS: ");
            num_cat(b,sizeof(b),500+vidas*250);
            sys_draw_string(cx-52,cy-12,b,0xFFD700,1);
            sys_draw_string(cx-104,cy+26,"ESPACO para a proxima fase",0xFFFF00,1);
        }
    }

    Render_Painel();
}

static void Flush_Grafico_Janela(void){
    if(my_app_slot<0||!MyApp.MainWindow) return;
    gui_draw_form((TForm*)MyApp.MainWindow);
    gui_render_form((TForm*)MyApp.MainWindow);
    Render_Game();
    OS_IPC_FlipBuffers(my_app_slot,WIN_W,WIN_H);
}

/* ============================================================================
   [20] IPC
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

static void Tratar_Fechamento_Software(void){
    if(my_app_slot<0) return;
    Audio_Stop();
    if(score>hiscore){ hiscore=score; Salvar_Hiscore(); }
    if(MyApp.MainWindow) gui_set_prop(MyApp.MainWindow,PROP_VISIBLE,0);
    uint32_t* b0=(uint32_t*)(uintptr_t)IPC_WINDOW_LIST[my_app_slot].buffer_ptr_0;
    uint32_t* b1=(uint32_t*)(uintptr_t)IPC_WINDOW_LIST[my_app_slot].buffer_ptr_1;
    if(b0) memset(b0,0,WIN_W*WIN_H*4);
    if(b1) memset(b1,0,WIN_W*WIN_H*4);
    IPC_WINDOW_LIST[my_app_slot].is_active=0;
    sys_sleep(50);
}

/* ============================================================================
   [21] ENTRADA
============================================================================ */

static void Pedir_Direcao(int dx,int dy){
    p_quer_x=dx; p_quer_y=dy;
}

static void Tratar_Tecla(unsigned char k){
    if(k==0) return;

    if(k=='r'||k=='R'){ Audio_Stop(); Novo_Jogo(); return; }
    if(k=='m'||k=='M'){
        mudo=!mudo;
        if(mudo) Audio_Stop();
        Msg(mudo?"SOM DESLIGADO":"SOM LIGADO");
        return;
    }
    if(k==' '){
        if(game_over){ Audio_Stop(); Novo_Jogo(); return; }
        if(fase_limpa){
            Audio_Stop();
            if(fase>=N_FASES) Novo_Jogo();
            else Nova_Fase(fase+1);
            return;
        }
        if(esperando){
            esperando=false;
            Tocar(S_INICIO,1);
            Msg("VAI!");
            return;
        }
        return;
    }
}

/* ============================================================================
   [22] MAIN
============================================================================ */

int main(int argc,char** argv){
    (void)argc; (void)argv;

    graphics_init_app(WIN_W,WIN_H);
    wm_init();

    my_app_slot=OS_IPC_RegisterApp(APP_TITLE,WIN_W,WIN_H);
    if(my_app_slot==-1) return -1;

    graphics_set_slot(my_app_slot);
    GUI_InitApplication(&MyApp,my_app_slot,APP_TITLE,WIN_W,WIN_H);
    if(MyApp.MainWindow) gui_set_prop(MyApp.MainWindow,PROP_COLOR,0x0A0E18);

    Gerar_SFX();
    Carregar_Hiscore();
    Novo_Jogo();
    Flush_Grafico_Janela();

    bool ultimo_foco=false;
    static int mouse_down=0,click_quiet=3;
    static int ultimo_x=0,ultimo_y=0;
    uint64_t kb_ant=0;

    while(1){
        if(IPC_WINDOW_LIST[my_app_slot].is_active==0){
            Tratar_Fechamento_Software();
            break;
        }

        bool focado=(IPC_CONTROL->active_focus_slot==my_app_slot);
        if(focado!=ultimo_foco){
            ultimo_foco=focado;
            if(MyApp.MainWindow) ((TForm*)MyApp.MainWindow)->ActiveFocus=focado;
            if(!focado) kb_ant=0;
        }

        if(focado){
            uint64_t kb=sys_key_state();

            if(kb & KB_LEFT)       Pedir_Direcao(-1,0);
            else if(kb & KB_RIGHT) Pedir_Direcao(1,0);
            else if(kb & KB_UP)    Pedir_Direcao(0,-1);
            else if(kb & KB_DOWN)  Pedir_Direcao(0,1);

            if((kb & KB_ESC) && !(kb_ant & KB_ESC)){
                if(!game_over&&!esperando&&!fase_limpa){
                    pausado=!pausado;
                    if(pausado) Audio_Stop();
                    Msg(pausado?"PAUSADO":"CONTINUANDO");
                }
            }

            kb_ant=kb;

            char key=Obter_Tecla_Entrada();
            if(key!=0){
                unsigned char kk=(unsigned char)key;
                rng_state ^= (uint32_t)kk*2654435761u;
                Tratar_Tecla(kk);
            }
        }

        if(IPC_WINDOW_LIST[my_app_slot].has_click_event==1){
            IPC_WINDOW_LIST[my_app_slot].has_click_event=0;
            click_quiet=0;
            if(focado){
                int rx=IPC_WINDOW_LIST[my_app_slot].local_click_x;
                int ry=IPC_WINDOW_LIST[my_app_slot].local_click_y;
                ultimo_x=rx; ultimo_y=ry;
                mouse_down=1;

                if(rx>=MX&&rx<MX+MW&&ry>=MY&&ry<MY+MH){
                    if(esperando){ esperando=false; Tocar(S_INICIO,1); Msg("VAI!"); }
                    else if(game_over){ Audio_Stop(); Novo_Jogo(); }
                    else if(fase_limpa){
                        Audio_Stop();
                        if(fase>=N_FASES) Novo_Jogo(); else Nova_Fase(fase+1);
                    }
                    else if(!pausado){
                        int cx=MX+(int)p_x+TILE/2;
                        int cy=MY+(int)p_y+TILE/2;
                        int ddx=rx-cx, ddy=ry-cy;
                        if(iabs_(ddx)>iabs_(ddy)) Pedir_Direcao(ddx>0?1:-1,0);
                        else                      Pedir_Direcao(0,ddy>0?1:-1);
                    }
                }
                events_process_mouse(rx,ry,1,0);
                GUI_ProcessMouseClick(&MyApp,rx,ry);
            }
        } else {
            if(click_quiet<3) click_quiet++;
        }

        if(click_quiet>=3&&mouse_down){
            events_process_mouse(ultimo_x,ultimo_y,0,0);
            GUI_MouseRelease(&MyApp);
            mouse_down=0;
        }

        Update_Game();
        Flush_Grafico_Janela();
        sys_sleep(focado?16:32);
    }

    sys_exit();
    return 0;
}
