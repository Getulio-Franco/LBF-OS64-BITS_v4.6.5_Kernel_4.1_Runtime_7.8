/* ============================================================================
   BOMBERMAN LBF v3.1 — movimento fluido e sprites redesenhados
   
   ---------------------------------------------------------------------------
   NOVIDADES v3.1
   
   [1] MOVIMENTO CONTINUO COMO O PAC-MAN. O inimigo anda TODOS os frames
       e decide ao passar pelo centro da celula. Antes so decidia a cada
       8-12 frames e andava aos saltos, o que dava o aspecto quadrado.
       Agora desliza sem paragens, com snap ao centro na passagem.
   
   [2] VELOCIDADES REEQUILIBRADAS. Jogador 5.2 px/frame (era 4.0),
       tecto 8.0. Inimigos 1.6-2.4, comparaveis ao Pac-Man.
   
   [3] SPRITES REDONDEADOS. Cupula em degraus, saia ondulada de 4 ondas,
       olhos grandes com pupilas que seguem a direccao. Cada tipo tem
       silhueta propria:
         BALLOOM  redondo, antena simples, olhar sonolento
         ONIL     cupula achatada com crista, olho alerta
         KONDORIA antena dupla luminosa, pupilas grandes, boca de dentes
         PASS     translucido, saia longa ondulante, olhos vazios
   
   [4] SEM PARAGENS POR COLISAO. Ao bater, realinha ao centro e escolhe
       nova direccao no MESMO frame. Antes ficava parado com think=99.
   
   [5] SOMBRA SUAVE sob cada personagem, para assentar no chao.
   
   ---------------------------------------------------------------------------
   MANTIDO DA v3.0
   - Mapa de perigo, BFS de fuga e de caca
   - Quatro personalidades, memoria de 6 celulas, coordenacao
   - Input por estado fisico, bombas em cadeia, 5 power-ups
   - 8 fases procedurais, porta escondida, mixer de audio
   
   CONTROLES
     WASD / setas    mover
     ESPACO          plantar bomba
     ENTER           detonar (remoto)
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

#define APP_TITLE   "Bomberman LBF v3.1"

#define WIN_W       900
#define WIN_H       680

#define GX          20
#define GY          60
#define GW          640
#define GH          560

#define PX          (GX + GW + 20)
#define PY          GY
#define PW          (WIN_W - PX - 20)

#define TILE        40
#define COLS        15
#define ROWS        13
#define MW          (COLS * TILE)
#define MH          (ROWS * TILE)
#define MX          (GX + (GW - MW)/2)
#define MY          (GY + (GH - MH)/2)

#define MAX_BOMBAS  12
#define MAX_INIM    8
#define MAX_POWER   16
#define MAX_PARTS   180
#define N_FASES     8

#define HS_FILE     "BOMBER.DAT"

#define M_PI_F      3.14159265358979f

#define MEM_CELULAS 6
#define BFS_MAX     (ROWS*COLS)

/* [2] velocidades em pixels por frame */
#define VEL_JOGADOR_BASE  5.2f
#define VEL_JOGADOR_MAX   8.0f
#define ASSIST_JOGADOR    4.2f

int my_app_slot = -1;
TGUIEnvironment MyApp;

/* ============================================================================
   [2] PROTOTIPOS
============================================================================ */

static uint32_t Shade(uint32_t c,int d);
static void Borda(int x,int y,int w,int h,uint32_t cor);
static void Msg(const char* m);
static void Tocar(int id,int prio);
static void Nova_Fase(int f);
static void Novo_Jogo(void);
static void Salvar_Hiscore(void);
static void Plantar_Bomba(void);
static void Detonar_Remoto(void);
static void Perder_Vida(void);

/* ============================================================================
   [3] TIPOS DE CELULA E POWER-UP
============================================================================ */

#define C_VAZIO     0
#define C_MURO      1
#define C_BLOCO     2

static int g_mapa[ROWS][COLS];

#define PU_BOMBA    0
#define PU_FOGO     1
#define PU_VELOC    2
#define PU_ESCUDO   3
#define PU_REMOTO   4
#define N_PU        5

static const char* pu_nome[N_PU] = {
    "BOMBA +1", "FOGO +1", "VELOCIDADE", "ESCUDO", "REMOTO"
};
static const char* pu_letra[N_PU] = { "B","F","V","E","R" };
static const uint32_t pu_cor[N_PU] = {
    0xE05050, 0xFF9030, 0x40C0E0, 0x40A0E0, 0xB060E0
};

#define IN_LENTO    0
#define IN_PATRULHA 1
#define IN_CACADOR  2
#define IN_FANTASMA 3
#define N_INIM      4

static const uint32_t cor_inim[N_INIM] = {
    0xF06888, 0xF0A848, 0x50D0E8, 0xB888F0
};
static const int pts_inim[N_INIM] = { 100, 150, 250, 400 };
static const char* nome_inim[N_INIM] = { "BALLOOM","ONIL","KONDORIA","PASS" };
/* centro da celula em coordenadas de labirinto (o actor ocupa TILE) */
static float Cel_X_Centro(int c){ return (float)(c*TILE); }
static float Cel_Y_Centro(int r){ return (float)(r*TILE); }

/* ============================================================================
   [4] ESTADO
============================================================================ */

typedef struct {
    float x, y;
    int   gx, gy;
    int   range;
    int   timer;
    bool  ativa;
    bool  remota;
} Bomba;

typedef struct {
    int  timer;
    bool ativo;
    int  tipo;
    int  dir;
} Fogo;

typedef struct {
    float x, y;
    int   dir_x, dir_y;
    int   tipo;
    bool  vivo;
    float vel;
    float vel_base;
    int   estado;              /* 0 normal, 1 fugindo, 2 cacando */
    int   mem_c[MEM_CELULAS];
    int   mem_r[MEM_CELULAS];
    int   mem_n;
    int   mem_idx;
    int   alvo_c, alvo_r;
    int   bfs_idade;
    int   anim;                /* [3] fase propria da animacao */
    int   ultima_cel;          /* para decidir so uma vez por celula */
} Inimigo;

typedef struct {
    int  gx, gy;
    int  tipo;
    bool ativo;
    int  vida;
} PowerUp;

typedef struct { float x,y,dx,dy; int vida; uint32_t cor; } Particula;

static Bomba   g_bombas[MAX_BOMBAS];
static Fogo    g_fogo[ROWS][COLS];
static Inimigo g_inim[MAX_INIM];
static PowerUp g_power[MAX_POWER];
static Particula g_parts[MAX_PARTS];

static int g_perigo[ROWS][COLS];
static int g_perigo_sujo = 1;

static float p_x, p_y;
static int   p_dir_x, p_dir_y;
static float p_vel;
static int   p_max_bombas, p_range;
static bool  p_escudo, p_remoto;
static int   p_invenc;
static int   p_anim;
static bool  p_andando;

static int vidas, score, fase, hiscore;
static int combo, combo_max;
static int inim_vivos, blocos_rest;
static int combo_janela;

static int  porta_gx, porta_gy;
static bool porta_revelada;
static bool porta_aberta;

static int tick, msg_timer, shake, flash;
static char msg[64];

static bool pausado=false, mudo=false;
static bool game_over=false, fase_limpa=false, esperando=true;

static bool k_esq=false, k_dir=false, k_cima=false, k_baixo=false;
static int  ultimo_eixo=0;

static uint32_t rng_state = 0xB0BEB011u;

static int bfs_fila[BFS_MAX];
static int bfs_pai[BFS_MAX];
static int bfs_dist[BFS_MAX];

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
static float fabsf_(float a){ return a<0?-a:a; }
static int iabs(int a){ return a<0?-a:a; }

static uint32_t Shade(uint32_t c,int d){
    int r=(int)((c>>16)&0xFF)+d;
    int g=(int)((c>>8)&0xFF)+d;
    int b=(int)(c&0xFF)+d;
    if(r<0)r=0; if(r>255)r=255;
    if(g<0)g=0; if(g>255)g=255;
    if(b<0)b=0; if(b>255)b=255;
    return ((uint32_t)r<<16)|((uint32_t)g<<8)|(uint32_t)b;
}

static uint32_t Mistura(uint32_t a,uint32_t b,int pct){
    int ar=(a>>16)&0xFF, ag=(a>>8)&0xFF, ab=a&0xFF;
    int br=(b>>16)&0xFF, bg=(b>>8)&0xFF, bb=b&0xFF;
    int r=ar+(br-ar)*pct/100;
    int g=ag+(bg-ag)*pct/100;
    int bl=ab+(bb-ab)*pct/100;
    return ((uint32_t)r<<16)|((uint32_t)g<<8)|(uint32_t)bl;
}

static void Spawn_Parts(float cx,float cy,uint32_t cor,int n){
    for(int k=0;k<n;k++)
        for(int i=0;i<MAX_PARTS;i++){
            if(g_parts[i].vida>0) continue;
            g_parts[i].x=cx; g_parts[i].y=cy;
            float ang=frand()*2.0f*M_PI_F;
            float spd=1.0f+frand()*4.0f;
            g_parts[i].dx=mcos(ang)*spd;
            g_parts[i].dy=msin(ang)*spd-1.0f;
            g_parts[i].vida=12+rand_int(16);
            g_parts[i].cor=cor;
            break;
        }
}

