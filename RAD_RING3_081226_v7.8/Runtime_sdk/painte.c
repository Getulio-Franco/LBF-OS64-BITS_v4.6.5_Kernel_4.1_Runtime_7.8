/* ============================================================================
   PAINTE LBF v5.1 - Editor de imagens com interface propria
   VERSAO EXEMPLO para programadores do LBF-OS64
   
   ---------------------------------------------------------------------------
   CORRECCOES v5.1 (padrao validado na Planilha e no WordPade)
   
   [1] g_press_ativa. O Explorer REENVIA has_click_event a cada frame
       enquanto o botao esta down. Cada reenvio chamava o handler outra
       vez, disparando itens de menu e botoes repetidamente.
       Agora so o PRIMEIRO clique de cada pressao age. Os reenvios
       apenas alimentam os arrastos legitimos (desenho, pan, regua).
   
   [2] Motor_Cancelar NAO envia events_process_mouse. Esse envio era
       o que accionava o controlo do SDK por baixo do menu.
   
   [3] g_clique_nosso decidido no primeiro clique e mantido ate ao
       release. O release consulta-o antes de enviar qualquer evento.
   
   ---------------------------------------------------------------------------
   NUCLEO INTACTO
     Primitivas: Linha Bresenham, Retangulo, Elipse midpoint, Balde scanline
     BMP 24-bit BI_RGB bottom-up; leitura 24 e 32 bits
     Viewport zoom 1x-4x, pan, auto-scroll, clamp
     Undo por troca de buffers
   
   CONTROLES
     B P E L R F G I H   ferramentas      1-8  espessura
     Z                   cicla zoom       T    troca cores
     Setas               rolam a vista    Del  limpa
     Ctrl+S O N Z        ficheiro e undo  Esc  cancela forma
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
extern void events_process_mouse(int x,int y,int pressed,int button);
extern int64_t sys_gui_get_prop(void* handle,int prop);
void GUI_Edit_MousePos(TGUIControl* edit,int local_x,bool arrasto);

/* ============================================================================
   [1] CONFIGURACAO E LAYOUT
============================================================================ */

#define APP_TITLE   "Painte LBF v5.1"

#define WIN_W       900
#define WIN_H       700

#define IMG_W       320
#define IMG_H       240

#define LY_MENU     28
#define MENU_H      20
#define LY_TOOLBAR  50
#define TOOLBAR_H   30
#define LY_CAMINHO  82
#define CAMINHO_H   24
#define LY_CORPO    108

#define PX          8
#define PW          108

#define FY_TOOL_LBL (LY_CORPO+2)
#define FY_TOOL     (FY_TOOL_LBL+14)
#define TOOL_CEL    26
#define TOOL_GAP    2
#define TOOL_COLS   2
#define TOOL_ROWS   6

#define FY_ESP_LBL  (FY_TOOL + TOOL_ROWS*(TOOL_CEL+TOOL_GAP) + 6)
#define FY_ESP      (FY_ESP_LBL + 14)
#define ESP_CEL     12

#define FY_PAL_LBL  (FY_ESP + ESP_CEL*4 + 8)
#define FY_PAL      (FY_PAL_LBL + 14)
#define PAL_CEL     14
#define PAL_GAP     1
#define PAL_COLS    7
#define PAL_ROWS    4

#define FY_AMOSTRA  (FY_PAL + PAL_ROWS*(PAL_CEL+PAL_GAP) + 8)
#define FY_INFO     (FY_AMOSTRA + 38)
#define PAINEL_FIM  (FY_INFO + 26)

#define REG_T       18
#define AREA_X      (PX + PW + 8)
#define AREA_Y      LY_CORPO
#define AREA_W      (WIN_W - AREA_X - 8)
#define AREA_H      (WIN_H - AREA_Y - 60)

#define CV_X        (AREA_X + REG_T)
#define CV_Y        (AREA_Y + REG_T)
#define CV_W        (AREA_W - REG_T)
#define CV_H        (AREA_H - REG_T)

#define LY_STATUS   (WIN_H - 52)

#define PATH_CAP    128

#define EC_X        (PX+70)
#define EC_Y        (LY_CAMINHO+1)
#define EC_W        (WIN_W-PX*2-70)
#define EC_H        22

#define N_MENUS     5
#define MENU_ITEM_H 22
#define MENU_W      190
#define MENU_TOGGLE_MS   220
#define MENU_BLOQ_FRAMES 14

#define K_UP        17
#define K_DOWN      18
#define K_LEFT      19
#define K_RIGHT     20
#define K_DELETE    127
#define K_ESC       27
#define K_CTRL_ON   30
#define K_CTRL_OFF  31

#define CLICK_QUIET     3
#define ZOOM_MAX        4
#define PAN_STEP        24
#define SB_T            12

#define C_CINZA     0xC0C0C0
#define C_CINZA_CL  0xDFDFDF
#define C_BRANCO    0xFFFFFF
#define C_PRETO     0x000000
#define C_SOMBRA    0x808080
#define C_SOMBRA_ES 0x404040
#define C_AZUL_SEL  0x000080
#define C_TEXTO     0x000000
#define C_MUTED     0x606060
#define C_FUNDO_CV  0x707070
#define C_REGUA     0xFFFFE8
#define C_REGUA_MK  0x404040

enum {
    T_LAPIS = 0, T_PINCEL, T_BORRACHA, T_LINHA,
    T_RET, T_RET_FULL, T_ELIPSE, T_ELIP_FULL,
    T_BALDE, T_GOTAS, T_MAO, T_COUNT
};

static const char* TOOL_NAME[T_COUNT] = {
    "Lapis", "Pincel", "Borracha", "Linha",
    "Retangulo", "Ret cheio", "Elipse", "Elipse cheia",
    "Balde", "Conta-gotas", "Mao"
};

#define AC_NOVO 1
#define AC_ABRIR 2
#define AC_SALVAR 3
#define AC_SALVARCOMO 4
#define AC_FECHAR 5
#define AC_UNDO 6
#define AC_LIMPAR 7
#define AC_ZOOMMAIS 8
#define AC_ZOOMMENOS 9
#define AC_ZOOM1 10
#define AC_REGUAS 11
#define AC_GRADE 12
#define AC_FLIPH 13
#define AC_FLIPV 14
#define AC_INVERT 15
#define AC_TROCAR 16
#define AC_ESPMAIS 17
#define AC_ESPMENOS 18
#define AC_TOOLBASE 30

#define IC_NOVO     (T_COUNT + 0)
#define IC_ABRIR    (T_COUNT + 1)
#define IC_SALVAR   (T_COUNT + 2)
#define IC_UNDO     (T_COUNT + 3)
#define IC_LIMPAR   (T_COUNT + 4)
#define IC_ZOOM     (T_COUNT + 5)
#define IC_FLIPH    (T_COUNT + 6)
#define IC_FLIPV    (T_COUNT + 7)
#define IC_INVERT   (T_COUNT + 8)
#define IC_TROCAR   (T_COUNT + 9)

int my_app_slot = -1;
TGUIEnvironment MyApp;

static TGUIControl* EditPath = NULL;

/* ============================================================================
   [2] PROTOTIPOS
============================================================================ */

static void s_copy(char* o,size_t n,const char* i);
static void s_cat(char* o,size_t n,const char* i);
static void num_cat(char* o,size_t n,int v);
static void Set_Status(const char* m);
static uint64_t agora_ms(void);
static const char* edit_text(TGUIControl* e);

static void Ret(int x,int y,int w,int h,uint32_t c);
static void Moldura95(int x,int y,int w,int h,bool af);
static void Texto(int x,int y,const char* s,uint32_t c);
static int  TextoW(const char* s);

static void Renderizar(void);
static void Recalcular_Canvas(void);
static void Clamp_View(void);
static int  View_Cols(void);
static int  View_Rows(void);
static int  Canvas_W(void);
static int  Canvas_H(void);
static void Guardar_Undo(void);
static void Desfazer(void);
static void Limpar(void);
static void Novo(void);
static void Abrir(void);
static void Salvar(void);
static void Espelhar_H(void);
static void Espelhar_V(void);
static void Inverter(void);
static void Trocar_Cores(void);
static void Set_Zoom(int n);
static void Scroll_View(int dx,int dy);
static void Revelar_Ponto(int ix,int iy);
static void Sel_Tool(int t);
static void Executar_Accao(int ac);
static void Abrir_Campo(bool salvar);

static bool Area_Bloqueada(int mx,int my);
static void Motor_Cancelar(void);
static bool Motor_Recebe_Clique(int rx,int ry);
static void Menu_Geometria(void);
static void Menu_Rect(int mi,int*x,int*y,int*w,int*h);
static void Menu_Fechar(void);
static bool Menu_TratarClique(int rx,int ry);
static int  Hit_MenuItem(int mx,int my);

static void Draw_Icone(int tipo,int x,int y,bool activo);
static void Montar_Toolbar(void);
static void Desenhar_MenuBar(void);
static void Desenhar_Toolbar(void);
static void Desenhar_Caminho(void);
static void Desenhar_Ferramentas(void);
static void Desenhar_Espessura(void);
static void Desenhar_Paleta(void);
static void Desenhar_Amostras(void);
static void Desenhar_Reguas(void);
static void Desenhar_Canvas(void);
static void Desenhar_Status(void);
static void Desenhar_MenuAberto(void);
static void Flush_Grafico(void);
static void Repor_Campo(void);

static int  Tool_Hit(int mx,int my);
static int  Esp_Hit(int mx,int my);
static int  Pal_Hit(int mx,int my);
static int  Amostra_Hit(int mx,int my);
static int  TB_Hit(int mx,int my);
static bool No_Canvas(int px,int py);
static void Tela_Para_Img(int px,int py,int* ix,int* iy);
static void Canvas_Down(int ix,int iy,uint32_t c);
static void Canvas_Move(int ix,int iy);
static void Canvas_Up(int ix,int iy);
static void Preencher(uint32_t c);

/* ============================================================================
   [3] ESTADO
============================================================================ */

static uint32_t img[IMG_W * IMG_H];
static uint32_t undo_img[IMG_W * IMG_H];
static bool     undo_valid = false;
static uint32_t shape_backup[IMG_W * IMG_H];
static bool     shape_active = false;

static uint32_t pal[28] = {
    0x000000, 0x808080, 0x800000, 0x808000, 0x008000, 0x008080, 0x000080,
    0x800080, 0x808040, 0x004040, 0x0080FF, 0x004080, 0x8000FF, 0x804000,
    0xFFFFFF, 0xC0C0C0, 0xFF0000, 0xFFFF00, 0x00FF00, 0x00FFFF, 0x0000FF,
    0xFF00FF, 0xFFFF80, 0x00FF80, 0x80FFFF, 0x8080FF, 0xFF0080, 0xFF8040
};
#define N_PAL 28

