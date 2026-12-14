/* ============================================================================
   TETRIS LBF v2.4
   
   ---------------------------------------------------------------------------
   NOVIDADES v2.4
   
   [1] INPUT POR ESTADO FISICO. sys_key_state() uma vez por frame.
       O DAS/ARR passa a depender do estado real da tecla, nao de
       holds de 8 frames que decaiam se o caractere falhasse.
   
   [2] TEMPO CORRECTO. get_system_ticks() conta ticks do PIT, nao ms.
       A 100 Hz cada tick vale 10 ms; a 1000 Hz vale 1 ms. O codigo
       assumia dt=16 ms fixo, o que fazia o DAS de "170 ms" durar
       ~270 ms reais. Agora convertemos pela frequencia real.
   
   [3] T-SPIN DETECTADO ANTES DE TRAVAR. O teste olhava a arena ja com
       a peca colocada, podendo contar os proprios blocos como cantos.
       Agora avalia com a peca ainda fora.
   
   [4] LOCK RESET COM REAVALIACAO. Apos girar ou mover, verificamos se
       a peca continua apoiada. Se saiu do chao, o timer zera sem
       gastar um dos 15 resets.
   
   [5] ESTATISTICAS POR PECA. Contador das 7 pecas, visivel no painel.
   
   [6] BARRA DE VELOCIDADE. Indicador visual do nivel alem do numero.
   
   ---------------------------------------------------------------------------
   MANTIDO — o que ja era bom
   - Rotacao SRS com wall kick (tabelas normal e I)
   - Fila de 4 + HOLD, ghost piece, hard/soft drop
   - Bag de 7 embaralhada
   - Lock delay 500 ms, DAS 170 ms / ARR 40 ms
   - Combo, T-spin, Tetris, animacao de limpeza
   - Mixer de audio em software, so eventos
   
   CONTROLES
     A/D ou setas    mover (segurar = DAS/ARR)
     W / seta cima   girar horario
     Q               girar anti-horario
     S / seta baixo  soft drop
     ESPACO          hard drop / iniciar
     C               hold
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

#define APP_TITLE   "Tetris LBF v2.4"

#define WIN_W       900
#define WIN_H       680

#define GX          20
#define GY          60
#define GW          640
#define GH          560

#define PX          (GX + GW + 20)
#define PY          GY
#define PW          (WIN_W - PX - 20)

#define TILE        26
#define COLS        10
#define ROWS        20
#define AW          (COLS * TILE)
#define AH          (ROWS * TILE)
#define AX          (GX + (GW - AW)/2)
#define AY          (GY + (GH - AH)/2)

#define HOLD_X      (GX + 24)
#define HOLD_Y      (GY + 60)
#define NEXT_X      (AX + AW + 30)
#define NEXT_Y      (GY + 60)

#define N_FILA      4
#define MAX_PARTS   160
#define HS_FILE     "TETRIS.DAT"

#define M_PI_F      3.14159265358979f

/* tempos em milissegundos reais */
#define DAS_MS      170
#define ARR_MS      40
#define LOCK_MS     500
#define LOCK_MAX_RESETS 15

int my_app_slot = -1;
TGUIEnvironment MyApp;

/* ============================================================================
   [2] PROTOTIPOS
============================================================================ */

static inline int Cel_Peca(int tipo,int rot,int x,int y);
static uint32_t Shade(uint32_t c,int d);
static void Borda(int x,int y,int w,int h,uint32_t cor);
static void Draw_Bloco(int px,int py,int sz,uint32_t cor,bool ghost);
static void Draw_Mini_Cor(int ox,int oy,int tipo,int sz,uint32_t cor);
static void Draw_Mini(int ox,int oy,int tipo,int sz);
static void Msg(const char* m);
static void Tocar(int id,int prio);
static void Nascer_Peca(void);
static void Travar_Peca(void);
static void Calc_Ghost(void);
static bool Pos_Valida(int tipo,int rot,int px,int py);
static void Novo_Jogo(void);
static void Salvar_Hiscore(void);

/* ============================================================================
   [3] PECAS
============================================================================ */

static const uint8_t g_peca[7][4][16] = {
    /* 0: I */
    {
        {0,0,0,0, 1,1,1,1, 0,0,0,0, 0,0,0,0},
        {0,0,1,0, 0,0,1,0, 0,0,1,0, 0,0,1,0},
        {0,0,0,0, 0,0,0,0, 1,1,1,1, 0,0,0,0},
        {0,1,0,0, 0,1,0,0, 0,1,0,0, 0,1,0,0}
    },
    /* 1: O */
    {
        {0,1,1,0, 0,1,1,0, 0,0,0,0, 0,0,0,0},
        {0,1,1,0, 0,1,1,0, 0,0,0,0, 0,0,0,0},
        {0,1,1,0, 0,1,1,0, 0,0,0,0, 0,0,0,0},
        {0,1,1,0, 0,1,1,0, 0,0,0,0, 0,0,0,0}
    },
    /* 2: T */
    {
        {0,1,0,0, 1,1,1,0, 0,0,0,0, 0,0,0,0},
        {0,1,0,0, 0,1,1,0, 0,1,0,0, 0,0,0,0},
        {0,0,0,0, 1,1,1,0, 0,1,0,0, 0,0,0,0},
        {0,1,0,0, 1,1,0,0, 0,1,0,0, 0,0,0,0}
    },
    /* 3: S */
    {
        {0,1,1,0, 1,1,0,0, 0,0,0,0, 0,0,0,0},
        {0,1,0,0, 0,1,1,0, 0,0,1,0, 0,0,0,0},
        {0,0,0,0, 0,1,1,0, 1,1,0,0, 0,0,0,0},
        {1,0,0,0, 1,1,0,0, 0,1,0,0, 0,0,0,0}
    },
    /* 4: Z */
    {
        {1,1,0,0, 0,1,1,0, 0,0,0,0, 0,0,0,0},
        {0,0,1,0, 0,1,1,0, 0,1,0,0, 0,0,0,0},
        {0,0,0,0, 1,1,0,0, 0,1,1,0, 0,0,0,0},
        {0,1,0,0, 1,1,0,0, 1,0,0,0, 0,0,0,0}
    },
    /* 5: J */
    {
        {1,0,0,0, 1,1,1,0, 0,0,0,0, 0,0,0,0},
        {0,1,1,0, 0,1,0,0, 0,1,0,0, 0,0,0,0},
        {0,0,0,0, 1,1,1,0, 0,0,1,0, 0,0,0,0},
        {0,1,0,0, 0,1,0,0, 1,1,0,0, 0,0,0,0}
    },
    /* 6: L */
    {
        {0,0,1,0, 1,1,1,0, 0,0,0,0, 0,0,0,0},
        {0,1,0,0, 0,1,0,0, 0,1,1,0, 0,0,0,0},
        {0,0,0,0, 1,1,1,0, 1,0,0,0, 0,0,0,0},
        {1,1,0,0, 0,1,0,0, 0,1,0,0, 0,0,0,0}
    }
};

