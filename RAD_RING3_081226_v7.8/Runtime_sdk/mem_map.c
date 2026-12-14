/* ============================================================================
   MEMMAP LBF v2.0 — Mapa de Memoria do Sistema
   
   ---------------------------------------------------------------------------
   AMBITO DESTA VERSAO
   
   Adaptado a base Kernel 3.9 + Runtime 7.8. As syscalls de diagnostico
   de memoria da 4.1 (SYS_HEAP_INFO 104 e SYS_STACK_INFO 97) nao existem
   aqui, portanto foram removidas em vez de mostradas como indisponiveis.
   
   O espaco libertado foi para a LISTA DE PROCESSOS, que agora ocupa a
   largura toda e mostra todos os PIDs com slot de VRAM cruzado.
   
   ---------------------------------------------------------------------------
   FONTES — todas confirmadas em system/liblib.h
   
     sys_get_total_memory / free / used   (54/55/56)  RAM fisica
     sys_get_ps_data                      (25)        pid, name, state, cr3
     get_video_info                       (63)        framebuffer
     sys_disk_info                        (98)        estado das unidades
     tabela IPC em 0x4000                             slots de VRAM
   
   Nenhuma syscall nova. Tudo read-only.
   
   ---------------------------------------------------------------------------
   O QUE MOSTRA
   
   [RAM]      total, usado, livre, ocupacao, historico no tempo
   [REGIOES]  enderecos fixos do kernel + framebuffer medido
   [VRAM]     32 slots, clique para ver o processo e os buffers
   [PROCESSOS] todos os PIDs: ring inferido, CR3, slot, foco, nome
   [DISCOS]   C/D/E: montada, escrevivel, reservada por quem
   
   ---------------------------------------------------------------------------
   SOBRE OS CR3
   
   TProcessInfo nao expoe o ring. Inferimos por dois criterios:
     1. nome conhecido dos processos Ring 0 do boot
     2. CR3 igual ao menor observado (o do kernel)
   
   Os Ring 0 partilham o mapa do kernel POR DESENHO — nao e sobreposicao.
   So os apps Ring 3 entram na verificacao de CR3 distintos.
   
   ---------------------------------------------------------------------------
   ATALHOS
     F5 actualizar   A auto   D detalhes   R relatorio   L limpar
     clique num slot de VRAM -> realca o processo correspondente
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

#define APP_NAME   "MemMap LBF"
#define APP_VER    "v2.0"
#define APP_TITLE  "MemMap LBF v2.0 - Mapa de Memoria e Processos"
#define APP_SHORT  "MemMap v2.0"
#define BUILD_TAG  "MEMMAP-BASE39"

#define WIN_W      960
#define WIN_H      800

#define MSG_LEN    256
#define MEMO_CAP   20000

#define CLICK_COOLDOWN 8
#define CLICK_QUIET    3
#define K_F5           133

#define LY_TOOLBAR  38
#define TOOLBAR_H   28

#define LY_SEC_RAM  78
#define LY_CARDS    96
#define CARDS_H     66
#define LY_BARRA    170
#define BARRA_H     24

#define LY_SEC_REG  206
#define LY_REG      224
#define REG_H       136      /* 6 regioes + faixa do historico */
#define HIST_H      32

#define LY_SEC_VRAM 372
#define LY_VRAM     390
#define VRAM_H      92

#define LY_SEC_PROC 494
#define LY_PROC     512
#define PROC_H      178      /* largura toda, todos os processos */

#define LY_SEC_DISK 702
#define LY_DISK     720
#define DISK_H      34

#define LY_LOG      762
#define LOG_H       20
#define LY_STATUS   786

#define MX          14
#define CONTENT_W   (WIN_W - MX*2)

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
#define C_GRADE        0xD8D8D8

#define C_AZUL         0x1B4F8A
#define C_VERDE        0x1D7A3E
#define C_VERDE_CLARO  0x35B05F
#define C_AMBAR        0xC07800
#define C_VERMELHO     0xA32020
#define C_CIANO        0x1B7A8A
#define C_ROXO         0x6B3FA0
#define C_LINHA_SEL    0xE4EEF8
#define C_GRAF_FUNDO   0xFAFAFA

int my_app_slot = -1;
TGUIEnvironment MyApp;

static TGUIControl *BtnAtual, *BtnAuto, *BtnDet, *BtnRelat, *BtnClear;
static TGUIControl *MemoLog, *LblStatus;

/* ============================================================================
   [2] ESTADO
============================================================================ */

static uint64_t g_ram_total = 0, g_ram_free = 0, g_ram_used = 0;
static bool     g_ram_ok = false;

static vesa_info_t g_fb;
static bool g_fb_ok = false;

static TProcessInfo g_ps[32];
static int g_ps_n = 0;

typedef struct {
    int      activo;
    int      pid;
    int      w, h;
    uint64_t buf0, buf1;
    char     titulo[32];
} SlotInfo;
static SlotInfo g_slots[MAX_EXTERNAL_APPS];
static int g_slots_activos = 0;
static int g_slot_sel = -1;
static int g_pid_realce = -1;      /* pid do slot seleccionado */

/* discos */
static disk_info_t g_dk[3];
static bool g_dk_ok[3] = {false,false,false};

static uint32_t g_leituras = 0;
static uint64_t g_tick_base = 0;
static char     g_status[MSG_LEN] = "Pronto.";

static const int  AUTO_TICKS[4] = { 0, 62, 125, 312 };
static const char* AUTO_NOME[4] = { "AUTO: OFF", "AUTO: 1s", "AUTO: 2s", "AUTO: 5s" };
static int g_auto = 0, g_auto_conta = 0;

#define HIST_LEN 60
static uint64_t g_hist[HIST_LEN];
static int g_hist_n = 0, g_hist_head = 0;

/* verificacao de cr3, apenas Ring 3 */
static int  g_cr3_apps       = 0;
static int  g_cr3_distintos  = 0;
static int  g_cr3_repetidos  = 0;
static int  g_ring0_n        = 0;
static bool g_cr3_verificado = false;

static void Flush_Grafico(void);
static void Set_Status(const char* m);
static void log_line(const char* m);

/* ============================================================================
   [3] HELPERS
============================================================================ */

static void s_copy(char* o, size_t n, const char* i){
    if(!o||n==0)return;
    if(!i)i="";
    strncpy(o,i,n-1); o[n-1]='\0';
}
static void s_cat(char* o, size_t n, const char* i){
    if(!o||n==0||!i)return;
    size_t u=strlen(o);
    if(u>=n-1)return;
    strncat(o,i,n-u-1); o[n-1]='\0';
}
static void u64_cat(char* o, size_t n, uint64_t v){
    char b[24]; itoa(v,b,10); s_cat(o,n,b);
}
static void hex_cat(char* o, size_t n, uint64_t v){
    static const char hx[]="0123456789ABCDEF";
    char h[20]; int k=0;
    if(v==0) h[k++]='0';
    else { char t[20]; int j=0; while(v>0&&j<16){t[j++]=hx[v&0xF];v>>=4;} while(j>0)h[k++]=t[--j]; }
    h[k]=0; s_cat(o,n,h);
}
static void hex8_cat(char* o, size_t n, uint64_t v){
    static const char hx[]="0123456789ABCDEF";
    char h[9];
    for(int i=7;i>=0;i--){ h[i]=hx[v&0xF]; v>>=4; }
    h[8]=0; s_cat(o,n,h);
}
static void fmt_bytes(char* o, size_t n, uint64_t b){
    o[0]='\0';
    if(b>=1073741824ULL){
        u64_cat(o,n,b/1073741824ULL); s_cat(o,n,".");
        u64_cat(o,n,(b%1073741824ULL)/107374183ULL); s_cat(o,n," GB");
    } else if(b>=1048576){
        u64_cat(o,n,b/1048576); s_cat(o,n,".");
        u64_cat(o,n,(b%1048576)/104857); s_cat(o,n," MB");
    } else if(b>=1024){
        u64_cat(o,n,b/1024); s_cat(o,n,".");
        u64_cat(o,n,(b%1024)/102); s_cat(o,n," KB");
    } else { u64_cat(o,n,b); s_cat(o,n," B"); }
}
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
        GUI_Memo_AddStr(MemoLog,"(registo truncado)\n");
    }
    GUI_Memo_AddStr(MemoLog,s);
}
static void log_raw(const char* m){
    char b[600]; s_copy(b,sizeof(b),m); s_cat(b,sizeof(b),"\n");
    Memo_Append(b);
}
static void log_line(const char* m){
    uint64_t seg=(get_system_ticks()-g_tick_base)/100;
    char b[600];
    s_copy(b,sizeof(b),"[");
    u64_cat(b,sizeof(b),seg/60); s_cat(b,sizeof(b),":");
    uint64_t ss=seg%60; if(ss<10)s_cat(b,sizeof(b),"0");
    u64_cat(b,sizeof(b),ss); s_cat(b,sizeof(b),"] ");
    s_cat(b,sizeof(b),m);
    log_raw(b);
}