static uint32_t cor_pri = 0x000000;
static uint32_t cor_sec = 0xFFFFFF;

static int  tool      = T_LAPIS;
static int  espessura = 2;
static int  zoom      = 1;
static bool modificado= false;
static bool ctrl_on   = false;
static bool mostra_reguas = true;
static bool mostra_grade  = false;

static char status_msg[96] = "Pronto.";
static char caminho_atual[PATH_CAP] = "";

static bool desenhando = false;
static int  drag_x0=0, drag_y0=0, drag_x1=0, drag_y1=0;
static int  last_x=-1, last_y=-1;
static uint32_t drag_cor = 0x000000;

static int cv_x = CV_X, cv_y = CV_Y;
static int view_x = 0, view_y = 0;
static bool tool_pan = false, panning = false;
static int pan_ref_x=0, pan_ref_y=0, pan_vx0=0, pan_vy0=0;

static int  g_mx=0, g_my=0;
static int  g_ultimo_x=0, g_ultimo_y=0;
static int  g_quiet=CLICK_QUIET;
static int  g_tb_press=-1;
static int  g_mouse_hold=0;
static bool editando_caminho=false;
static bool salvando_como=false;
static bool campo_down=false;

/* ---------------------------------------------------------------------------
   [FIX 1 e 3] CONTROLO DE PRESSAO
   
   g_press_ativa   true desde o primeiro clique ate ao release.
                   Enquanto activa, os reenvios do Explorer sao ignorados
                   para accoes; so os arrastos legitimos continuam.
   
   g_clique_nosso  decidido no PRIMEIRO clique. O release consulta-o.
--------------------------------------------------------------------------- */
static bool g_press_ativa=false;
static bool g_clique_nosso=false;

typedef struct { const char* texto; int accao; } ItemMenu;
static const char* g_menu_tit[N_MENUS]={"File","Edit","View","Image","Colors"};
static int g_menu_x[N_MENUS], g_menu_w[N_MENUS];
static int g_menu_aberto=-1, g_menu_hover=-1;
static uint64_t g_menu_ms=0;

static const ItemMenu m_file[]={
    {"Novo",AC_NOVO},{"Abrir...",AC_ABRIR},{"Salvar",AC_SALVAR},
    {"Salvar como...",AC_SALVARCOMO},{"-",0},{"Fechar",AC_FECHAR}
};
static const ItemMenu m_edit[]={
    {"Desfazer",AC_UNDO},{"-",0},{"Limpar tudo",AC_LIMPAR}
};
static const ItemMenu m_view[]={
    {"Zoom +",AC_ZOOMMAIS},{"Zoom -",AC_ZOOMMENOS},
    {"Zoom 1x",AC_ZOOM1},{"-",0},
    {"Reguas",AC_REGUAS},{"Grade de pixels",AC_GRADE}
};
static const ItemMenu m_image[]={
    {"Espelhar horizontal",AC_FLIPH},{"Espelhar vertical",AC_FLIPV},
    {"-",0},{"Inverter cores",AC_INVERT}
};
static const ItemMenu m_colors[]={
    {"Trocar primaria/secundaria",AC_TROCAR},{"-",0},
    {"Espessura +",AC_ESPMAIS},{"Espessura -",AC_ESPMENOS}
};
static const ItemMenu* g_menus[N_MENUS]={m_file,m_edit,m_view,m_image,m_colors};
static const int g_menu_n[N_MENUS]={6,3,6,4,4};

static int g_bloq_frames=0,g_bloq_x=0,g_bloq_y=0,g_bloq_w=0,g_bloq_h=0;

typedef struct { int x,y,w,h; int accao; int tipo; } TbBtn;
#define TB_MAX 16
static TbBtn g_tb[TB_MAX];
static int g_tb_n=0;

/* ============================================================================
   [4] HELPERS
============================================================================ */

static void s_copy(char* o,size_t n,const char* i){
    if(!o||n==0)return; if(!i)i="";
    strncpy(o,i,n-1); o[n-1]='\0';
}
static void s_cat(char* o,size_t n,const char* i){
    if(!o||n==0||!i)return;
    size_t u=strlen(o); if(u>=n-1)return;
    strncat(o,i,n-u-1); o[n-1]='\0';
}
static void num_cat(char* o,size_t n,int v){
    char b[16]; int k=0;
    unsigned int u; bool neg=false;
    if(v<0){neg=true;u=(unsigned int)(-v);} else u=(unsigned int)v;
    if(u==0)b[k++]='0';
    else{
        char t[16]; int j=0;
        while(u>0&&j<15){t[j++]=(char)('0'+(u%10));u/=10;}
        if(neg)b[k++]='-';
        while(j>0&&k<15)b[k++]=t[--j];
    }
    b[k]='\0';
    s_cat(o,n,b);
}
static const char* edit_text(TGUIControl* e){
    const char* t=e?GUI_Edit_GetText(e):NULL; return t?t:"";
}
static void Set_Status(const char* m){ s_copy(status_msg,sizeof(status_msg),m); }
static uint64_t agora_ms(void){ return get_system_ticks(); }

static void Ret(int x,int y,int w,int h,uint32_t c){ if(w>0&&h>0)sys_draw_rect(x,y,w,h,c); }
static void Moldura95(int x,int y,int w,int h,bool af){
    uint32_t cl=af?C_SOMBRA:C_BRANCO, es=af?C_BRANCO:C_SOMBRA;
    Ret(x,y,w,1,cl); Ret(x,y,1,h,cl);
    Ret(x,y+h-1,w,1,es); Ret(x+w-1,y,1,h,es);
    Ret(x+1,y+1,w-2,1,af?C_SOMBRA_ES:C_CINZA_CL);
    Ret(x+1,y+1,1,h-2,af?C_SOMBRA_ES:C_CINZA_CL);
}
static void Texto(int x,int y,const char* s,uint32_t c){ if(s)sys_draw_string(x,y,(char*)s,c,1); }
static int TextoW(const char* s){ return (int)strlen(s)*8; }

/* ============================================================================
   [5] PIXEL E PRIMITIVAS
============================================================================ */

static inline bool Dentro(int x,int y){
    return x>=0&&x<IMG_W&&y>=0&&y<IMG_H;
}
static inline void Put(int x,int y,uint32_t c){
    if(Dentro(x,y))img[y*IMG_W+x]=0xFF000000u|(c&0x00FFFFFFu);
}
static inline uint32_t Get(int x,int y){
    return Dentro(x,y)?(img[y*IMG_W+x]&0x00FFFFFFu):0xFFFFFF;
}

static void Blob(int x,int y,int n,uint32_t c){
    int r=n/2;
    for(int dy=-r;dy<=r;dy++)
        for(int dx=-r;dx<=r;dx++)Put(x+dx,y+dy,c);
}

static void Linha(int x0,int y0,int x1,int y1,int n,uint32_t c){
    int dx=(x1>x0)?(x1-x0):(x0-x1);
    int dy=(y1>y0)?(y1-y0):(y0-y1);
    int sx=(x0<x1)?1:-1;
    int sy=(y0<y1)?1:-1;
    int err=dx-dy;
    int guarda=IMG_W*IMG_H*2;
    while(guarda-->0){
        Blob(x0,y0,n,c);
        if(x0==x1&&y0==y1)break;
        int e2=err*2;
        if(e2>-dy){err-=dy;x0+=sx;}
        if(e2< dx){err+=dx;y0+=sy;}
    }
}

static void Retangulo(int x0,int y0,int x1,int y1,bool cheio,int n,uint32_t c){
    if(x0>x1){int t=x0;x0=x1;x1=t;}
    if(y0>y1){int t=y0;y0=y1;y1=t;}
    if(cheio){
        for(int y=y0;y<=y1;y++)
            for(int x=x0;x<=x1;x++)Put(x,y,c);
    }else{
        Linha(x0,y0,x1,y0,n,c);
        Linha(x0,y1,x1,y1,n,c);
        Linha(x0,y0,x0,y1,n,c);
        Linha(x1,y0,x1,y1,n,c);
    }
}

static void Elipse(int x0,int y0,int x1,int y1,bool cheia,int n,uint32_t c){
    if(x0>x1){int t=x0;x0=x1;x1=t;}
    if(y0>y1){int t=y0;y0=y1;y1=t;}
    int cx=(x0+x1)/2, cy=(y0+y1)/2;
    int rx=(x1-x0)/2, ry=(y1-y0)/2;
    if(rx<1||ry<1){Linha(x0,y0,x1,y1,n,c);return;}

    int64_t rx2=(int64_t)rx*rx, ry2=(int64_t)ry*ry;

    if(cheia){
        for(int dy=-ry;dy<=ry;dy++){
            int64_t alvo=rx2*(ry2-(int64_t)dy*dy);
            int mx=0;
            while(mx<rx&&(int64_t)(mx+1)*(mx+1)*ry2<=alvo)mx++;
            for(int x=cx-mx;x<=cx+mx;x++)Put(x,cy+dy,c);
        }
        return;
    }

    int x=0,y=ry;
    int64_t px=0,py=2*rx2*y;
    int64_t p1=ry2-rx2*ry+rx2/4;
    while(px<py){
        Blob(cx+x,cy+y,n,c); Blob(cx-x,cy+y,n,c);
        Blob(cx+x,cy-y,n,c); Blob(cx-x,cy-y,n,c);
        x++; px+=2*ry2;
        if(p1<0)p1+=ry2+px;
        else{y--;py-=2*rx2;p1+=ry2+px-py;}
    }
    int64_t p2=ry2*(int64_t)(x*2+1)*(x*2+1)/4
              +rx2*(int64_t)(y-1)*(y-1)-rx2*ry2;
    while(y>=0){
        Blob(cx+x,cy+y,n,c); Blob(cx-x,cy+y,n,c);
        Blob(cx+x,cy-y,n,c); Blob(cx-x,cy-y,n,c);
        y--; py-=2*rx2;
        if(p2>0)p2+=rx2-py;
        else{x++;px+=2*ry2;p2+=rx2-py+px;}
    }
}

#define FILL_STACK 8192
static int fill_sx[FILL_STACK], fill_sy[FILL_STACK];