static const uint32_t cor_peca[7] = {
    0x30D0E0, 0xE0D040, 0xB060E0, 0x50D060,
    0xE05050, 0x5080E0, 0xE09040
};
static const char* nome_peca[7] = { "I","O","T","S","Z","J","L" };

static const int g_kick_normal[4][5][2] = {
    {{0,0},{-1,0},{-1,-1},{0,2},{-1,2}},
    {{0,0},{1,0},{1,1},{0,-2},{1,-2}},
    {{0,0},{1,0},{1,-1},{0,2},{1,2}},
    {{0,0},{-1,0},{-1,1},{0,-2},{-1,-2}}
};
static const int g_kick_I[4][5][2] = {
    {{0,0},{-2,0},{1,0},{-2,1},{1,-2}},
    {{0,0},{-1,0},{2,0},{-1,-2},{2,1}},
    {{0,0},{2,0},{-1,0},{2,-1},{-1,2}},
    {{0,0},{1,0},{-2,0},{1,2},{-2,-1}}
};

/* ============================================================================
   [4] ESTADO
============================================================================ */

static int  g_arena[ROWS][COLS];
static int  g_tipo, g_rot, g_px, g_py;
static int  g_fila[N_FILA];
static int  g_bag[7], g_bag_n;
static int  g_hold;
static bool g_hold_usado;
static int  g_ghost_y;

static int score, linhas, nivel, hiscore;
static int combo, combo_max;
static int tetris_count, tspin_count, pecas_total;
static int pecas_por_tipo[7];        /* [5] estatistica por peca */

static int acum_ms, queda_ms;
static int lock_timer, lock_resets;
static bool no_chao;
static bool ultimo_foi_giro;         /* [3] para o T-spin */

static int das_timer, das_dir, arr_timer;
static bool soft_drop;

static int tick, msg_timer, shake, flash;
static char msg[64];

static bool limpando;
static int  limpa_timer;
static int  limpa_linhas[4];
static int  limpa_n;

static bool pausado=false, mudo=false;
static bool game_over=false, esperando=true;

typedef struct { float x,y,dx,dy; int vida; uint32_t cor; } Particula;
static Particula g_parts[MAX_PARTS];

/* [2] conversao de ticks para ms */
static int g_hz = 100;               /* detectado no arranque */
static uint64_t g_tick_anterior = 0;
static int g_dt_acum_us = 0;         /* acumulador em microssegundos */

static uint32_t rng_state = 0xC0FFEE11u;

/* ============================================================================
   [5] HELPERS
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

static uint32_t Shade(uint32_t c,int d){
    int r=(int)((c>>16)&0xFF)+d;
    int g=(int)((c>>8)&0xFF)+d;
    int b=(int)(c&0xFF)+d;
    if(r<0)r=0; if(r>255)r=255;
    if(g<0)g=0; if(g>255)g=255;
    if(b<0)b=0; if(b>255)b=255;
    return ((uint32_t)r<<16)|((uint32_t)g<<8)|(uint32_t)b;
}

static void Spawn_Parts(float cx,float cy,uint32_t cor,int n){
    for(int k=0;k<n;k++)
        for(int i=0;i<MAX_PARTS;i++){
            if(g_parts[i].vida>0) continue;
            g_parts[i].x=cx; g_parts[i].y=cy;
            float ang=frand()*2.0f*M_PI_F;
            float spd=1.0f+frand()*3.5f;
            g_parts[i].dx=mcos(ang)*spd;
            g_parts[i].dy=msin(ang)*spd-1.0f;
            g_parts[i].vida=12+rand_int(14);
            g_parts[i].cor=cor;
            break;
        }
}

/* ---------------------------------------------------------------------------
   [2] DETECCAO DA FREQUENCIA DO PIT
   
   Sem SYS_TIMER_STATS nesta base, inferimos por amostragem: medimos
   quantos ticks passam num sys_sleep conhecido. Se 100 ms de sleep
   dao ~10 ticks, e 100 Hz; se dao ~100, e 1000 Hz.
--------------------------------------------------------------------------- */
static void Detectar_Hz(void){
    uint64_t t0=get_system_ticks();
    sys_sleep(100);
    uint64_t t1=get_system_ticks();
    uint64_t d=t1-t0;
    if(d>=50)      g_hz=1000;
    else if(d>=5)  g_hz=100;
    else           g_hz=100;   /* fallback conservador */
}

/* Devolve o delta em milissegundos desde a ultima chamada, com
   acumulador sub-milissegundo para nao perder fraccoes. */