/* ============================================================================
   [6] AUDIO — MIXER EM SOFTWARE
============================================================================ */

#define MIX_FRAMES  24000
#define MIX_TICKS   30
#define SFX_MAX     15000
#define EV_SLOTS    4

enum {
    S_PLANTA=0,S_EXPLODE,S_BLOCO,S_INIM_MORRE,S_POWER,S_MORTE,
    S_FASE,S_GAMEOVER,S_PORTA,S_ESCUDO,S_REMOTO,S_COMBO,S_INICIO,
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
            case S_PLANTA: case S_BLOCO: case S_ESCUDO: case S_REMOTO:
                n=6500; break;
            case S_INIM_MORRE: case S_POWER: case S_PORTA: case S_COMBO:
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
                case S_PLANTA:
                    freq=320.0f-160.0f*t;
                    val=(msin(acc)*0.8f+(frand()-0.5f)*0.2f)*14000.0f*env*env; break;
                case S_EXPLODE:
                    freq=140.0f-110.0f*t;
                    if(freq<25.0f) freq=25.0f;
                    val=(msin(acc)*0.35f+(frand()-0.5f)*0.65f)*20000.0f*env; break;
                case S_BLOCO:
                    freq=420.0f-280.0f*t;
                    val=(msin(acc)*0.5f+(frand()-0.5f)*0.5f)*12000.0f*env*env; break;
                case S_INIM_MORRE:
                    freq=820.0f-620.0f*t;
                    val=(msin(acc)*0.6f+msin(acc*1.5f)*0.4f)*14000.0f*env; break;
                case S_POWER:
                    freq=560.0f+880.0f*t;
                    val=(msin(acc)*0.7f+msin(acc*2.0f)*0.3f)*14000.0f*(1.0f-t*0.5f); break;
                case S_MORTE:
                    freq=460.0f-420.0f*t;
                    if(freq<32.0f) freq=32.0f;
                    val=(msin(acc)*0.7f+(frand()-0.5f)*0.3f)*17000.0f*env; break;
                case S_FASE:{
                    int d=(int)(t*6.0f);
                    float m[]={1.0f,1.25f,1.5f,2.0f,2.5f,3.0f};
                    freq=420.0f*m[d>5?5:d];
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
                case S_PORTA:{
                    int d=(int)(t*3.0f);
                    float m[]={1.0f,1.5f,2.0f};
                    freq=520.0f*m[d>2?2:d];
                    float loc=(t*3.0f)-(float)d;
                    val=(msin(acc)*0.6f+msin(acc*2.0f)*0.4f)*14000.0f*(1.0f-loc*0.4f);
                    break;}
                case S_ESCUDO:
                    freq=760.0f+260.0f*msin(t*28.0f);
                    val=(msin(acc)*0.7f+msin(acc*2.0f)*0.3f)*11000.0f*env; break;
                case S_REMOTO:
                    freq=1100.0f-500.0f*t;
                    val=(msin(acc)*0.6f+msin(acc*3.0f)*0.4f)*11000.0f*env; break;
                case S_COMBO:
                    freq=800.0f+420.0f*msin(t*24.0f);
                    val=(msin(acc)*0.6f+msin(acc*1.5f)*0.4f)*12000.0f*env; break;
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
   [8] MAPA PROCEDURAL
============================================================================ */

static bool Zona_Inicial(int c,int r){
    return (r<=2 && c<=2);
}

static void Gerar_Mapa(int f){
    blocos_rest=0;
    for(int r=0;r<ROWS;r++)
        for(int c=0;c<COLS;c++){
            g_fogo[r][c].ativo=false;
            g_fogo[r][c].timer=0;
            g_perigo[r][c]=0;

            if(r==0||r==ROWS-1||c==0||c==COLS-1||(r%2==0&&c%2==0)){
                g_mapa[r][c]=C_MURO;
                continue;
            }
            if(Zona_Inicial(c,r)){ g_mapa[r][c]=C_VAZIO; continue; }

            int chance = 52 + f*3;
            if(chance>78) chance=78;
            if(rand_int(100) < chance){
                g_mapa[r][c]=C_BLOCO;
                blocos_rest++;
            } else g_mapa[r][c]=C_VAZIO;
        }

    porta_revelada=false;
    porta_aberta=false;
    int tent=400;
    do{
        porta_gx=1+rand_int(COLS-2);
        porta_gy=1+rand_int(ROWS-2);
        tent--;
    } while(tent>0 && g_mapa[porta_gy][porta_gx]!=C_BLOCO);
    if(g_mapa[porta_gy][porta_gx]!=C_BLOCO){
        for(int r=1;r<ROWS-1;r++)
            for(int c=1;c<COLS-1;c++)
                if(g_mapa[r][c]==C_BLOCO){ porta_gx=c; porta_gy=r; break; }
    }
    g_perigo_sujo=1;
}

static void Spawn_Power(int gx,int gy,int forcado){
    for(int i=0;i<MAX_POWER;i++){
        if(g_power[i].ativo) continue;
        g_power[i].gx=gx;
        g_power[i].gy=gy;
        if(forcado>=0) g_power[i].tipo=forcado;
        else{
            float r=frand();
            if(r<0.30f)      g_power[i].tipo=PU_BOMBA;
            else if(r<0.60f) g_power[i].tipo=PU_FOGO;
            else if(r<0.78f) g_power[i].tipo=PU_VELOC;
            else if(r<0.91f) g_power[i].tipo=PU_ESCUDO;
            else             g_power[i].tipo=PU_REMOTO;
        }
        g_power[i].ativo=true;
        g_power[i].vida=900;
        return;
    }
}

static void Init_Inimigos(int f){
    int qtd = 3 + f/2;
    if(qtd>MAX_INIM) qtd=MAX_INIM;

    inim_vivos=0;
    for(int i=0;i<MAX_INIM;i++) g_inim[i].vivo=false;

    for(int i=0;i<qtd;i++){
        int gx=0,gy=0,tent=300;
        do{
            gx=1+rand_int(COLS-2);
            gy=1+rand_int(ROWS-2);
            tent--;
        } while(tent>0 && (g_mapa[gy][gx]!=C_VAZIO || (gx<5 && gy<5)));
        if(g_mapa[gy][gx]!=C_VAZIO) continue;

        Inimigo* e=&g_inim[i];
        e->x=(float)(gx*TILE);
        e->y=(float)(gy*TILE);
        e->vivo=true;
        e->estado=0;
        e->mem_n=0; e->mem_idx=0;
        e->alvo_c=gx; e->alvo_r=gy;
        e->bfs_idade=99;
        e->anim=rand_int(40);
        e->ultima_cel=-1;
        for(int k=0;k<MEM_CELULAS;k++){ e->mem_c[k]=-1; e->mem_r[k]=-1; }

        int tipo;
        if(f<=2)      tipo=(i%2==0)?IN_LENTO:IN_PATRULHA;
        else if(f<=4) tipo=(i%3==0)?IN_CACADOR:((i%3==1)?IN_PATRULHA:IN_LENTO);
        else          tipo=(i%4==0)?IN_FANTASMA:((i%4==1)?IN_CACADOR:
                          ((i%4==2)?IN_PATRULHA:IN_LENTO));
        e->tipo=tipo;

        /* [2] velocidades comparaveis ao Pac-Man: 1.6 a 2.4 px/frame */
        float base;
        switch(tipo){
            case IN_LENTO:    base=1.60f; break;
            case IN_PATRULHA: base=2.05f; break;
            case IN_CACADOR:  base=2.25f; break;
            default:          base=1.85f; break;
        }
        e->vel_base = base + (float)f*0.045f;
        if(e->vel_base>2.85f) e->vel_base=2.85f;
        e->vel = e->vel_base;

        int d=rand_int(4);
        e->dir_x=(d==0)?1:(d==1)?-1:0;
        e->dir_y=(d==2)?1:(d==3)?-1:0;
        inim_vivos++;
    }
}

static void Limpar_Entidades(void){
    for(int i=0;i<MAX_BOMBAS;i++) g_bombas[i].ativa=false;
    for(int i=0;i<MAX_POWER;i++) g_power[i].ativo=false;
    for(int i=0;i<MAX_PARTS;i++) g_parts[i].vida=0;
    for(int r=0;r<ROWS;r++)
        for(int c=0;c<COLS;c++){
            g_fogo[r][c].ativo=false; g_fogo[r][c].timer=0;
            g_perigo[r][c]=0;
        }
    g_perigo_sujo=1;
}

static void Posicionar_Jogador(void){
    p_x=(float)(1*TILE);
    p_y=(float)(1*TILE);
    p_dir_x=1; p_dir_y=0;
    p_invenc=120;
    p_anim=0;
    p_andando=false;
}

static void Nova_Fase(int f){
    fase=f;
    Limpar_Entidades();
    Gerar_Mapa(f);
    Init_Inimigos(f);
    Posicionar_Jogador();
    combo=0; combo_janela=0;
    fase_limpa=false;
    esperando=false;

    char m[64];
    s_copy(m,sizeof(m),"FASE ");
    num_cat(m,sizeof(m),f);
    Msg(m);
}

static void Novo_Jogo(void){
    vidas=3; score=0; combo=0; combo_max=0;
    p_max_bombas=1; p_range=2;
    p_vel=VEL_JOGADOR_BASE;
    p_escudo=false; p_remoto=false;
    game_over=false; pausado=false;
    shake=0; flash=0; msg_timer=0;
    k_esq=k_dir=k_cima=k_baixo=false;
    ultimo_eixo=0;
    Nova_Fase(1);
    esperando=true;
    Msg("ESPACO PARA COMECAR");
}

/* ============================================================================
   [9] COLISAO
============================================================================ */

static bool Sobrepoe_Celula(float nx,float ny,int c,int r){
    const int M=6;
    int x0=(int)(nx+M)/TILE;
    int x1=(int)(nx+TILE-1-M)/TILE;
    int y0=(int)(ny+M)/TILE;
    int y1=(int)(ny+TILE-1-M)/TILE;
    return (c>=x0 && c<=x1 && r>=y0 && r<=y1);
}

static bool Bloqueia_Jogador(int c,int r,float nx,float ny){
    if(c<0||c>=COLS||r<0||r>=ROWS) return true;
    if(g_mapa[r][c]==C_MURO||g_mapa[r][c]==C_BLOCO) return true;

    for(int i=0;i<MAX_BOMBAS;i++){
        if(!g_bombas[i].ativa) continue;
        if(g_bombas[i].gx!=c||g_bombas[i].gy!=r) continue;
        if(Sobrepoe_Celula(nx,ny,c,r)) continue;
        return true;
    }
    return false;
}

static bool Bloqueia_Inimigo(int c,int r,int tipo){
    if(c<0||c>=COLS||r<0||r>=ROWS) return true;
    if(g_mapa[r][c]==C_MURO) return true;
    if(g_mapa[r][c]==C_BLOCO && tipo!=IN_FANTASMA) return true;
    for(int i=0;i<MAX_BOMBAS;i++){
        if(!g_bombas[i].ativa) continue;
        if(g_bombas[i].gx==c&&g_bombas[i].gy==r) return true;
    }
    return false;
}

static bool Pode_Estar(float nx,float ny,bool jogador,int tipo){
    const int M=6;
    int x0=(int)(nx+M)/TILE;
    int x1=(int)(nx+TILE-1-M)/TILE;
    int y0=(int)(ny+M)/TILE;
    int y1=(int)(ny+TILE-1-M)/TILE;
    for(int r=y0;r<=y1;r++)
        for(int c=x0;c<=x1;c++){
            if(jogador){ if(Bloqueia_Jogador(c,r,nx,ny)) return false; }
            else       { if(Bloqueia_Inimigo(c,r,tipo)) return false; }
        }
    return true;
}

/* ============================================================================
   [10] MAPA DE PERIGO
============================================================================ */

static void Recalcular_Perigo(void){
    for(int r=0;r<ROWS;r++)
        for(int c=0;c<COLS;c++)
            g_perigo[r][c]=0;

    for(int r=0;r<ROWS;r++)
        for(int c=0;c<COLS;c++)
            if(g_fogo[r][c].ativo) g_perigo[r][c]=100;

    int dx[]={0,0,1,-1};
    int dy[]={1,-1,0,0};

    for(int b=0;b<MAX_BOMBAS;b++){
        if(!g_bombas[b].ativa) continue;
        int gx=g_bombas[b].gx, gy=g_bombas[b].gy;
        int range=g_bombas[b].range;

        int peso;
        if(g_bombas[b].remota) peso=55;
        else {
            int t=g_bombas[b].timer;
            peso = 90 - (t*60)/110;
            if(peso<20) peso=20;
            if(peso>90) peso=90;
        }

        if(g_perigo[gy][gx]<peso) g_perigo[gy][gx]=peso;

        for(int d=0;d<4;d++){
            for(int k=1;k<=range;k++){
                int nx=gx+dx[d]*k, ny=gy+dy[d]*k;
                if(nx<0||nx>=COLS||ny<0||ny>=ROWS) break;
                if(g_mapa[ny][nx]==C_MURO) break;
                if(g_perigo[ny][nx]<peso) g_perigo[ny][nx]=peso;
                if(g_mapa[ny][nx]==C_BLOCO) break;
            }
        }
    }
    g_perigo_sujo=0;
}

/* ============================================================================
   [11] BFS
============================================================================ */

static inline int IDX(int c,int r){ return r*COLS+c; }

static bool BFS_Primeiro_Passo(int c0,int r0,int tipo,int modo,
                               int dc,int dr,int* out_c,int* out_r){
    int n=ROWS*COLS;
    for(int i=0;i<n;i++){ bfs_pai[i]=-1; bfs_dist[i]=-1; }

    int ini=IDX(c0,r0);
    int head=0, tail=0;
    bfs_fila[tail++]=ini;
    bfs_dist[ini]=0;

    int achou=-1;
    int dx[]={1,-1,0,0};
    int dy[]={0,0,1,-1};

    while(head<tail && tail<BFS_MAX){
        int cur=bfs_fila[head++];
        int cc=cur%COLS, rr=cur/COLS;

        if(modo==0){
            if(g_perigo[rr][cc]==0 && cur!=ini){ achou=cur; break; }
        } else {
            if(cc==dc && rr==dr){ achou=cur; break; }
        }

        if(modo==0 && bfs_dist[cur]>=10) continue;

        for(int d=0;d<4;d++){
            int nc=cc+dx[d], nr=rr+dy[d];
            if(nc<0||nc>=COLS||nr<0||nr>=ROWS) continue;
            int ni=IDX(nc,nr);
            if(bfs_dist[ni]>=0) continue;
            if(Bloqueia_Inimigo(nc,nr,tipo)) continue;
            if(modo==0 && g_perigo[nr][nc]>g_perigo[rr][cc]) continue;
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
   [12] BOMBAS E EXPLOSOES
============================================================================ */

static void Marcar_Fogo(int c,int r,int tipo,int dir){
    if(c<0||c>=COLS||r<0||r>=ROWS) return;
    g_fogo[r][c].ativo=true;
    g_fogo[r][c].timer=26;
    g_fogo[r][c].tipo=tipo;
    g_fogo[r][c].dir=dir;
}

static void Explodir(int idx);

static void Destruir_Bloco(int c,int r){
    g_mapa[r][c]=C_VAZIO;
    blocos_rest--;
    score += 20;
    Spawn_Parts(MX+c*TILE+TILE*0.5f, MY+r*TILE+TILE*0.5f, 0xC08040, 6);
    Tocar(S_BLOCO,0);

    if(c==porta_gx && r==porta_gy){
        porta_revelada=true;
        Tocar(S_PORTA,1);
        Msg("PORTA REVELADA!");
    } else if(frand()<0.26f){
        Spawn_Power(c,r,-1);
    }
}

static void Explodir(int idx){
    if(!g_bombas[idx].ativa) return;
    int gx=g_bombas[idx].gx;
    int gy=g_bombas[idx].gy;
    int range=g_bombas[idx].range;
    g_bombas[idx].ativa=false;

    Tocar(S_EXPLODE,1);
    shake=6;

    Marcar_Fogo(gx,gy,0,0);
    Spawn_Parts(MX+gx*TILE+TILE*0.5f, MY+gy*TILE+TILE*0.5f, 0xFFC040, 10);

    int dx[]={0,0,1,-1};
    int dy[]={1,-1,0,0};

    for(int d=0;d<4;d++){
        for(int r=1;r<=range;r++){
            int nx=gx+dx[d]*r;
            int ny=gy+dy[d]*r;
            if(nx<0||nx>=COLS||ny<0||ny>=ROWS) break;
            if(g_mapa[ny][nx]==C_MURO) break;

            if(g_mapa[ny][nx]==C_BLOCO){
                Marcar_Fogo(nx,ny,2,d);
                Destruir_Bloco(nx,ny);
                break;
            }

            Marcar_Fogo(nx,ny,(r==range)?2:1,d);

            for(int b=0;b<MAX_BOMBAS;b++){
                if(!g_bombas[b].ativa) continue;
                if(g_bombas[b].gx==nx&&g_bombas[b].gy==ny)
                    g_bombas[b].timer=1;
            }
            for(int p=0;p<MAX_POWER;p++)
                if(g_power[p].ativo && g_power[p].gx==nx && g_power[p].gy==ny)
                    g_power[p].ativo=false;
        }
    }
    g_perigo_sujo=1;
}

static void Plantar_Bomba(void){
    if(game_over||fase_limpa||esperando||pausado) return;

    int gx=(int)((p_x+TILE*0.5f)/TILE);
    int gy=(int)((p_y+TILE*0.5f)/TILE);

    for(int i=0;i<MAX_BOMBAS;i++)
        if(g_bombas[i].ativa && g_bombas[i].gx==gx && g_bombas[i].gy==gy)
            return;

    int ativas=0;
    for(int i=0;i<MAX_BOMBAS;i++) if(g_bombas[i].ativa) ativas++;
    if(ativas>=p_max_bombas) return;

    for(int i=0;i<MAX_BOMBAS;i++){
        if(g_bombas[i].ativa) continue;
        g_bombas[i].x=(float)(gx*TILE);
        g_bombas[i].y=(float)(gy*TILE);
        g_bombas[i].gx=gx;
        g_bombas[i].gy=gy;
        g_bombas[i].range=p_range;
        g_bombas[i].timer=p_remoto?600:110;
        g_bombas[i].remota=p_remoto;
        g_bombas[i].ativa=true;
        Tocar(S_PLANTA,0);
        g_perigo_sujo=1;
        return;
    }
}

static void Detonar_Remoto(void){
    if(!p_remoto) return;
    bool alguma=false;
    for(int i=0;i<MAX_BOMBAS;i++)
        if(g_bombas[i].ativa && g_bombas[i].remota){
            g_bombas[i].timer=1;
            alguma=true;
        }
    if(alguma){ Tocar(S_REMOTO,1); g_perigo_sujo=1; }
}

/* ============================================================================
   [13] DANO E MORTE
============================================================================ */

static void Perder_Vida(void){
    if(p_invenc>0) return;

    if(p_escudo){
        p_escudo=false;
        p_invenc=70;
        Tocar(S_ESCUDO,1);
        Msg("ESCUDO ABSORVEU!");
        Spawn_Parts(MX+p_x+TILE*0.5f, MY+p_y+TILE*0.5f, 0x40A0E0, 12);
        return;
    }

    vidas--;
    shake=14; flash=8;
    Spawn_Parts(MX+p_x+TILE*0.5f, MY+p_y+TILE*0.5f, 0x40C0E0, 22);

    if(vidas<=0){
        game_over=true;
        Tocar(S_GAMEOVER,2);
        if(score>hiscore){ hiscore=score; Salvar_Hiscore(); Msg("NOVO RECORDE!"); }
    } else {
        Tocar(S_MORTE,2);
        Posicionar_Jogador();
        Msg("VIDA PERDIDA");
    }
}

static void Matar_Inimigo(int i){
    if(!g_inim[i].vivo) return;
    g_inim[i].vivo=false;
    inim_vivos--;

    if(combo_janela>0) combo++;
    else combo=1;
    combo_janela=40;
    if(combo>combo_max) combo_max=combo;

    int mult = combo>1 ? combo : 1;
    if(mult>5) mult=5;
    score += pts_inim[g_inim[i].tipo]*mult;

    Spawn_Parts(MX+g_inim[i].x+TILE*0.5f, MY+g_inim[i].y+TILE*0.5f,
                cor_inim[g_inim[i].tipo], 14);
    Tocar(S_INIM_MORRE,1);
    if(combo>1) Tocar(S_COMBO,1);

    if(score>hiscore){ hiscore=score; Salvar_Hiscore(); }

    if(inim_vivos<=0){
        if(porta_revelada) porta_aberta=true;
        Msg(porta_aberta?"ENTRE NA PORTA!":"TODOS MORTOS!");
    }
}

/* ============================================================================
   [14] MOVIMENTO DO JOGADOR
============================================================================ */

static void Mover_Jogador(void){
    int dx=0,dy=0;
    if(k_esq)  dx-=1;
    if(k_dir)  dx+=1;
    if(k_cima) dy-=1;
    if(k_baixo)dy+=1;

    if(dx==0&&dy==0){ p_andando=false; return; }

    if(dx!=0&&dy!=0){
        if(ultimo_eixo==0) dy=0;
        else               dx=0;
    }
    if(dx!=0) ultimo_eixo=0;
    if(dy!=0) ultimo_eixo=1;

    p_dir_x=dx; p_dir_y=dy;
    p_anim++;
    p_andando=true;

    float passo=p_vel;
    float nx=p_x+dx*passo;
    float ny=p_y+dy*passo;

    if(Pode_Estar(nx,ny,true,0)){
        p_x=nx; p_y=ny;
    } else {
        /* corner assist mais generoso para acompanhar a velocidade nova */
        const float ASSIST=ASSIST_JOGADOR;
        if(dx!=0){
            float cy=(float)(((int)(p_y+TILE*0.5f)/TILE)*TILE);
            float dif=cy-p_y;
            if(fabsf_(dif)>1.0f){
                float ay=p_y+((dif>0)?ASSIST:-ASSIST);
                if(fabsf_(ay-cy)<ASSIST) ay=cy;
                if(Pode_Estar(p_x,ay,true,0)) p_y=ay;
            }
        } else {
            float cx=(float)(((int)(p_x+TILE*0.5f)/TILE)*TILE);
            float dif=cx-p_x;
            if(fabsf_(dif)>1.0f){
                float ax=p_x+((dif>0)?ASSIST:-ASSIST);
                if(fabsf_(ax-cx)<ASSIST) ax=cx;
                if(Pode_Estar(ax,p_y,true,0)) p_x=ax;
            }
        }
    }

    if(p_x<TILE) p_x=TILE;
    if(p_y<TILE) p_y=TILE;
    if(p_x>(COLS-2)*TILE) p_x=(float)((COLS-2)*TILE);
    if(p_y>(ROWS-2)*TILE) p_y=(float)((ROWS-2)*TILE);
}

/* ============================================================================
   [15] IA DOS INIMIGOS
   
   [1] PADRAO DO PAC-MAN: anda todos os frames, decide ao cruzar o
       centro da celula. O snap elimina a deriva e o movimento fica
       continuo, sem os saltos da versao anterior.
============================================================================ */

static void Lembrar_Celula(Inimigo* e,int c,int r){
    e->mem_c[e->mem_idx]=c;
    e->mem_r[e->mem_idx]=r;
    e->mem_idx=(e->mem_idx+1)%MEM_CELULAS;
    if(e->mem_n<MEM_CELULAS) e->mem_n++;
}

static bool Na_Memoria(Inimigo* e,int c,int r){
    for(int k=0;k<e->mem_n;k++)
        if(e->mem_c[k]==c && e->mem_r[k]==r) return true;
    return false;
}

static bool Ocupada_Por_Outro(int i,int c,int r){
    for(int k=0;k<MAX_INIM;k++){
        if(k==i||!g_inim[k].vivo) continue;
        int oc=(int)((g_inim[k].x+TILE*0.5f)/TILE);
        int or_=(int)((g_inim[k].y+TILE*0.5f)/TILE);
        if(oc==c&&or_==r) return true;
    }
    return false;
}

static void Escolher_Direccao(Inimigo* e,int i,int ec,int er,
                              int pref_dx,int pref_dy,int pc,int pr){
    int dx[]={1,-1,0,0};
    int dy[]={0,0,1,-1};
    int melhor=-99999, mdx=0, mdy=0;

    for(int d=0;d<4;d++){
        int nc=ec+dx[d], nr=er+dy[d];
        if(Bloqueia_Inimigo(nc,nr,e->tipo)) continue;

        int pts=0;
        pts -= g_perigo[nr][nc]*3;

        if(dx[d]==-e->dir_x && dy[d]==-e->dir_y &&
           (e->dir_x||e->dir_y)) pts -= 25;

        if(Na_Memoria(e,nc,nr)) pts -= 30;
        if(Ocupada_Por_Outro(i,nc,nr)) pts -= 20;
        if(dx[d]==pref_dx && dy[d]==pref_dy) pts += 40;

        if(e->tipo==IN_CACADOR || e->tipo==IN_FANTASMA){
            int antes=iabs(pc-ec)+iabs(pr-er);
            int depois=iabs(pc-nc)+iabs(pr-nr);
            pts += (antes-depois)*12;
        }

        pts += rand_int(12);

        if(pts>melhor){ melhor=pts; mdx=dx[d]; mdy=dy[d]; }
    }
    e->dir_x=mdx; e->dir_y=mdy;
}

static void Decidir_No_Centro(Inimigo* e,int i,int ec,int er,int pc,int pr){
    Lembrar_Celula(e,ec,er);

    /* CAMADA 1: sobreviver */
    if(g_perigo[er][ec]>0){
        int sc,sr;
        if(e->bfs_idade>=4 &&
           BFS_Primeiro_Passo(ec,er,e->tipo,0,0,0,&sc,&sr)){
            e->dir_x=sc-ec; e->dir_y=sr-er;
            e->estado=1;
            e->bfs_idade=0;
            return;
        }
        e->estado=1;
        Escolher_Direccao(e,i,ec,er,0,0,pc,pr);
        return;
    }

    e->estado=0;

    /* CAMADA 2: objectivo conforme o tipo */
    if(e->tipo==IN_LENTO){
        int pdx=e->dir_x, pdy=e->dir_y;
        if(rand_int(100)<20 || Bloqueia_Inimigo(ec+pdx,er+pdy,e->tipo)){
            int d=rand_int(4);
            pdx=(d==0)?1:(d==1)?-1:0;
            pdy=(d==2)?1:(d==3)?-1:0;
        }
        Escolher_Direccao(e,i,ec,er,pdx,pdy,pc,pr);
    }
    else if(e->tipo==IN_PATRULHA){
        int pdx=e->dir_x, pdy=e->dir_y;
        bool frente_livre = !Bloqueia_Inimigo(ec+pdx,er+pdy,e->tipo);
        int laterais=0;
        if(pdx!=0){
            if(!Bloqueia_Inimigo(ec,er-1,e->tipo)) laterais++;
            if(!Bloqueia_Inimigo(ec,er+1,e->tipo)) laterais++;
        } else {
            if(!Bloqueia_Inimigo(ec-1,er,e->tipo)) laterais++;
            if(!Bloqueia_Inimigo(ec+1,er,e->tipo)) laterais++;
        }
        if(!frente_livre || (laterais>0 && rand_int(100)<25)){
            int d=rand_int(4);
            pdx=(d==0)?1:(d==1)?-1:0;
            pdy=(d==2)?1:(d==3)?-1:0;
        }
        Escolher_Direccao(e,i,ec,er,pdx,pdy,pc,pr);
    }
    else if(e->tipo==IN_CACADOR){
        int sc,sr;
        e->estado=2;
        if(e->bfs_idade>=6 &&
           BFS_Primeiro_Passo(ec,er,e->tipo,1,pc,pr,&sc,&sr)){
            e->alvo_c=sc; e->alvo_r=sr;
            e->bfs_idade=0;
        }
        int pdx=e->alvo_c-ec, pdy=e->alvo_r-er;
        if(pdx>1)pdx=1; if(pdx<-1)pdx=-1;
        if(pdy>1)pdy=1; if(pdy<-1)pdy=-1;
        Escolher_Direccao(e,i,ec,er,pdx,pdy,pc,pr);
    }
    else {
        int ddx=pc-ec, ddy=pr-er;
        int pdx=0,pdy=0;
        if(iabs(ddx)>iabs(ddy)) pdx=(ddx>0)?1:-1;
        else                    pdy=(ddy>0)?1:-1;
        Escolher_Direccao(e,i,ec,er,pdx,pdy,pc,pr);
    }
}

static void Mover_Inimigos(void){
    int pc=(int)((p_x+TILE*0.5f)/TILE);
    int pr=(int)((p_y+TILE*0.5f)/TILE);

    for(int i=0;i<MAX_INIM;i++){
        if(!g_inim[i].vivo) continue;
        Inimigo* e=&g_inim[i];

        e->anim++;
        e->bfs_idade++;

        int ec=(int)((e->x+TILE*0.5f)/TILE);
        int er=(int)((e->y+TILE*0.5f)/TILE);

        /* velocidade conforme estado e terreno */
        e->vel = e->vel_base;
        if(e->estado==1) e->vel = e->vel_base*1.30f;
        if(e->tipo==IN_FANTASMA && g_mapa[er][ec]==C_BLOCO)
            e->vel = e->vel_base*0.60f;
        if(e->tipo==IN_CACADOR){
            int dist=iabs(pc-ec)+iabs(pr-er);
            if(dist<=4) e->vel = e->vel_base*1.15f;
        }

        /* --------------------------------------------------------------
           [1] DECISAO NO CENTRO DA CELULA, como o Pac-Man.
           
           Detectamos a passagem pelo centro: se estamos a menos de
           metade do passo, fazemos snap e decidimos. Isto acontece
           UMA vez por celula porque depois nos afastamos do centro.
        -------------------------------------------------------------- */
        float cx=Cel_X_Centro(ec), cy=Cel_Y_Centro(er);
        float tol = e->vel*0.60f;
        bool no_centro = (fabsf_(e->x-cx)<=tol) && (fabsf_(e->y-cy)<=tol);

        int cel_actual = er*COLS+ec;

        if(no_centro && cel_actual != e->ultima_cel){
            e->x=cx; e->y=cy;
            e->ultima_cel=cel_actual;
            Decidir_No_Centro(e,i,ec,er,pc,pr);
        }

        /* [4] se ficou sem direccao, decide ja — nao espera */
        if(e->dir_x==0 && e->dir_y==0){
            e->x=cx; e->y=cy;
            Decidir_No_Centro(e,i,ec,er,pc,pr);
            if(e->dir_x==0 && e->dir_y==0){
                /* cercado: tenta qualquer vizinho livre */
                int dx[]={1,-1,0,0}, dy[]={0,0,1,-1};
                for(int d=0;d<4;d++)
                    if(!Bloqueia_Inimigo(ec+dx[d],er+dy[d],e->tipo)){
                        e->dir_x=dx[d]; e->dir_y=dy[d]; break;
                    }
            }
        }

        /* ANDA TODOS OS FRAMES — e isto que da fluidez */
        float nx=e->x+e->dir_x*e->vel;
        float ny=e->y+e->dir_y*e->vel;

        if(Pode_Estar(nx,ny,false,e->tipo)){
            e->x=nx; e->y=ny;
        } else {
            /* bateu: realinha ao centro e força nova decisao no proximo
               teste, sem parar o movimento */
            e->x=cx; e->y=cy;
            e->ultima_cel=-1;
            e->dir_x=0; e->dir_y=0;
        }
    }
}

/* ============================================================================
   [16] UPDATE
============================================================================ */

static void Update_Parts(void){
    for(int i=0;i<MAX_PARTS;i++){
        Particula* p=&g_parts[i];
        if(p->vida<=0) continue;
        p->x+=p->dx; p->y+=p->dy;
        p->dy+=0.18f; p->dx*=0.98f;
        p->vida--;
    }
}

static void Update_Game(void){
    tick++;
    Audio_Tick();
    if(msg_timer>0) msg_timer--;
    if(shake>0) shake--;
    if(flash>0) flash--;
    if(combo_janela>0){ combo_janela--; if(!combo_janela) combo=0; }
    Update_Parts();

    if(game_over||esperando||pausado||fase_limpa) return;

    if(p_invenc>0) p_invenc--;

    Mover_Jogador();

    for(int i=0;i<MAX_BOMBAS;i++){
        if(!g_bombas[i].ativa) continue;
        int antes=g_bombas[i].timer;
        g_bombas[i].timer--;
        if((antes/10)!=(g_bombas[i].timer/10)) g_perigo_sujo=1;
        if(g_bombas[i].timer<=0) Explodir(i);
    }

    int pc=(int)((p_x+TILE*0.5f)/TILE);
    int pr=(int)((p_y+TILE*0.5f)/TILE);

    for(int r=0;r<ROWS;r++)
        for(int c=0;c<COLS;c++){
            if(!g_fogo[r][c].ativo) continue;
            g_fogo[r][c].timer--;
            if(g_fogo[r][c].timer<=0){
                g_fogo[r][c].ativo=false;
                g_perigo_sujo=1;
                continue;
            }
            if(c==pc&&r==pr) Perder_Vida();
            for(int i=0;i<MAX_INIM;i++){
                if(!g_inim[i].vivo) continue;
                int ec=(int)((g_inim[i].x+TILE*0.5f)/TILE);
                int er=(int)((g_inim[i].y+TILE*0.5f)/TILE);
                if(ec==c&&er==r) Matar_Inimigo(i);
            }
        }

    if(g_perigo_sujo) Recalcular_Perigo();

    Mover_Inimigos();

    for(int i=0;i<MAX_INIM;i++){
        if(!g_inim[i].vivo) continue;
        float ddx=g_inim[i].x-p_x;
        float ddy=g_inim[i].y-p_y;
        if(fabsf_(ddx)<TILE*0.58f && fabsf_(ddy)<TILE*0.58f){
            Perder_Vida();
            break;
        }
    }

    for(int i=0;i<MAX_POWER;i++){
        if(!g_power[i].ativo) continue;
        g_power[i].vida--;
        if(g_power[i].vida<=0){ g_power[i].ativo=false; continue; }

        if(g_power[i].gx==pc && g_power[i].gy==pr){
            int t=g_power[i].tipo;
            g_power[i].ativo=false;
            Tocar(S_POWER,1);
            score += 50;
            switch(t){
                case PU_BOMBA:
                    p_max_bombas++;
                    if(p_max_bombas>MAX_BOMBAS) p_max_bombas=MAX_BOMBAS;
                    break;
                case PU_FOGO:
                    p_range++;
                    if(p_range>8) p_range=8;
                    break;
                case PU_VELOC:
                    p_vel += 0.55f;
                    if(p_vel>VEL_JOGADOR_MAX) p_vel=VEL_JOGADOR_MAX;
                    break;
                case PU_ESCUDO: p_escudo=true; break;
                case PU_REMOTO: p_remoto=true; break;
            }
            Msg(pu_nome[t]);
            Spawn_Parts(MX+pc*TILE+TILE*0.5f, MY+pr*TILE+TILE*0.5f, pu_cor[t], 10);
        }
    }

    if(porta_aberta && pc==porta_gx && pr==porta_gy){
        fase_limpa=true;
        int bonus = 600 + vidas*200 + blocos_rest*5;
        score += bonus;
        Tocar(S_FASE,2);
        if(score>hiscore){ hiscore=score; Salvar_Hiscore(); }
        Msg("FASE CONCLUIDA!");
    }
}

/* ============================================================================
   [17] RENDER
============================================================================ */

static void Borda(int x,int y,int w,int h,uint32_t cor){
    if(w<=0||h<=0) return;
    graphics_fill_rect(x,y,w,1,cor);
    graphics_fill_rect(x,y+h-1,w,1,cor);
    graphics_fill_rect(x,y,1,h,cor);
    graphics_fill_rect(x+w-1,y,1,h,cor);
}

/* [5] sombra oval suave, para assentar o personagem no chao */
static void Sombra(int cx,int by,int larg){
    uint32_t s1=0x0C1C10, s2=0x102414;
    graphics_fill_rect(cx-larg/2,   by,   larg,   2, s2);
    graphics_fill_rect(cx-larg/2+3, by+2, larg-6, 2, s1);
}

static void Draw_Jogador(int px,int py,bool piscando){
    if(piscando && (tick/4)%2==0) return;

    uint32_t corpo = p_escudo ? 0x50B0F0 : 0xF0F0F8;
    uint32_t capac = 0x3888E0;
    uint32_t macacao = 0x2856B8;

    Sombra(px+20, py+37, 24);

    /* pernas com passo alternado */
    int passo = p_andando ? (p_anim/5)%4 : 0;
    int pe_e = (passo==1)?2:((passo==3)?-1:0);
    int pe_d = (passo==1)?-1:((passo==3)?2:0);
    graphics_fill_rect(px+10, py+31+pe_e, 8, 6, macacao);
    graphics_fill_rect(px+22, py+31+pe_d, 8, 6, macacao);
    graphics_fill_rect(px+9,  py+35+pe_e, 10, 3, 0x1C3878);
    graphics_fill_rect(px+21, py+35+pe_d, 10, 3, 0x1C3878);

    /* tronco: arredondado nos ombros */
    graphics_fill_rect(px+10, py+19, 20, 13, corpo);
    graphics_fill_rect(px+8,  py+21, 24, 9,  corpo);
    graphics_fill_rect(px+10, py+19, 20, 3,  Shade(corpo,35));
    /* cinto */
    graphics_fill_rect(px+9,  py+28, 22, 3, macacao);
    graphics_fill_rect(px+17, py+28, 6, 3, 0xFFD040);

    /* bracos: balancam com o passo */
    int br_e = (passo==1)?-1:((passo==3)?1:0);
    int br_d = (passo==1)?1:((passo==3)?-1:0);
    graphics_fill_rect(px+5,  py+21+br_e, 5, 8, corpo);
    graphics_fill_rect(px+30, py+21+br_d, 5, 8, corpo);
    graphics_fill_rect(px+5,  py+27+br_e, 5, 3, 0xFFC8A0);
    graphics_fill_rect(px+30, py+27+br_d, 5, 3, 0xFFC8A0);

    /* capacete: cupula em degraus */
    graphics_fill_rect(px+11, py+3,  18, 3, capac);
    graphics_fill_rect(px+9,  py+5,  22, 4, capac);
    graphics_fill_rect(px+8,  py+8,  24, 8, capac);
    graphics_fill_rect(px+11, py+3,  18, 2, Shade(capac,55));
    graphics_fill_rect(px+9,  py+5,  6,  3, Shade(capac,35));
    /* antena */
    graphics_fill_rect(px+19, py+0, 2, 4, 0xFFD040);
    graphics_fill_rect(px+18, py+0, 4, 2, 0xFFF080);

    /* viseira com olhar na direccao */
    graphics_fill_rect(px+10, py+9, 20, 7, 0xE8F4FF);
    graphics_fill_rect(px+10, py+9, 20, 2, 0xFFFFFF);
    int ox = p_dir_x*2;
    int oy = p_dir_y*1;
    graphics_fill_rect(px+13+ox, py+11+oy, 4, 4, 0x182848);
    graphics_fill_rect(px+23+ox, py+11+oy, 4, 4, 0x182848);
    graphics_fill_rect(px+14+ox, py+11+oy, 2, 2, 0x4878C0);
    graphics_fill_rect(px+24+ox, py+11+oy, 2, 2, 0x4878C0);

    if(p_escudo){
        uint32_t an=(tick/6)%2 ? 0x70D0FF : 0x40A0E0;
        Borda(px+3,py+1,34,38,an);
        Borda(px+2,py+0,36,40,Shade(an,-40));
    }
}

/* ---------------------------------------------------------------------------
   [3] INIMIGOS REDESENHADOS
   
   Linguagem visual dos fantasmas do Pac-Man: cupula em degraus, saia
   ondulada, olhos grandes com pupilas direccionais. Cada tipo tem
   silhueta e detalhes proprios para se distinguirem de relance.
--------------------------------------------------------------------------- */
static void Draw_Inimigo(int px,int py,int tipo,int estado,int anim,
                         int dir_x,int dir_y){
    uint32_t c=cor_inim[tipo];
    int bal=(anim/7)%2;
    int flut=(anim/14)%2;      /* respiracao vertical subtil */
    int yo=flut?0:1;

    Sombra(px+20, py+37, 22);

    /* aura de estado */
    if(estado==1 && (tick/4)%2==0){
        Borda(px+4,py+2+yo,32,34,0xFF6040);
    } else if(estado==2 && (tick/8)%2==0){
        Borda(px+5,py+3+yo,30,32,Shade(c,70));
    }

    if(tipo==IN_FANTASMA){
        /* --- PASS: translucido, saia longa ondulante --- */
        uint32_t cc=Mistura(c,0x1A3828,25);
        /* cupula */
        graphics_fill_rect(px+13,py+3+yo,14,3,Shade(cc,40));
        graphics_fill_rect(px+10,py+5+yo,20,4,cc);
        graphics_fill_rect(px+8, py+8+yo,24,16,cc);
        graphics_fill_rect(px+10,py+5+yo,20,2,Shade(cc,60));
        graphics_fill_rect(px+8, py+8+yo,4,10,Shade(cc,30));
        /* saia: 5 ondas longas */
        for(int k=0;k<5;k++){
            int alt=4+(((k+bal)%2)?3:0);
            graphics_fill_rect(px+8+k*5, py+24+yo, 5, alt, cc);
            graphics_fill_rect(px+8+k*5, py+24+yo+alt-1, 5, 1, Shade(cc,-40));
        }
        /* olhos vazios, sem pupila — e o que atravessa paredes */
        graphics_fill_rect(px+12,py+12+yo,6,7,0xE8F0FF);
        graphics_fill_rect(px+22,py+12+yo,6,7,0xE8F0FF);
        graphics_fill_rect(px+13+dir_x,py+14+yo+dir_y,4,4,0x6048A0);
        graphics_fill_rect(px+23+dir_x,py+14+yo+dir_y,4,4,0x6048A0);
        /* boca pequena */
        graphics_fill_rect(px+17,py+21+yo,6,2,Shade(cc,-50));
        return;
    }

    /* --- corpo base comum: cupula + saia de 4 ondas --- */
    int topo_y = py+4+yo;
    int corpo_y = py+9+yo;
    int corpo_h = 16;

    if(tipo==IN_PATRULHA){
        /* ONIL: cupula mais achatada, com crista */
        graphics_fill_rect(px+12,topo_y+1,16,3,c);
        graphics_fill_rect(px+9, topo_y+3,22,4,c);
        graphics_fill_rect(px+8, corpo_y,24,corpo_h,c);
        /* crista dorsal */
        graphics_fill_rect(px+14,topo_y-2,12,3,Shade(c,-45));
        graphics_fill_rect(px+16,topo_y-4,8,3,Shade(c,-25));
    } else {
        /* cupula padrao em degraus */
        graphics_fill_rect(px+13,topo_y,14,3,c);
        graphics_fill_rect(px+10,topo_y+2,20,4,c);
        graphics_fill_rect(px+8, corpo_y,24,corpo_h,c);
    }

    /* brilho superior e lateral */
    graphics_fill_rect(px+13,topo_y,14,2,Shade(c,55));
    graphics_fill_rect(px+8, corpo_y,4,corpo_h-4,Shade(c,30));
    graphics_fill_rect(px+28,corpo_y,4,corpo_h-4,Shade(c,-35));

    /* saia ondulada de 4 ondas */
    for(int k=0;k<4;k++){
        int yy=py+25+yo+(((k+bal)%2)?2:0);
        graphics_fill_rect(px+8+k*6, yy, 6, 4, c);
        graphics_fill_rect(px+8+k*6, yy+3, 6, 1, Shade(c,-45));
    }

    /* --- detalhes por tipo --- */
    if(tipo==IN_CACADOR){
        /* KONDORIA: antena dupla luminosa, pulsante */
        uint32_t lc=(tick/5)%2 ? 0xFFFF90 : 0xFFD040;
        graphics_fill_rect(px+12,topo_y-5,3,6,Shade(c,50));
        graphics_fill_rect(px+25,topo_y-5,3,6,Shade(c,50));
        graphics_fill_rect(px+11,topo_y-7,5,3,lc);
        graphics_fill_rect(px+24,topo_y-7,5,3,lc);
    }
    else if(tipo==IN_LENTO){
        /* BALLOOM: antena simples com bolinha, olhar sonolento */
        graphics_fill_rect(px+19,topo_y-4,2,5,Shade(c,40));
        graphics_fill_rect(px+18,topo_y-6,4,3,Shade(c,70));
    }

    /* --- olhos --- */
    int eye_y = py+13+yo;
    if(tipo==IN_LENTO){
        /* semi-cerrados: sonolento */
        graphics_fill_rect(px+11,eye_y+2,7,5,0xFFFFFF);
        graphics_fill_rect(px+22,eye_y+2,7,5,0xFFFFFF);
        graphics_fill_rect(px+11,eye_y+1,7,2,Shade(c,-30));
        graphics_fill_rect(px+22,eye_y+1,7,2,Shade(c,-30));
        graphics_fill_rect(px+13+dir_x,eye_y+3+dir_y,3,3,0x181828);
        graphics_fill_rect(px+24+dir_x,eye_y+3+dir_y,3,3,0x181828);
    }
    else if(tipo==IN_CACADOR){
        /* grandes e intensos */
        graphics_fill_rect(px+10,eye_y,8,8,0xFFFFFF);
        graphics_fill_rect(px+22,eye_y,8,8,0xFFFFFF);
        graphics_fill_rect(px+12+dir_x*2,eye_y+2+dir_y*2,4,4,0x101020);
        graphics_fill_rect(px+24+dir_x*2,eye_y+2+dir_y*2,4,4,0x101020);
        /* brilho na pupila */
        graphics_fill_rect(px+12+dir_x*2,eye_y+2+dir_y*2,2,2,0x405070);
        graphics_fill_rect(px+24+dir_x*2,eye_y+2+dir_y*2,2,2,0x405070);
        /* boca de dentes */
        graphics_fill_rect(px+14,py+22+yo,12,3,0x201020);
        for(int k=0;k<3;k++)
            graphics_fill_rect(px+15+k*4,py+22+yo,2,2,0xFFFFFF);
    }
    else {
        /* ONIL: alerta, sobrancelha inclinada */
        graphics_fill_rect(px+11,eye_y,7,7,0xFFFFFF);
        graphics_fill_rect(px+22,eye_y,7,7,0xFFFFFF);
        graphics_fill_rect(px+13+dir_x,eye_y+2+dir_y,3,3,0x181828);
        graphics_fill_rect(px+24+dir_x,eye_y+2+dir_y,3,3,0x181828);
        graphics_fill_rect(px+11,eye_y-1,7,2,Shade(c,-50));
        graphics_fill_rect(px+22,eye_y-1,7,2,Shade(c,-50));
        /* boca reta */
        graphics_fill_rect(px+16,py+22+yo,8,2,Shade(c,-60));
    }
}

static void Render_Painel(void){
    graphics_fill_rect(PX,PY,PW,GH,0x101828);
    Borda(PX,PY,PW,GH,0x405070);

    int y=PY+12;
    char b[80];

    sys_draw_string(PX+12,y,"BOMBERMAN",0xFF9030,1); y+=14;
    sys_draw_string(PX+12,y,"LBF v3.1",0x607090,1); y+=20;

    sys_draw_string(PX+12,y,"PONTOS",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),score);
    sys_draw_string(PX+12,y,b,0xFFFFFF,1); y+=16;

    sys_draw_string(PX+12,y,"RECORDE",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),hiscore);
    sys_draw_string(PX+12,y,b,0xFFD700,1); y+=16;

    sys_draw_string(PX+12,y,"FASE",0x8090A0,1);
    sys_draw_string(PX+90,y,"VIDAS",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),fase);
    s_cat(b,sizeof(b),"/"); num_cat(b,sizeof(b),N_FASES);
    sys_draw_string(PX+12,y,b,0x40D0FF,1);
    for(int i=0;i<vidas&&i<6;i++){
        int nx=PX+90+i*15;
        graphics_fill_rect(nx+2,y,9,4,0x3888E0);
        graphics_fill_rect(nx,y+4,13,5,0xF0F0F8);
    }
    y+=18;

    sys_draw_string(PX+12,y,"ARSENAL",0x8090A0,1); y+=12;
    b[0]='\0'; s_copy(b,sizeof(b),"BOMBAS "); num_cat(b,sizeof(b),p_max_bombas);
    s_cat(b,sizeof(b),"  FOGO "); num_cat(b,sizeof(b),p_range);
    sys_draw_string(PX+12,y,b,0xE08050,1); y+=12;
    b[0]='\0'; s_copy(b,sizeof(b),"VELOC ");
    num_cat(b,sizeof(b),(int)(p_vel*10.0f));
    sys_draw_string(PX+12,y,b,0x40C0E0,1);
    if(p_escudo) sys_draw_string(PX+90,y,"ESCUDO",0x40A0E0,1);
    if(p_remoto) sys_draw_string(PX+150,y,"REMOTO",0xB060E0,1);
    y+=18;

    sys_draw_string(PX+12,y,"INIMIGOS",0x8090A0,1);
    b[0]='\0'; num_cat(b,sizeof(b),inim_vivos);
    sys_draw_string(PX+90,y,b,inim_vivos?0xE06080:0x50D060,1);
    y+=13;

    for(int i=0;i<MAX_INIM && y<PY+GH-150;i++){
        if(!g_inim[i].vivo) continue;
        int t=g_inim[i].tipo;
        /* miniatura com a cupula, para reconhecer no painel */
        graphics_fill_rect(PX+13,y+1,8,2,cor_inim[t]);
        graphics_fill_rect(PX+12,y+3,10,6,cor_inim[t]);
        graphics_fill_rect(PX+14,y+4,2,2,0xFFFFFF);
        graphics_fill_rect(PX+18,y+4,2,2,0xFFFFFF);
        sys_draw_string(PX+26,y,nome_inim[t],0x90A0B0,1);
        const char* est = g_inim[i].estado==1 ? "FOGE" :
                          (g_inim[i].estado==2 ? "CACA" : "");
        uint32_t ce = g_inim[i].estado==1 ? 0xFF6040 : 0xFFD040;
        if(est[0]) sys_draw_string(PX+112,y,est,ce,1);
        y+=11;
    }
    y+=8;

    sys_draw_string(PX+12,y,"POWER-UPS",0x8090A0,1); y+=12;
    for(int i=0;i<N_PU;i++){
        graphics_fill_rect(PX+12,y,10,9,pu_cor[i]);
        sys_draw_string(PX+14,y+1,pu_letra[i],0x000000,1);
        sys_draw_string(PX+28,y+1,pu_nome[i],0x90A0B0,1);
        y+=11;
    }
    y+=10;

    sys_draw_string(PX+12,y,"WASD mover",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"ESP bomba ENTER remoto",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"ESC pause M som R reset",0x607080,1); y+=13;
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
        uint32_t c=0x060C10 + (uint32_t)(i*2)*0x010201;
        graphics_fill_rect(GX,GY+i*(GH/8),GW,GH/8,c);
    }

    for(int i=0;i<8;i++){
        int fh=MH/8;
        int fy=MY+i*fh;
        if(i==7) fh=MH-7*(MH/8);
        uint32_t c=0x14301C + (uint32_t)i*0x010201;
        graphics_fill_rect(MX,fy,MW,fh,c);
    }

    for(int r=0;r<ROWS;r++)
        for(int c=0;c<COLS;c++)
            if((r+c)%2==0 && g_mapa[r][c]==C_VAZIO)
                graphics_fill_rect(MX+c*TILE,MY+r*TILE,TILE,TILE,0x183820);

    /* aviso de perigo */
    for(int r=0;r<ROWS;r++)
        for(int c=0;c<COLS;c++){
            if(g_perigo[r][c]<=0) continue;
            if(g_fogo[r][c].ativo) continue;
            if(g_mapa[r][c]!=C_VAZIO) continue;
            int p=g_perigo[r][c];
            if(p<35) continue;
            int px=MX+c*TILE+sx, py=MY+r*TILE+sy;
            uint32_t tint = (p>70) ? 0x502018 : 0x382018;
            graphics_fill_rect(px+2,py+2,TILE-4,1,tint);
            graphics_fill_rect(px+2,py+TILE-3,TILE-4,1,tint);
            graphics_fill_rect(px+2,py+2,1,TILE-4,tint);
            graphics_fill_rect(px+TILE-3,py+2,1,TILE-4,tint);
        }

    if(porta_revelada){
        int px=MX+porta_gx*TILE+sx, py=MY+porta_gy*TILE+sy;
        uint32_t pc = porta_aberta ? 0xFFD700 : 0x806040;
        graphics_fill_rect(px+6,py+4,28,34,pc);
        graphics_fill_rect(px+9,py+7,22,28,Shade(pc,-40));
        graphics_fill_rect(px+26,py+20,4,4,Shade(pc,60));
        if(porta_aberta && (tick/8)%2==0)
            Borda(px+4,py+2,32,38,0xFFFF80);
    }

    for(int r=0;r<ROWS;r++)
        for(int c=0;c<COLS;c++){
            int px=MX+c*TILE+sx, py=MY+r*TILE+sy;
            int t=g_mapa[r][c];
            if(t==C_MURO){
                graphics_fill_rect(px,py,TILE,TILE,0x606878);
                graphics_fill_rect(px,py,TILE,3,0x808898);
                graphics_fill_rect(px,py,3,TILE,0x707888);
                graphics_fill_rect(px,py+TILE-3,TILE,3,0x383C48);
                graphics_fill_rect(px+TILE-3,py,3,TILE,0x484C58);
                graphics_fill_rect(px+6,py+6,3,3,0x909AA8);
                graphics_fill_rect(px+TILE-9,py+TILE-9,3,3,0x505868);
            } else if(t==C_BLOCO){
                graphics_fill_rect(px+1,py+1,TILE-2,TILE-2,0xA06838);
                graphics_fill_rect(px+1,py+1,TILE-2,3,0xC08850);
                graphics_fill_rect(px+1,py+TILE-4,TILE-2,3,0x704820);
                graphics_fill_rect(px+1,py+13,TILE-2,2,0x805028);
                graphics_fill_rect(px+1,py+26,TILE-2,2,0x805028);
                graphics_fill_rect(px+19,py+2,2,11,0x805028);
                graphics_fill_rect(px+10,py+15,2,11,0x805028);
                graphics_fill_rect(px+28,py+15,2,11,0x805028);
                graphics_fill_rect(px+19,py+28,2,10,0x805028);
            }
        }

    for(int i=0;i<MAX_POWER;i++){
        if(!g_power[i].ativo) continue;
        if(g_power[i].vida<120 && (tick/5)%2==0) continue;
        int px=MX+g_power[i].gx*TILE+sx;
        int py=MY+g_power[i].gy*TILE+sy;
        uint32_t c=pu_cor[g_power[i].tipo];
        int pulso=(tick/10)%2;
        graphics_fill_rect(px+7,py+7,26,26,c);
        graphics_fill_rect(px+7,py+7,26,3,Shade(c,60));
        Borda(px+6,py+6,28,28,pulso?Shade(c,80):Shade(c,-30));
        sys_draw_string(px+16,py+16,pu_letra[g_power[i].tipo],0x000000,1);
    }

    for(int i=0;i<MAX_BOMBAS;i++){
        if(!g_bombas[i].ativa) continue;
        int px=MX+(int)g_bombas[i].x+sx;
        int py=MY+(int)g_bombas[i].y+sy;
        bool urgente = g_bombas[i].timer<35;
        int pulso = urgente ? ((tick/3)%2) : ((tick/10)%2);
        uint32_t corpo = pulso ? 0x383848 : 0x181820;
        Sombra(px+20,py+35,22);
        /* corpo esferico em degraus */
        graphics_fill_rect(px+12,py+10,16,3,corpo);
        graphics_fill_rect(px+9, py+13,22,16,corpo);
        graphics_fill_rect(px+12,py+29,16,4,corpo);
        graphics_fill_rect(px+13,py+15,6,5,Shade(corpo,70));
        graphics_fill_rect(px+19,py+6,3,5,0x806040);
        uint32_t faisca = urgente ? 0xFF4020 : 0xFFC040;
        graphics_fill_rect(px+17,py+3,7,4,faisca);
        if(pulso) graphics_fill_rect(px+19,py+1,3,3,0xFFFF80);
        if(g_bombas[i].remota)
            graphics_fill_rect(px+17,py+20,6,6,0xB060E0);
    }

    for(int r=0;r<ROWS;r++)
        for(int c=0;c<COLS;c++){
            if(!g_fogo[r][c].ativo) continue;
            int px=MX+c*TILE+sx, py=MY+r*TILE+sy;
            int t=g_fogo[r][c].timer;
            float inten = (float)t/26.0f;
            uint32_t ext = (inten>0.6f)?0xFF6020:((inten>0.3f)?0xE04010:0xA02808);
            uint32_t mei = (inten>0.6f)?0xFFC040:((inten>0.3f)?0xE09020:0xA06010);
            uint32_t nuc = (inten>0.5f)?0xFFFFC0:0xFFD080;

            graphics_fill_rect(px,py,TILE,TILE,ext);
            if(g_fogo[r][c].tipo==0){
                graphics_fill_rect(px+4,py+4,TILE-8,TILE-8,mei);
                graphics_fill_rect(px+12,py+12,TILE-24,TILE-24,nuc);
            } else {
                int d=g_fogo[r][c].dir;
                if(d==0||d==1){
                    graphics_fill_rect(px+8,py,TILE-16,TILE,mei);
                    graphics_fill_rect(px+15,py,TILE-30,TILE,nuc);
                } else {
                    graphics_fill_rect(px,py+8,TILE,TILE-16,mei);
                    graphics_fill_rect(px,py+15,TILE,TILE-30,nuc);
                }
            }
        }

    for(int i=0;i<MAX_INIM;i++){
        if(!g_inim[i].vivo) continue;
        Draw_Inimigo(MX+(int)g_inim[i].x+sx, MY+(int)g_inim[i].y+sy,
                     g_inim[i].tipo, g_inim[i].estado, g_inim[i].anim,
                     g_inim[i].dir_x, g_inim[i].dir_y);
    }

    if(!game_over)
        Draw_Jogador(MX+(int)p_x+sx, MY+(int)p_y+sy, p_invenc>0);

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

    Borda(MX-2,MY-2,MW+4,MH+4,0x405878);
    Borda(GX-2,GY-2,GW+4,GH+4,0x506890);
    Borda(GX-1,GY-1,GW+2,GH+2,0x283848);

    if(msg_timer>0){
        int tw=(int)strlen(msg)*8;
        int mx=GX+(GW-tw)/2;
        graphics_fill_rect(mx-8,GY+8,tw+16,16,0x000000);
        sys_draw_string(mx,GY+12,msg,0xFFD700,1);
    }

    int cx=MX+MW/2, cy=MY+MH/2;
    if(esperando&&!game_over){
        graphics_fill_rect(cx-150,cy-60,300,120,0x102040);
        Borda(cx-150,cy-60,300,120,0x4080D0);
        sys_draw_string(cx-56,cy-44,"BOMBERMAN LBF",0xFF9030,1);
        sys_draw_string(cx-104,cy-16,"Inimigos fluidos com IA de fuga",0x90A0B0,1);
        sys_draw_string(cx-100,cy+0,"e caca pelo caminho real",0x7090B0,1);
        sys_draw_string(cx-76,cy+30,"ESPACO para comecar",0xFFFF00,1);
    } else if(pausado){
        graphics_fill_rect(cx-110,cy-30,220,60,0x102040);
        Borda(cx-110,cy-30,220,60,0x4080D0);
        sys_draw_string(cx-28,cy-16,"PAUSADO",0xFFFFFF,1);
        sys_draw_string(cx-72,cy+6,"ESC para continuar",0xFFD700,1);
    } else if(game_over){
        graphics_fill_rect(cx-140,cy-60,280,120,0x301010);
        Borda(cx-140,cy-60,280,120,0xA03030);
        sys_draw_string(cx-36,cy-44,"GAME OVER",0xFFFFFF,1);
        char b[64];
        s_copy(b,sizeof(b),"PONTOS: "); num_cat(b,sizeof(b),score);
        sys_draw_string(cx-60,cy-18,b,0xFFD700,1);
        s_copy(b,sizeof(b),"FASE: "); num_cat(b,sizeof(b),fase);
        sys_draw_string(cx-40,cy-2,b,0x40D0FF,1);
        s_copy(b,sizeof(b),"COMBO MAX: "); num_cat(b,sizeof(b),combo_max);
        sys_draw_string(cx-64,cy+14,b,0xFF8000,1);
        sys_draw_string(cx-64,cy+38,"R para recomecar",0xFFFF00,1);
    } else if(fase_limpa){
        graphics_fill_rect(cx-150,cy-55,300,110,0x103010);
        Borda(cx-150,cy-55,300,110,0x30A030);
        char b[64];
        if(fase>=N_FASES){
            sys_draw_string(cx-56,cy-40,"JOGO COMPLETO!",0xFFFFFF,1);
            s_copy(b,sizeof(b),"TOTAL: "); num_cat(b,sizeof(b),score);
            sys_draw_string(cx-56,cy-12,b,0xFFD700,1);
            sys_draw_string(cx-100,cy+24,"ESPACO para jogar de novo",0xFFFF00,1);
        } else {
            sys_draw_string(cx-56,cy-40,"FASE CONCLUIDA",0xFFFFFF,1);
            s_copy(b,sizeof(b),"BONUS: ");
            num_cat(b,sizeof(b),600+vidas*200+blocos_rest*5);
            sys_draw_string(cx-56,cy-12,b,0xFFD700,1);
            sys_draw_string(cx-104,cy+24,"ESPACO para a proxima fase",0xFFFF00,1);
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
   [18] IPC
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
   [19] COMANDOS DISCRETOS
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
        if(fase_limpa){
            Audio_Stop();
            if(fase>=N_FASES) Novo_Jogo();
            else Nova_Fase(fase+1);
            return;
        }
        if(esperando){ esperando=false; Tocar(S_INICIO,1); Msg("VAI!"); return; }
        if(pausado){ pausado=false; Msg("CONTINUANDO"); return; }
        return;
    }
}

/* ============================================================================
   [20] MAIN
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
            if(!focado){
                k_esq=k_dir=k_cima=k_baixo=false;
                kb_ant=0;
            }
        }

        if(focado){
            uint64_t kb = sys_key_state();

            k_esq   = (kb & KB_LEFT)  != 0;
            k_dir   = (kb & KB_RIGHT) != 0;
            k_cima  = (kb & KB_UP)    != 0;
            k_baixo = (kb & KB_DOWN)  != 0;

            if((kb & KB_SPACE) && !(kb_ant & KB_SPACE))
                Plantar_Bomba();

            if((kb & KB_ENTER) && !(kb_ant & KB_ENTER))
                Detonar_Remoto();

            if((kb & KB_ESC) && !(kb_ant & KB_ESC)){
                if(!game_over&&!esperando&&!fase_limpa){
                    pausado=!pausado;
                    if(pausado) Audio_Stop();
                    Msg(pausado?"PAUSADO":"CONTINUANDO");
                }
            }

            kb_ant = kb;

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
                    else if(!pausado) Plantar_Bomba();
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