static void Balde(int x,int y,uint32_t nova){
    if(!Dentro(x,y))return;
    uint32_t alvo=Get(x,y);
    nova&=0x00FFFFFFu;
    if(alvo==nova)return;
    int sp=0;
    fill_sx[sp]=x;fill_sy[sp]=y;sp++;
    int guarda=IMG_W*IMG_H*2;
    while(sp>0&&guarda-->0){
        sp--;
        int px=fill_sx[sp],py=fill_sy[sp];
        if(!Dentro(px,py))continue;
        if((img[py*IMG_W+px]&0x00FFFFFFu)!=alvo)continue;
        int xa=px,xb=px;
        while(xa>0&&(img[py*IMG_W+xa-1]&0x00FFFFFFu)==alvo)xa--;
        while(xb<IMG_W-1&&(img[py*IMG_W+xb+1]&0x00FFFFFFu)==alvo)xb++;
        for(int i=xa;i<=xb;i++)img[py*IMG_W+i]=0xFF000000u|nova;
        for(int i=xa;i<=xb;i++){
            if(py>0&&(img[(py-1)*IMG_W+i]&0x00FFFFFFu)==alvo&&sp<FILL_STACK){
                fill_sx[sp]=i;fill_sy[sp]=py-1;sp++;
            }
            if(py<IMG_H-1&&(img[(py+1)*IMG_W+i]&0x00FFFFFFu)==alvo&&sp<FILL_STACK){
                fill_sx[sp]=i;fill_sy[sp]=py+1;sp++;
            }
        }
    }
}

/* ============================================================================
   [6] OPERACOES
============================================================================ */

static void Guardar_Undo(void){
    for(int i=0;i<IMG_W*IMG_H;i++)undo_img[i]=img[i];
    undo_valid=true;
}

static void Desfazer(void){
    if(!undo_valid){Set_Status("Nada para desfazer.");return;}
    for(int i=0;i<IMG_W*IMG_H;i++){
        uint32_t t=img[i];img[i]=undo_img[i];undo_img[i]=t;
    }
    modificado=true;
    Set_Status("Desfeito (repetir refaz).");
}

static void Preencher(uint32_t c){
    uint32_t v=0xFF000000u|(c&0x00FFFFFFu);
    for(int i=0;i<IMG_W*IMG_H;i++)img[i]=v;
}

static void Limpar(void){
    Guardar_Undo();
    Preencher(cor_sec);
    modificado=true;
    Set_Status("Canvas limpo com a cor secundaria.");
}

static void Novo(void){
    Guardar_Undo();
    Preencher(0xFFFFFF);
    modificado=false;
    caminho_atual[0]='\0';
    if(EditPath)GUI_Edit_SetText(EditPath,"");
    view_x=0;view_y=0;zoom=1;
    editando_caminho=true;salvando_como=true;
    MyApp.ActiveFocus=EditPath;
    if(EditPath&&EditPath->KernelHandle)
        g_focused_control=(void*)EditPath->KernelHandle;
    Set_Status("Nova imagem 320x240. Escreva o nome em Arquivo.");
}

static void Espelhar_H(void){
    Guardar_Undo();
    for(int y=0;y<IMG_H;y++)
        for(int x=0;x<IMG_W/2;x++){
            uint32_t t=img[y*IMG_W+x];
            img[y*IMG_W+x]=img[y*IMG_W+(IMG_W-1-x)];
            img[y*IMG_W+(IMG_W-1-x)]=t;
        }
    modificado=true;
    Set_Status("Espelhado horizontal.");
}

static void Espelhar_V(void){
    Guardar_Undo();
    for(int y=0;y<IMG_H/2;y++)
        for(int x=0;x<IMG_W;x++){
            uint32_t t=img[y*IMG_W+x];
            img[y*IMG_W+x]=img[(IMG_H-1-y)*IMG_W+x];
            img[(IMG_H-1-y)*IMG_W+x]=t;
        }
    modificado=true;
    Set_Status("Espelhado vertical.");
}

static void Inverter(void){
    Guardar_Undo();
    for(int i=0;i<IMG_W*IMG_H;i++)
        img[i]=0xFF000000u|(~img[i]&0x00FFFFFFu);
    modificado=true;
    Set_Status("Cores invertidas.");
}

static void Trocar_Cores(void){
    uint32_t t=cor_pri;cor_pri=cor_sec;cor_sec=t;
    Set_Status("Primaria e secundaria trocadas.");
}

/* ============================================================================
   [7] BMP
============================================================================ */

static void wr16(uint8_t* p,uint16_t v){ p[0]=v&0xFF;p[1]=(v>>8)&0xFF; }
static void wr32(uint8_t* p,uint32_t v){
    p[0]=v&0xFF;p[1]=(v>>8)&0xFF;p[2]=(v>>16)&0xFF;p[3]=(v>>24)&0xFF;
}
static uint32_t rd32(const uint8_t* p){
    return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
}
static int32_t rd32s(const uint8_t* p){ return (int32_t)rd32(p); }
static uint16_t rd16(const uint8_t* p){
    return (uint16_t)((uint16_t)p[0]|((uint16_t)p[1]<<8));
}

#define BMP_BUF_CAP (IMG_W*IMG_H*4+4096)
static uint8_t bmp_buf[BMP_BUF_CAP];

static void Salvar(void){
    char caminho[PATH_CAP];
    s_copy(caminho,sizeof(caminho),edit_text(EditPath));
    if(!caminho[0]){Set_Status("Escreva o nome do ficheiro em Arquivo.");return;}

    int row_size=((IMG_W*3+3)/4)*4;
    int pix_size=row_size*IMG_H;
    int file_size=54+pix_size;
    if(file_size>BMP_BUF_CAP){Set_Status("Buffer insuficiente.");return;}

    for(int i=0;i<file_size;i++)bmp_buf[i]=0;
    bmp_buf[0]='B';bmp_buf[1]='M';
    wr32(bmp_buf+2,(uint32_t)file_size);
    wr32(bmp_buf+10,54);
    wr32(bmp_buf+14,40);
    wr32(bmp_buf+18,(uint32_t)IMG_W);
    wr32(bmp_buf+22,(uint32_t)IMG_H);
    wr16(bmp_buf+26,1);
    wr16(bmp_buf+28,24);
    wr32(bmp_buf+34,(uint32_t)pix_size);
    wr32(bmp_buf+38,2835);
    wr32(bmp_buf+42,2835);

    for(int y=0;y<IMG_H;y++){
        int src_y=IMG_H-1-y;
        uint8_t* row=bmp_buf+54+y*row_size;
        for(int x=0;x<IMG_W;x++){
            uint32_t c=img[src_y*IMG_W+x];
            row[x*3+0]=(uint8_t)(c&0xFF);
            row[x*3+1]=(uint8_t)((c>>8)&0xFF);
            row[x*3+2]=(uint8_t)((c>>16)&0xFF);
        }
    }

    int rc=sys_fat_write(caminho,(void*)bmp_buf,(uint32_t)file_size);
    char m[96];m[0]='\0';
    if(rc==0){
        s_cat(m,sizeof(m),"Salvo ");
        num_cat(m,sizeof(m),file_size);
        s_cat(m,sizeof(m)," bytes.");
        modificado=false;
        s_copy(caminho_atual,sizeof(caminho_atual),caminho);
    }else{
        s_cat(m,sizeof(m),"ERRO ao gravar (rc=");
        num_cat(m,sizeof(m),rc);s_cat(m,sizeof(m),")");
    }
    Set_Status(m);
    editando_caminho=false;salvando_como=false;
    MyApp.ActiveFocus=NULL;
}

static void Abrir(void){
    char caminho[PATH_CAP];
    s_copy(caminho,sizeof(caminho),edit_text(EditPath));
    if(!caminho[0]){Set_Status("Informe o caminho.");return;}

    int n=sys_fat_read(caminho,(void*)bmp_buf,BMP_BUF_CAP);
    if(n<0)n=0;
    if(n>BMP_BUF_CAP)n=BMP_BUF_CAP;
    if(n<54){Set_Status("Vazio ou nao encontrado.");return;}
    if(bmp_buf[0]!='B'||bmp_buf[1]!='M'){Set_Status("Nao e BMP.");return;}

    uint32_t off=rd32(bmp_buf+10);
    int32_t w=rd32s(bmp_buf+18);
    int32_t h=rd32s(bmp_buf+22);
    uint16_t bpp=rd16(bmp_buf+28);
    uint32_t comp=rd32(bmp_buf+30);

    if(bpp!=24&&bpp!=32){Set_Status("So BMP 24 ou 32 bits.");return;}
    if(comp!=0&&comp!=3){Set_Status("Comprimido nao suportado.");return;}
    if(w<=0||h==0){Set_Status("Dimensao invalida.");return;}

    int height=(h>0)?h:-h;
    int bpx=bpp/8;
    int row_size=((w*bpx+3)/4)*4;
    if(off>=(uint32_t)n){Set_Status("Offset invalido.");return;}

    Guardar_Undo();
    Preencher(0xFFFFFF);

    int cw=(w<IMG_W)?w:IMG_W;
    int ch=(height<IMG_H)?height:IMG_H;
    int ox=(IMG_W-cw)/2, oy=(IMG_H-ch)/2;

    for(int y=0;y<ch;y++){
        int src_row=(h>0)?(height-1-y):y;
        const uint8_t* row=bmp_buf+off+(uint32_t)src_row*row_size;
        if((long)(row-bmp_buf)+cw*bpx>n)break;
        for(int x=0;x<cw;x++){
            uint8_t b=row[x*bpx+0],g=row[x*bpx+1],r=row[x*bpx+2];
            img[(oy+y)*IMG_W+(ox+x)]=
                0xFF000000u|((uint32_t)r<<16)|((uint32_t)g<<8)|b;
        }
    }

    s_copy(caminho_atual,sizeof(caminho_atual),caminho);
    modificado=false;
    view_x=0;view_y=0;zoom=1;

    char m[96];m[0]='\0';
    s_cat(m,sizeof(m),"Aberto ");
    num_cat(m,sizeof(m),w);s_cat(m,sizeof(m),"x");
    num_cat(m,sizeof(m),height);
    if(w>IMG_W||height>IMG_H)s_cat(m,sizeof(m)," recortado");
    else if(w<IMG_W||height<IMG_H)s_cat(m,sizeof(m)," centralizado");
    Set_Status(m);
    editando_caminho=false;salvando_como=false;
    MyApp.ActiveFocus=NULL;
}

/* ============================================================================
   [8] VIEWPORT
============================================================================ */

static int View_Cols(void){ return CV_W/zoom; }
static int View_Rows(void){ return CV_H/zoom; }

static void Clamp_View(void){
    int mx=IMG_W-View_Cols(), my=IMG_H-View_Rows();
    if(mx<0)mx=0; if(my<0)my=0;
    if(view_x>mx)view_x=mx;
    if(view_y>my)view_y=my;
    if(view_x<0)view_x=0;
    if(view_y<0)view_y=0;
}

static int Canvas_W(void){
    int c=View_Cols(); if(c>IMG_W)c=IMG_W;
    return c*zoom;
}
static int Canvas_H(void){
    int r=View_Rows(); if(r>IMG_H)r=IMG_H;
    return r*zoom;
}

static void Recalcular_Canvas(void){
    Clamp_View();
    cv_x=CV_X+(CV_W-Canvas_W())/2;
    cv_y=CV_Y+(CV_H-Canvas_H())/2;
    if(cv_x<CV_X)cv_x=CV_X;
    if(cv_y<CV_Y)cv_y=CV_Y;
}