static void Hist_Push(uint64_t v){
    g_hist[g_hist_head]=v;
    g_hist_head=(g_hist_head+1)%HIST_LEN;
    if(g_hist_n<HIST_LEN)g_hist_n++;
}
static uint64_t Hist_Get(int i){
    if(i<0||i>=g_hist_n)return 0;
    int st=(g_hist_n<HIST_LEN)?0:g_hist_head;
    return g_hist[(st+i)%HIST_LEN];
}

/* ============================================================================
   [4] DETECCAO DE RING
   
   TProcessInfo tem pid, name, state, cr3 — mas nao o ring.
   Dois criterios, por ordem de fiabilidade:
     1. nome conhecido dos processos Ring 0 criados no boot
     2. CR3 igual ao menor observado (o do kernel, criado primeiro)
============================================================================ */

static const char* g_nomes_ring0[] = {
    "Kernel_Task", "Zombie_Reaper", "Shell", "App_Launcher", "App_Exec"
};
#define N_NOMES_RING0 5

static bool Nome_Eh_Ring0(const char* n){
    if(!n||!n[0]) return false;
    for(int i=0;i<N_NOMES_RING0;i++)
        if(strcmp(n, g_nomes_ring0[i])==0) return true;
    return false;
}

static uint64_t CR3_Kernel(void){
    uint64_t menor = 0xFFFFFFFFFFFFFFFFULL;
    for(int i=0;i<g_ps_n;i++){
        if(g_ps[i].state==0) continue;
        uint64_t c=g_ps[i].cr3;
        if(c && c<menor) menor=c;
    }
    return (menor==0xFFFFFFFFFFFFFFFFULL) ? 0 : menor;
}

static bool Processo_Eh_Ring0(int i){
    if(i<0||i>=g_ps_n) return false;
    if(Nome_Eh_Ring0(g_ps[i].name)) return true;
    uint64_t ck = CR3_Kernel();
    if(ck && g_ps[i].cr3==ck) return true;
    return false;
}

/* Slot de VRAM deste pid, ou -1 */
static int Slot_Do_Pid(uint64_t pid){
    if(pid==0) return -1;
    for(int i=0;i<MAX_EXTERNAL_APPS;i++)
        if(g_slots[i].activo && (uint64_t)g_slots[i].pid==pid) return i;
    return -1;
}

static void Verificar_CR3(void){
    g_cr3_apps=0; g_cr3_distintos=0; g_cr3_repetidos=0;
    g_ring0_n=0; g_cr3_verificado=false;

    uint64_t vistos[32];
    int nv=0;

    for(int i=0;i<g_ps_n;i++){
        if(g_ps[i].state==0) continue;
        uint64_t c=g_ps[i].cr3;
        if(c==0) continue;
        if(Processo_Eh_Ring0(i)){ g_ring0_n++; continue; }
        g_cr3_apps++;
        bool ja=false;
        for(int k=0;k<nv;k++) if(vistos[k]==c){ ja=true; break; }
        if(ja) g_cr3_repetidos++;
        else if(nv<32) vistos[nv++]=c;
    }
    g_cr3_distintos=nv;
    g_cr3_verificado=(g_cr3_apps>0);
}

/* ============================================================================
   [5] COLETA — tudo read-only
============================================================================ */

static void Coletar_RAM(void){
    g_ram_total = sys_get_total_memory();
    g_ram_free  = sys_get_free_memory();
    g_ram_used  = sys_get_used_memory();
    g_ram_ok = (g_ram_total > 0);
    if(g_ram_ok) Hist_Push(g_ram_used);
}

static void Coletar_FB(void){
    g_fb_ok = (get_video_info(&g_fb) == 0);
}

static void Coletar_Processos(void){
    g_ps_n = sys_get_ps_data(g_ps, 32);
    if(g_ps_n<0) g_ps_n=0;
    if(g_ps_n>32) g_ps_n=32;
}

static void Coletar_Slots(void){
    g_slots_activos=0;
    ipc_lock(&IPC_CONTROL->lock);
    for(int i=0;i<MAX_EXTERNAL_APPS;i++){
        g_slots[i].activo = IPC_WINDOW_LIST[i].is_active ? 1 : 0;
        g_slots[i].pid    = IPC_WINDOW_LIST[i].pid;
        g_slots[i].w      = IPC_WINDOW_LIST[i].width;
        g_slots[i].h      = IPC_WINDOW_LIST[i].height;
        g_slots[i].buf0   = IPC_WINDOW_LIST[i].buffer_ptr_0;
        g_slots[i].buf1   = IPC_WINDOW_LIST[i].buffer_ptr_1;
        s_copy(g_slots[i].titulo,sizeof(g_slots[i].titulo),
               (const char*)IPC_WINDOW_LIST[i].title);
        if(g_slots[i].activo && g_slots[i].pid) g_slots_activos++;
    }
    ipc_unlock(&IPC_CONTROL->lock);
}

static void Coletar_Discos(void){
    for(int d=0;d<3;d++)
        g_dk_ok[d] = (sys_disk_info((uint8_t)d, &g_dk[d]) == 0);
}

static void Coletar_Tudo(void){
    Coletar_RAM();
    Coletar_FB();
    Coletar_Processos();
    Coletar_Slots();
    Coletar_Discos();
    Verificar_CR3();
    g_leituras++;
}

/* ============================================================================
   [6] REGIOES CONHECIDAS
   
   Sem as duas entradas do heap: dependiam do SYS_HEAP_INFO.
   Ficam 6, todas verificaveis nesta base.
============================================================================ */

#define REG_MAX 8

typedef struct {
    const char* nome;
    uint64_t    base;
    uint64_t    tamanho;
    uint32_t    cor;
    int         dinamico;
} Regiao;

static Regiao g_reg[REG_MAX];
static int g_reg_n = 0;

static void Reg_Add(const char* nome, uint64_t base, uint64_t tam,
                    uint32_t cor, int din){
    if(g_reg_n >= REG_MAX) return;
    g_reg[g_reg_n].nome=nome; g_reg[g_reg_n].base=base;
    g_reg[g_reg_n].tamanho=tam; g_reg[g_reg_n].cor=cor;
    g_reg[g_reg_n].dinamico=din;
    g_reg_n++;
}