static int Delta_Ms(void){
    uint64_t agora=get_system_ticks();
    uint64_t d=agora-g_tick_anterior;
    g_tick_anterior=agora;

    /* microssegundos: d * 1e6 / hz */
    g_dt_acum_us += (int)((d*1000000ULL)/(uint64_t)g_hz);
    int ms=g_dt_acum_us/1000;
    g_dt_acum_us%=1000;
    if(ms>100) ms=100;          /* clamp para saltos grandes */
    return ms;
}

/* ============================================================================
   [6] AUDIO — MIXER EM SOFTWARE, SOMENTE EVENTOS
============================================================================ */

#define MIX_FRAMES  24000
#define MIX_TICKS   30
#define SFX_MAX     15000
#define EV_SLOTS    4

enum {
    S_MOVE=0,S_ROT,S_LOCK,S_HARD,S_LINE1,S_LINE2,S_LINE3,S_TETRIS,
    S_TSPIN,S_LEVEL,S_HOLD,S_GAMEOVER,S_COMBO,S_INICIO,
    N_SFX
};

static int16_t sfx[N_SFX][SFX_MAX] __attribute__((aligned(4096)));
static uint32_t sfx_frames[N_SFX];
static int16_t g_mix[MIX_FRAMES*2] __attribute__((aligned(4096)));

typedef struct { int id; uint32_t pos; int prio; } EvSlot;
static EvSlot ev[EV_SLOTS];
static int ev_cool = 0;
static int  mix_tick_count = MIX_TICKS;
static bool audio_rodando = false;