static bool No_Canvas(int px,int py){
    return px>=cv_x&&px<cv_x+Canvas_W()&&py>=cv_y&&py<cv_y+Canvas_H();
}

static void Tela_Para_Img(int px,int py,int* ix,int* iy){
    int x=view_x+(px-cv_x)/zoom;
    int y=view_y+(py-cv_y)/zoom;
    if(x<0)x=0; if(y<0)y=0;
    if(x>=IMG_W)x=IMG_W-1;
    if(y>=IMG_H)y=IMG_H-1;
    *ix=x;*iy=y;
}

static void Set_Zoom(int novo){
    if(novo<1)novo=1;
    if(novo>ZOOM_MAX)novo=ZOOM_MAX;
    if(novo==zoom)return;
    int cx=view_x+View_Cols()/2, cy=view_y+View_Rows()/2;
    zoom=novo;
    view_x=cx-View_Cols()/2;
    view_y=cy-View_Rows()/2;
    Clamp_View();Recalcular_Canvas();
}

static void Scroll_View(int dx,int dy){
    view_x+=dx;view_y+=dy;
    Clamp_View();Recalcular_Canvas();
}

static void Revelar_Ponto(int ix,int iy){
    int vc=View_Cols(),vr=View_Rows();
    if(vc>=IMG_W&&vr>=IMG_H)return;
    if(ix<view_x)view_x=ix;
    if(ix>=view_x+vc)view_x=ix-vc+1;
    if(iy<view_y)view_y=iy;
    if(iy>=view_y+vr)view_y=iy-vr+1;
    Clamp_View();Recalcular_Canvas();
}

/* ============================================================================
   [9] HIT-TESTS DO PAINEL
============================================================================ */

static int Tool_Hit(int mx,int my){
    if(mx<PX||my<FY_TOOL)return -1;
    int passo=TOOL_CEL+TOOL_GAP;
    int rx=mx-PX, ry=my-FY_TOOL;
    if(ry>=TOOL_ROWS*passo)return -1;
    int col=rx/passo, lin=ry/passo;
    if(col>=TOOL_COLS||lin>=TOOL_ROWS)return -1;
    if(rx%passo>=TOOL_CEL||ry%passo>=TOOL_CEL)return -1;
    int idx=lin*TOOL_COLS+col;
    return (idx<T_COUNT)?idx:-1;
}

static int Esp_Hit(int mx,int my){
    if(my<FY_ESP||my>=FY_ESP+ESP_CEL*4)return -1;
    if(mx<PX||mx>=PX+PW)return -1;
    int lin=(my-FY_ESP)/ESP_CEL;
    int n=(mx<PX+PW/2)?(lin*2+1):(lin*2+2);
    if(n<1||n>8)return -1;
    return n;
}

static int Pal_Hit(int mx,int my){
    if(mx<PX||my<FY_PAL)return -1;
    int passo=PAL_CEL+PAL_GAP;
    int rx=mx-PX, ry=my-FY_PAL;
    if(ry>=PAL_ROWS*passo)return -1;
    int col=rx/passo, lin=ry/passo;
    if(col>=PAL_COLS||lin>=PAL_ROWS)return -1;
    if(rx%passo>=PAL_CEL||ry%passo>=PAL_CEL)return -1;
    int idx=lin*PAL_COLS+col;
    return (idx<N_PAL)?idx:-1;
}

static int Amostra_Hit(int mx,int my){
    if(my<FY_AMOSTRA||my>=FY_AMOSTRA+34)return 0;
    if(mx<PX+4||mx>=PX+44)return 0;
    return 1;
}

static int TB_Hit(int mx,int my){
    for(int i=0;i<g_tb_n;i++){
        TbBtn* b=&g_tb[i];
        if(mx>=b->x&&mx<b->x+b->w&&my>=b->y&&my<b->y+b->h)return i;
    }
    return -1;
}

/* ============================================================================
   [10] ICONES
============================================================================ */

static void Draw_Icone(int tipo,int x,int y,bool activo){
    uint32_t ink=activo?0x000000:0x303030;
    uint32_t cinza=0x808080;

    switch(tipo){
        case T_LAPIS:
            for(int k=0;k<11;k++){
                Ret(x+14-k,y+3+k,3,2,0xE0C040);
                Ret(x+14-k,y+3+k,1,2,0xFFF0A0);
            }
            Ret(x+3,y+14,3,3,0x404040);
            Ret(x+2,y+16,2,2,ink);
            Ret(x+15,y+2,3,3,0xE06060);
            break;
        case T_PINCEL:
            for(int k=0;k<8;k++)Ret(x+13-k,y+2+k,3,2,0x805020);
            Ret(x+6,y+9,5,4,cinza);
            Ret(x+6,y+9,5,1,0xC0C0C0);
            Ret(x+3,y+13,6,5,0x303030);
            Ret(x+2,y+16,4,3,ink);
            break;
        case T_BORRACHA:
            Ret(x+4,y+9,13,7,0xF0A0B0);
            Ret(x+4,y+9,13,2,0xFFC0D0);
            Ret(x+6,y+6,13,4,0xE08090);
            Ret(x+4,y+15,13,1,0xA06070);
            Ret(x+3,y+9,1,7,ink);
            Ret(x+17,y+6,1,10,ink);
            Ret(x+6,y+5,11,1,ink);
            break;
        case T_LINHA:
            for(int k=0;k<15;k++)Ret(x+3+k,y+16-k,2,2,ink);
            Ret(x+2,y+16,3,3,0x4080D0);
            Ret(x+16,y+2,3,3,0x4080D0);
            break;
        case T_RET:
            Ret(x+3,y+5,15,11,0xFFFFFF);
            Ret(x+3,y+5,15,1,ink);Ret(x+3,y+15,15,1,ink);
            Ret(x+3,y+5,1,11,ink);Ret(x+17,y+5,1,11,ink);
            break;
        case T_RET_FULL:
            Ret(x+3,y+5,15,11,0x4080D0);
            Ret(x+3,y+5,15,1,ink);Ret(x+3,y+15,15,1,ink);
            Ret(x+3,y+5,1,11,ink);Ret(x+17,y+5,1,11,ink);
            Ret(x+4,y+6,13,2,0x60A0F0);
            break;
        case T_ELIPSE:
            Ret(x+7,y+4,7,1,ink);
            Ret(x+5,y+5,3,1,ink);Ret(x+13,y+5,3,1,ink);
            Ret(x+4,y+6,2,2,ink);Ret(x+15,y+6,2,2,ink);
            Ret(x+3,y+8,2,5,ink);Ret(x+16,y+8,2,5,ink);
            Ret(x+4,y+13,2,2,ink);Ret(x+15,y+13,2,2,ink);
            Ret(x+5,y+15,3,1,ink);Ret(x+13,y+15,3,1,ink);
            Ret(x+7,y+16,7,1,ink);
            break;
        case T_ELIP_FULL:
            Ret(x+7,y+4,7,13,0xE04040);
            Ret(x+5,y+5,11,11,0xE04040);
            Ret(x+4,y+7,13,7,0xE04040);
            Ret(x+7,y+5,5,2,0xFF8080);
            Ret(x+7,y+4,7,1,ink);Ret(x+7,y+16,7,1,ink);
            break;
        case T_BALDE:
            Ret(x+5,y+5,11,9,0xC0C0C0);
            Ret(x+5,y+5,11,2,0xE8E8E8);
            Ret(x+4,y+5,1,9,ink);Ret(x+16,y+5,1,9,ink);
            Ret(x+5,y+14,11,1,ink);
            Ret(x+7,y+3,7,1,ink);
            Ret(x+6,y+4,1,2,ink);Ret(x+14,y+4,1,2,ink);
            Ret(x+16,y+11,3,2,0x4080D0);
            Ret(x+17,y+13,3,3,0x4080D0);
            Ret(x+18,y+16,2,2,0x4080D0);
            break;
        case T_GOTAS:
            Ret(x+14,y+2,4,4,cinza);
            Ret(x+14,y+2,4,1,0xE0E0E0);
            for(int k=0;k<8;k++)Ret(x+12-k,y+6+k,2,2,0xD0D0D0);
            Ret(x+4,y+14,3,3,ink);
            Ret(x+3,y+16,2,2,0x4080D0);
            break;
        case T_MAO:
            Ret(x+6,y+8,9,8,0xFFD8B0);
            Ret(x+6,y+8,9,1,0xFFF0D8);
            Ret(x+5,y+9,1,6,ink);Ret(x+15,y+9,1,6,ink);
            Ret(x+6,y+16,9,1,ink);
            Ret(x+6,y+4,2,5,0xFFD8B0);Ret(x+5,y+4,1,5,ink);
            Ret(x+9,y+3,2,6,0xFFD8B0);Ret(x+8,y+3,1,6,ink);
            Ret(x+12,y+4,2,5,0xFFD8B0);Ret(x+11,y+4,1,5,ink);
            Ret(x+15,y+7,2,5,0xFFD8B0);
            break;

        case IC_NOVO:
            Ret(x+5,y+3,10,15,C_BRANCO);
            Ret(x+5,y+3,10,1,ink);Ret(x+5,y+17,10,1,ink);
            Ret(x+4,y+3,1,15,ink);Ret(x+15,y+5,1,13,ink);
            Ret(x+12,y+3,1,3,ink);Ret(x+13,y+4,1,1,ink);Ret(x+14,y+5,1,1,ink);
            for(int k=0;k<3;k++)Ret(x+7,y+8+k*3,6,1,0xA0A0A0);
            break;
        case IC_ABRIR:
            Ret(x+3,y+7,6,2,0xC8A030);
            Ret(x+3,y+9,15,9,0xFFD860);
            Ret(x+3,y+9,15,1,0xFFF0A0);
            Ret(x+2,y+9,1,9,ink);Ret(x+18,y+9,1,9,ink);Ret(x+3,y+18,15,1,ink);
            Ret(x+5,y+11,12,5,0xFFE890);
            break;
        case IC_SALVAR:
            Ret(x+3,y+4,15,15,0x2050A0);
            Ret(x+3,y+4,15,1,0x4080D0);
            Ret(x+6,y+4,9,6,C_BRANCO);
            Ret(x+11,y+5,3,4,cinza);
            Ret(x+6,y+12,9,7,0xD0D0D0);
            Ret(x+7,y+14,7,1,cinza);Ret(x+7,y+16,7,1,cinza);
            break;
        case IC_UNDO:
            Ret(x+5,y+9,10,2,0x2050A0);
            Ret(x+5,y+7,2,4,0x2050A0);
            Ret(x+4,y+8,1,2,0x2050A0);
            Ret(x+3,y+9,1,1,0x2050A0);
            Ret(x+13,y+11,2,3,0x2050A0);
            break;
        case IC_LIMPAR:
            Ret(x+4,y+7,13,10,0xE0E0E0);
            Ret(x+4,y+7,13,1,ink);Ret(x+4,y+16,13,1,ink);
            Ret(x+3,y+7,1,10,ink);Ret(x+17,y+7,1,10,ink);
            Ret(x+7,y+4,7,3,cinza);
            Ret(x+6,y+10,3,4,0xFF8080);
            Ret(x+11,y+10,3,4,0x80FF80);
            break;
        case IC_ZOOM:
            Ret(x+5,y+5,8,8,C_BRANCO);
            Ret(x+5,y+5,8,1,ink);Ret(x+5,y+12,8,1,ink);
            Ret(x+4,y+5,1,8,ink);Ret(x+13,y+5,1,8,ink);
            Ret(x+12,y+12,2,2,ink);Ret(x+14,y+14,2,2,ink);Ret(x+16,y+16,2,2,ink);
            Ret(x+7,y+8,4,1,0x4080D0);Ret(x+8,y+7,2,3,0x4080D0);
            break;
        case IC_FLIPH:
            Ret(x+3,y+6,6,9,0x4080D0);
            Ret(x+12,y+6,6,9,0xA0C0F0);
            Ret(x+9,y+4,1,13,ink);
            Ret(x+7,y+10,2,1,ink);Ret(x+11,y+10,2,1,ink);
            break;
        case IC_FLIPV:
            Ret(x+5,y+3,11,6,0x4080D0);
            Ret(x+5,y+12,11,6,0xA0C0F0);
            Ret(x+3,y+9,15,1,ink);
            Ret(x+10,y+7,1,2,ink);Ret(x+10,y+11,1,2,ink);
            break;
        case IC_INVERT:
            Ret(x+4,y+5,7,11,0x000000);
            Ret(x+11,y+5,7,11,0xFFFFFF);
            Ret(x+4,y+5,14,1,ink);Ret(x+4,y+15,14,1,ink);
            Ret(x+3,y+5,1,11,ink);Ret(x+18,y+5,1,11,ink);
            Ret(x+11,y+5,1,11,ink);
            break;
        case IC_TROCAR:
            Ret(x+4,y+5,7,7,0x000000);
            Ret(x+10,y+10,7,7,0xFFFFFF);
            Ret(x+10,y+10,7,1,ink);Ret(x+10,y+16,7,1,ink);
            Ret(x+10,y+10,1,7,ink);Ret(x+16,y+10,1,7,ink);
            Ret(x+13,y+5,4,1,ink);Ret(x+15,y+4,1,3,ink);
            Ret(x+4,y+15,4,1,ink);Ret(x+5,y+14,1,3,ink);
            break;
    }
}