static void Montar_Regioes(void){
    g_reg_n=0;

    Reg_Add("IPC (32 janelas + control)", IPC_SHARED_ADDR,
            sizeof(AppWindowInfo)*MAX_EXTERNAL_APPS + sizeof(IPC_Global_Control),
            C_CIANO, 0);
    Reg_Add("AHCI CL / FB / CT", 0x02000000, 0x20000, C_AMBAR, 0);
    Reg_Add("AHCI bounce buffer", 0x02080000, 32768, C_AMBAR, 0);
    Reg_Add("EHCI DMA fixo", 0x04000000, 0, C_ROXO, 0);

    if(g_fb_ok)
        Reg_Add("Framebuffer VESA", g_fb.lfb_address,
                (uint64_t)g_fb.pitch * g_fb.height, C_AZUL, 1);

    Reg_Add("VRAM slots 0..31", VRAM_SHARED_BASE,
            (uint64_t)MAX_EXTERNAL_APPS * APP_TOTAL_MEM, C_VERDE, 0);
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

/* ============================================================================
   [8] RAM
============================================================================ */

static void Desenhar_Cards_RAM(void){
    int gap=10, cw=(CONTENT_W-gap*3)/4;
    char v[40], sub[96];

    if(!g_ram_ok){
        s_copy(v,sizeof(v),"--");
        s_copy(sub,sizeof(sub),"F5 para ler");
        Card(MX,LY_CARDS,cw,CARDS_H,"RAM TOTAL",v,sub,C_TEXTO_MUTED,C_AMBAR);
        Card(MX+cw+gap,LY_CARDS,cw,CARDS_H,"EM USO",v,sub,C_TEXTO_MUTED,C_AMBAR);
        Card(MX+(cw+gap)*2,LY_CARDS,cw,CARDS_H,"LIVRE",v,sub,C_TEXTO_MUTED,C_AMBAR);
        Card(MX+(cw+gap)*3,LY_CARDS,cw,CARDS_H,"OCUPACAO",v,sub,C_TEXTO_MUTED,C_AMBAR);
        return;
    }

    uint64_t pct = g_ram_total ? (g_ram_used*100ULL)/g_ram_total : 0;

    fmt_bytes(v,sizeof(v),g_ram_total);
    s_copy(sub,sizeof(sub),"detectada pelo PMM");
    Card(MX,LY_CARDS,cw,CARDS_H,"RAM TOTAL",v,sub,C_AZUL,C_AZUL);

    fmt_bytes(v,sizeof(v),g_ram_used);
    s_copy(sub,sizeof(sub),"paginas atribuidas");
    {
        uint32_t c=(pct>85)?C_VERMELHO:((pct>60)?C_AMBAR:C_ROXO);
        Card(MX+cw+gap,LY_CARDS,cw,CARDS_H,"EM USO",v,sub,c,c);
    }

    fmt_bytes(v,sizeof(v),g_ram_free);
    s_copy(sub,sizeof(sub),"disponivel para alocar");
    Card(MX+(cw+gap)*2,LY_CARDS,cw,CARDS_H,"LIVRE",v,sub,C_VERDE,C_VERDE);

    s_copy(v,sizeof(v),""); u64_cat(v,sizeof(v),pct); s_cat(v,sizeof(v),"%");
    s_copy(sub,sizeof(sub),"");
    u64_cat(sub,sizeof(sub),g_slots_activos); s_cat(sub,sizeof(sub)," janelas  ");
    u64_cat(sub,sizeof(sub),g_ps_n); s_cat(sub,sizeof(sub)," processos");
    {
        uint32_t c=(pct>85)?C_VERMELHO:((pct>60)?C_AMBAR:C_VERDE);
        Card(MX+(cw+gap)*3,LY_CARDS,cw,CARDS_H,"OCUPACAO",v,sub,c,c);
    }
}

static void Desenhar_Barra_RAM(void){
    int x=MX,y=LY_BARRA,w=CONTENT_W,h=BARRA_H;
    Ret(x,y,w,h,C_GRAF_FUNDO);
    Contorno(x,y,w,h,C_BORDA_ESCURA);
    if(!g_ram_ok||g_ram_total==0){
        TextoCentro(x+w/2,y+h/2-4,"sem dados de RAM",C_TEXTO_MUTED,1);
        return;
    }
    int px=x+8,pw=w-16,py=y+5,ph=h-10;
    Ret(px,py,pw,ph,0xE8E8E8);
    Contorno(px,py,pw,ph,C_BORDA_MEDIA);

    int wu=(int)((g_ram_used*pw)/g_ram_total);
    if(wu>pw)wu=pw;
    if(wu<1&&g_ram_used)wu=1;
    uint64_t pct=(g_ram_used*100ULL)/g_ram_total;
    uint32_t c=(pct>85)?C_VERMELHO:((pct>60)?C_AMBAR:C_VERDE_CLARO);
    if(wu>0)Ret(px,py,wu,ph,c);
    for(int k=1;k<20;k++) Ret(px+(pw*k)/20,py,1,ph,C_GRADE);

    char lb[64]; lb[0]='\0';
    u64_cat(lb,sizeof(lb),pct); s_cat(lb,sizeof(lb),"%");
    TextoCentro(px+pw/2,py+ph/2-4,lb,(pct>50)?C_BRANCO:C_TEXTO,1);
}

/* ============================================================================
   [9] REGIOES + HISTORICO
============================================================================ */

static void Desenhar_Regioes(void){
    int x=MX,y=LY_REG,w=CONTENT_W,h=REG_H;
    Ret(x,y,w,h,C_BRANCO);
    Contorno(x,y,w,h,C_BORDA_ESCURA);

    Ret(x+1,y+1,w-2,18,C_FUNDO_SEC);
    Texto(x+8,   y+5,"REGIAO",C_TEXTO,1);
    Texto(x+300, y+5,"BASE",C_TEXTO,1);
    Texto(x+430, y+5,"TAMANHO",C_TEXTO,1);
    Texto(x+540, y+5,"ORIGEM",C_TEXTO,1);
    Texto(x+660, y+5,"ENDERECO COMPLETO",C_TEXTO,1);
    Ret(x+1,y+19,w-2,1,C_BORDA_MEDIA);

    Montar_Regioes();

    int yy=y+24;
    for(int i=0;i<g_reg_n;i++){
        char addr[32], tam[32];
        Ret(x+8,yy+2,6,8,g_reg[i].cor);
        Texto(x+20,yy,g_reg[i].nome,C_TEXTO,1);

        s_copy(addr,sizeof(addr),"0x");
        hex8_cat(addr,sizeof(addr),g_reg[i].base);
        Texto(x+300,yy,addr,C_AZUL,1);

        if(g_reg[i].tamanho){
            fmt_bytes(tam,sizeof(tam),g_reg[i].tamanho);
            Texto(x+430,yy,tam,C_TEXTO_FRACO,1);
        } else Texto(x+430,yy,"?",C_TEXTO_MUTED,1);

        Texto(x+540,yy,g_reg[i].dinamico?"syscall":"constante",
              g_reg[i].dinamico?C_VERDE:C_TEXTO_MUTED,1);

        char full[48];
        s_copy(full,sizeof(full),"0x");
        hex_cat(full,sizeof(full),g_reg[i].base);
        Texto(x+660,yy,full,C_TEXTO_MUTED,1);
        yy+=15;
    }
}

static void Desenhar_Historico(void){
    int bh=HIST_H;
    int bx=MX+4, bw=CONTENT_W-8;
    int by=LY_REG+REG_H-bh-4;

    Ret(bx,by,bw,bh,C_GRAF_FUNDO);
    Contorno(bx,by,bw,bh,C_BORDA_MEDIA);
    Texto(bx+6,by+4,"RAM USADA NO TEMPO",C_TEXTO_MUTED,1);

    if(g_hist_n<2){
        Texto(bx+6,by+17,"aguardando amostras (A activa o auto)",C_TEXTO_MUTED,1);
        return;
    }
    uint64_t mx=1;
    for(int i=0;i<g_hist_n;i++) if(Hist_Get(i)>mx)mx=Hist_Get(i);

    int gx=bx+160, gw=bw-172;
    int n=g_hist_n; if(n>HIST_LEN)n=HIST_LEN;
    int st=g_hist_n-n;
    int cw=gw/HIST_LEN; if(cw<1)cw=1;
    for(int i=0;i<n;i++){
        uint64_t vv=Hist_Get(st+i);
        int hh=(int)((vv*(bh-10))/mx);
        if(hh<1&&vv>0)hh=1;
        Ret(gx+i*cw,by+bh-3-hh,cw-1,hh,C_ROXO);
    }
    char v[32]; fmt_bytes(v,sizeof(v),mx);
    TextoDir(bx+bw-6,by+4,v,C_TEXTO_MUTED,1);
}

/* ============================================================================
   [10] VRAM POR SLOT
============================================================================ */

#define VR_CELL_W  26
#define VR_CELL_H  28
#define VR_X       (MX+10)
#define VR_Y       (LY_VRAM+22)

static void Desenhar_VRAM(void){
    int x=MX,y=LY_VRAM,w=CONTENT_W,h=VRAM_H;
    Ret(x,y,w,h,C_GRAF_FUNDO);
    Contorno(x,y,w,h,C_BORDA_ESCURA);

    char lb[160], xb[40];
    s_copy(lb,sizeof(lb),"cada slot reserva ");
    fmt_bytes(xb,sizeof(xb),APP_TOTAL_MEM); s_cat(lb,sizeof(lb),xb);
    s_cat(lb,sizeof(lb)," (2 buffers de ");
    fmt_bytes(xb,sizeof(xb),APP_BUFFER_SIZE); s_cat(lb,sizeof(lb),xb);
    s_cat(lb,sizeof(lb),")");
    Texto(x+8,y+5,lb,C_TEXTO_FRACO,1);

    s_copy(lb,sizeof(lb),"");
    u64_cat(lb,sizeof(lb),g_slots_activos);
    s_cat(lb,sizeof(lb)," activos de ");
    u64_cat(lb,sizeof(lb),MAX_EXTERNAL_APPS);
    TextoDir(x+w-8,y+5,lb,C_TEXTO_MUTED,1);

    for(int i=0;i<MAX_EXTERNAL_APPS;i++){
        int cx=VR_X+i*VR_CELL_W, cy=VR_Y;
        bool sistema=(i<5);
        bool activo=g_slots[i].activo && g_slots[i].pid;
        bool sel=(i==g_slot_sel);

        uint32_t bg = sel?C_AZUL:(activo?C_VERDE_CLARO:(sistema?0xD0D8E0:0xE8E8E8));
        Ret(cx,cy,VR_CELL_W-2,VR_CELL_H,bg);
        Contorno(cx,cy,VR_CELL_W-2,VR_CELL_H,sel?C_AZUL:C_BORDA_MEDIA);

        char n[8]; n[0]='\0'; u64_cat(n,sizeof(n),i);
        TextoCentro(cx+(VR_CELL_W-2)/2,cy+3,n,
                    (sel||activo)?C_BRANCO:C_TEXTO_MUTED,1);
        if(sistema) TextoCentro(cx+(VR_CELL_W-2)/2,cy+16,"s",C_TEXTO_MUTED,1);
        else if(activo) TextoCentro(cx+(VR_CELL_W-2)/2,cy+16,"*",C_BRANCO,1);
    }

    int dy=VR_Y+VR_CELL_H+5;
    if(g_slot_sel>=0 && g_slot_sel<MAX_EXTERNAL_APPS){
        SlotInfo* s=&g_slots[g_slot_sel];
        char d[256];
        s_copy(d,sizeof(d),"slot ");
        u64_cat(d,sizeof(d),g_slot_sel);
        if(s->activo && s->pid){
            s_cat(d,sizeof(d),": ");
            s_cat(d,sizeof(d),s->titulo[0]?s->titulo:"(sem titulo)");
            s_cat(d,sizeof(d),"  pid ");
            u64_cat(d,sizeof(d),s->pid);
            s_cat(d,sizeof(d),"  ");
            u64_cat(d,sizeof(d),s->w); s_cat(d,sizeof(d),"x");
            u64_cat(d,sizeof(d),s->h);
            s_cat(d,sizeof(d),"  buf0 0x");
            hex_cat(d,sizeof(d),s->buf0);
            Texto(x+10,dy,d,C_AZUL,1);
        } else {
            s_cat(d,sizeof(d),": livre   base 0x");
            hex_cat(d,sizeof(d),VRAM_SHARED_BASE+(uint64_t)g_slot_sel*APP_TOTAL_MEM);
            Texto(x+10,dy,d,C_TEXTO_MUTED,1);
        }
    } else {
        Texto(x+10,dy,"clique num slot para ver o processo e realca-lo na lista",
              C_TEXTO_MUTED,1);
    }
}

static int Hit_Slot(int mx,int my){
    if(my<VR_Y||my>=VR_Y+VR_CELL_H) return -1;
    if(mx<VR_X) return -1;
    int i=(mx-VR_X)/VR_CELL_W;
    if(i<0||i>=MAX_EXTERNAL_APPS) return -1;
    if((mx-VR_X)%VR_CELL_W >= VR_CELL_W-2) return -1;
    return i;
}

/* ============================================================================
   [11] PROCESSOS — largura toda
   
   Colunas: PID | RING | CR3 | SLOT | FOCO | NOME
   
   O slot vem do cruzamento com a tabela IPC: mostra qual janela este
   processo owns. O FOCO indica se e a janela activa do Explorer.
   Ring 0 a cinza, Ring 3 normal. A linha do pid realcado (slot
   seleccionado) ganha fundo azul-claro.
============================================================================ */

#define PC_PID   10
#define PC_RING  56
#define PC_CR3   112
#define PC_SLOT  226
#define PC_FOCO  286
#define PC_NOME  350

static void Desenhar_Processos(void){
    int x=MX,y=LY_PROC,w=CONTENT_W,h=PROC_H;
    Ret(x,y,w,h,C_BRANCO);
    Contorno(x,y,w,h,C_BORDA_ESCURA);

    /* cabecalho */
    Ret(x+1,y+1,w-2,18,C_FUNDO_SEC);
    Texto(x+PC_PID,  y+5,"PID",C_TEXTO,1);
    Texto(x+PC_RING, y+5,"RING",C_TEXTO,1);
    Texto(x+PC_CR3,  y+5,"CR3",C_TEXTO,1);
    Texto(x+PC_SLOT, y+5,"SLOT",C_TEXTO,1);
    Texto(x+PC_FOCO, y+5,"FOCO",C_TEXTO,1);
    Texto(x+PC_NOME, y+5,"NOME DO PROCESSO",C_TEXTO,1);
    {
        char n[64]; n[0]='\0';
        u64_cat(n,sizeof(n),g_ps_n);
        s_cat(n,sizeof(n)," (");
        u64_cat(n,sizeof(n),g_ring0_n);
        s_cat(n,sizeof(n)," r0 / ");
        u64_cat(n,sizeof(n),g_cr3_apps);
        s_cat(n,sizeof(n)," r3)");
        TextoDir(x+w-8,y+5,n,C_TEXTO_MUTED,1);
    }
    Ret(x+1,y+19,w-2,1,C_BORDA_MEDIA);

    /* lista: calcula quantas cabem antes do veredito */
    int yy=y+24;
    int rodape_h=32;
    int limite=y+h-rodape_h-2;
    int max_lin=(limite-yy)/14;
    if(max_lin<1)max_lin=1;

    int foco_slot = IPC_CONTROL->active_focus_slot;

    if(g_ps_n>0){
        int mostrar=g_ps_n;
        if(mostrar>max_lin) mostrar=max_lin;

        for(int i=0;i<mostrar;i++){
            bool r0=Processo_Eh_Ring0(i);
            int  sl=Slot_Do_Pid(g_ps[i].pid);
            bool focado=(sl>=0 && sl==foco_slot);
            bool realce=((int)g_ps[i].pid==g_pid_realce);

            if(realce) Ret(x+2,yy-1,w-4,13,C_LINHA_SEL);

            char b[32];

            /* PID */
            b[0]='\0'; u64_cat(b,sizeof(b),g_ps[i].pid);
            Texto(x+PC_PID,yy,b,realce?C_AZUL:C_TEXTO,1);

            /* RING */
            Texto(x+PC_RING,yy,r0?"0":"3",r0?C_TEXTO_MUTED:C_VERDE,1);

            /* CR3 */
            b[0]='\0'; s_copy(b,sizeof(b),"0x");
            hex8_cat(b,sizeof(b),g_ps[i].cr3);
            Texto(x+PC_CR3,yy,b,r0?C_TEXTO_MUTED:C_AZUL,1);

            /* SLOT */
            if(sl>=0){
                b[0]='\0'; u64_cat(b,sizeof(b),sl);
                Texto(x+PC_SLOT,yy,b,C_VERDE,1);
            } else Texto(x+PC_SLOT,yy,"-",C_TEXTO_MUTED,1);

            /* FOCO */
            if(focado) Texto(x+PC_FOCO,yy,"*",C_AMBAR,1);
            else if(sl>=0) Texto(x+PC_FOCO,yy,".",C_TEXTO_MUTED,1);
            else Texto(x+PC_FOCO,yy,"",C_TEXTO_MUTED,1);

            /* NOME + titulo da janela se houver */
            b[0]='\0';
            s_copy(b,sizeof(b),g_ps[i].name);
            Texto(x+PC_NOME,yy,b,r0?C_TEXTO_MUTED:C_TEXTO_FRACO,1);

            if(sl>=0 && g_slots[sl].titulo[0]){
                char t[64];
                s_copy(t,sizeof(t),"\"");
                s_cat(t,sizeof(t),g_slots[sl].titulo);
                s_cat(t,sizeof(t),"\"");
                Texto(x+PC_NOME+180,yy,t,C_TEXTO_MUTED,1);
            }
            yy+=14;
        }
        if(g_ps_n>mostrar){
            char m[48];
            s_copy(m,sizeof(m),"+ ");
            u64_cat(m,sizeof(m),g_ps_n-mostrar);
            s_cat(m,sizeof(m)," mais (D lista todos)");
            Texto(x+PC_PID,yy,m,C_AMBAR,1);
        }
    } else {
        Texto(x+PC_PID,yy,"SYS_GET_PS_DATA sem dados",C_TEXTO_MUTED,1);
    }

    /* rodape: veredito dos CR3 */
    int vy=y+h-rodape_h+4;
    Ret(x+4,vy-4,w-8,1,C_BORDA_MEDIA);

    if(g_cr3_verificado){
        char b[200];
        if(g_cr3_repetidos==0){
            s_copy(b,sizeof(b),"");
            u64_cat(b,sizeof(b),g_cr3_distintos);
            s_cat(b,sizeof(b)," apps Ring3, cada um com CR3 proprio: OK");
            Texto(x+10,vy,b,C_VERDE,1);
            Texto(x+10,vy+14,"Ring0 partilha o mapa do kernel por desenho.",
                  C_TEXTO_MUTED,1);
        } else {
            s_copy(b,sizeof(b),"");
            u64_cat(b,sizeof(b),g_cr3_repetidos);
            s_cat(b,sizeof(b)," app(s) Ring3 partilham CR3 - verificar!");
            Texto(x+10,vy,b,C_VERMELHO,1);
            Texto(x+10,vy+14,"mesmo CR3 em apps = mesmo espaco de enderecos.",
                  C_TEXTO_MUTED,1);
        }
    } else {
        Texto(x+10,vy,"nenhum app Ring3 activo para comparar",C_TEXTO_MUTED,1);
        Texto(x+10,vy+14,"so processos Ring0: partilham o mapa do kernel.",
              C_TEXTO_MUTED,1);
    }
}

/* ============================================================================
   [12] DISCOS — faixa compacta
   
   Mostra o essencial de cada unidade: montada, escrevivel, e quem tem
   a reserva. Este ultimo campo e util para diagnosticar porque uma
   escrita falha com dois processos abertos.
============================================================================ */

static void Desenhar_Discos(void){
    int x=MX,y=LY_DISK,w=CONTENT_W,h=DISK_H;
    Ret(x,y,w,h,C_BRANCO);
    Contorno(x,y,w,h,C_BORDA_ESCURA);

    int colw=(w-16)/3;
    static const char* letra[3]={"C:","D:","E:"};

    for(int d=0;d<3;d++){
        int cx=x+8+d*colw;
        char b[128];

        if(!g_dk_ok[d]){
            s_copy(b,sizeof(b),letra[d]);
            s_cat(b,sizeof(b)," sem informacao");
            Texto(cx,y+6,b,C_TEXTO_MUTED,1);
            continue;
        }
        disk_info_t* k=&g_dk[d];

        s_copy(b,sizeof(b),letra[d]);
        s_cat(b,sizeof(b)," ");
        if(!k->presente){
            s_cat(b,sizeof(b),"ausente");
            Texto(cx,y+6,b,C_TEXTO_MUTED,1);
            continue;
        }
        s_cat(b,sizeof(b),k->montada?"montada":"NAO montada");
        s_cat(b,sizeof(b),k->write_ok?"  escreve":"  so-leitura");
        Texto(cx,y+6,b,k->montada?C_VERDE:C_AMBAR,1);

        b[0]='\0';
        if(k->reservada_por){
            s_cat(b,sizeof(b),"reservada pid ");
            u64_cat(b,sizeof(b),k->reservada_por);
            Texto(cx,y+20,b,C_AMBAR,1);
        } else {
            s_cat(b,sizeof(b),"reserva livre");
            Texto(cx,y+20,b,C_TEXTO_MUTED,1);
        }
    }
}

/* ============================================================================
   [13] FLUSH
============================================================================ */

static void Desenhar_Tudo(void){
    char nota[160];
    s_copy(nota,sizeof(nota),"leituras ");
    u64_cat(nota,sizeof(nota),g_leituras);
    s_cat(nota,sizeof(nota),"  |  "); s_cat(nota,sizeof(nota),BUILD_TAG);

    Secao(LY_SEC_RAM,"RAM FISICA",nota);
    Desenhar_Cards_RAM();
    Desenhar_Barra_RAM();

    Secao(LY_SEC_REG,"REGIOES ENDERECADAS","constantes do kernel + framebuffer medido");
    Desenhar_Regioes();
    Desenhar_Historico();

    Secao(LY_SEC_VRAM,"VRAM DOS SLOTS","clique num slot para realcar o processo");
    Desenhar_VRAM();

    Secao(LY_SEC_PROC,"PROCESSOS E ESPACOS DE ENDERECO","pid | ring | cr3 | slot | foco | nome");
    Desenhar_Processos();

    Secao(LY_SEC_DISK,"UNIDADES","reserva livre = qualquer processo pode escrever");
    Desenhar_Discos();
}

static void Flush_Grafico(void){
    if(my_app_slot<0||!MyApp.MainWindow)return;
    gui_draw_form((TForm*)MyApp.MainWindow);
    gui_render_form((TForm*)MyApp.MainWindow);
    Desenhar_Tudo();
    OS_IPC_FlipBuffers(my_app_slot,WIN_W,WIN_H);
}

/* ============================================================================
   [14] ACCOES
============================================================================ */

static void Atualizar(void){
    Coletar_Tudo();
    char m[MSG_LEN], v[32];
    s_copy(m,sizeof(m),"RAM ");
    fmt_bytes(v,sizeof(v),g_ram_used); s_cat(m,sizeof(m),v);
    s_cat(m,sizeof(m)," de ");
    fmt_bytes(v,sizeof(v),g_ram_total); s_cat(m,sizeof(m),v);
    s_cat(m,sizeof(m),"  |  ");
    u64_cat(m,sizeof(m),g_slots_activos); s_cat(m,sizeof(m)," janelas  ");
    u64_cat(m,sizeof(m),g_ps_n); s_cat(m,sizeof(m)," proc (");
    u64_cat(m,sizeof(m),g_ring0_n); s_cat(m,sizeof(m)," r0 / ");
    u64_cat(m,sizeof(m),g_cr3_apps); s_cat(m,sizeof(m)," r3)");
    log_line(m);
    Set_Status("Estado actualizado.");
}

static void Ciclar_Auto(void){
    g_auto=(g_auto+1)%4;
    g_auto_conta=0;
    if(BtnAuto&&BtnAuto->KernelHandle)
        gui_set_prop((void*)BtnAuto->KernelHandle,PROP_CAPTION,
                     (uintptr_t)AUTO_NOME[g_auto]);
    Set_Status(AUTO_NOME[g_auto]);
}

static void Detalhes(void){
    char m[MSG_LEN], v[32];

    log_line("--- RAM FISICA ---");
    if(g_ram_ok){
        s_copy(m,sizeof(m),"  total ");
        fmt_bytes(v,sizeof(v),g_ram_total); s_cat(m,sizeof(m),v);
        s_cat(m,sizeof(m),"  usado ");
        fmt_bytes(v,sizeof(v),g_ram_used); s_cat(m,sizeof(m),v);
        s_cat(m,sizeof(m),"  livre ");
        fmt_bytes(v,sizeof(v),g_ram_free); s_cat(m,sizeof(m),v);
        log_line(m);
        s_copy(m,sizeof(m),"  paginas 4K: total ");
        u64_cat(m,sizeof(m),g_ram_total/4096);
        s_cat(m,sizeof(m),"  usadas ");
        u64_cat(m,sizeof(m),g_ram_used/4096);
        log_line(m);
    } else log_line("  indisponivel");

    log_line("--- REGIOES ---");
    Montar_Regioes();
    for(int i=0;i<g_reg_n;i++){
        s_copy(m,sizeof(m),"  0x");
        hex_cat(m,sizeof(m),g_reg[i].base);
        s_cat(m,sizeof(m),"  ");
        s_cat(m,sizeof(m),g_reg[i].nome);
        if(g_reg[i].tamanho){
            s_cat(m,sizeof(m),"  ");
            fmt_bytes(v,sizeof(v),g_reg[i].tamanho); s_cat(m,sizeof(m),v);
        }
        log_line(m);
    }

    log_line("--- FRAMEBUFFER ---");
    if(g_fb_ok){
        s_copy(m,sizeof(m),"  LFB 0x"); hex_cat(m,sizeof(m),g_fb.lfb_address);
        s_cat(m,sizeof(m),"  ");
        u64_cat(m,sizeof(m),g_fb.width); s_cat(m,sizeof(m),"x");
        u64_cat(m,sizeof(m),g_fb.height); s_cat(m,sizeof(m),"x");
        u64_cat(m,sizeof(m),g_fb.bpp);
        log_line(m);
        s_copy(m,sizeof(m),"  pitch ");
        u64_cat(m,sizeof(m),g_fb.pitch);
        s_cat(m,sizeof(m),"  total ");
        fmt_bytes(v,sizeof(v),(uint64_t)g_fb.pitch*g_fb.height);
        s_cat(m,sizeof(m),v);
        log_line(m);
    } else log_line("  indisponivel");

    log_line("--- PROCESSOS (todos) ---");
    {
        uint64_t ck=CR3_Kernel();
        s_copy(m,sizeof(m),"  CR3 do kernel: 0x");
        hex_cat(m,sizeof(m),ck);
        log_line(m);
    }
    for(int i=0;i<g_ps_n;i++){
        bool r0=Processo_Eh_Ring0(i);
        int sl=Slot_Do_Pid(g_ps[i].pid);
        s_copy(m,sizeof(m),"  pid ");
        u64_cat(m,sizeof(m),g_ps[i].pid);
        s_cat(m,sizeof(m),r0?" r0":" r3");
        s_cat(m,sizeof(m),"  cr3 0x");
        hex_cat(m,sizeof(m),g_ps[i].cr3);
        if(sl>=0){ s_cat(m,sizeof(m),"  slot "); u64_cat(m,sizeof(m),sl); }
        s_cat(m,sizeof(m),"  ");
        s_cat(m,sizeof(m),g_ps[i].name);
        log_line(m);
    }

    log_line("--- SLOTS DE VRAM ACTIVOS ---");
    for(int i=0;i<MAX_EXTERNAL_APPS;i++){
        if(!g_slots[i].activo||!g_slots[i].pid) continue;
        s_copy(m,sizeof(m),"  slot ");
        u64_cat(m,sizeof(m),i);
        s_cat(m,sizeof(m),"  pid ");
        u64_cat(m,sizeof(m),g_slots[i].pid);
        s_cat(m,sizeof(m),"  ");
        s_cat(m,sizeof(m),g_slots[i].titulo);
        s_cat(m,sizeof(m),"  ");
        u64_cat(m,sizeof(m),g_slots[i].w); s_cat(m,sizeof(m),"x");
        u64_cat(m,sizeof(m),g_slots[i].h);
        log_line(m);
        s_copy(m,sizeof(m),"    buf0 0x");
        hex_cat(m,sizeof(m),g_slots[i].buf0);
        s_cat(m,sizeof(m),"  buf1 0x");
        hex_cat(m,sizeof(m),g_slots[i].buf1);
        log_line(m);
    }

    log_line("--- UNIDADES ---");
    for(int d=0;d<3;d++){
        if(!g_dk_ok[d]) continue;
        disk_info_t* k=&g_dk[d];
        s_copy(m,sizeof(m),"  dev ");
        u64_cat(m,sizeof(m),d);
        s_cat(m,sizeof(m),k->presente?" presente":" ausente");
        s_cat(m,sizeof(m),k->montada?" montada":" nao-montada");
        s_cat(m,sizeof(m),k->write_ok?" escreve":" so-leitura");
        s_cat(m,sizeof(m),"  reserva pid ");
        u64_cat(m,sizeof(m),k->reservada_por);
        log_line(m);
    }

    log_line("--- VEREDITO DOS CR3 ---");
    s_copy(m,sizeof(m),"  ring0 ");
    u64_cat(m,sizeof(m),g_ring0_n);
    s_cat(m,sizeof(m),"  ring3 ");
    u64_cat(m,sizeof(m),g_cr3_apps);
    s_cat(m,sizeof(m),"  distintos ");
    u64_cat(m,sizeof(m),g_cr3_distintos);
    s_cat(m,sizeof(m),"  partilhados ");
    u64_cat(m,sizeof(m),g_cr3_repetidos);
    log_line(m);
    if(g_cr3_verificado && g_cr3_repetidos==0)
        log_line("  Cada app Ring3 tem CR3 proprio: espacos separados, correcto.");
    else if(g_cr3_verificado)
        log_line("  ATENCAO: apps Ring3 com CR3 repetido.");

    Set_Status("Detalhes registados.");
}

static void Relatorio(void){
    char cab[3600], v[32];

    Coletar_Tudo();

    s_copy(cab,sizeof(cab),APP_NAME); s_cat(cab,sizeof(cab)," ");
    s_cat(cab,sizeof(cab),APP_VER); s_cat(cab,sizeof(cab)," - MAPA DE MEMORIA\n");
    s_cat(cab,sizeof(cab),"BUILD: "); s_cat(cab,sizeof(cab),BUILD_TAG);
    s_cat(cab,sizeof(cab),"\nPID: "); u64_cat(cab,sizeof(cab),sys_get_pid());
    s_cat(cab,sizeof(cab),"\nLeituras: "); u64_cat(cab,sizeof(cab),g_leituras);
    s_cat(cab,sizeof(cab),"\n");

    s_cat(cab,sizeof(cab),"\n--- RAM ---\nTotal: ");
    fmt_bytes(v,sizeof(v),g_ram_total); s_cat(cab,sizeof(cab),v);
    s_cat(cab,sizeof(cab),"\nUsado: ");
    fmt_bytes(v,sizeof(v),g_ram_used); s_cat(cab,sizeof(cab),v);
    s_cat(cab,sizeof(cab),"\nLivre: ");
    fmt_bytes(v,sizeof(v),g_ram_free); s_cat(cab,sizeof(cab),v);
    if(g_ram_total){
        s_cat(cab,sizeof(cab),"\nOcupacao: ");
        u64_cat(cab,sizeof(cab),(g_ram_used*100ULL)/g_ram_total);
        s_cat(cab,sizeof(cab),"%");
    }
    s_cat(cab,sizeof(cab),"\n");

    s_cat(cab,sizeof(cab),"\n--- REGIOES ---\n");
    Montar_Regioes();
    for(int i=0;i<g_reg_n;i++){
        s_cat(cab,sizeof(cab),"0x"); hex_cat(cab,sizeof(cab),g_reg[i].base);
        s_cat(cab,sizeof(cab),"  "); s_cat(cab,sizeof(cab),g_reg[i].nome);
        if(g_reg[i].tamanho){
            s_cat(cab,sizeof(cab),"  ");
            fmt_bytes(v,sizeof(v),g_reg[i].tamanho); s_cat(cab,sizeof(cab),v);
        }
        s_cat(cab,sizeof(cab),"\n");
    }

    if(g_fb_ok){
        s_cat(cab,sizeof(cab),"\n--- FRAMEBUFFER ---\nLFB: 0x");
        hex_cat(cab,sizeof(cab),g_fb.lfb_address);
        s_cat(cab,sizeof(cab),"\nModo: ");
        u64_cat(cab,sizeof(cab),g_fb.width); s_cat(cab,sizeof(cab),"x");
        u64_cat(cab,sizeof(cab),g_fb.height); s_cat(cab,sizeof(cab),"x");
        u64_cat(cab,sizeof(cab),g_fb.bpp);
        s_cat(cab,sizeof(cab),"\nPitch: "); u64_cat(cab,sizeof(cab),g_fb.pitch);
        s_cat(cab,sizeof(cab),"\nTotal: ");
        fmt_bytes(v,sizeof(v),(uint64_t)g_fb.pitch*g_fb.height);
        s_cat(cab,sizeof(cab),v); s_cat(cab,sizeof(cab),"\n");
    }

    s_cat(cab,sizeof(cab),"\n--- PROCESSOS ---\npid ring cr3 slot nome\n");
    for(int i=0;i<g_ps_n;i++){
        int sl=Slot_Do_Pid(g_ps[i].pid);
        s_cat(cab,sizeof(cab),""); u64_cat(cab,sizeof(cab),g_ps[i].pid);
        s_cat(cab,sizeof(cab),Processo_Eh_Ring0(i)?"  r0  ":"  r3  ");
        s_cat(cab,sizeof(cab),"0x"); hex_cat(cab,sizeof(cab),g_ps[i].cr3);
        s_cat(cab,sizeof(cab),"  ");
        if(sl>=0) u64_cat(cab,sizeof(cab),sl);
        else s_cat(cab,sizeof(cab),"-");
        s_cat(cab,sizeof(cab),"  "); s_cat(cab,sizeof(cab),g_ps[i].name);
        s_cat(cab,sizeof(cab),"\n");
    }

    s_cat(cab,sizeof(cab),"\n--- SLOTS ACTIVOS ---\n");
    for(int i=0;i<MAX_EXTERNAL_APPS;i++){
        if(!g_slots[i].activo||!g_slots[i].pid) continue;
        s_cat(cab,sizeof(cab),"slot "); u64_cat(cab,sizeof(cab),i);
        s_cat(cab,sizeof(cab),"  pid "); u64_cat(cab,sizeof(cab),g_slots[i].pid);
        s_cat(cab,sizeof(cab),"  "); s_cat(cab,sizeof(cab),g_slots[i].titulo);
        s_cat(cab,sizeof(cab),"  ");
        u64_cat(cab,sizeof(cab),g_slots[i].w); s_cat(cab,sizeof(cab),"x");
        u64_cat(cab,sizeof(cab),g_slots[i].h);
        s_cat(cab,sizeof(cab),"\n  buf0 0x"); hex_cat(cab,sizeof(cab),g_slots[i].buf0);
        s_cat(cab,sizeof(cab),"  buf1 0x"); hex_cat(cab,sizeof(cab),g_slots[i].buf1);
        s_cat(cab,sizeof(cab),"\n");
    }

    s_cat(cab,sizeof(cab),"\n--- UNIDADES ---\n");
    for(int d=0;d<3;d++){
        if(!g_dk_ok[d]) continue;
        disk_info_t* k=&g_dk[d];
        s_cat(cab,sizeof(cab),"dev "); u64_cat(cab,sizeof(cab),d);
        s_cat(cab,sizeof(cab),k->presente?" presente":" ausente");
        s_cat(cab,sizeof(cab),k->montada?" montada":" nao-montada");
        s_cat(cab,sizeof(cab),k->write_ok?" escreve":" so-leitura");
        s_cat(cab,sizeof(cab)," reserva_pid=");
        u64_cat(cab,sizeof(cab),k->reservada_por);
        s_cat(cab,sizeof(cab),"\n");
    }

    s_cat(cab,sizeof(cab),"\n--- VEREDITO DOS CR3 ---\nRing0: ");
    u64_cat(cab,sizeof(cab),g_ring0_n);
    s_cat(cab,sizeof(cab),"\nRing3: "); u64_cat(cab,sizeof(cab),g_cr3_apps);
    s_cat(cab,sizeof(cab),"\nCR3 distintos: ");
    u64_cat(cab,sizeof(cab),g_cr3_distintos);
    s_cat(cab,sizeof(cab),"\nCR3 partilhados: ");
    u64_cat(cab,sizeof(cab),g_cr3_repetidos);
    s_cat(cab,sizeof(cab),"\n");
    if(g_cr3_repetidos==0)
        s_cat(cab,sizeof(cab),"Espacos separados: cada app com o seu CR3.\n");
    else
        s_cat(cab,sizeof(cab),"ATENCAO: apps Ring3 com CR3 repetido.\n");

    s_cat(cab,sizeof(cab),"\n--- NOTA ---\n");
    s_cat(cab,sizeof(cab),"Ring 0 (pid 1..5) partilha o mapa do kernel: normal.\n");
    s_cat(cab,sizeof(cab),"Esta versao nao usa SYS_HEAP_INFO nem SYS_STACK_INFO:\n");
    s_cat(cab,sizeof(cab),"essas syscalls nao existem na base actual.\n");
    s_cat(cab,sizeof(cab),"Todas as leituras sao read-only.\n");

    s_cat(cab,sizeof(cab),"\n--- REGISTO ---\n");
    const char* txt = MemoLog ? GUI_Memo_GetText(MemoLog) : NULL;

    /* nome fixo 8.3: "MEMMAP_10.TXT" tinha 9 chars e o FAT32 rejeitava */
    sys_fat_chdir("/");
    int r1=sys_fat_write("MEMMAP.TXT",(void*)cab,(uint32_t)strlen(cab));
    int r2=(txt&&txt[0])?sys_fat_append("MEMMAP.TXT",(char*)txt,(uint32_t)strlen(txt)):0;

    if(r1==0&&r2==0){
        log_line("Exportado: C:/MEMMAP.TXT");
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
   [15] JANELA
============================================================================ */

typedef struct {
    uint8_t dummy[sizeof(IPC_WINDOW_LIST[0])];
    volatile uint8_t fila_teclado_virtual;
    volatile uint8_t tem_evento_teclado;
} __attribute__((packed)) AppWindowInfoExtended;

static char Obter_Tecla(void){
    if(my_app_slot<0)return 0;
    AppWindowInfoExtended* e=(AppWindowInfoExtended*)&IPC_WINDOW_LIST[my_app_slot];
    if(e->tem_evento_teclado==1){
        char k=(char)e->fila_teclado_virtual;
        e->tem_evento_teclado=0; return k;
    }
    return get_key();
}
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
   [16] CALLBACKS E LAYOUT
============================================================================ */

static void OnAtual(void* s){(void)s;Atualizar();}
static void OnAuto(void* s){(void)s;Ciclar_Auto();}
static void OnDet(void* s){(void)s;Detalhes();}
static void OnRelat(void* s){(void)s;Relatorio();}
static void OnClear(void* s){
    (void)s;
    if(MemoLog)GUI_Memo_Clear(MemoLog);
    g_tick_base=get_system_ticks();
    log_line("Registo limpo.");
    Set_Status("Pronto.");
}

static bool Handle_Key(char key){
    if(key==0)return false;
    unsigned char k=(unsigned char)key;
    if(k=='a'||k=='A'){OnAuto(NULL);return true;}
    if(k=='d'||k=='D'){OnDet(NULL);return true;}
    if(k=='r'||k=='R'){OnRelat(NULL);return true;}
    if(k=='l'||k=='L'){OnClear(NULL);return true;}
    if(k==K_F5){OnAtual(NULL);return true;}
    return false;
}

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

    BtnAtual = GUI_CreateButton(&MyApp,x,y,110,h,"ATUALIZAR",OnAtual); x+=110+gap;
    BtnAuto  = GUI_CreateButton(&MyApp,x,y,110,h,AUTO_NOME[g_auto],OnAuto); x+=110+gap;
    BtnDet   = GUI_CreateButton(&MyApp,x,y,108,h,"DETALHES",OnDet);   x+=108+gap;
    BtnRelat = GUI_CreateButton(&MyApp,x,y,110,h,"RELATORIO",OnRelat); x+=110+gap;
    BtnClear = GUI_CreateButton(&MyApp,x,y,90, h,"LIMPAR",  OnClear);

    MemoLog=GUI_CreateMemo(&MyApp,MX,LY_LOG,CONTENT_W,LOG_H);
    if(MemoLog&&MemoLog->KernelHandle)
        gui_set_prop((void*)MemoLog->KernelHandle,PROP_COLOR,C_BRANCO);

    LblStatus=GUI_CreateLabel(&MyApp,MX,LY_STATUS,"Pronto.");

    Reg(BtnAtual);Reg(BtnAuto);Reg(BtnDet);Reg(BtnRelat);Reg(BtnClear);
}

/* ============================================================================
   [17] MAIN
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
    log_raw("Mapa de Memoria e Processos");
    log_raw("==========================================================");
    log_raw("");
    log_raw("Fontes: sys_get_total/free/used_memory, sys_get_ps_data,");
    log_raw("        get_video_info, sys_disk_info, tabela IPC.");
    log_raw("Tudo read-only. Nenhuma syscall nova.");
    log_raw("");
    log_raw("Esta versao nao usa SYS_HEAP_INFO nem SYS_STACK_INFO:");
    log_raw("essas syscalls nao existem na base Kernel 3.9.");
    log_raw("");
    log_raw("A lista de processos mostra pid, ring, CR3, slot de VRAM,");
    log_raw("foco e nome. Clique num slot para realcar o processo.");
    log_raw("");
    log_raw("Atalhos: F5 ler | A auto | D detalhes | R relatorio | L limpar");
    log_raw("");

    g_tick_base=get_system_ticks();
    Coletar_Tudo();

    {
        char m[MSG_LEN];
        s_copy(m,sizeof(m),"Build "); s_cat(m,sizeof(m),BUILD_TAG);
        s_cat(m,sizeof(m),"  |  pid "); u64_cat(m,sizeof(m),sys_get_pid());
        log_raw(m);
    }
    {
        char m[MSG_LEN];
        s_copy(m,sizeof(m),"fontes: RAM ");
        s_cat(m,sizeof(m),g_ram_ok?"ok":"--");
        s_cat(m,sizeof(m),"  video ");
        s_cat(m,sizeof(m),g_fb_ok?"ok":"--");
        s_cat(m,sizeof(m),"  processos ");
        u64_cat(m,sizeof(m),g_ps_n);
        s_cat(m,sizeof(m),"  discos ");
        u64_cat(m,sizeof(m),(g_dk_ok[0]?1:0)+(g_dk_ok[1]?1:0)+(g_dk_ok[2]?1:0));
        log_raw(m);
    }
    log_raw("");

    Atualizar();
    Set_Status("Pronto. Clique nos slots de VRAM para explorar.");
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

        if(AUTO_TICKS[g_auto]>0){
            g_auto_conta++;
            if(g_auto_conta>=AUTO_TICKS[g_auto]){
                g_auto_conta=0;
                Coletar_Tudo();
                redraw=true;
            }
        }

        if(focado){
            char key=Obter_Tecla();
            if(key!=0){
                if(!Handle_Key(key))GUI_ProcessKeyboard(&MyApp,key);
                redraw=true;
            }
        }

        if(click_cool>0)click_cool--;
        if(IPC_WINDOW_LIST[my_app_slot].has_click_event==1){
            IPC_WINDOW_LIST[my_app_slot].has_click_event=0;
            click_quiet=0;
            if(focado){
                int rx=IPC_WINDOW_LIST[my_app_slot].local_click_x;
                int ry=IPC_WINDOW_LIST[my_app_slot].local_click_y;
                ultimo_x=rx;ultimo_y=ry;

                int sl=Hit_Slot(rx,ry);
                if(sl>=0){
                    g_slot_sel=sl;
                    Coletar_Slots();
                    g_pid_realce = (g_slots[sl].activo && g_slots[sl].pid)
                                 ? g_slots[sl].pid : -1;
                    redraw=true;
                    mouse_down=1; mouse_hold=0;
                }
                else if(dentro(MemoLog,rx,ry)){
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
        sys_sleep(focado?16:32);
    }
    sys_exit();
    return 0;
}