static void Gerar_SFX(void){
    const float sr=48000.0f;
    for(int s=0;s<N_SFX;s++){
        int n;
        switch(s){
            case S_MOVE: case S_ROT: case S_LOCK: case S_HARD: case S_HOLD:
                n=6500; break;
            case S_LINE1: case S_LINE2: case S_LINE3:
            case S_TSPIN: case S_LEVEL: case S_COMBO:
                n=9000; break;
            default: n=15000; break;
        }
        sfx_frames[s]=(uint32_t)n;

        float acc=0.0f;
        for(int i=0;i<n;i++){
            float t=(float)i/(float)n;
            float env=1.0f-t;
            float freq,val;
            switch(s){
                case S_MOVE:
                    freq=760.0f-260.0f*t;
                    val=msin(acc)*8000.0f*env*env; break;
                case S_ROT:
                    freq=980.0f+320.0f*t;
                    val=(msin(acc)*0.7f+msin(acc*2.0f)*0.3f)*9000.0f*env*env; break;
                case S_LOCK:
                    freq=280.0f-140.0f*t;
                    val=(msin(acc)*0.8f+(frand()-0.5f)*0.2f)*13000.0f*env*env; break;
                case S_HARD:
                    freq=180.0f+90.0f*t;
                    val=(msin(acc)*0.6f+(frand()-0.5f)*0.4f)*15000.0f*env*env; break;
                case S_LINE1:
                    freq=520.0f+520.0f*t;
                    val=(msin(acc)*0.7f+msin(acc*1.5f)*0.3f)*14000.0f*env; break;
                case S_LINE2:{
                    int d=(int)(t*2.0f);
                    float m[]={1.0f,1.33f};
                    freq=560.0f*m[d>1?1:d];
                    float loc=(t*2.0f)-(float)d;
                    val=(msin(acc)*0.7f+msin(acc*2.0f)*0.3f)*15000.0f*(1.0f-loc*0.35f);
                    break;}
                case S_LINE3:{
                    int d=(int)(t*3.0f);
                    float m[]={1.0f,1.25f,1.5f};
                    freq=600.0f*m[d>2?2:d];
                    float loc=(t*3.0f)-(float)d;
                    val=(msin(acc)*0.7f+msin(acc*2.0f)*0.3f)*15000.0f*(1.0f-loc*0.3f);
                    break;}
                case S_TETRIS:{
                    int d=(int)(t*5.0f);
                    float m[]={1.0f,1.25f,1.5f,2.0f,2.5f};
                    freq=620.0f*m[d>4?4:d];
                    float loc=(t*5.0f)-(float)d;
                    val=(msin(acc)*0.6f+msin(acc*1.5f)*0.3f+msin(acc*3.0f)*0.1f)
                        *16000.0f*(1.0f-loc*0.3f);
                    break;}
                case S_TSPIN:
                    freq=900.0f+700.0f*msin(t*26.0f);
                    val=(msin(acc)*0.6f+msin(acc*2.5f)*0.4f)*15000.0f*env; break;
                case S_LEVEL:{
                    int d=(int)(t*6.0f);
                    float m[]={1.0f,1.25f,1.5f,2.0f,2.5f,3.0f};
                    freq=440.0f*m[d>5?5:d];
                    float loc=(t*6.0f)-(float)d;
                    val=msin(acc)*16000.0f*(1.0f-loc*0.4f);
                    break;}
                case S_HOLD:
                    freq=640.0f-200.0f*t;
                    val=(msin(acc)*0.7f+msin(acc*1.5f)*0.3f)*10000.0f*env; break;
                case S_GAMEOVER:{
                    int d=(int)(t*4.0f);
                    float m[]={1.0f,0.8f,0.63f,0.5f};
                    freq=400.0f*m[d>3?3:d];
                    float loc=(t*4.0f)-(float)d;
                    val=(msin(acc)*0.7f+msin(acc*0.5f)*0.3f)*16000.0f*(1.0f-loc*0.4f);
                    break;}
                case S_COMBO:
                    freq=800.0f+400.0f*msin(t*24.0f);
                    val=(msin(acc)*0.6f+msin(acc*1.5f)*0.4f)*13000.0f*env; break;
                default:{
                    int d=(int)(t*3.0f);
                    float m[]={1.0f,1.5f,2.0f};
                    freq=440.0f*m[d>2?2:d];
                    float loc=(t*3.0f)-(float)d;
                    val=msin(acc)*14000.0f*(1.0f-loc*0.5f);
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
    bool tem_evento=false;
    for(int s=0;s<EV_SLOTS;s++)
        if(ev[s].id>=0){ tem_evento=true; break; }

    if(!tem_evento){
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
   [7] HIGH SCORE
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
   [8] LOGICA
============================================================================ */

static inline int Cel_Peca(int tipo,int rot,int x,int y){
    if(tipo<0||tipo>6||rot<0||rot>3||x<0||x>3||y<0||y>3) return 0;
    return g_peca[tipo][rot][y*4+x];
}

static bool Pos_Valida(int tipo,int rot,int px,int py){
    for(int y=0;y<4;y++)
        for(int x=0;x<4;x++){
            if(!Cel_Peca(tipo,rot,x,y)) continue;
            int ax=px+x, ay=py+y;
            if(ax<0||ax>=COLS||ay>=ROWS) return false;
            if(ay>=0 && g_arena[ay][ax]) return false;
        }
    return true;
}

static void Calc_Ghost(void){
    int gy=g_py;
    while(Pos_Valida(g_tipo,g_rot,g_px,gy+1)) gy++;
    g_ghost_y=gy;
}

static int Proxima_Bag(void){
    if(g_bag_n<=0){
        for(int i=0;i<7;i++) g_bag[i]=i;
        for(int i=6;i>0;i--){
            int j=rand_int(i+1);
            int t=g_bag[i]; g_bag[i]=g_bag[j]; g_bag[j]=t;
        }
        g_bag_n=7;
    }
    return g_bag[--g_bag_n];
}

static void Nascer_Peca(void){
    g_tipo=g_fila[0];
    for(int i=0;i<N_FILA-1;i++) g_fila[i]=g_fila[i+1];
    g_fila[N_FILA-1]=Proxima_Bag();

    g_rot=0; g_px=3; g_py=-1;
    g_hold_usado=false;
    lock_timer=0; lock_resets=0; no_chao=false;
    acum_ms=0;
    ultimo_foi_giro=false;
    pecas_total++;
    if(g_tipo>=0&&g_tipo<7) pecas_por_tipo[g_tipo]++;

    if(!Pos_Valida(g_tipo,g_rot,g_px,g_py)){
        game_over=true;
        Tocar(S_GAMEOVER,2);
        shake=16;
        if(score>hiscore){ hiscore=score; Salvar_Hiscore(); Msg("NOVO RECORDE!"); }
        return;
    }
    Calc_Ghost();
}

/* [4] reavalia o apoio e gere o reset do lock */
static void Reavaliar_Apoio(bool foi_accao){
    bool apoiado = !Pos_Valida(g_tipo,g_rot,g_px,g_py+1);
    if(!apoiado){
        no_chao=false;
        lock_timer=0;
        return;
    }
    no_chao=true;
    if(foi_accao && lock_resets<LOCK_MAX_RESETS){
        lock_timer=0;
        lock_resets++;
    }
}

static bool Girar(int delta){
    int novo=(g_rot+delta+4)%4;
    const int (*tab)[5][2]=(g_tipo==0)?g_kick_I:g_kick_normal;
    int base=(delta>0)?g_rot:novo;
    for(int k=0;k<5;k++){
        int dx=tab[base][k][0], dy=tab[base][k][1];
        if(delta<0){ dx=-dx; dy=-dy; }
        if(Pos_Valida(g_tipo,novo,g_px+dx,g_py+dy)){
            g_rot=novo; g_px+=dx; g_py+=dy;
            Calc_Ghost();
            Tocar(S_ROT,0);
            ultimo_foi_giro=true;
            Reavaliar_Apoio(true);
            return true;
        }
    }
    return false;
}

static bool Mover(int dx){
    if(!Pos_Valida(g_tipo,g_rot,g_px+dx,g_py)) return false;
    g_px+=dx;
    Calc_Ghost();
    Tocar(S_MOVE,0);
    ultimo_foi_giro=false;
    Reavaliar_Apoio(true);
    return true;
}

static bool Descer(void){
    if(!Pos_Valida(g_tipo,g_rot,g_px,g_py+1)) return false;
    g_py++;
    ultimo_foi_giro=false;
    return true;
}

/* [3] T-spin avaliado ANTES de colocar a peca na arena */
static bool Eh_TSpin(void){
    if(g_tipo!=2) return false;
    if(!ultimo_foi_giro) return false;
    int cx=g_px+1, cy=g_py+1, cantos=0;
    int dx[]={-1,1,-1,1}, dy[]={-1,-1,1,1};
    for(int i=0;i<4;i++){
        int ax=cx+dx[i], ay=cy+dy[i];
        if(ax<0||ax>=COLS||ay>=ROWS){ cantos++; continue; }
        if(ay>=0 && g_arena[ay][ax]) cantos++;
    }
    return cantos>=3;
}

static void Travar_Peca(void){
    bool tspin=Eh_TSpin();

    for(int y=0;y<4;y++)
        for(int x=0;x<4;x++){
            if(!Cel_Peca(g_tipo,g_rot,x,y)) continue;
            int ax=g_px+x, ay=g_py+y;
            if(ax>=0&&ax<COLS&&ay>=0&&ay<ROWS) g_arena[ay][ax]=g_tipo+1;
        }

    Tocar(S_LOCK,0);

    limpa_n=0;
    for(int y=0;y<ROWS;y++){
        bool cheia=true;
        for(int x=0;x<COLS;x++) if(!g_arena[y][x]){ cheia=false; break; }
        if(cheia&&limpa_n<4) limpa_linhas[limpa_n++]=y;
    }

    if(limpa_n>0){
        limpando=true; limpa_timer=18; flash=6;
        if(limpa_n==4){ shake=10; tetris_count++; }
        if(tspin) tspin_count++;

        int base_pts;
        if(tspin){
            switch(limpa_n){
                case 1: base_pts=800; break;
                case 2: base_pts=1200; break;
                default: base_pts=1600; break;
            }
            Tocar(S_TSPIN,2); Msg("T-SPIN!");
        } else {
            switch(limpa_n){
                case 1: base_pts=100; Tocar(S_LINE1,1); break;
                case 2: base_pts=300; Tocar(S_LINE2,1); break;
                case 3: base_pts=500; Tocar(S_LINE3,1); break;
                default: base_pts=800; Tocar(S_TETRIS,2); Msg("TETRIS!"); break;
            }
        }

        combo++;
        if(combo>combo_max) combo_max=combo;
        int bonus=(combo>1)?(50*(combo-1)*nivel):0;
        if(combo>1&&limpa_n<4) Tocar(S_COMBO,1);

        score += base_pts*nivel + bonus;
        linhas += limpa_n;

        int nn=linhas/10+1;
        if(nn>nivel){
            nivel=nn;
            Tocar(S_LEVEL,2); Msg("NIVEL SUBIU!");
            queda_ms=800-(nivel-1)*70;
            if(queda_ms<70) queda_ms=70;
        }

        for(int k=0;k<limpa_n;k++){
            int ly=limpa_linhas[k];
            for(int x=0;x<COLS;x++){
                int t=g_arena[ly][x];
                uint32_t pc=(t>0)?cor_peca[t-1]:0xFFFFFF;
                Spawn_Parts(AX+x*TILE+TILE*0.5f, AY+ly*TILE+TILE*0.5f, pc, 2);
            }
        }
        if(score>hiscore){ hiscore=score; Salvar_Hiscore(); }
    } else {
        combo=0;
        Nascer_Peca();
    }
}

static void Colapsar_Linhas(void){
    for(int k=limpa_n-1;k>=0;k--){
        int ly=limpa_linhas[k];
        for(int y=ly;y>0;y--)
            for(int x=0;x<COLS;x++) g_arena[y][x]=g_arena[y-1][x];
        for(int x=0;x<COLS;x++) g_arena[0][x]=0;
    }
    limpando=false; limpa_n=0;
    Nascer_Peca();
}

static void Hard_Drop(void){
    int dist=0;
    while(Pos_Valida(g_tipo,g_rot,g_px,g_py+1)){ g_py++; dist++; }
    score += dist*2;
    Tocar(S_HARD,1);
    shake=4;
    ultimo_foi_giro=false;      /* hard drop anula T-spin */
    for(int x=0;x<4;x++)
        for(int y=3;y>=0;y--)
            if(Cel_Peca(g_tipo,g_rot,x,y)){
                Spawn_Parts(AX+(g_px+x)*TILE+TILE*0.5f,
                            AY+(g_py+y)*TILE+TILE, cor_peca[g_tipo], 2);
                break;
            }
    Travar_Peca();
}

static void Fazer_Hold(void){
    if(g_hold_usado) return;
    Tocar(S_HOLD,1);
    if(g_hold<0){
        g_hold=g_tipo;
        Nascer_Peca();
    } else {
        int t=g_hold;
        g_hold=g_tipo;
        g_tipo=t;
        g_rot=0; g_px=3; g_py=-1;
        lock_timer=0; lock_resets=0; no_chao=false; acum_ms=0;
        ultimo_foi_giro=false;
        if(!Pos_Valida(g_tipo,g_rot,g_px,g_py)){
            game_over=true;
            Tocar(S_GAMEOVER,2);
            if(score>hiscore){ hiscore=score; Salvar_Hiscore(); }
            return;
        }
        Calc_Ghost();
    }
    g_hold_usado=true;
    Msg("HOLD");
}

static void Novo_Jogo(void){
    for(int y=0;y<ROWS;y++)
        for(int x=0;x<COLS;x++) g_arena[y][x]=0;

    score=0; linhas=0; nivel=1; combo=0; combo_max=0;
    tetris_count=0; tspin_count=0; pecas_total=0;
    for(int i=0;i<7;i++) pecas_por_tipo[i]=0;
    queda_ms=800; acum_ms=0;
    lock_timer=0; lock_resets=0; no_chao=false;
    ultimo_foi_giro=false;
    das_timer=0; das_dir=0; arr_timer=0; soft_drop=false;
    g_hold=-1; g_hold_usado=false; g_bag_n=0;
    limpando=false; limpa_n=0; limpa_timer=0;
    game_over=false; pausado=false;
    shake=0; flash=0; msg_timer=0;
    for(int i=0;i<MAX_PARTS;i++) g_parts[i].vida=0;

    for(int i=0;i<N_FILA;i++) g_fila[i]=Proxima_Bag();
    Nascer_Peca();
    esperando=true;
    Msg("ESPACO PARA COMECAR");
}

/* ============================================================================
   [9] UPDATE
============================================================================ */

static void Update_Parts(void){
    for(int i=0;i<MAX_PARTS;i++){
        Particula* p=&g_parts[i];
        if(p->vida<=0) continue;
        p->x+=p->dx; p->y+=p->dy;
        p->dy+=0.20f; p->dx*=0.98f;
        p->vida--;
    }
}

static void Update_Game(int dt){
    tick++;
    Audio_Tick();
    if(msg_timer>0) msg_timer--;
    if(shake>0) shake--;
    if(flash>0) flash--;
    Update_Parts();

    if(game_over||esperando||pausado) return;

    if(limpando){
        limpa_timer--;
        if(limpa_timer<=0) Colapsar_Linhas();
        return;
    }

    /* [1] DAS/ARR pelo estado real da tecla, gerido no main */
    if(das_dir!=0){
        das_timer+=dt;
        if(das_timer>=DAS_MS){
            arr_timer+=dt;
            while(arr_timer>=ARR_MS){ arr_timer-=ARR_MS; Mover(das_dir); }
        }
    }

    int eff=queda_ms;
    if(soft_drop){ eff=queda_ms/12; if(eff<25) eff=25; }

    acum_ms+=dt;
    while(acum_ms>=eff){
        acum_ms-=eff;
        if(Descer()){
            if(soft_drop) score+=1;
            no_chao=false; lock_timer=0;
        } else { no_chao=true; break; }
    }

    if(!Pos_Valida(g_tipo,g_rot,g_px,g_py+1)){
        no_chao=true;
        lock_timer+=dt;
        if(lock_timer>=LOCK_MS) Travar_Peca();
    } else { no_chao=false; lock_timer=0; }
}

/* ============================================================================
   [10] RENDER
============================================================================ */

static void Borda(int x,int y,int w,int h,uint32_t cor){
    if(w<=0||h<=0) return;
    graphics_fill_rect(x,y,w,1,cor);
    graphics_fill_rect(x,y+h-1,w,1,cor);
    graphics_fill_rect(x,y,1,h,cor);
    graphics_fill_rect(x+w-1,y,1,h,cor);
}

static void Draw_Bloco(int px,int py,int sz,uint32_t cor,bool ghost){
    if(sz<6) return;
    if(ghost){
        Borda(px+2,py+2,sz-4,sz-4,Shade(cor,-40));
        return;
    }
    graphics_fill_rect(px+1,py+1,sz-2,sz-2,cor);
    graphics_fill_rect(px+1,py+1,sz-2,3,Shade(cor,60));
    graphics_fill_rect(px+1,py+1,3,sz-2,Shade(cor,35));
    graphics_fill_rect(px+1,py+sz-4,sz-2,3,Shade(cor,-60));
    graphics_fill_rect(px+sz-4,py+1,3,sz-2,Shade(cor,-35));
    if(sz>12) graphics_fill_rect(px+5,py+5,sz-10,2,Shade(cor,25));
}

static void Draw_Mini_Cor(int ox,int oy,int tipo,int sz,uint32_t cor){
    if(tipo<0||tipo>6) return;
    int minx=4,maxx=-1,miny=4,maxy=-1;
    for(int y=0;y<4;y++)
        for(int x=0;x<4;x++)
            if(Cel_Peca(tipo,0,x,y)){
                if(x<minx)minx=x;
                if(x>maxx)maxx=x;
                if(y<miny)miny=y;
                if(y>maxy)maxy=y;
            }
    if(maxx<0) return;
    int w=(maxx-minx+1)*sz, h=(maxy-miny+1)*sz;
    int bx=ox+(4*sz-w)/2-minx*sz;
    int by=oy+(4*sz-h)/2-miny*sz;
    for(int y=0;y<4;y++)
        for(int x=0;x<4;x++)
            if(Cel_Peca(tipo,0,x,y))
                Draw_Bloco(bx+x*sz,by+y*sz,sz,cor,false);
}

static void Draw_Mini(int ox,int oy,int tipo,int sz){
    if(tipo<0||tipo>6) return;
    Draw_Mini_Cor(ox,oy,tipo,sz,cor_peca[tipo]);
}

static void Render_Painel(void){
    graphics_fill_rect(PX,PY,PW,GH,0x101828);
    Borda(PX,PY,PW,GH,0x405070);

    int y=PY+10;
    char b[80];

    sys_draw_string(PX+12,y,"TETRIS",0x30D0E0,1); y+=13;
    sys_draw_string(PX+12,y,"LBF v2.4",0x607090,1); y+=18;

    sys_draw_string(PX+12,y,"PONTOS",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),score);
    sys_draw_string(PX+12,y,b,0xFFFFFF,1); y+=15;

    sys_draw_string(PX+12,y,"RECORDE",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),hiscore);
    sys_draw_string(PX+12,y,b,0xFFD700,1); y+=16;

    sys_draw_string(PX+12,y,"NIVEL",0x8090A0,1);
    b[0]='\0'; num_cat(b,sizeof(b),nivel);
    sys_draw_string(PX+70,y,b,0xFF9040,1);
    sys_draw_string(PX+100,y,"LINHAS",0x8090A0,1);
    b[0]='\0'; num_cat(b,sizeof(b),linhas);
    sys_draw_string(PX+160,y,b,0x50D060,1);
    y+=13;

    /* progresso ate ao proximo nivel */
    graphics_fill_rect(PX+12,y,PW-24,5,0x203040);
    graphics_fill_rect(PX+12,y,(PW-24)*(linhas%10)/10,5,0x50D060);
    y+=11;

    /* [6] barra de velocidade: quanto menor o queda_ms, mais cheio */
    sys_draw_string(PX+12,y,"VELOCIDADE",0x8090A0,1); y+=11;
    graphics_fill_rect(PX+12,y,PW-24,5,0x203040);
    {
        int frac=(800-queda_ms)*100/730;
        if(frac<0)frac=0; if(frac>100)frac=100;
        uint32_t cv=(frac>75)?0xE05050:((frac>45)?0xFF9040:0x50D060);
        graphics_fill_rect(PX+12,y,(PW-24)*frac/100,5,cv);
    }
    y+=13;

    sys_draw_string(PX+12,y,"COMBO",0x8090A0,1);
    b[0]='\0'; num_cat(b,sizeof(b),combo);
    sys_draw_string(PX+70,y,b,combo>1?0xFF8000:0xC0C0C0,1);
    y+=16;

    sys_draw_string(PX+12,y,"ESTATISTICAS",0x8090A0,1); y+=12;
    b[0]='\0'; s_copy(b,sizeof(b),"TETRIS "); num_cat(b,sizeof(b),tetris_count);
    sys_draw_string(PX+12,y,b,0x30D0E0,1);
    b[0]='\0'; s_copy(b,sizeof(b),"T-SPIN "); num_cat(b,sizeof(b),tspin_count);
    sys_draw_string(PX+100,y,b,0xB060E0,1);
    y+=12;
    b[0]='\0'; s_copy(b,sizeof(b),"COMBO MAX "); num_cat(b,sizeof(b),combo_max);
    sys_draw_string(PX+12,y,b,0xFF8000,1);
    b[0]='\0'; s_copy(b,sizeof(b),"PECAS "); num_cat(b,sizeof(b),pecas_total);
    sys_draw_string(PX+120,y,b,0x90A0B0,1);
    y+=16;

    /* [5] contagem por peca, em duas colunas compactas */
    sys_draw_string(PX+12,y,"PECAS POR TIPO",0x8090A0,1); y+=12;
    for(int i=0;i<7;i++){
        int col=i%2, lin=i/2;
        int bx=PX+12+col*94, by=y+lin*11;
        graphics_fill_rect(bx,by+1,7,7,cor_peca[i]);
        sys_draw_string(bx+10,by,nome_peca[i],0x90A0B0,1);
        b[0]='\0'; num_cat(b,sizeof(b),pecas_por_tipo[i]);
        sys_draw_string(bx+24,by,b,0x708090,1);
    }
    y+=4*11+10;

    sys_draw_string(PX+12,y,"CONTROLES",0x8090A0,1); y+=12;
    sys_draw_string(PX+12,y,"A/D mover  W/Q girar",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"S descer   ESP hard",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"C hold     ESC pause",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"M som      R restart",0x607080,1); y+=14;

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
        uint32_t c=0x040810 + (uint32_t)(i*2)*0x010102;
        graphics_fill_rect(GX, GY+i*(GH/8), GW, GH/8, c);
    }

    for(int i=0;i<8;i++){
        int fh=AH/8;
        int fy=AY+i*fh;
        if(i==7) fh=AH-7*(AH/8);
        graphics_fill_rect(AX,fy,AW,fh,0x080C18);
    }
    for(int x=0;x<=COLS;x++)
        graphics_fill_rect(AX+x*TILE,AY,1,AH,0x141C30);
    for(int y=0;y<=ROWS;y++)
        graphics_fill_rect(AX,AY+y*TILE,AW,1,0x141C30);

    for(int y=0;y<ROWS;y++){
        bool na_limpa=false;
        for(int k=0;k<limpa_n;k++) if(limpa_linhas[k]==y) na_limpa=true;
        for(int x=0;x<COLS;x++){
            int t=g_arena[y][x];
            if(!t) continue;
            uint32_t cor=cor_peca[t-1];
            if(na_limpa) cor=((limpa_timer/3)%2==0)?0xFFFFFF:Shade(cor,60);
            Draw_Bloco(AX+x*TILE+sx,AY+y*TILE+sy,TILE,cor,false);
        }
    }

    if(!game_over&&!limpando&&!esperando){
        uint32_t cp=cor_peca[g_tipo];
        for(int y=0;y<4;y++)
            for(int x=0;x<4;x++){
                if(!Cel_Peca(g_tipo,g_rot,x,y)) continue;
                int ay=g_ghost_y+y;
                if(ay<0||ay>=ROWS) continue;
                Draw_Bloco(AX+(g_px+x)*TILE+sx,AY+ay*TILE+sy,TILE,cp,true);
            }
        for(int y=0;y<4;y++)
            for(int x=0;x<4;x++){
                if(!Cel_Peca(g_tipo,g_rot,x,y)) continue;
                int ay=g_py+y;
                if(ay<0||ay>=ROWS) continue;
                uint32_t c=cp;
                if(no_chao&&lock_timer>250&&(tick/4)%2==0) c=Shade(cp,50);
                Draw_Bloco(AX+(g_px+x)*TILE+sx,AY+ay*TILE+sy,TILE,c,false);
            }
    }

    for(int i=0;i<MAX_PARTS;i++){
        Particula* p=&g_parts[i];
        if(p->vida<=0) continue;
        int sz=p->vida>10?3:2;
        graphics_fill_rect((int)p->x+sx,(int)p->y+sy,sz,sz,p->cor);
    }

    if(flash>0){
        uint32_t fc=(flash%2)?0xFFFFFF:0x80C0FF;
        Borda(AX,AY,AW,AH,fc);
    }

    Borda(AX-2,AY-2,AW+4,AH+4,0x405878);
    Borda(GX-2,GY-2,GW+4,GH+4,0x506890);
    Borda(GX-1,GY-1,GW+2,GH+2,0x283848);

    sys_draw_string(HOLD_X,HOLD_Y-18,"HOLD  (C)",0x8090A0,1);
    graphics_fill_rect(HOLD_X,HOLD_Y,4*20,4*20,0x0A1018);
    Borda(HOLD_X,HOLD_Y,4*20,4*20,g_hold_usado?0x404050:0x506890);
    if(g_hold>=0){
        uint32_t hc=g_hold_usado?Shade(cor_peca[g_hold],-70):cor_peca[g_hold];
        Draw_Mini_Cor(HOLD_X,HOLD_Y,g_hold,20,hc);
    }

    {
        int ly=HOLD_Y+4*20+24;
        sys_draw_string(HOLD_X,ly,"QUEDA",0x8090A0,1); ly+=13;
        char b[48];
        b[0]='\0'; num_cat(b,sizeof(b),queda_ms); s_cat(b,sizeof(b)," ms");
        sys_draw_string(HOLD_X,ly,b,0x90A0B0,1); ly+=18;

        sys_draw_string(HOLD_X,ly,"PROXIMA",0x8090A0,1); ly+=13;
        sys_draw_string(HOLD_X,ly,nome_peca[g_fila[0]],cor_peca[g_fila[0]],1);
        ly+=20;

        /* [2] mostra o Hz detectado, util para diagnostico */
        b[0]='\0'; s_copy(b,sizeof(b),"PIT ");
        num_cat(b,sizeof(b),g_hz); s_cat(b,sizeof(b)," Hz");
        sys_draw_string(HOLD_X,ly,b,0x506070,1);
    }

    sys_draw_string(NEXT_X,NEXT_Y-18,"PROXIMAS",0x8090A0,1);
    {
        int ny=NEXT_Y;
        for(int i=0;i<N_FILA;i++){
            int sz=(i==0)?18:14;
            int box=4*sz;
            graphics_fill_rect(NEXT_X,ny,box+8,box+8,0x0A1018);
            Borda(NEXT_X,ny,box+8,box+8,(i==0)?0x506890:0x304050);
            Draw_Mini(NEXT_X+4,ny+4,g_fila[i],sz);
            sys_draw_string(NEXT_X+box+16,ny+box/2-4,
                            nome_peca[g_fila[i]],cor_peca[g_fila[i]],1);
            ny+=box+14;
        }
    }

    if(msg_timer>0){
        int tw=(int)strlen(msg)*8;
        int mx=GX+(GW-tw)/2;
        graphics_fill_rect(mx-8,GY+8,tw+16,16,0x000000);
        sys_draw_string(mx,GY+12,msg,0xFFD700,1);
    }

    int cx=AX+AW/2, cy=AY+AH/2;
    if(esperando&&!game_over){
        graphics_fill_rect(cx-125,cy-45,250,90,0x102040);
        Borda(cx-125,cy-45,250,90,0x4080D0);
        sys_draw_string(cx-44,cy-28,"TETRIS LBF",0x30D0E0,1);
        sys_draw_string(cx-76,cy+4,"ESPACO para comecar",0xFFFF00,1);
    } else if(pausado){
        graphics_fill_rect(cx-110,cy-30,220,60,0x102040);
        Borda(cx-110,cy-30,220,60,0x4080D0);
        sys_draw_string(cx-28,cy-16,"PAUSADO",0xFFFFFF,1);
        sys_draw_string(cx-72,cy+6,"ESC para continuar",0xFFD700,1);
    } else if(game_over){
        graphics_fill_rect(cx-125,cy-60,250,120,0x301010);
        Borda(cx-125,cy-60,250,120,0xA03030);
        sys_draw_string(cx-36,cy-44,"GAME OVER",0xFFFFFF,1);
        char b[64];
        s_copy(b,sizeof(b),"PONTOS: "); num_cat(b,sizeof(b),score);
        sys_draw_string(cx-60,cy-18,b,0xFFD700,1);
        s_copy(b,sizeof(b),"LINHAS: "); num_cat(b,sizeof(b),linhas);
        sys_draw_string(cx-52,cy-2,b,0x50D060,1);
        s_copy(b,sizeof(b),"NIVEL: "); num_cat(b,sizeof(b),nivel);
        sys_draw_string(cx-44,cy+14,b,0xFF9040,1);
        sys_draw_string(cx-64,cy+38,"R para recomecar",0xFFFF00,1);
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
   [11] IPC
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
   [12] COMANDOS DISCRETOS
============================================================================ */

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
        if(esperando){ esperando=false; Tocar(S_INICIO,1); Msg("VAI!"); return; }
        if(pausado){ pausado=false; Msg("CONTINUANDO"); return; }
        return;
    }
}

/* ============================================================================
   [13] MAIN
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

    /* [2] detecta a frequencia real do PIT antes de medir tempo */
    Detectar_Hz();
    g_tick_anterior=get_system_ticks();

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
            if(!focado){
                das_dir=0; soft_drop=false;
                kb_ant=0;
            }
        }

        int dt=Delta_Ms();

        /* ==============================================================
           [1] INPUT POR ESTADO FISICO
           
           Movimento lateral: borda de subida move uma vez e arma o DAS.
           Enquanto a tecla estiver pressionada, o Update_Game faz o ARR.
           Ao soltar, o DAS cancela imediatamente.
        ============================================================== */
        if(focado){
            uint64_t kb=sys_key_state();

            bool esq = (kb & KB_LEFT)!=0;
            bool dir = (kb & KB_RIGHT)!=0;
            bool esq_nova = esq && !(kb_ant & KB_LEFT);
            bool dir_nova = dir && !(kb_ant & KB_RIGHT);

            soft_drop = (kb & KB_DOWN)!=0;

            if(!game_over && !esperando && !pausado && !limpando){
                /* a ultima tecla pressionada ganha */
                if(esq_nova){
                    Mover(-1); das_dir=-1; das_timer=0; arr_timer=0;
                } else if(dir_nova){
                    Mover(1); das_dir=1; das_timer=0; arr_timer=0;
                }

                /* soltou a que estava activa: cancela ou troca para a outra */
                if(das_dir==-1 && !esq){
                    if(dir){ Mover(1); das_dir=1; das_timer=0; arr_timer=0; }
                    else das_dir=0;
                }
                if(das_dir==1 && !dir){
                    if(esq){ Mover(-1); das_dir=-1; das_timer=0; arr_timer=0; }
                    else das_dir=0;
                }

                /* giros na borda */
                if((kb & KB_UP) && !(kb_ant & KB_UP)) Girar(1);
                if((kb & KB_Q)  && !(kb_ant & KB_Q))  Girar(-1);

                /* hard drop e hold na borda */
                if((kb & KB_SPACE) && !(kb_ant & KB_SPACE)) Hard_Drop();
                if((kb & KB_C) && !(kb_ant & KB_C)) Fazer_Hold();
            }

            /* pausa por ESC */
            if((kb & KB_ESC) && !(kb_ant & KB_ESC)){
                if(!game_over&&!esperando){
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
                if(rx>=AX&&rx<AX+AW&&ry>=AY&&ry<AY+AH){
                    if(esperando){ esperando=false; Tocar(S_INICIO,1); Msg("VAI!"); }
                    else if(game_over){ Audio_Stop(); Novo_Jogo(); }
                    else if(!pausado&&!limpando) Girar(1);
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

        Update_Game(dt);
        Flush_Grafico_Janela();
        sys_sleep(focado?16:32);
    }

    sys_exit();
    return 0;
}