/* ============================================================================
   [11] DESENHO DA INTERFACE
============================================================================ */

static void Menu_Geometria(void){
    int x=8;
    for(int i=0;i<N_MENUS;i++){
        int w=TextoW(g_menu_tit[i])+14;
        g_menu_x[i]=x;g_menu_w[i]=w;x+=w+2;
    }
}
static void Menu_Rect(int mi,int*x,int*y,int*w,int*h){
    if(mi<0||mi>=N_MENUS){*x=*y=*w=*h=0;return;}
    *x=g_menu_x[mi];*y=LY_MENU+MENU_H;
    *w=MENU_W;*h=g_menu_n[mi]*MENU_ITEM_H+6;
}

static void Desenhar_MenuBar(void){
    Ret(0,LY_MENU,WIN_W,MENU_H,C_CINZA);
    Ret(0,LY_MENU+MENU_H-1,WIN_W,1,C_SOMBRA);
    Menu_Geometria();
    for(int i=0;i<N_MENUS;i++){
        if(g_menu_aberto==i){
            Ret(g_menu_x[i],LY_MENU+2,g_menu_w[i],MENU_H-4,C_AZUL_SEL);
            Texto(g_menu_x[i]+7,LY_MENU+6,g_menu_tit[i],C_BRANCO);
        }else Texto(g_menu_x[i]+7,LY_MENU+6,g_menu_tit[i],C_TEXTO);
    }
}

static void Montar_Toolbar(void){
    g_tb_n=0;
    int x=8,y=LY_TOOLBAR+3,s=24;
    int tipos[10]={IC_NOVO,IC_ABRIR,IC_SALVAR,IC_UNDO,IC_LIMPAR,
                   IC_ZOOM,IC_FLIPH,IC_FLIPV,IC_INVERT,IC_TROCAR};
    int accs[10]={AC_NOVO,AC_ABRIR,AC_SALVAR,AC_UNDO,AC_LIMPAR,
                  AC_ZOOMMAIS,AC_FLIPH,AC_FLIPV,AC_INVERT,AC_TROCAR};
    for(int i=0;i<10;i++){
        if(g_tb_n>=TB_MAX)break;
        g_tb[g_tb_n].x=x;g_tb[g_tb_n].y=y;
        g_tb[g_tb_n].w=s;g_tb[g_tb_n].h=s;
        g_tb[g_tb_n].accao=accs[i];g_tb[g_tb_n].tipo=tipos[i];
        g_tb_n++;
        x+=s+1;
        if(i==4||i==5)x+=6;
    }
}

static void Desenhar_Toolbar(void){
    Ret(0,LY_TOOLBAR,WIN_W,TOOLBAR_H,C_CINZA);
    Ret(0,LY_TOOLBAR,WIN_W,1,C_BRANCO);
    Ret(0,LY_TOOLBAR+TOOLBAR_H-1,WIN_W,1,C_SOMBRA);
    for(int i=0;i<g_tb_n;i++){
        TbBtn* b=&g_tb[i];
        bool pr=(g_tb_press==i);
        Ret(b->x,b->y,b->w,b->h,pr?C_CINZA_CL:C_CINZA);
        Moldura95(b->x,b->y,b->w,b->h,pr);
        Draw_Icone(b->tipo,b->x+2,b->y+2,true);
    }
    char z[32];z[0]='\0';
    s_cat(z,sizeof(z),"Zoom ");num_cat(z,sizeof(z),zoom);s_cat(z,sizeof(z),"x");
    Texto(WIN_W-100,LY_TOOLBAR+11,z,C_MUTED);
}

static void Desenhar_Caminho(void){
    Ret(0,LY_CAMINHO,WIN_W,CAMINHO_H,C_CINZA);
    Ret(0,LY_CAMINHO,WIN_W,1,C_BRANCO);
    Ret(0,LY_CAMINHO+CAMINHO_H-1,WIN_W,1,C_SOMBRA);
    if(editando_caminho)
        Texto(PX+4,LY_CAMINHO+7,"Arquivo:",C_TEXTO);
    else if(caminho_atual[0])
        Texto(PX+4,LY_CAMINHO+7,caminho_atual,C_MUTED);
    else
        Texto(PX+4,LY_CAMINHO+7,"File > Abrir para carregar uma imagem",C_MUTED);
}

static void Desenhar_Ferramentas(void){
    Texto(PX,FY_TOOL_LBL,"Ferramentas",C_TEXTO);
    int passo=TOOL_CEL+TOOL_GAP;
    for(int i=0;i<T_COUNT;i++){
        int col=i%TOOL_COLS, lin=i/TOOL_COLS;
        int x=PX+col*passo, y=FY_TOOL+lin*passo;
        bool sel=(i==tool);
        Ret(x,y,TOOL_CEL,TOOL_CEL,sel?C_CINZA_CL:C_CINZA);
        Moldura95(x,y,TOOL_CEL,TOOL_CEL,sel);
        Draw_Icone(i,x+3,y+3,sel);
    }
}

static void Desenhar_Espessura(void){
    Texto(PX,FY_ESP_LBL,"Espessura",C_TEXTO);
    for(int lin=0;lin<4;lin++){
        for(int lado=0;lado<2;lado++){
            int n=lin*2+lado+1;
            int x=PX+lado*(PW/2);
            int y=FY_ESP+lin*ESP_CEL;
            bool sel=(n==espessura);
            Ret(x,y,PW/2-1,ESP_CEL-1,sel?C_AZUL_SEL:C_BRANCO);
            Moldura95(x,y,PW/2-1,ESP_CEL-1,true);
            uint32_t lc=sel?C_BRANCO:C_PRETO;
            int h=n; if(h>ESP_CEL-4)h=ESP_CEL-4;
            Ret(x+6,y+(ESP_CEL-1-h)/2,PW/2-14,h,lc);
        }
    }
}

static void Desenhar_Paleta(void){
    Texto(PX,FY_PAL_LBL,"Cores",C_TEXTO);
    int passo=PAL_CEL+PAL_GAP;
    for(int i=0;i<N_PAL;i++){
        int col=i%PAL_COLS, lin=i/PAL_COLS;
        int x=PX+col*passo, y=FY_PAL+lin*passo;
        Ret(x,y,PAL_CEL,PAL_CEL,pal[i]);
        Moldura95(x,y,PAL_CEL,PAL_CEL,true);
    }
}

static void Desenhar_Amostras(void){
    int bx=PX+8, by=FY_AMOSTRA;
    Ret(bx+14,by+12,26,20,cor_sec);
    Moldura95(bx+14,by+12,26,20,true);
    Ret(bx,by,26,20,cor_pri);
    Moldura95(bx,by,26,20,true);
    Texto(bx+46,by+4,"1a",C_TEXTO);
    Texto(bx+46,by+18,"2a",C_MUTED);
    Texto(PX,FY_INFO,"Esq=1a Dir=2a",C_MUTED);
    Texto(PX,FY_INFO+12,"Clique troca",C_MUTED);
}

static void Desenhar_Reguas(void){
    if(!mostra_reguas)return;

    Ret(AREA_X,AREA_Y,REG_T,REG_T,C_CINZA);
    Moldura95(AREA_X,AREA_Y,REG_T,REG_T,true);

    Ret(CV_X,AREA_Y,CV_W,REG_T,C_REGUA);
    Moldura95(CV_X,AREA_Y,CV_W,REG_T,true);

    int passo=(zoom>=3)?10:((zoom==2)?20:50);
    for(int ix=view_x;ix<IMG_W;ix+=passo){
        int sx=cv_x+(ix-view_x)*zoom;
        if(sx<CV_X||sx>=CV_X+CV_W)break;
        bool maior=(ix%(passo*2)==0);
        Ret(sx,AREA_Y+(maior?6:10),1,maior?10:6,C_REGUA_MK);
        if(maior){
            char n[12];n[0]='\0';num_cat(n,sizeof(n),ix);
            if(sx+TextoW(n)<CV_X+CV_W)Texto(sx+2,AREA_Y+3,n,C_REGUA_MK);
        }
    }

    Ret(AREA_X,CV_Y,REG_T,CV_H,C_REGUA);
    Moldura95(AREA_X,CV_Y,REG_T,CV_H,true);
    for(int iy=view_y;iy<IMG_H;iy+=passo){
        int sy=cv_y+(iy-view_y)*zoom;
        if(sy<CV_Y||sy>=CV_Y+CV_H)break;
        bool maior=(iy%(passo*2)==0);
        Ret(AREA_X+(maior?6:10),sy,maior?10:6,1,C_REGUA_MK);
        if(maior&&iy>0){
            char n[12];n[0]='\0';num_cat(n,sizeof(n),iy);
            if(sy+10<CV_Y+CV_H)Texto(AREA_X+1,sy+2,n,C_REGUA_MK);
        }
    }

    if(last_x>=0&&last_x>=view_x&&last_x<view_x+View_Cols()){
        int sx=cv_x+(last_x-view_x)*zoom;
        Ret(sx,AREA_Y+1,1,REG_T-2,0xE02020);
    }
    if(last_y>=0&&last_y>=view_y&&last_y<view_y+View_Rows()){
        int sy=cv_y+(last_y-view_y)*zoom;
        Ret(AREA_X+1,sy,REG_T-2,1,0xE02020);
    }
}

static void Desenhar_Canvas(void){
    int cw=Canvas_W(),ch=Canvas_H();
    int vc=View_Cols(),vr=View_Rows();
    if(vc>IMG_W)vc=IMG_W;
    if(vr>IMG_H)vr=IMG_H;

    Ret(CV_X,CV_Y,CV_W,CV_H,C_FUNDO_CV);

    Ret(cv_x+2,cv_y+2,cw,ch,C_SOMBRA_ES);
    Ret(cv_x-1,cv_y-1,cw+2,ch+2,C_BRANCO);
    Ret(cv_x-2,cv_y-2,cw+4,1,C_SOMBRA);
    Ret(cv_x-2,cv_y-2,1,ch+4,C_SOMBRA);

    if(!ram_buffer||bpp_bytes!=4)return;

    for(int ry=0;ry<vr;ry++){
        int iy=view_y+ry;
        if(iy>=IMG_H)break;
        int sy=cv_y+ry*zoom;
        if(sy<0||sy+zoom>screen_h)continue;
        const uint32_t* src=&img[iy*IMG_W+view_x];
        for(int zy=0;zy<zoom;zy++){
            uint32_t* dst=(uint32_t*)(ram_buffer+
                          (size_t)(sy+zy)*(size_t)screen_pitch);
            for(int rx=0;rx<vc;rx++){
                int sx=cv_x+rx*zoom;
                if(sx<0||sx+zoom>screen_w)continue;
                uint32_t c=src[rx]&0x00FFFFFFu;
                for(int zx=0;zx<zoom;zx++)dst[sx+zx]=c;
            }
        }
    }

    if(mostra_grade&&zoom>=3){
        uint32_t gc=0xD0D0D0;
        for(int rx=0;rx<=vc;rx++){
            int sx=cv_x+rx*zoom;
            if(sx>=cv_x+cw)break;
            Ret(sx,cv_y,1,ch,gc);
        }
        for(int ry=0;ry<=vr;ry++){
            int sy=cv_y+ry*zoom;
            if(sy>=cv_y+ch)break;
            Ret(cv_x,sy,cw,1,gc);
        }
    }

    if(IMG_W>View_Cols()){
        int bx=CV_X,by=CV_Y+CV_H-SB_T;
        Ret(bx,by,CV_W,SB_T,C_CINZA_CL);
        int th=CV_W*View_Cols()/IMG_W; if(th<16)th=16;
        int mx=IMG_W-View_Cols();
        int tx=(mx>0)?(CV_W-th)*view_x/mx:0;
        Ret(bx+tx,by+1,th,SB_T-2,C_CINZA);
        Moldura95(bx+tx,by+1,th,SB_T-2,false);
    }
    if(IMG_H>View_Rows()){
        int bx=CV_X+CV_W-SB_T,by=CV_Y;
        Ret(bx,by,SB_T,CV_H,C_CINZA_CL);
        int th=CV_H*View_Rows()/IMG_H; if(th<16)th=16;
        int my=IMG_H-View_Rows();
        int ty=(my>0)?(CV_H-th)*view_y/my:0;
        Ret(bx+1,by+ty,SB_T-2,th,C_CINZA);
        Moldura95(bx+1,by+ty,SB_T-2,th,false);
    }

    if(!desenhando&&!tool_pan&&last_x>=0&&last_y>=0&&
       last_x>=view_x&&last_x<view_x+vc&&
       last_y>=view_y&&last_y<view_y+vr){
        int sx=cv_x+(last_x-view_x)*zoom;
        int sy=cv_y+(last_y-view_y)*zoom;
        Ret(sx-5,sy,11,1,0xFF00FF);
        Ret(sx,sy-5,1,11,0xFF00FF);
    }
}

static void Desenhar_Status(void){
    int y=LY_STATUS;
    Ret(0,y,WIN_W,WIN_H-y-2,C_CINZA);
    Ret(0,y,WIN_W,1,C_SOMBRA);
    Ret(0,y+1,WIN_W,1,C_BRANCO);

    int p1=8,w1=340;
    int p2=p1+w1+4,w2=150;
    int p3=p2+w2+4,w3=170;
    int p4=p3+w3+4,w4=WIN_W-p4-8;

    Moldura95(p1,y+4,w1,18,true);
    Moldura95(p2,y+4,w2,18,true);
    Moldura95(p3,y+4,w3,18,true);
    Moldura95(p4,y+4,w4,18,true);

    Texto(p1+6,y+9,status_msg,C_TEXTO);

    char b[80];
    b[0]='\0';
    if(last_x>=0){
        num_cat(b,sizeof(b),last_x);s_cat(b,sizeof(b),", ");
        num_cat(b,sizeof(b),last_y);
    }else s_cat(b,sizeof(b),"-, -");
    s_cat(b,sizeof(b),"  320x240");
    Texto(p2+6,y+9,b,C_TEXTO);

    b[0]='\0';
    s_cat(b,sizeof(b),TOOL_NAME[tool]);
    s_cat(b,sizeof(b)," e");num_cat(b,sizeof(b),espessura);
    s_cat(b,sizeof(b)," z");num_cat(b,sizeof(b),zoom);
    Texto(p3+6,y+9,b,C_TEXTO);

    b[0]='\0';
    if(modificado)s_cat(b,sizeof(b),"[MOD] ");
    if(IMG_W>View_Cols()||IMG_H>View_Rows()){
        s_cat(b,sizeof(b),"vista ");
        num_cat(b,sizeof(b),view_x);s_cat(b,sizeof(b),",");
        num_cat(b,sizeof(b),view_y);
    }else s_cat(b,sizeof(b),"imagem completa");
    Texto(p4+6,y+9,b,modificado?0x802020:C_MUTED);

    Texto(8,y+28,"B P E L R F G I H | 1-8 esp | Z zoom | T troca | setas rolam | Ctrl+S O N Z",
          C_MUTED);
}

static void Desenhar_MenuAberto(void){
    if(g_menu_aberto<0)return;
    int mi=g_menu_aberto;
    int x,y,w,h;Menu_Rect(mi,&x,&y,&w,&h);
    Ret(x+3,y+3,w,h,C_SOMBRA_ES);
    Ret(x,y,w,h,C_CINZA);
    Moldura95(x,y,w,h,false);
    for(int i=0;i<g_menu_n[mi];i++){
        int iy=y+3+i*MENU_ITEM_H;
        const char* t=g_menus[mi][i].texto;
        if(strcmp(t,"-")==0){
            Ret(x+6,iy+MENU_ITEM_H/2,w-12,1,C_SOMBRA);
            Ret(x+6,iy+MENU_ITEM_H/2+1,w-12,1,C_BRANCO);
            continue;
        }
        if(g_menu_hover==i){
            Ret(x+3,iy,w-6,MENU_ITEM_H,C_AZUL_SEL);
            Texto(x+16,iy+7,t,C_BRANCO);
        }else Texto(x+16,iy+7,t,C_TEXTO);
        bool mk=false;int ac=g_menus[mi][i].accao;
        if(ac==AC_REGUAS&&mostra_reguas)mk=true;
        if(ac==AC_GRADE&&mostra_grade)mk=true;
        if(mk)Texto(x+5,iy+7,"*",g_menu_hover==i?C_BRANCO:C_TEXTO);
    }
}

/* repoe o campo do caminho tapado pelo overlay */
static void Repor_Campo(void){
    if(!editando_caminho||!EditPath)return;
    int x=EditPath->Left,y=EditPath->Top;
    int w=EditPath->Width,h=EditPath->Height;
    Ret(x,y,w,h,C_BRANCO);
    Moldura95(x,y,w,h,true);
    const char* t=edit_text(EditPath);
    int maxch=(w-12)/8;
    if(maxch<1)maxch=1;
    if(maxch>150)maxch=150;
    char buf[160];
    s_copy(buf,sizeof(buf),t);
    int ln=(int)strlen(buf);
    if(ln>maxch){
        int off=ln-maxch;
        for(int i=0;i<maxch;i++)buf[i]=buf[off+i];
        buf[maxch]='\0';
    }
    Texto(x+5,y+(h-8)/2,buf,C_TEXTO);
    int cx=x+5+TextoW(buf);
    if(cx<x+w-5)Ret(cx,y+3,1,h-6,C_PRETO);
}

static void Flush_Grafico(void){
    if(my_app_slot<0||!MyApp.MainWindow)return;
    gui_draw_form((TForm*)MyApp.MainWindow);
    gui_render_form((TForm*)MyApp.MainWindow);

    Desenhar_MenuBar();
    Desenhar_Toolbar();
    Desenhar_Caminho();

    Ret(PX-2,LY_CORPO,PW+4,PAINEL_FIM-LY_CORPO,C_CINZA);
    Desenhar_Ferramentas();
    Desenhar_Espessura();
    Desenhar_Paleta();
    Desenhar_Amostras();

    Desenhar_Reguas();
    Desenhar_Canvas();
    Desenhar_Status();

    Repor_Campo();
    Desenhar_MenuAberto();

    OS_IPC_FlipBuffers(my_app_slot,WIN_W,WIN_H);
}

static void Renderizar(void){
    Recalcular_Canvas();
    Flush_Grafico();
}

/* ============================================================================
   [12] FERRAMENTAS
============================================================================ */

static bool Tool_Eh_Forma(int t){
    return t==T_LINHA||t==T_RET||t==T_RET_FULL||t==T_ELIPSE||t==T_ELIP_FULL;
}
static bool Tool_Eh_Traco(int t){
    return t==T_LAPIS||t==T_PINCEL||t==T_BORRACHA;
}

static void Aplicar_Forma(int x0,int y0,int x1,int y1,uint32_t c){
    switch(tool){
        case T_LINHA:     Linha(x0,y0,x1,y1,espessura,c);break;
        case T_RET:       Retangulo(x0,y0,x1,y1,false,espessura,c);break;
        case T_RET_FULL:  Retangulo(x0,y0,x1,y1,true,espessura,c);break;
        case T_ELIPSE:    Elipse(x0,y0,x1,y1,false,espessura,c);break;
        case T_ELIP_FULL: Elipse(x0,y0,x1,y1,true,espessura,c);break;
        default:break;
    }
}

static void Traco_Ponto(int x,int y,uint32_t c){
    int n=(tool==T_LAPIS)?1:espessura;
    if(tool==T_BORRACHA)c=cor_sec;
    if(last_x>=0&&last_y>=0)Linha(last_x,last_y,x,y,n,c);
    else Blob(x,y,n,c);
    last_x=x;last_y=y;
}

static void Canvas_Down(int ix,int iy,uint32_t c){
    drag_cor=c;
    drag_x0=ix;drag_y0=iy;drag_x1=ix;drag_y1=iy;
    desenhando=true;
    last_x=-1;last_y=-1;

    if(tool==T_BALDE){
        Guardar_Undo();
        Balde(ix,iy,c);
        modificado=true;desenhando=false;
        Set_Status("Balde aplicado.");
        return;
    }
    if(tool==T_GOTAS){
        cor_pri=Get(ix,iy);
        desenhando=false;
        Set_Status("Cor capturada para primaria.");
        return;
    }
    if(Tool_Eh_Forma(tool)){
        Guardar_Undo();
        for(int i=0;i<IMG_W*IMG_H;i++)shape_backup[i]=img[i];
        shape_active=true;
        return;
    }
    if(Tool_Eh_Traco(tool)){
        Guardar_Undo();
        Traco_Ponto(ix,iy,c);
        modificado=true;
    }
}

static void Canvas_Move(int ix,int iy){
    if(!desenhando){last_x=ix;last_y=iy;return;}
    drag_x1=ix;drag_y1=iy;
    if(shape_active){
        for(int i=0;i<IMG_W*IMG_H;i++)img[i]=shape_backup[i];
        Aplicar_Forma(drag_x0,drag_y0,ix,iy,drag_cor);
        return;
    }
    if(Tool_Eh_Traco(tool)){
        Traco_Ponto(ix,iy,drag_cor);
        modificado=true;
    }
}

static void Canvas_Up(int ix,int iy){
    if(!desenhando)return;
    if(shape_active){
        for(int i=0;i<IMG_W*IMG_H;i++)img[i]=shape_backup[i];
        Aplicar_Forma(drag_x0,drag_y0,ix,iy,drag_cor);
        shape_active=false;
        modificado=true;
        Set_Status("Forma aplicada.");
    }
    desenhando=false;
    last_x=ix;last_y=iy;
}

static void Sel_Tool(int t){
    if(t<0||t>=T_COUNT)return;
    tool=t;
    tool_pan=(t==T_MAO);
    Set_Status(TOOL_NAME[t]);
}

/* ============================================================================
   [13] MENUS
============================================================================ */

static int Hit_MenuBar(int mx,int my){
    if(my<LY_MENU||my>=LY_MENU+MENU_H)return -1;
    for(int i=0;i<N_MENUS;i++)
        if(mx>=g_menu_x[i]&&mx<g_menu_x[i]+g_menu_w[i])return i;
    return -1;
}
static int Hit_MenuItem(int mx,int my){
    if(g_menu_aberto<0)return -1;
    int x,y,w,h;Menu_Rect(g_menu_aberto,&x,&y,&w,&h);
    if(mx<x||mx>=x+w||my<y||my>=y+h)return -1;
    int i=(my-y-3)/MENU_ITEM_H;
    if(i<0||i>=g_menu_n[g_menu_aberto])return -1;
    if(strcmp(g_menus[g_menu_aberto][i].texto,"-")==0)return -1;
    return i;
}
static bool No_Painel_Menu(int mx,int my){
    if(g_menu_aberto<0)return false;
    int x,y,w,h;Menu_Rect(g_menu_aberto,&x,&y,&w,&h);
    return (mx>=x&&mx<x+w&&my>=y&&my<y+h);
}

static void Bloquear_Area(int x,int y,int w,int h){
    g_bloq_x=x;g_bloq_y=y;g_bloq_w=w;g_bloq_h=h;
    g_bloq_frames=MENU_BLOQ_FRAMES;
}
static bool Area_Bloqueada(int mx,int my){
    if(g_bloq_frames<=0)return false;
    return (mx>=g_bloq_x&&mx<g_bloq_x+g_bloq_w&&
            my>=g_bloq_y&&my<g_bloq_y+g_bloq_h);
}

/* [FIX 2] sem events_process_mouse */
static void Motor_Cancelar(void){
    GUI_MouseRelease(&MyApp);
    g_mouse_hold=0;g_tb_press=-1;
}

static void Menu_Abrir(int i){
    if(g_menu_aberto<0)Motor_Cancelar();
    g_menu_aberto=i;g_menu_hover=-1;g_menu_ms=agora_ms();
}
static void Menu_Fechar(void){ g_menu_aberto=-1;g_menu_hover=-1; }

static bool Menu_TratarClique(int rx,int ry){
    if(g_menu_aberto>=0){
        int it=Hit_MenuItem(rx,ry);
        if(it>=0){
            int x,y,w,h;Menu_Rect(g_menu_aberto,&x,&y,&w,&h);
            int ac=g_menus[g_menu_aberto][it].accao;
            Bloquear_Area(x,y,w,h);
            Menu_Fechar();
            Motor_Cancelar();
            Executar_Accao(ac);
            return true;
        }
    }
    int mb=Hit_MenuBar(rx,ry);
    if(mb>=0){
        if(mb==g_menu_aberto){
            if(agora_ms()-g_menu_ms>MENU_TOGGLE_MS){
                int x,y,w,h;Menu_Rect(g_menu_aberto,&x,&y,&w,&h);
                Bloquear_Area(x,y,w,h);Menu_Fechar();
            }
        }else Menu_Abrir(mb);
        return true;
    }
    if(No_Painel_Menu(rx,ry)){
        int x,y,w,h;Menu_Rect(g_menu_aberto,&x,&y,&w,&h);
        Bloquear_Area(x,y,w,h);
        return true;
    }
    if(g_menu_aberto>=0){
        int x,y,w,h;Menu_Rect(g_menu_aberto,&x,&y,&w,&h);
        Bloquear_Area(x,y,w,h);Menu_Fechar();
        return true;
    }
    return false;
}

static bool Motor_Recebe_Clique(int rx,int ry){
    if(g_clique_nosso)return false;
    if(g_menu_aberto>=0)return false;
    if(Area_Bloqueada(rx,ry))return false;
    events_process_mouse(rx,ry,1,0);
    GUI_ProcessMouseClick(&MyApp,rx,ry);
    return true;
}

/* ============================================================================
   [14] ACCOES
============================================================================ */

static void Abrir_Campo(bool salvar){
    editando_caminho=true;salvando_como=salvar;
    MyApp.ActiveFocus=EditPath;
    if(EditPath&&EditPath->KernelHandle)
        g_focused_control=(void*)EditPath->KernelHandle;
    Set_Status(salvar?"Digite o caminho e Enter para salvar."
                     :"Digite o caminho e Enter para abrir.");
}

static void Executar_Accao(int ac){
    switch(ac){
        case AC_NOVO:Novo();break;
        case AC_ABRIR:Abrir_Campo(false);break;
        case AC_SALVAR:Salvar();break;
        case AC_SALVARCOMO:Abrir_Campo(true);break;
        case AC_FECHAR:
            if(my_app_slot>=0)IPC_WINDOW_LIST[my_app_slot].is_active=0;
            break;
        case AC_UNDO:Desfazer();break;
        case AC_LIMPAR:Limpar();break;
        case AC_ZOOMMAIS:Set_Zoom(zoom>=ZOOM_MAX?1:zoom+1);break;
        case AC_ZOOMMENOS:Set_Zoom(zoom-1);break;
        case AC_ZOOM1:Set_Zoom(1);break;
        case AC_REGUAS:mostra_reguas=!mostra_reguas;break;
        case AC_GRADE:mostra_grade=!mostra_grade;break;
        case AC_FLIPH:Espelhar_H();break;
        case AC_FLIPV:Espelhar_V();break;
        case AC_INVERT:Inverter();break;
        case AC_TROCAR:Trocar_Cores();break;
        case AC_ESPMAIS:if(espessura<8)espessura++;break;
        case AC_ESPMENOS:if(espessura>1)espessura--;break;
        default:
            if(ac>=AC_TOOLBASE&&ac<AC_TOOLBASE+T_COUNT)
                Sel_Tool(ac-AC_TOOLBASE);
            break;
    }
}

/* ============================================================================
   [15] TECLADO
============================================================================ */

static bool Handle_Key(char key){
    if(key==0)return false;
    unsigned char k=(unsigned char)key;

    if(k==K_CTRL_ON){ctrl_on=true;return true;}
    if(k==K_CTRL_OFF){ctrl_on=false;return true;}

    if(ctrl_on){
        unsigned char b=k;
        if(b>='a'&&b<='z')b-=32;
        if(b>='A'&&b<='Z'){
            switch(b){
                case 'S':Salvar();return true;
                case 'O':Abrir_Campo(false);return true;
                case 'N':Novo();return true;
                case 'Z':Desfazer();return true;
                default:break;
            }
        }
        else if(k>=1&&k<=26&&k!=8&&k!=9&&k!=10&&k!=13){
            switch(k){
                case 19:Salvar();return true;
                case 15:Abrir_Campo(false);return true;
                case 14:Novo();return true;
                case 26:Desfazer();return true;
                default:break;
            }
        }
        return true;
    }

    if(k==13||k==10){
        if(MyApp.ActiveFocus==EditPath){
            if(salvando_como)Salvar(); else Abrir();
            return true;
        }
    }

    if(k==K_ESC){
        if(g_menu_aberto>=0){Menu_Fechar();return true;}
        if(MyApp.ActiveFocus==EditPath){
            MyApp.ActiveFocus=NULL;
            editando_caminho=false;salvando_como=false;
            Set_Status("Campo fechado.");return true;
        }
        if(desenhando&&shape_active){
            for(int i=0;i<IMG_W*IMG_H;i++)img[i]=shape_backup[i];
            shape_active=false;desenhando=false;
            Set_Status("Forma cancelada.");
        }
        return true;
    }

    if(MyApp.ActiveFocus==EditPath)return false;

    if(k>='1'&&k<='8'){espessura=k-'0';return true;}
    if(k=='z'||k=='Z'){Executar_Accao(AC_ZOOMMAIS);return true;}
    if(k=='h'||k=='H'){Sel_Tool(T_MAO);return true;}

    if(k==K_UP){Scroll_View(0,-PAN_STEP);return true;}
    if(k==K_DOWN){Scroll_View(0,PAN_STEP);return true;}
    if(k==K_LEFT){Scroll_View(-PAN_STEP,0);return true;}
    if(k==K_RIGHT){Scroll_View(PAN_STEP,0);return true;}

    switch(k){
        case 'b':case 'B':Sel_Tool(T_LAPIS);return true;
        case 'p':case 'P':Sel_Tool(T_PINCEL);return true;
        case 'e':case 'E':Sel_Tool(T_BORRACHA);return true;
        case 'l':case 'L':Sel_Tool(T_LINHA);return true;
        case 'r':case 'R':Sel_Tool(T_RET);return true;
        case 'f':case 'F':Sel_Tool(T_BALDE);return true;
        case 'g':case 'G':Sel_Tool(T_GOTAS);return true;
        case 'i':case 'I':Sel_Tool(T_ELIPSE);return true;
        case 't':case 'T':Trocar_Cores();return true;
        case '+':case '=':if(espessura<8)espessura++;return true;
        case '-':if(espessura>1)espessura--;return true;
        case K_DELETE:Limpar();return true;
        default:break;
    }
    return false;
}

/* ============================================================================
   [16] IPC E LAYOUT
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
        e->tem_evento_teclado=0;return k;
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

static void Criar_Layout(void){
    EditPath=GUI_CreateEdit(&MyApp,EC_X,EC_Y,EC_W,EC_H,"",NULL);
}

static void Posicionar_Campos(void){
    if(EditPath&&EditPath->KernelHandle)
        gui_set_prop((void*)EditPath->KernelHandle,PROP_VISIBLE,editando_caminho?1:0);
}

static bool No_Campo_Path(int rx,int ry){
    return EditPath && editando_caminho &&
           rx>=EditPath->Left && rx<EditPath->Left+EditPath->Width &&
           ry>=EditPath->Top  && ry<EditPath->Top+EditPath->Height;
}

/* ============================================================================
   [17] MAIN
============================================================================ */

int main(int argc,char* argv[]){
    bool primeiro=true,ultimo_foco=false;

    graphics_init_app(WIN_W,WIN_H);
    wm_init();
    my_app_slot=OS_IPC_RegisterApp(APP_TITLE,WIN_W,WIN_H);
    if(my_app_slot==-1)return -1;
    graphics_set_slot(my_app_slot);
    GUI_InitApplication(&MyApp,my_app_slot,APP_TITLE,WIN_W,WIN_H);
    if(MyApp.MainWindow)gui_set_prop(MyApp.MainWindow,PROP_COLOR,C_CINZA);

    Menu_Geometria();
    Criar_Layout();
    Montar_Toolbar();
    Recalcular_Canvas();
    Preencher(0xFFFFFF);

    if(argc>=2&&argv[1]&&argv[1][0]){
        GUI_Edit_SetText(EditPath,argv[1]);
        Abrir();
    }else Set_Status("Pronto. Escolha uma ferramenta e desenhe.");

    editando_caminho=false;salvando_como=false;
    MyApp.ActiveFocus=NULL;
    Posicionar_Campos();
    Renderizar();

    while(1){
        if(IPC_WINDOW_LIST[my_app_slot].is_active==0){Fechar_Software();break;}

        bool redraw=false;
        if(primeiro){primeiro=false;redraw=true;}

        bool focado=(IPC_CONTROL->active_focus_slot==my_app_slot);
        if(focado!=ultimo_foco){
            ultimo_foco=focado;
            if(MyApp.MainWindow)((TForm*)MyApp.MainWindow)->ActiveFocus=focado;
            if(!focado){
                Menu_Fechar();Motor_Cancelar();
                panning=false;ctrl_on=false;
                g_clique_nosso=false;g_press_ativa=false;
            }
            redraw=true;
        }

        /* hover do menu enquanto a pressao dura */
        if(g_menu_aberto>=0&&g_press_ativa){
            int h=Hit_MenuItem(g_mx,g_my);
            if(h!=g_menu_hover){g_menu_hover=h;redraw=true;}
        }

        /* teclado */
        if(focado){
            char key=Obter_Tecla();
            if(key!=0){
                unsigned char k=(unsigned char)key;
                if(g_menu_aberto>=0){
                    int n=g_menu_n[g_menu_aberto];
                    if(k==K_DOWN){
                        int i=g_menu_hover;
                        for(int t=0;t<n;t++){
                            i=(i+1)%n;
                            if(strcmp(g_menus[g_menu_aberto][i].texto,"-")!=0)break;
                        }
                        g_menu_hover=i;
                    }else if(k==K_UP){
                        int i=g_menu_hover<0?0:g_menu_hover;
                        for(int t=0;t<n;t++){
                            i=(i-1+n)%n;
                            if(strcmp(g_menus[g_menu_aberto][i].texto,"-")!=0)break;
                        }
                        g_menu_hover=i;
                    }else if(k==K_LEFT)Menu_Abrir((g_menu_aberto-1+N_MENUS)%N_MENUS);
                    else if(k==K_RIGHT)Menu_Abrir((g_menu_aberto+1)%N_MENUS);
                    else if(k==13||k==10){
                        if(g_menu_hover>=0){
                            int ac=g_menus[g_menu_aberto][g_menu_hover].accao;
                            Menu_Fechar();Executar_Accao(ac);
                        }
                    }else if(k==K_ESC)Menu_Fechar();
                }
                else Handle_Key(key);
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
            g_quiet=0;

            if(focado){
                int rx=IPC_WINDOW_LIST[my_app_slot].local_click_x;
                int ry=IPC_WINDOW_LIST[my_app_slot].local_click_y;
                g_ultimo_x=rx;g_ultimo_y=ry;g_mx=rx;g_my=ry;

                /* --- REENVIO: so arrastos legitimos --- */
                if(g_press_ativa){
                    if(panning){
                        view_x=pan_vx0-(rx-pan_ref_x)/zoom;
                        view_y=pan_vy0-(ry-pan_ref_y)/zoom;
                        Clamp_View();Recalcular_Canvas();
                        redraw=true;
                    }
                    else if(desenhando&&No_Canvas(rx,ry)){
                        int ix,iy;
                        Tela_Para_Img(rx,ry,&ix,&iy);
                        Canvas_Move(ix,iy);
                        Revelar_Ponto(ix,iy);
                        redraw=true;
                    }
                    else if(campo_down&&No_Campo_Path(rx,ry)){
                        events_process_mouse(rx,ry,1,0);
                        GUI_ProcessMouseClick(&MyApp,rx,ry);
                        redraw=true;
                    }
                    else if(No_Canvas(rx,ry)){
                        /* so move o cursor em cruz */
                        int ix,iy;
                        Tela_Para_Img(rx,ry,&ix,&iy);
                        last_x=ix;last_y=iy;
                        redraw=true;
                    }
                }
                /* --- PRIMEIRO clique desta pressao --- */
                else{
                    g_press_ativa=true;

                    /* 1: menu */
                    if(Menu_TratarClique(rx,ry)){
                        g_clique_nosso=true;g_mouse_hold=0;redraw=true;
                    }
                    else{
                        int tb=TB_Hit(rx,ry);
                        /* 2: toolbar */
                        if(tb>=0){
                            g_clique_nosso=true;
                            g_tb_press=tb;g_mouse_hold=4;
                            Executar_Accao(g_tb[tb].accao);
                            redraw=true;
                        }
                        /* 3: campo do caminho (SDK) */
                        else if(No_Campo_Path(rx,ry)){
                            g_clique_nosso=false;
                            campo_down=true;g_mouse_hold=0;
                            MyApp.ActiveFocus=EditPath;
                            g_focused_control=(void*)EditPath->KernelHandle;
                            events_process_mouse(rx,ry,1,0);
                            GUI_Edit_MousePos(EditPath,rx-EditPath->Left,false);
                            redraw=true;
                        }
                        else{
                            int t=Tool_Hit(rx,ry);
                            if(t>=0){
                                g_clique_nosso=true;g_mouse_hold=0;
                                Sel_Tool(t);redraw=true;
                            }
                            else{
                                int n=Esp_Hit(rx,ry);
                                if(n>0){
                                    g_clique_nosso=true;g_mouse_hold=0;
                                    espessura=n;redraw=true;
                                }
                                else{
                                    int p=Pal_Hit(rx,ry);
                                    if(p>=0){
                                        g_clique_nosso=true;g_mouse_hold=0;
                                        mouse_t mm;get_mouse(&mm);
                                        if(mm.buttons&2){
                                            cor_sec=pal[p];
                                            Set_Status("Cor secundaria.");
                                        }else{
                                            cor_pri=pal[p];
                                            Set_Status("Cor primaria.");
                                        }
                                        redraw=true;
                                    }
                                    else if(Amostra_Hit(rx,ry)){
                                        g_clique_nosso=true;g_mouse_hold=0;
                                        Trocar_Cores();redraw=true;
                                    }
                                    else if(No_Canvas(rx,ry)){
                                        g_clique_nosso=true;g_mouse_hold=0;
                                        int ix,iy;
                                        Tela_Para_Img(rx,ry,&ix,&iy);
                                        if(tool_pan){
                                            panning=true;
                                            pan_ref_x=rx;pan_ref_y=ry;
                                            pan_vx0=view_x;pan_vy0=view_y;
                                        }else{
                                            Canvas_Down(ix,iy,cor_pri);
                                        }
                                        MyApp.ActiveFocus=NULL;
                                        redraw=true;
                                    }
                                    else{
                                        g_clique_nosso=false;
                                        if(Motor_Recebe_Clique(rx,ry))redraw=true;
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }else{
            if(g_quiet<CLICK_QUIET)g_quiet++;
        }

        if(g_mouse_hold>0){
            g_mouse_hold--;
            if(g_mouse_hold==0){g_tb_press=-1;redraw=true;}
        }

        /* --------------------------------------------------------------
           RELEASE — fim da pressao
           
           [FIX 3] se o primeiro clique foi nosso, nada vai ao motor.
        -------------------------------------------------------------- */
        if(g_quiet>=CLICK_QUIET&&g_press_ativa){
            if(panning)panning=false;
            if(desenhando){
                int ix=last_x,iy=last_y;
                if(shape_active){ix=drag_x1;iy=drag_y1;}
                Canvas_Up(ix,iy);
            }

            if(!g_clique_nosso && g_menu_aberto<0 && g_bloq_frames<=0 &&
               !Area_Bloqueada(g_ultimo_x,g_ultimo_y)){
                events_process_mouse(g_ultimo_x,g_ultimo_y,0,0);
            }
            GUI_MouseRelease(&MyApp);

            g_press_ativa=false;
            campo_down=false;
            g_clique_nosso=false;
            redraw=true;
        }

        if(g_bloq_frames>0)g_bloq_frames--;

        if(redraw){
            Montar_Toolbar();
            Posicionar_Campos();
            Flush_Grafico();
        }
        sys_sleep(focado?16:32);
    }

    sys_exit();
    return 0;
}
