/* ============================================================================
   PLANILHA LBF v2.0 - Folha de calculo profissional do LBF-OS64
   
   ---------------------------------------------------------------------------
   NOVIDADES v2.0
   
   [1] MULTIPLAS FOLHAS. Quatro folhas independentes, cada uma com a sua
       grelha 26x60. Separadores no rodape, clique muda de folha.
       Referencias entre folhas: =Folha2!A1  =SOMA(Folha2!A1:A10)
   
   [2] GRAFICOS. A partir da seleccao, tres tipos: barras, linhas, circular.
       Desenhados numa janela propria com titulo, eixos e legenda.
       Detecta automaticamente se a primeira coluna e rotulos.
   
   [3] FORMATACAO CONDICIONAL. Seis tipos de regra por intervalo:
       maior que, menor que, igual a, entre, texto contem, duplicados.
       Cada regra tem cor de fundo e cor de texto proprias.
   
   ---------------------------------------------------------------------------
   MANTIDO DA v1.1
     Parser recursivo com 12 funcoes, intervalos, referencias absolutas,
     deteccao de ciclos, cache de avaliacao.
     Dois campos de entrada visiveis: Conteudo e Formula.
     g_press_ativa para ignorar os reenvios do Explorer.
     Reposicao dos controlos tapados pelo overlay.
     Formato .CSV proprio que guarda formulas E formatacao.
   
   ---------------------------------------------------------------------------
   REGRA DE OURO DO ROTEAMENTO
   
   g_press_ativa  true desde o primeiro clique ate ao release. Os reenvios
                  do Explorer sao ignorados para accoes.
   g_clique_nosso decidido no primeiro clique; o release consulta-o antes
                  de enviar qualquer evento ao motor.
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
   [1] CONFIGURACAO
============================================================================ */

#define APP_TITLE   "Planilha LBF v2.0"

#define WIN_W       960
#define WIN_H       740

#define N_COLS      26
#define N_ROWS      60
#define N_FOLHAS    4
#define CEL_CAP     96

/* --- layout vertical --- */
#define LY_MENU     28
#define MENU_H      20
#define LY_TOOLBAR  50
#define TOOLBAR_H   28
#define LY_INFO     80
#define INFO_H      22
#define LY_CONT     104
#define LY_FORM     130
#define CAMPO_H     24
#define LY_GRID     160
#define GRID_H      470
#define LY_ABAS     634
#define ABAS_H      24
#define LY_STATUS   662

#define MX          8

#define HDR_H       20
#define HDR_W       44
#define ROW_H       18
#define COL_W_DEF   78
#define SB_W        14

#define GX          MX
#define GY          LY_GRID
#define GW          (WIN_W - MX*2)
#define GH          GRID_H

#define CEL_X       (GX + HDR_W)
#define CEL_Y       (GY + HDR_H)
#define CEL_W       (GW - HDR_W - SB_W)
#define CEL_H       (GH - HDR_H - SB_W)

#define VIS_COLS_MAX 20
#define VIS_ROWS     (CEL_H / ROW_H)

#define REF_BOX_W   56
#define LBL_W       76
#define CAMPO_X     (MX + REF_BOX_W + 6 + LBL_W)
#define CAMPO_W     (WIN_W - CAMPO_X - MX)

#define N_MENUS     7
#define MENU_ITEM_H 22
#define MENU_W      220
#define MENU_TOGGLE_MS 220
#define MENU_BLOQ_FRAMES 14

#define K_UP        17
#define K_DOWN      18
#define K_LEFT      19
#define K_RIGHT     20
#define K_HOME      21
#define K_END       22
#define K_PGUP      23
#define K_PGDN      24
#define K_DELETE    127
#define K_ESC       27
#define K_F2        130
#define K_SHIFT_ON  28
#define K_SHIFT_OFF 29
#define K_CTRL_ON   30
#define K_CTRL_OFF  31

#define CLICK_QUIET 3
#define PATH_CAP    128

/* --- paleta --- */
#define C_CINZA     0xC0C0C0
#define C_CINZA_CL  0xDFDFDF
#define C_BRANCO    0xFFFFFF
#define C_PRETO     0x000000
#define C_SOMBRA    0x808080
#define C_SOMBRA_ES 0x404040
#define C_AZUL_SEL  0x000080
#define C_AZUL_CL   0xD0E0F8
#define C_TEXTO     0x000000
#define C_MUTED     0x606060
#define C_GRADE     0xC8C8C8
#define C_HDR       0xD8D8D8
#define C_HDR_SEL   0xA8C0E0
#define C_ERRO      0xC02020
#define C_NUM       0x000080
#define C_FORM      0x006000
#define C_ABA_ON    0xFFFFFF
#define C_ABA_OFF   0xB8B8B8

/* --- accoes --- */
#define AC_NOVO 1
#define AC_ABRIR 2
#define AC_SALVAR 3
#define AC_SALVARCOMO 4
#define AC_EXPORTAR 5
#define AC_FECHAR 6
#define AC_COPIAR 7
#define AC_RECORTAR 8
#define AC_COLAR 9
#define AC_LIMPAR 10
#define AC_TUDO 11
#define AC_NEGRITO 12
#define AC_ALINESQ 13
#define AC_ALINCENT 14
#define AC_ALINDIR 15
#define AC_DECMAIS 16
#define AC_DECMENOS 17
#define AC_ORDENAR_A 18
#define AC_ORDENAR_D 19
#define AC_INS_LINHA 20
#define AC_DEL_LINHA 21
#define AC_INS_COL 22
#define AC_DEL_COL 23
#define AC_RECALC 24
#define AC_PROPS 25
#define AC_SOBRE 26
#define AC_LARG_AUTO 27
/* graficos */
#define AC_GRAF_BARRAS 30
#define AC_GRAF_LINHAS 31
#define AC_GRAF_CIRC   32
#define AC_GRAF_FECHAR 33
/* condicional */
#define AC_FC_NOVA     40
#define AC_FC_LIMPAR   41
#define AC_FC_LISTAR   42
/* folhas */
#define AC_FOLHA_NOVA  50
#define AC_FOLHA_RENOME 51
#define AC_FOLHA_BASE  60

int my_app_slot=-1;
TGUIEnvironment MyApp;

static TGUIControl* EditConteudo=NULL;
static TGUIControl* EditFormula=NULL;
static TGUIControl* EditPath=NULL;
static TGUIControl* EditFC1=NULL;
static TGUIControl* EditFC2=NULL;
static TGUIControl* EditNome=NULL;

/* ============================================================================
   [2] TIPOS
============================================================================ */

#define CT_VAZIA  0
#define CT_NUM    1
#define CT_TEXTO  2
#define CT_FORM   3

typedef struct {
    char     raw[CEL_CAP];
    uint8_t  tipo;
    uint8_t  negrito;
    uint8_t  alin;
    int8_t   dec;
    double   valor;
    char     erro[12];
    uint8_t  calc_ok;
    uint8_t  visitando;
} Celula;

/* --- formatacao condicional --- */
#define FC_MAIOR   0
#define FC_MENOR   1
#define FC_IGUAL   2
#define FC_ENTRE   3
#define FC_CONTEM  4
#define FC_DUPLIC  5
#define FC_MAX     12

typedef struct {
    bool     activa;
    uint8_t  tipo;
    double   v1,v2;
    char     txt[32];
    uint32_t cor_fundo;
    uint32_t cor_texto;
    int      c0,r0,c1,r1;
    int      folha;
} RegraFC;

static RegraFC fc[FC_MAX];
static int fc_n=0;

/* --- grafico --- */
#define GR_NENHUM 0
#define GR_BARRAS 1
#define GR_LINHAS 2
#define GR_CIRC   3
#define GR_MAX_PTS 32

typedef struct {
    int  tipo;
    int  n;
    char rotulo[GR_MAX_PTS][24];
    double val[GR_MAX_PTS];
    char titulo[64];
} Grafico;

static Grafico graf={0};
static bool graf_visivel=false;

/* --- folhas --- */
typedef struct {
    char nome[20];
    Celula cel[N_ROWS][N_COLS];
    int  col_w[N_COLS];
    int  cur_c,cur_r;
    int  top_r,left_c;
    int  sel_c0,sel_r0,sel_c1,sel_r1;
    bool tem_sel;
} Folha;

static Folha folhas[N_FOLHAS];
static int folha_actual=0;
static int folhas_usadas=1;

/* ponteiros de conveniencia para a folha activa */
#define PLAN   (folhas[folha_actual].cel)
#define COLW   (folhas[folha_actual].col_w)
#define CUR_C  (folhas[folha_actual].cur_c)
#define CUR_R  (folhas[folha_actual].cur_r)
#define TOP_R  (folhas[folha_actual].top_r)
#define LEFT_C (folhas[folha_actual].left_c)
#define SEL_C0 (folhas[folha_actual].sel_c0)
#define SEL_R0 (folhas[folha_actual].sel_r0)
#define SEL_C1 (folhas[folha_actual].sel_c1)
#define SEL_R1 (folhas[folha_actual].sel_r1)
#define TEMSEL (folhas[folha_actual].tem_sel)

static int vis_cols=0;
static bool modificado=false;
static char caminho_atual[PATH_CAP]="";
static char status_msg[96]="Pronto.";

static bool ctrl_on=false, shift_on=false;
static int  campo_activo=0;   /* 0 nada,1 conteudo,2 formula,3 path,4 fc1,5 fc2,6 nome */
static bool salvando_como=false;

static int  clip_nc=0, clip_nr=0;
static Celula clip_cel[64][16];

static int total_formulas=0, total_erros=0;
static double soma_seleccao=0.0;
static int conta_seleccao=0;

/* rato */
static int g_mx=0,g_my=0;
static int g_ultimo_x=0,g_ultimo_y=0;
static int g_quiet=CLICK_QUIET;
static int  g_hold=0;
static int  g_tb_press=-1;
static bool arrastando_sel=false;
static bool arrastando_sb=false;
static int  sb_offset=0;
static int  arrastando_col=-1;
static int  col_arrasto_x0=0,col_arrasto_w0=0;
static bool campo_down=false;
static bool g_press_ativa=false;
static bool g_clique_nosso=false;

static int sbv_x=0,sbv_y=0,sbv_h=0,thv_y=0,thv_h=0;
static int sbh_x=0,sbh_y=0,sbh_w=0,thh_x=0,thh_w=0;
static bool sbv_on=false,sbh_on=false;

/* menus */
typedef struct { const char* texto; int accao; } ItemMenu;
static const char* menu_tit[N_MENUS]={"File","Edit","Format","Data","Insert","Chart","Help"};
static int menu_x[N_MENUS],menu_w[N_MENUS];
static int menu_aberto=-1,menu_hover=-1;
static uint64_t menu_ms=0;

static const ItemMenu m_file[]={
    {"Novo",AC_NOVO},{"Abrir...",AC_ABRIR},{"Salvar",AC_SALVAR},
    {"Salvar como...",AC_SALVARCOMO},{"Exportar CSV puro",AC_EXPORTAR},
    {"-",0},{"Propriedades",AC_PROPS},{"-",0},{"Fechar",AC_FECHAR}
};
static const ItemMenu m_edit[]={
    {"Copiar",AC_COPIAR},{"Recortar",AC_RECORTAR},{"Colar",AC_COLAR},
    {"-",0},{"Limpar conteudo",AC_LIMPAR},{"Seleccionar tudo",AC_TUDO}
};
static const ItemMenu m_format[]={
    {"Negrito",AC_NEGRITO},{"-",0},
    {"Alinhar esquerda",AC_ALINESQ},{"Centrar",AC_ALINCENT},
    {"Alinhar direita",AC_ALINDIR},{"-",0},
    {"Mais decimais",AC_DECMAIS},{"Menos decimais",AC_DECMENOS},
    {"-",0},{"Condicional: nova regra",AC_FC_NOVA},
    {"Condicional: limpar",AC_FC_LIMPAR},
    {"Condicional: listar",AC_FC_LISTAR},
    {"-",0},{"Largura automatica",AC_LARG_AUTO}
};
static const ItemMenu m_data[]={
    {"Ordenar crescente",AC_ORDENAR_A},{"Ordenar decrescente",AC_ORDENAR_D},
    {"-",0},{"Recalcular tudo",AC_RECALC}
};
static const ItemMenu m_insert[]={
    {"Inserir linha",AC_INS_LINHA},{"Remover linha",AC_DEL_LINHA},
    {"-",0},{"Inserir coluna",AC_INS_COL},{"Remover coluna",AC_DEL_COL},
    {"-",0},{"Nova folha",AC_FOLHA_NOVA},{"Renomear folha",AC_FOLHA_RENOME}
};
static const ItemMenu m_chart[]={
    {"Grafico de barras",AC_GRAF_BARRAS},
    {"Grafico de linhas",AC_GRAF_LINHAS},
    {"Grafico circular",AC_GRAF_CIRC},
    {"-",0},{"Fechar grafico",AC_GRAF_FECHAR}
};
static const ItemMenu m_help[]={{"Sobre a Planilha",AC_SOBRE}};

static const ItemMenu* menus[N_MENUS]={m_file,m_edit,m_format,m_data,m_insert,m_chart,m_help};
static const int menu_n[N_MENUS]={9,6,14,4,8,5,1};

static int bloq_frames=0,bloq_x=0,bloq_y=0,bloq_w=0,bloq_h=0;

typedef struct { int x,y,w,h; int accao; const char* rot; } TbBtn;
#define TB_MAX 16
static TbBtn tb[TB_MAX];
static int tb_n=0;

/* dialogos */
#define DLG_NENHUM 0
#define DLG_PROPS 1
#define DLG_SOBRE 2
#define DLG_FC 3
#define DLG_FCLISTA 4
#define DLG_NOME 5
static int dialogo=DLG_NENHUM;
static int fc_tipo_sel=0;
static int fc_cor_sel=0;

static const uint32_t fc_paleta[6]={
    0xFFD0D0, 0xD0FFD0, 0xD0D0FF, 0xFFFFD0, 0xFFD0FF, 0xD0FFFF
};
static const uint32_t fc_texto[6]={
    0x800000, 0x006000, 0x000080, 0x606000, 0x600060, 0x006060
};

/* ============================================================================
   [3] PROTOTIPOS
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
static void TextoBold(int x,int y,const char* s,uint32_t c);
static int  TextoW(const char* s);

static void Flush_Grafico(void);
static void Renderizar(void);
static void Executar_Accao(int ac);

static void Cel_Limpar(int c,int r);
static void Cel_Definir(int c,int r,const char* raw);
static void Recalcular_Tudo(void);
static double Avaliar(int f,int c,int r);
static void Formatar_Valor(char* out,size_t n,double v,int dec);
static void Cel_Texto_Visivel(int c,int r,char* out,size_t n);
static void Ref_Nome(int c,int r,char* out,size_t n);
static bool Ref_Parse(const char* s,int* c,int* r);
static int  Folha_Por_Nome(const char* s,int n);

static void Clamp_Scroll(void);
static void Scroll_Para_Cursor(void);
static int  Col_X(int c);
static void Calc_Visiveis(void);
static void Sel_Normalizar(void);
static void Actualizar_Resumo(void);
static void Sincronizar_Campos(void);
static void Init_Folha(int f);
static void Mudar_Folha(int f);

static void Menu_Geometria(void);
static void Menu_Rect(int mi,int*x,int*y,int*w,int*h);
static void Menu_Fechar(void);
static bool Menu_TratarClique(int rx,int ry);
static int  Hit_MenuItem(int mx,int my);
static void Motor_Cancelar(void);
static bool Area_Bloqueada(int mx,int my);

static void Montar_Toolbar(void);
static void Desenhar_MenuBar(void);
static void Desenhar_Toolbar(void);
static void Desenhar_Info(void);
static void Desenhar_Campos(void);
static void Desenhar_Grid(void);
static void Desenhar_Abas(void);
static void Desenhar_Status(void);
static void Desenhar_MenuAberto(void);
static void Desenhar_Dialogo(void);
static void Desenhar_Grafico(void);
static void Repor_Campos(void);

static void Novo(void);
static void Abrir(void);
static void Salvar(void);
static void Exportar_CSV(void);
static void Copiar(void);
static void Recortar(void);
static void Colar(void);
static void Limpar_Sel(void);
static void Selecionar_Tudo(void);
static void Ordenar(bool crescente);
static void Inserir_Linha(void);
static void Remover_Linha(void);
static void Inserir_Coluna(void);
static void Remover_Coluna(void);
static void Largura_Auto(void);
static void Comecar_Edicao(int qual);
static void Confirmar_Edicao(void);
static void Cancelar_Edicao(void);
static void Aplicar_Formato(int ac);
static void Abrir_Campo_Path(bool salvar);

static void FC_Abrir(void);
static void FC_Confirmar(void);
static void FC_Limpar(void);
static bool FC_Cores(int f,int c,int r,uint32_t* fg,uint32_t* bg);
static void Grafico_Criar(int tipo);
static void Grafico_Fechar(void);
static uint32_t Mix_claro(uint32_t c);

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
    char b[16];int k=0;
    unsigned int u;bool neg=false;
    if(v<0){neg=true;u=(unsigned int)(-v);}else u=(unsigned int)v;
    if(u==0)b[k++]='0';
    else{
        char t[16];int j=0;
        while(u>0&&j<15){t[j++]=(char)('0'+(u%10));u/=10;}
        if(neg)b[k++]='-';
        while(j>0&&k<15)b[k++]=t[--j];
    }
    b[k]='\0';s_cat(o,n,b);
}
static void Set_Status(const char* m){ s_copy(status_msg,sizeof(status_msg),m); }
static uint64_t agora_ms(void){ return get_system_ticks(); }
static const char* edit_text(TGUIControl* e){
    const char* t=e?GUI_Edit_GetText(e):NULL;return t?t:"";
}

static void Ret(int x,int y,int w,int h,uint32_t c){if(w>0&&h>0)sys_draw_rect(x,y,w,h,c);}
static void Moldura95(int x,int y,int w,int h,bool af){
    uint32_t cl=af?C_SOMBRA:C_BRANCO,es=af?C_BRANCO:C_SOMBRA;
    Ret(x,y,w,1,cl);Ret(x,y,1,h,cl);
    Ret(x,y+h-1,w,1,es);Ret(x+w-1,y,1,h,es);
    Ret(x+1,y+1,w-2,1,af?C_SOMBRA_ES:C_CINZA_CL);
    Ret(x+1,y+1,1,h-2,af?C_SOMBRA_ES:C_CINZA_CL);
}
static void Texto(int x,int y,const char* s,uint32_t c){if(s)sys_draw_string(x,y,(char*)s,c,1);}
static void TextoBold(int x,int y,const char* s,uint32_t c){
    if(!s)return;
    sys_draw_string(x,y,(char*)s,c,1);
    sys_draw_string(x+1,y,(char*)s,c,1);
}
static int TextoW(const char* s){return (int)strlen(s)*8;}

static double fabs_d(double v){return v<0?-v:v;}

static double pow_d(double b,double e){
    if(e==0)return 1.0;
    int neg=(e<0);
    int n=(int)(neg?-e:e);
    double r=1.0;
    for(int i=0;i<n&&i<64;i++)r*=b;
    if(neg&&r!=0)r=1.0/r;
    double frac=(neg?-e:e)-n;
    if(frac>0.0001&&b>0){
        double x=(b-1)/(b+1),x2=x*x,ln=0,t=x;
        for(int k=0;k<15;k++){ln+=t/(2*k+1);t*=x2;}
        ln*=2;
        double z=frac*ln,ex=1,term=1;
        for(int k=1;k<20;k++){term*=z/k;ex+=term;}
        r*=ex;
    }
    return r;
}
static double sqrt_d(double v){
    if(v<=0)return 0;
    double x=v;
    for(int i=0;i<24;i++)x=0.5*(x+v/x);
    return x;
}

static bool tem_ci(const char* hay,const char* ne){
    if(!hay||!ne||!ne[0])return false;
    int lh=(int)strlen(hay),ln=(int)strlen(ne);
    if(ln>lh)return false;
    for(int i=0;i<=lh-ln;i++){
        bool ok=true;
        for(int j=0;j<ln;j++){
            char a=hay[i+j],b=ne[j];
            if(a>='a'&&a<='z')a-=32;
            if(b>='a'&&b<='z')b-=32;
            if(a!=b){ok=false;break;}
        }
        if(ok)return true;
    }
    return false;
}

/* ============================================================================
   [5] REFERENCIAS
============================================================================ */

static void Ref_Nome(int c,int r,char* out,size_t n){
    out[0]='\0';
    if(c<0||c>=N_COLS||r<0||r>=N_ROWS)return;
    char l[3];l[0]=(char)('A'+c);l[1]='\0';
    s_copy(out,n,l);
    num_cat(out,n,r+1);
}

static bool Ref_Parse(const char* s,int* c,int* r){
    int i=0;
    if(s[i]=='$')i++;
    char ch=s[i];
    if(ch>='a'&&ch<='z')ch-=32;
    if(ch<'A'||ch>'Z')return false;
    int cc=ch-'A';
    i++;
    if(s[i]=='$')i++;
    if(s[i]<'0'||s[i]>'9')return false;
    int rr=0;
    while(s[i]>='0'&&s[i]<='9'){rr=rr*10+(s[i]-'0');i++;}
    rr--;
    if(cc<0||cc>=N_COLS||rr<0||rr>=N_ROWS)return false;
    *c=cc;*r=rr;
    return true;
}

static int Folha_Por_Nome(const char* s,int n){
    char tmp[24];
    if(n>23)n=23;
    for(int i=0;i<n;i++)tmp[i]=s[i];
    tmp[n]='\0';
    for(int f=0;f<folhas_usadas;f++)
        if(strcmp(tmp,folhas[f].nome)==0)return f;
    return -1;
}

/* ============================================================================
   [6] PARSER
============================================================================ */

typedef struct {
    const char* p;
    bool erro;
    char msg[12];
    int  folha_ctx;
} Parser;

static double P_Expr(Parser* ps);

static void P_Erro(Parser* ps,const char* m){
    if(!ps->erro){ps->erro=true;s_copy(ps->msg,sizeof(ps->msg),m);}
}
static void P_Espacos(Parser* ps){
    while(*ps->p==' '||*ps->p=='\t')ps->p++;
}

static int P_Ident(Parser* ps,char* out,int cap){
    int n=0;
    P_Espacos(ps);
    if(*ps->p=='$'&&n<cap-1)out[n++]=*ps->p++;
    while((*ps->p>='A'&&*ps->p<='Z')||(*ps->p>='a'&&*ps->p<='z')||
          (*ps->p>='_')){
        if(n<cap-1)out[n++]=*ps->p;
        ps->p++;
    }
    if(*ps->p=='$'&&n<cap-1)out[n++]=*ps->p++;
    while(*ps->p>='0'&&*ps->p<='9'){
        if(n<cap-1)out[n++]=*ps->p;
        ps->p++;
    }
    out[n]='\0';
    return n;
}

static double P_Numero(Parser* ps){
    P_Espacos(ps);
    double v=0;
    bool algum=false;
    while(*ps->p>='0'&&*ps->p<='9'){v=v*10+(*ps->p-'0');ps->p++;algum=true;}
    if(*ps->p=='.'){
        ps->p++;
        double f=0.1;
        while(*ps->p>='0'&&*ps->p<='9'){v+=f*(*ps->p-'0');f*=0.1;ps->p++;algum=true;}
    }
    if(!algum)P_Erro(ps,"#NUM!");
    return v;
}

typedef struct { double soma,min,max; int conta,n; } Agreg;

static void Agreg_Add(Agreg* a,double v){
    if(a->n==0){a->min=v;a->max=v;}
    else{if(v<a->min)a->min=v;if(v>a->max)a->max=v;}
    a->soma+=v;a->conta++;a->n++;
}

/* aceita Folha2!A1 ou A1, com intervalo opcional */
static bool P_Range(Parser* ps,Agreg* ag){
    const char* save=ps->p;
    char id[32];
    P_Ident(ps,id,sizeof(id));
    int fl=ps->folha_ctx;
    int c,r;

    P_Espacos(ps);
    if(*ps->p=='!'){
        /* id era o nome da folha */
        fl=Folha_Por_Nome(id,(int)strlen(id));
        if(fl<0){ps->p=save;return false;}
        ps->p++;
        char id2[32];
        P_Ident(ps,id2,sizeof(id2));
        if(!Ref_Parse(id2,&c,&r)){ps->p=save;return false;}
    }else{
        if(!Ref_Parse(id,&c,&r)){ps->p=save;return false;}
    }

    ag->soma=0;ag->conta=0;ag->n=0;ag->min=0;ag->max=0;
    P_Espacos(ps);
    if(*ps->p==':'){
        ps->p++;
        char id3[32];
        P_Ident(ps,id3,sizeof(id3));
        int c2,r2;
        /* pode ter prefixo de folha tambem */
        P_Espacos(ps);
        if(*ps->p=='!'){
            ps->p++;
            char id4[32];
            P_Ident(ps,id4,sizeof(id4));
            if(!Ref_Parse(id4,&c2,&r2)){P_Erro(ps,"#REF!");return true;}
        }else{
            if(!Ref_Parse(id3,&c2,&r2)){P_Erro(ps,"#REF!");return true;}
        }
        int c0=c<c2?c:c2,c1=c>c2?c:c2;
        int r0=r<r2?r:r2,r1=r>r2?r:r2;
        for(int rr=r0;rr<=r1;rr++)
            for(int cc=c0;cc<=c1;cc++){
                Celula* ce=&folhas[fl].cel[rr][cc];
                if(ce->tipo==CT_VAZIA||ce->tipo==CT_TEXTO)continue;
                double v=Avaliar(fl,cc,rr);
                if(ce->erro[0]){P_Erro(ps,ce->erro);continue;}
                Agreg_Add(ag,v);
            }
    }else{
        Celula* ce=&folhas[fl].cel[r][c];
        if(ce->tipo!=CT_VAZIA&&ce->tipo!=CT_TEXTO){
            double v=Avaliar(fl,c,r);
            if(ce->erro[0])P_Erro(ps,ce->erro);
            else Agreg_Add(ag,v);
        }
    }
    return true;
}

static double P_Funcao(Parser* ps,const char* nome){
    P_Espacos(ps);
    if(*ps->p!='('){P_Erro(ps,"#SINT!");return 0;}
    ps->p++;

    Agreg ag={0,0,0,0,0};
    double primeiro=0,segundo=0,terceiro=0;
    int nargs=0;

    while(1){
        P_Espacos(ps);
        if(*ps->p==')'){ps->p++;break;}
        if(*ps->p=='\0'){P_Erro(ps,"#SINT!");break;}

        Agreg local={0,0,0,0,0};
        double v;
        if(P_Range(ps,&local)){
            ag.soma+=local.soma;
            if(ag.n==0){ag.min=local.min;ag.max=local.max;}
            else if(local.n>0){
                if(local.min<ag.min)ag.min=local.min;
                if(local.max>ag.max)ag.max=local.max;
            }
            ag.conta+=local.conta;
            ag.n+=local.n;
            v=local.n>0?local.soma:0;
        }else{
            v=P_Expr(ps);
            Agreg_Add(&ag,v);
        }
        if(nargs==0)primeiro=v;
        if(nargs==1)segundo=v;
        if(nargs==2)terceiro=v;
        nargs++;

        P_Espacos(ps);
        if(*ps->p==','||*ps->p==';'){ps->p++;continue;}
        if(*ps->p==')'){ps->p++;break;}
        P_Erro(ps,"#SINT!");break;
    }

    if(!strcmp(nome,"SOMA")||!strcmp(nome,"SUM"))return ag.soma;
    if(!strcmp(nome,"MEDIA")||!strcmp(nome,"AVERAGE"))
        return ag.n>0?ag.soma/ag.n:0;
    if(!strcmp(nome,"MIN"))return ag.n>0?ag.min:0;
    if(!strcmp(nome,"MAX"))return ag.n>0?ag.max:0;
    if(!strcmp(nome,"CONT")||!strcmp(nome,"COUNT"))return (double)ag.conta;
    if(!strcmp(nome,"ABS"))return fabs_d(primeiro);
    if(!strcmp(nome,"RAIZ")||!strcmp(nome,"SQRT")){
        if(primeiro<0){P_Erro(ps,"#NUM!");return 0;}
        return sqrt_d(primeiro);
    }
    if(!strcmp(nome,"POT")||!strcmp(nome,"POWER"))
        return pow_d(primeiro,nargs>1?segundo:2);
    if(!strcmp(nome,"ARRED")||!strcmp(nome,"ROUND")){
        int d=(int)(nargs>1?segundo:0);
        double f=pow_d(10,d);
        double x=primeiro*f;
        double fl=(double)(long long)x;
        if(x-fl>=0.5)fl+=1;
        return f!=0?fl/f:fl;
    }
    if(!strcmp(nome,"SE")||!strcmp(nome,"IF"))
        return primeiro!=0?segundo:terceiro;
    if(!strcmp(nome,"INT"))return (double)(long long)primeiro;
    if(!strcmp(nome,"NEG"))return -primeiro;

    P_Erro(ps,"#FUNC!");
    return 0;
}

static double P_Atomo(Parser* ps){
    P_Espacos(ps);
    if(ps->erro)return 0;

    if(*ps->p=='-'){ps->p++;return -P_Atomo(ps);}
    if(*ps->p=='+'){ps->p++;return P_Atomo(ps);}

    if(*ps->p=='('){
        ps->p++;
        double v=P_Expr(ps);
        P_Espacos(ps);
        if(*ps->p==')')ps->p++;
        else P_Erro(ps,"#SINT!");
        return v;
    }

    if((*ps->p>='0'&&*ps->p<='9')||*ps->p=='.')return P_Numero(ps);

    const char* save=ps->p;
    char id[32];
    P_Ident(ps,id,sizeof(id));
    if(id[0]=='\0'){P_Erro(ps,"#SINT!");return 0;}

    P_Espacos(ps);
    if(*ps->p=='('){
        char up[32];int i;
        for(i=0;id[i]&&i<31;i++){
            char ch=id[i];
            if(ch>='a'&&ch<='z')ch-=32;
            up[i]=ch;
        }
        up[i]='\0';
        return P_Funcao(ps,up);
    }

    ps->p=save;
    Agreg ag={0,0,0,0,0};
    if(P_Range(ps,&ag))return ag.soma;

    P_Erro(ps,"#REF!");
    return 0;
}

static double P_Fator(Parser* ps){
    double v=P_Atomo(ps);
    P_Espacos(ps);
    if(*ps->p=='^'){ps->p++;return pow_d(v,P_Fator(ps));}
    return v;
}

static double P_Termo(Parser* ps){
    double v=P_Fator(ps);
    while(!ps->erro){
        P_Espacos(ps);
        char op=*ps->p;
        if(op!='*'&&op!='/'&&op!='%')break;
        ps->p++;
        double d=P_Fator(ps);
        if(op=='*')v*=d;
        else if(op=='/'){
            if(d==0){P_Erro(ps,"#DIV/0!");return 0;}
            v/=d;
        }else{
            if(d==0){P_Erro(ps,"#DIV/0!");return 0;}
            long long a=(long long)v,b=(long long)d;
            v=(double)(b!=0?a%b:0);
        }
    }
    return v;
}

static double P_Expr(Parser* ps){
    double v=P_Termo(ps);
    while(!ps->erro){
        P_Espacos(ps);
        char op=*ps->p;
        if(op!='+'&&op!='-')break;
        ps->p++;
        double d=P_Termo(ps);
        if(op=='+')v+=d;else v-=d;
    }
    return v;
}

/* ============================================================================
   [7] AVALIACAO
============================================================================ */

static double Avaliar(int f,int c,int r){
    if(f<0||f>=N_FOLHAS)return 0;
    if(c<0||c>=N_COLS||r<0||r>=N_ROWS)return 0;
    Celula* ce=&folhas[f].cel[r][c];

    if(ce->tipo==CT_VAZIA||ce->tipo==CT_TEXTO)return 0;
    if(ce->tipo==CT_NUM)return ce->valor;

    if(ce->visitando){
        s_copy(ce->erro,sizeof(ce->erro),"#CIRC!");
        ce->calc_ok=1;
        return 0;
    }
    if(ce->calc_ok)return ce->valor;

    ce->visitando=1;
    ce->erro[0]='\0';

    Parser ps;
    ps.p=ce->raw+1;
    ps.erro=false;
    ps.msg[0]='\0';
    ps.folha_ctx=f;

    double v=P_Expr(&ps);
    if(ps.erro){s_copy(ce->erro,sizeof(ce->erro),ps.msg);v=0;}
    ce->valor=v;
    ce->calc_ok=1;
    ce->visitando=0;
    return v;
}

static void Recalcular_Tudo(void){
    total_formulas=0;total_erros=0;
    for(int f=0;f<folhas_usadas;f++)
        for(int r=0;r<N_ROWS;r++)
            for(int c=0;c<N_COLS;c++){
                Celula* ce=&folhas[f].cel[r][c];
                ce->calc_ok=0;ce->visitando=0;ce->erro[0]='\0';
                if(ce->tipo==CT_FORM)total_formulas++;
            }
    for(int f=0;f<folhas_usadas;f++)
        for(int r=0;r<N_ROWS;r++)
            for(int c=0;c<N_COLS;c++)
                if(folhas[f].cel[r][c].tipo==CT_FORM){
                    Avaliar(f,c,r);
                    if(folhas[f].cel[r][c].erro[0])total_erros++;
                }
    Actualizar_Resumo();
}

/* ============================================================================
   [8] CELULAS
============================================================================ */

static void Cel_Limpar(int c,int r){
    if(c<0||c>=N_COLS||r<0||r>=N_ROWS)return;
    Celula* ce=&PLAN[r][c];
    ce->raw[0]='\0';
    ce->tipo=CT_VAZIA;
    ce->valor=0;
    ce->erro[0]='\0';
    ce->calc_ok=0;
    ce->visitando=0;
}

static bool Eh_Numero(const char* s){
    if(!s||!s[0])return false;
    int i=0;
    if(s[i]=='-'||s[i]=='+')i++;
    bool dig=false,ponto=false;
    while(s[i]){
        if(s[i]>='0'&&s[i]<='9')dig=true;
        else if(s[i]=='.'&&!ponto)ponto=true;
        else return false;
        i++;
    }
    return dig;
}

static double Str_Para_Num(const char* s){
    double v=0,f=0.1;
    int i=0;bool neg=false;
    if(s[i]=='-'){neg=true;i++;}
    else if(s[i]=='+')i++;
    while(s[i]>='0'&&s[i]<='9'){v=v*10+(s[i]-'0');i++;}
    if(s[i]=='.'){
        i++;
        while(s[i]>='0'&&s[i]<='9'){v+=f*(s[i]-'0');f*=0.1;i++;}
    }
    return neg?-v:v;
}

static void Cel_Definir(int c,int r,const char* raw){
    if(c<0||c>=N_COLS||r<0||r>=N_ROWS)return;
    Celula* ce=&PLAN[r][c];
    s_copy(ce->raw,CEL_CAP,raw?raw:"");
    ce->erro[0]='\0';
    ce->calc_ok=0;
    ce->visitando=0;

    if(!ce->raw[0]){ce->tipo=CT_VAZIA;ce->valor=0;return;}
    if(ce->raw[0]=='='){ce->tipo=CT_FORM;ce->valor=0;return;}
    if(Eh_Numero(ce->raw)){ce->tipo=CT_NUM;ce->valor=Str_Para_Num(ce->raw);return;}
    ce->tipo=CT_TEXTO;ce->valor=0;
}

static void Formatar_Valor(char* out,size_t n,double v,int dec){
    out[0]='\0';
    if(dec<0){
        double av=fabs_d(v);
        if(av>=1000000)dec=0;
        else if(av>=1000)dec=1;
        else if(av>=1)dec=2;
        else dec=4;
    }
    if(dec>6)dec=6;

    double f=pow_d(10,dec);
    double x=v*f;
    long long inteiro;
    if(x>=0){
        double fl=(double)(long long)x;
        inteiro=(long long)((x-fl>=0.5)?fl+1:fl);
    }else{
        double ax=-x;
        double fl=(double)(long long)ax;
        inteiro=-(long long)((ax-fl>=0.5)?fl+1:fl);
    }

    bool neg=(inteiro<0);
    unsigned long long u=neg?(unsigned long long)(-inteiro):(unsigned long long)inteiro;

    char digs[32];int nd=0;
    if(u==0)digs[nd++]='0';
    while(u>0&&nd<30){digs[nd++]=(char)('0'+(u%10));u/=10;}

    char buf[48];int k=0;
    if(neg)buf[k++]='-';
    if(dec==0){
        for(int i=nd-1;i>=0;i--)buf[k++]=digs[i];
    }else{
        while(nd<=dec)digs[nd++]='0';
        for(int i=nd-1;i>=dec;i--)buf[k++]=digs[i];
        buf[k++]='.';
        for(int i=dec-1;i>=0;i--)buf[k++]=digs[i];
    }
    buf[k]='\0';
    s_copy(out,n,buf);
}

static void Cel_Texto_Visivel(int c,int r,char* out,size_t n){
    out[0]='\0';
    if(c<0||c>=N_COLS||r<0||r>=N_ROWS)return;
    Celula* ce=&PLAN[r][c];
    if(ce->tipo==CT_VAZIA)return;
    if(ce->tipo==CT_TEXTO){s_copy(out,n,ce->raw);return;}
    if(ce->erro[0]){s_copy(out,n,ce->erro);return;}
    Formatar_Valor(out,n,ce->valor,ce->dec);
}

/* ============================================================================
   [8b] FORMATACAO CONDICIONAL
============================================================================ */

static bool FC_Cores(int f,int c,int r,uint32_t* fg,uint32_t* bg){
    Celula* ce=&folhas[f].cel[r][c];
    if(ce->tipo==CT_VAZIA)return false;

    for(int i=0;i<fc_n;i++){
        RegraFC* g=&fc[i];
        if(!g->activa)continue;
        if(g->folha!=f)continue;
        if(c<g->c0||c>g->c1||r<g->r0||r>g->r1)continue;

        bool casa=false;
        double v=ce->valor;
        bool numerico=(ce->tipo==CT_NUM||ce->tipo==CT_FORM);

        switch(g->tipo){
            case FC_MAIOR: casa=numerico&&v>g->v1; break;
            case FC_MENOR: casa=numerico&&v<g->v1; break;
            case FC_IGUAL:
                if(numerico)casa=(fabs_d(v-g->v1)<0.000001);
                else casa=tem_ci(ce->raw,g->txt);
                break;
            case FC_ENTRE: casa=numerico&&v>=g->v1&&v<=g->v2; break;
            case FC_CONTEM: casa=tem_ci(ce->raw,g->txt); break;
            case FC_DUPLIC:{
                if(ce->tipo==CT_TEXTO){
                    int cnt=0;
                    for(int rr=g->r0;rr<=g->r1;rr++)
                        for(int cc=g->c0;cc<=g->c1;cc++){
                            Celula* o=&folhas[f].cel[rr][cc];
                            if(o->tipo==CT_TEXTO&&strcmp(o->raw,ce->raw)==0)cnt++;
                        }
                    casa=(cnt>1);
                }else if(numerico){
                    int cnt=0;
                    for(int rr=g->r0;rr<=g->r1;rr++)
                        for(int cc=g->c0;cc<=g->c1;cc++){
                            Celula* o=&folhas[f].cel[rr][cc];
                            if((o->tipo==CT_NUM||o->tipo==CT_FORM)&&
                               fabs_d(o->valor-v)<0.000001)cnt++;
                        }
                    casa=(cnt>1);
                }
                break;}
        }
        if(casa){
            if(bg)*bg=g->cor_fundo;
            if(fg)*fg=g->cor_texto;
            return true;
        }
    }
    return false;
}

static void FC_Limpar(void){
    for(int i=0;i<FC_MAX;i++)fc[i].activa=false;
    fc_n=0;
    modificado=true;
    Set_Status("Regras condicionais removidas.");
}

static void FC_Confirmar(void){
    if(fc_n>=FC_MAX){Set_Status("Limite de 12 regras atingido.");return;}
    Sel_Normalizar();

    RegraFC* g=&fc[fc_n];
    g->activa=true;
    g->tipo=(uint8_t)fc_tipo_sel;
    g->v1=Str_Para_Num(edit_text(EditFC1));
    g->v2=Str_Para_Num(edit_text(EditFC2));
    s_copy(g->txt,sizeof(g->txt),edit_text(EditFC1));
    g->cor_fundo=fc_paleta[fc_cor_sel];
    g->cor_texto=fc_texto[fc_cor_sel];
    g->c0=SEL_C0;g->c1=SEL_C1;
    g->r0=SEL_R0;g->r1=SEL_R1;
    g->folha=folha_actual;
    fc_n++;

    modificado=true;
    dialogo=DLG_NENHUM;
    campo_activo=0;
    MyApp.ActiveFocus=NULL;
    Sincronizar_Campos();
    Set_Status("Regra condicional adicionada.");
}

/* ============================================================================
   [9] GEOMETRIA
============================================================================ */

static void Calc_Visiveis(void){
    int acc=0,n=0;
    for(int c=LEFT_C;c<N_COLS;c++){
        if(acc+COLW[c]>CEL_W)break;
        acc+=COLW[c];n++;
        if(n>=VIS_COLS_MAX)break;
    }
    if(n<1)n=1;
    vis_cols=n;
}

static int Col_X(int c){
    int x=CEL_X;
    for(int k=LEFT_C;k<c&&k<N_COLS;k++)x+=COLW[k];
    return x;
}

static void Clamp_Scroll(void){
    int maxr=N_ROWS-VIS_ROWS;
    if(maxr<0)maxr=0;
    if(TOP_R>maxr)TOP_R=maxr;
    if(TOP_R<0)TOP_R=0;
    Calc_Visiveis();
    int maxc=N_COLS-vis_cols;
    if(maxc<0)maxc=0;
    if(LEFT_C>maxc)LEFT_C=maxc;
    if(LEFT_C<0)LEFT_C=0;
    Calc_Visiveis();
}

static void Scroll_Para_Cursor(void){
    if(CUR_R<TOP_R)TOP_R=CUR_R;
    if(CUR_R>=TOP_R+VIS_ROWS)TOP_R=CUR_R-VIS_ROWS+1;
    if(CUR_C<LEFT_C)LEFT_C=CUR_C;
    Calc_Visiveis();
    if(CUR_C>=LEFT_C+vis_cols)LEFT_C=CUR_C-vis_cols+1;
    Clamp_Scroll();
}

static void Sel_Normalizar(void){
    if(!TEMSEL){SEL_C0=SEL_C1=CUR_C;SEL_R0=SEL_R1=CUR_R;return;}
    if(SEL_C0>SEL_C1){int t=SEL_C0;SEL_C0=SEL_C1;SEL_C1=t;}
    if(SEL_R0>SEL_R1){int t=SEL_R0;SEL_R0=SEL_R1;SEL_R1=t;}
}

static bool Na_Sel(int c,int r){
    if(!TEMSEL)return (c==CUR_C&&r==CUR_R);
    int c0=SEL_C0<SEL_C1?SEL_C0:SEL_C1;
    int c1=SEL_C0>SEL_C1?SEL_C0:SEL_C1;
    int r0=SEL_R0<SEL_R1?SEL_R0:SEL_R1;
    int r1=SEL_R0>SEL_R1?SEL_R0:SEL_R1;
    return c>=c0&&c<=c1&&r>=r0&&r<=r1;
}

static void Actualizar_Resumo(void){
    soma_seleccao=0;conta_seleccao=0;
    int c0,c1,r0,r1;
    if(TEMSEL){
        c0=SEL_C0<SEL_C1?SEL_C0:SEL_C1;
        c1=SEL_C0>SEL_C1?SEL_C0:SEL_C1;
        r0=SEL_R0<SEL_R1?SEL_R0:SEL_R1;
        r1=SEL_R0>SEL_R1?SEL_R0:SEL_R1;
    }else{c0=c1=CUR_C;r0=r1=CUR_R;}
    for(int r=r0;r<=r1;r++)
        for(int c=c0;c<=c1;c++){
            Celula* ce=&PLAN[r][c];
            if(ce->tipo==CT_VAZIA||ce->tipo==CT_TEXTO)continue;
            if(ce->erro[0])continue;
            soma_seleccao+=ce->valor;
            conta_seleccao++;
        }
}

static void Sincronizar_Campos(void){
    if(campo_activo)return;
    Celula* ce=&PLAN[CUR_R][CUR_C];
    if(EditConteudo){
        if(ce->tipo==CT_FORM){
            char v[48];
            if(ce->erro[0])s_copy(v,sizeof(v),ce->erro);
            else Formatar_Valor(v,sizeof(v),ce->valor,ce->dec);
            GUI_Edit_SetText(EditConteudo,v);
        }else GUI_Edit_SetText(EditConteudo,ce->raw);
    }
    if(EditFormula){
        if(ce->tipo==CT_FORM)GUI_Edit_SetText(EditFormula,ce->raw);
        else GUI_Edit_SetText(EditFormula,"");
    }
}

static void Init_Folha(int f){
    if(f<0||f>=N_FOLHAS)return;
    Folha* F=&folhas[f];
    for(int c=0;c<N_COLS;c++)F->col_w[c]=COL_W_DEF;
    for(int r=0;r<N_ROWS;r++)
        for(int c=0;c<N_COLS;c++){
            Celula* ce=&F->cel[r][c];
            ce->raw[0]='\0';
            ce->tipo=CT_VAZIA;
            ce->negrito=0;
            ce->alin=0;
            ce->dec=-1;
            ce->valor=0;
            ce->erro[0]='\0';
            ce->calc_ok=0;
            ce->visitando=0;
        }
    F->cur_c=F->cur_r=0;
    F->top_r=F->left_c=0;
    F->sel_c0=F->sel_r0=F->sel_c1=F->sel_r1=0;
    F->tem_sel=false;
    if(f>=folhas_usadas)folhas_usadas=f+1;
}

static void Mudar_Folha(int f){
    if(f<0||f>=folhas_usadas)return;
    if(campo_activo&&campo_activo!=3)Confirmar_Edicao();
    folha_actual=f;
    campo_activo=0;
    MyApp.ActiveFocus=NULL;
    Clamp_Scroll();
    Sincronizar_Campos();
    Actualizar_Resumo();
    char m[64];m[0]='\0';
    s_cat(m,sizeof(m),"Folha: ");
    s_cat(m,sizeof(m),folhas[f].nome);
    Set_Status(m);
}

static bool Grid_Hit(int px,int py,int* c,int* r){
    if(px<CEL_X||px>=CEL_X+CEL_W)return false;
    if(py<CEL_Y||py>=CEL_Y+CEL_H)return false;
    int rr=TOP_R+(py-CEL_Y)/ROW_H;
    if(rr<0||rr>=N_ROWS)return false;
    int x=CEL_X;
    for(int k=0;k<vis_cols;k++){
        int cc=LEFT_C+k;
        if(px>=x&&px<x+COLW[cc]){if(c)*c=cc;if(r)*r=rr;return true;}
        x+=COLW[cc];
    }
    return false;
}

static int Hdr_Col_Hit(int px,int py){
    if(py<GY||py>=GY+HDR_H)return -1;
    int x=CEL_X;
    for(int k=0;k<vis_cols;k++){
        int cc=LEFT_C+k;
        if(px>=x&&px<x+COLW[cc])return cc;
        x+=COLW[cc];
    }
    return -1;
}

static int Hdr_Borda_Hit(int px,int py){
    if(py<GY||py>=GY+HDR_H)return -1;
    int x=CEL_X;
    for(int k=0;k<vis_cols;k++){
        int cc=LEFT_C+k;
        x+=COLW[cc];
        if(px>=x-3&&px<=x+3)return cc;
    }
    return -1;
}

static int Hdr_Linha_Hit(int px,int py){
    if(px<GX||px>=GX+HDR_W)return -1;
    if(py<CEL_Y||py>=CEL_Y+CEL_H)return -1;
    int rr=TOP_R+(py-CEL_Y)/ROW_H;
    return (rr>=0&&rr<N_ROWS)?rr:-1;
}

static int Aba_Hit(int px,int py){
    if(py<LY_ABAS||py>=LY_ABAS+ABAS_H)return -1;
    int x=MX;
    for(int f=0;f<folhas_usadas;f++){
        int w=TextoW(folhas[f].nome)+24;
        if(px>=x&&px<x+w)return f;
        x+=w+2;
    }
    return -1;
}

/* ============================================================================
   [10] MENUS
============================================================================ */

static void Menu_Geometria(void){
    int x=8;
    for(int i=0;i<N_MENUS;i++){
        int w=TextoW(menu_tit[i])+14;
        menu_x[i]=x;menu_w[i]=w;x+=w+2;
    }
}
static void Menu_Rect(int mi,int*x,int*y,int*w,int*h){
    if(mi<0||mi>=N_MENUS){*x=*y=*w=*h=0;return;}
    *x=menu_x[mi];*y=LY_MENU+MENU_H;
    *w=MENU_W;*h=menu_n[mi]*MENU_ITEM_H+6;
}
static int Hit_MenuBar(int mx,int my){
    if(my<LY_MENU||my>=LY_MENU+MENU_H)return -1;
    for(int i=0;i<N_MENUS;i++)
        if(mx>=menu_x[i]&&mx<menu_x[i]+menu_w[i])return i;
    return -1;
}
static int Hit_MenuItem(int mx,int my){
    if(menu_aberto<0)return -1;
    int x,y,w,h;Menu_Rect(menu_aberto,&x,&y,&w,&h);
    if(mx<x||mx>=x+w||my<y||my>=y+h)return -1;
    int i=(my-y-3)/MENU_ITEM_H;
    if(i<0||i>=menu_n[menu_aberto])return -1;
    if(strcmp(menus[menu_aberto][i].texto,"-")==0)return -1;
    return i;
}
static bool No_Painel_Menu(int mx,int my){
    if(menu_aberto<0)return false;
    int x,y,w,h;Menu_Rect(menu_aberto,&x,&y,&w,&h);
    return mx>=x&&mx<x+w&&my>=y&&my<y+h;
}
static void Bloquear_Area(int x,int y,int w,int h){
    bloq_x=x;bloq_y=y;bloq_w=w;bloq_h=h;bloq_frames=MENU_BLOQ_FRAMES;
}
static bool Area_Bloqueada(int mx,int my){
    if(bloq_frames<=0)return false;
    return mx>=bloq_x&&mx<bloq_x+bloq_w&&my>=bloq_y&&my<bloq_y+bloq_h;
}
static void Motor_Cancelar(void){
    GUI_MouseRelease(&MyApp);
    g_hold=0;g_tb_press=-1;
}
static void Menu_Abrir(int i){
    if(menu_aberto<0)Motor_Cancelar();
    menu_aberto=i;menu_hover=-1;menu_ms=agora_ms();
}
static void Menu_Fechar(void){menu_aberto=-1;menu_hover=-1;}

static bool Menu_TratarClique(int rx,int ry){
    if(menu_aberto>=0){
        int it=Hit_MenuItem(rx,ry);
        if(it>=0){
            int x,y,w,h;Menu_Rect(menu_aberto,&x,&y,&w,&h);
            int ac=menus[menu_aberto][it].accao;
            Bloquear_Area(x,y,w,h);
            Menu_Fechar();
            Motor_Cancelar();
            Executar_Accao(ac);
            return true;
        }
    }
    int mb=Hit_MenuBar(rx,ry);
    if(mb>=0){
        if(mb==menu_aberto){
            if(agora_ms()-menu_ms>MENU_TOGGLE_MS){
                int x,y,w,h;Menu_Rect(menu_aberto,&x,&y,&w,&h);
                Bloquear_Area(x,y,w,h);Menu_Fechar();
            }
        }else Menu_Abrir(mb);
        return true;
    }
    if(No_Painel_Menu(rx,ry)){
        int x,y,w,h;Menu_Rect(menu_aberto,&x,&y,&w,&h);
        Bloquear_Area(x,y,w,h);
        return true;
    }
    if(menu_aberto>=0){
        int x,y,w,h;Menu_Rect(menu_aberto,&x,&y,&w,&h);
        Bloquear_Area(x,y,w,h);Menu_Fechar();
        return true;
    }
    return false;
}

/* ============================================================================
   [11] OPERACOES
============================================================================ */

static void Novo(void){
    for(int f=0;f<N_FOLHAS;f++)Init_Folha(f);
    folhas_usadas=1;
    for(int f=0;f<N_FOLHAS;f++){
        char n[20];n[0]='\0';
        s_cat(n,sizeof(n),"Folha");num_cat(n,sizeof(n),f+1);
        s_copy(folhas[f].nome,sizeof(folhas[f].nome),n);
    }
    folha_actual=0;
    fc_n=0;
    for(int i=0;i<FC_MAX;i++)fc[i].activa=false;
    graf_visivel=false;graf.tipo=GR_NENHUM;
    modificado=false;
    caminho_atual[0]='\0';
    campo_activo=0;
    if(EditPath)GUI_Edit_SetText(EditPath,"");
    Recalcular_Tudo();
    Sincronizar_Campos();
    Abrir_Campo_Path(true);
    Set_Status("Nova planilha. Escreva o nome em Arquivo.");
}

static void Copiar(void){
    Sel_Normalizar();
    int nc=SEL_C1-SEL_C0+1,nr=SEL_R1-SEL_R0+1;
    if(nc>16)nc=16;
    if(nr>64)nr=64;
    clip_nc=nc;clip_nr=nr;
    for(int r=0;r<nr;r++)
        for(int c=0;c<nc;c++)
            clip_cel[r][c]=PLAN[SEL_R0+r][SEL_C0+c];
    char m[64];m[0]='\0';
    num_cat(m,sizeof(m),nc);s_cat(m,sizeof(m),"x");
    num_cat(m,sizeof(m),nr);s_cat(m,sizeof(m)," copiado.");
    Set_Status(m);
}

static void Recortar(void){
    Copiar();
    for(int r=SEL_R0;r<=SEL_R1;r++)
        for(int c=SEL_C0;c<=SEL_C1;c++)Cel_Limpar(c,r);
    modificado=true;
    Recalcular_Tudo();Sincronizar_Campos();
    Set_Status("Recortado.");
}

static void Colar(void){
    if(clip_nc<=0||clip_nr<=0){Set_Status("Clipboard vazio.");return;}
    for(int r=0;r<clip_nr;r++)
        for(int c=0;c<clip_nc;c++){
            int dc=CUR_C+c,dr=CUR_R+r;
            if(dc>=N_COLS||dr>=N_ROWS)continue;
            Celula src=clip_cel[r][c];
            PLAN[dr][dc].negrito=src.negrito;
            PLAN[dr][dc].alin=src.alin;
            PLAN[dr][dc].dec=src.dec;
            Cel_Definir(dc,dr,src.raw);
        }
    modificado=true;
    Recalcular_Tudo();Sincronizar_Campos();
    Set_Status("Colado.");
}

static void Limpar_Sel(void){
    Sel_Normalizar();
    for(int r=SEL_R0;r<=SEL_R1;r++)
        for(int c=SEL_C0;c<=SEL_C1;c++)Cel_Limpar(c,r);
    modificado=true;
    Recalcular_Tudo();Sincronizar_Campos();
    Set_Status("Conteudo limpo.");
}

static void Selecionar_Tudo(void){
    SEL_C0=0;SEL_R0=0;SEL_C1=N_COLS-1;SEL_R1=N_ROWS-1;
    TEMSEL=true;
    Actualizar_Resumo();
    Set_Status("Tudo seleccionado.");
}

/* ordena so o intervalo seleccionado, mantendo as linhas juntas */
static void Ordenar(bool crescente){
    Sel_Normalizar();
    int c=CUR_C;
    if(c<0||c>=N_COLS)return;
    int r0=SEL_R0,r1=SEL_R1;
    if(r1<=r0){Set_Status("Seleccione 2+ linhas para ordenar.");return;}

    for(int i=r0;i<r1;i++){
        for(int j=r0;j<r1-(i-r0);j++){
            Celula* a=&PLAN[j][c];
            Celula* b=&PLAN[j+1][c];
            double va=(a->tipo==CT_VAZIA)?1e300:a->valor;
            double vb=(b->tipo==CT_VAZIA)?1e300:b->valor;
            if(a->tipo==CT_TEXTO)va=1e299;
            if(b->tipo==CT_TEXTO)vb=1e299;
            bool troca=crescente?(va>vb):(va<vb);
            if(troca){
                for(int k=0;k<N_COLS;k++){
                    Celula t=PLAN[j][k];
                    PLAN[j][k]=PLAN[j+1][k];
                    PLAN[j+1][k]=t;
                }
            }
        }
    }
    modificado=true;
    Recalcular_Tudo();Sincronizar_Campos();
    Set_Status(crescente?"Ordenado crescente.":"Ordenado decrescente.");
}

static void Inserir_Linha(void){
    int r0=CUR_R;
    if(r0<0||r0>=N_ROWS)return;
    for(int r=N_ROWS-1;r>r0;r--)
        for(int c=0;c<N_COLS;c++)PLAN[r][c]=PLAN[r-1][c];
    for(int c=0;c<N_COLS;c++){
        Cel_Limpar(c,r0);
        PLAN[r0][c].negrito=0;PLAN[r0][c].alin=0;PLAN[r0][c].dec=-1;
    }
    modificado=true;Recalcular_Tudo();Sincronizar_Campos();
    Set_Status("Linha inserida.");
}

static void Remover_Linha(void){
    int r0=CUR_R;
    if(r0<0||r0>=N_ROWS)return;
    for(int r=r0;r<N_ROWS-1;r++)
        for(int c=0;c<N_COLS;c++)PLAN[r][c]=PLAN[r+1][c];
    for(int c=0;c<N_COLS;c++){
        Cel_Limpar(c,N_ROWS-1);
        PLAN[N_ROWS-1][c].negrito=0;
        PLAN[N_ROWS-1][c].alin=0;
        PLAN[N_ROWS-1][c].dec=-1;
    }
    modificado=true;Recalcular_Tudo();Sincronizar_Campos();
    Set_Status("Linha removida.");
}

static void Inserir_Coluna(void){
    int c0=CUR_C;
    if(c0<0||c0>=N_COLS)return;
    for(int c=N_COLS-1;c>c0;c--)
        for(int r=0;r<N_ROWS;r++)PLAN[r][c]=PLAN[r][c-1];
    for(int r=0;r<N_ROWS;r++){
        Cel_Limpar(c0,r);
        PLAN[r][c0].negrito=0;PLAN[r][c0].alin=0;PLAN[r][c0].dec=-1;
    }
    modificado=true;Recalcular_Tudo();Sincronizar_Campos();
    Set_Status("Coluna inserida.");
}

static void Remover_Coluna(void){
    int c0=CUR_C;
    if(c0<0||c0>=N_COLS)return;
    for(int c=c0;c<N_COLS-1;c++)
        for(int r=0;r<N_ROWS;r++)PLAN[r][c]=PLAN[r][c+1];
    for(int r=0;r<N_ROWS;r++){
        Cel_Limpar(N_COLS-1,r);
        PLAN[r][N_COLS-1].negrito=0;
        PLAN[r][N_COLS-1].alin=0;
        PLAN[r][N_COLS-1].dec=-1;
    }
    modificado=true;Recalcular_Tudo();Sincronizar_Campos();
    Set_Status("Coluna removida.");
}

static void Largura_Auto(void){
    int c=CUR_C;
    if(c<0||c>=N_COLS)return;
    int maxw=40;
    char buf[CEL_CAP];
    for(int r=0;r<N_ROWS;r++){
        Cel_Texto_Visivel(c,r,buf,sizeof(buf));
        int w=TextoW(buf)+12;
        if(w>maxw)maxw=w;
    }
    if(maxw>240)maxw=240;
    COLW[c]=maxw;
    Clamp_Scroll();
    Set_Status("Largura ajustada.");
}

static void Comecar_Edicao(int qual){
    campo_activo=qual;
    TGUIControl* alvo=(qual==2)?EditFormula:EditConteudo;
    if(!alvo)return;
    Celula* ce=&PLAN[CUR_R][CUR_C];
    if(qual==2)GUI_Edit_SetText(alvo,ce->tipo==CT_FORM?ce->raw:"=");
    else GUI_Edit_SetText(alvo,ce->raw);
    MyApp.ActiveFocus=alvo;
    if(alvo->KernelHandle)g_focused_control=(void*)alvo->KernelHandle;
    Set_Status(qual==2?"Formula: escreva =A1+B2 e Enter."
                      :"Conteudo: escreva e Enter. Esc cancela.");
}

static void Confirmar_Edicao(void){
    if(!campo_activo||campo_activo==3)return;
    if(campo_activo>=4)return;
    char buf[CEL_CAP];
    TGUIControl* src=(campo_activo==2)?EditFormula:EditConteudo;
    s_copy(buf,sizeof(buf),edit_text(src));
    Cel_Definir(CUR_C,CUR_R,buf);
    modificado=true;
    campo_activo=0;
    MyApp.ActiveFocus=NULL;
    Recalcular_Tudo();
    if(CUR_R<N_ROWS-1)CUR_R++;
    Scroll_Para_Cursor();
    Sincronizar_Campos();
    Set_Status("Celula actualizada.");
}

static void Cancelar_Edicao(void){
    campo_activo=0;
    MyApp.ActiveFocus=NULL;
    Sincronizar_Campos();
    Set_Status("Edicao cancelada.");
}

static void Aplicar_Formato(int ac){
    Sel_Normalizar();
    for(int r=SEL_R0;r<=SEL_R1;r++)
        for(int c=SEL_C0;c<=SEL_C1;c++){
            Celula* ce=&PLAN[r][c];
            switch(ac){
                case AC_NEGRITO:ce->negrito=!ce->negrito;break;
                case AC_ALINESQ:ce->alin=1;break;
                case AC_ALINCENT:ce->alin=2;break;
                case AC_ALINDIR:ce->alin=3;break;
                case AC_DECMAIS:
                    if(ce->dec<0)ce->dec=2;
                    else if(ce->dec<6)ce->dec++;
                    break;
                case AC_DECMENOS:
                    if(ce->dec>0)ce->dec--;
                    else if(ce->dec<0)ce->dec=0;
                    break;
            }
        }
    modificado=true;
    Sincronizar_Campos();
}

/* ============================================================================
   [11b] GRAFICOS
============================================================================ */

static void Grafico_Criar(int tipo){
    Sel_Normalizar();
    int c0=SEL_C0,c1=SEL_C1,r0=SEL_R0,r1=SEL_R1;
    if(c1<c0||r1<r0){Set_Status("Seleccione um intervalo primeiro.");return;}

    graf.tipo=tipo;
    graf.n=0;

    /* detecta se a primeira coluna sao rotulos */
    bool tem_rot=false;
    if(c1>c0){
        int textos=0;
        for(int r=r0;r<=r1;r++)
            if(PLAN[r][c0].tipo==CT_TEXTO)textos++;
        tem_rot=(textos>(r1-r0+1)/2);
    }

    int col_val=tem_rot?(c0+1):c0;
    int col_rot=tem_rot?c0:-1;

    /* se varias colunas numericas, usa a primeira */
    for(int r=r0;r<=r1&&graf.n<GR_MAX_PTS;r++){
        Celula* ce=&PLAN[r][col_val];
        if(ce->tipo!=CT_NUM&&ce->tipo!=CT_FORM)continue;
        if(ce->erro[0])continue;
        graf.val[graf.n]=ce->valor;
        if(col_rot>=0){
            s_copy(graf.rotulo[graf.n],24,PLAN[r][col_rot].raw);
        }else{
            char ref[8];Ref_Nome(col_val,r,ref,sizeof(ref));
            s_copy(graf.rotulo[graf.n],24,ref);
        }
        graf.n++;
    }

    if(graf.n<1){
        graf.tipo=GR_NENHUM;
        Set_Status("Sem valores numericos na seleccao.");
        return;
    }

    graf.titulo[0]='\0';
    s_cat(graf.titulo,sizeof(graf.titulo),folhas[folha_actual].nome);
    s_cat(graf.titulo,sizeof(graf.titulo)," - ");
    char a[8],b[8];
    Ref_Nome(c0,r0,a,sizeof(a));
    Ref_Nome(c1,r1,b,sizeof(b));
    s_cat(graf.titulo,sizeof(graf.titulo),a);
    s_cat(graf.titulo,sizeof(graf.titulo),":");
    s_cat(graf.titulo,sizeof(graf.titulo),b);

    graf_visivel=true;
    Set_Status("Grafico criado a partir da seleccao.");
}

static void Grafico_Fechar(void){
    graf_visivel=false;
    Set_Status("Grafico fechado.");
}

static void Graf_Rect(int* x,int* y,int* w,int* h){
    *w=620;*h=420;
    *x=(WIN_W-*w)/2;
    *y=(WIN_H-*h)/2-20;
}

static void Desenhar_Grafico(void){
    if(!graf_visivel||graf.tipo==GR_NENHUM||graf.n<1)return;

    int x,y,w,h;Graf_Rect(&x,&y,&w,&h);
    Ret(x+5,y+5,w,h,C_SOMBRA_ES);
    Ret(x,y,w,h,C_BRANCO);
    Moldura95(x,y,w,h,false);

    Ret(x+2,y+2,w-4,24,C_AZUL_SEL);
    Texto(x+8,y+9,graf.titulo,C_BRANCO);

    /* botao fechar */
    int bx=x+w-24,by=y+5;
    Ret(bx,by,18,18,C_CINZA);
    Moldura95(bx,by,18,18,false);
    for(int k=0;k<7;k++){
        Ret(bx+5+k,by+5+k,2,2,C_PRETO);
        Ret(bx+11-k,by+5+k,2,2,C_PRETO);
    }

    int px=x+56, py=y+42;
    int pw=w-80, ph=h-110;

    double vmax=0,vmin=0;
    double soma=0;
    for(int i=0;i<graf.n;i++){
        if(graf.val[i]>vmax)vmax=graf.val[i];
        if(graf.val[i]<vmin)vmin=graf.val[i];
        soma+=fabs_d(graf.val[i]);
    }
    if(vmax<=0)vmax=1;
    if(vmin>0)vmin=0;
    double span=vmax-vmin;
    if(span<=0)span=1;

    static const uint32_t cores[8]={
        0x4080D0,0xE06040,0x40A060,0xE0C040,
        0x8060C0,0x40B0C0,0xD06090,0x90A040
    };

    if(graf.tipo==GR_CIRC){
        int cx=px+pw/2-60, cy=py+ph/2;
        int raio=(ph<pw-140?ph:pw-140)/2-10;
        if(raio<40)raio=40;
        if(soma<=0)soma=1;

        /* sectores por varrimento angular simples */
        for(int yy=-raio;yy<=raio;yy++){
            for(int xx=-raio;xx<=raio;xx++){
                if(xx*xx+yy*yy>raio*raio)continue;
                /* angulo em graus, 0 = topo, sentido horario */
                double ang;
                if(yy==0&&xx==0)ang=0;
                else{
                    /* atan2 aproximado por series nao vale a pena:
                       usamos quadrantes + razao */
                    double ax=xx<0?-xx:xx;
                    double ay=yy<0?-yy:yy;
                    double base;
                    if(ax<0.0001)base=90;
                    else{
                        double t=ay/ax;
                        /* atan(t) ~ t/(1+0.28*t*t) em radianos, bom ate 1 */
                        double at;
                        if(t<=1)at=t/(1.0+0.28*t*t);
                        else at=1.5707963-(1.0/t)/(1.0+0.28*(1.0/t)*(1.0/t));
                        base=at*57.29578;
                    }
                    if(xx>=0&&yy<0)ang=90-base;         /* quad 1 */
                    else if(xx>=0&&yy>=0)ang=90+base;   /* quad 4 */
                    else if(xx<0&&yy>=0)ang=270-base;   /* quad 3 */
                    else ang=270+base;                  /* quad 2 */
                }
                double frac=ang/360.0;
                double acc=0;
                int idx=0;
                for(int i=0;i<graf.n;i++){
                    acc+=fabs_d(graf.val[i])/soma;
                    if(frac<=acc){idx=i;break;}
                    idx=i;
                }
                Ret(cx+xx,cy+yy,1,1,cores[idx%8]);
            }
        }
        /* circulo de contorno */
        for(int a=0;a<360;a+=2){
            double rad=a*0.0174533;
            /* sin/cos por serie curta */
            double s=rad,c=1;
            {
                double t=rad,tt=rad;
                for(int k=1;k<8;k++){tt*=-rad*rad/((2*k)*(2*k+1));t+=tt;}
                s=t;
                double u=1,uu=1;
                for(int k=1;k<8;k++){uu*=-rad*rad/((2*k-1)*(2*k));u+=uu;}
                c=u;
            }
            int ex=cx+(int)(s*raio), ey=cy-(int)(c*raio);
            Ret(ex,ey,1,1,C_PRETO);
        }

        /* legenda */
        int lx=px+pw-130, ly=py+10;
        for(int i=0;i<graf.n&&i<12;i++){
            Ret(lx,ly,10,10,cores[i%8]);
            Moldura95(lx,ly,10,10,true);
            char b[40];b[0]='\0';
            s_cat(b,sizeof(b),graf.rotulo[i]);
            s_cat(b,sizeof(b)," ");
            char v[24];Formatar_Valor(v,sizeof(v),graf.val[i],1);
            s_cat(b,sizeof(b),v);
            if(strlen(b)>15)b[15]='\0';
            Texto(lx+14,ly+2,b,C_TEXTO);
            ly+=14;
        }
    }
    else{
        /* eixos */
        Ret(px,py,1,ph,C_PRETO);
        Ret(px,py+ph,pw,1,C_PRETO);

        /* grelha horizontal e escala */
        for(int k=0;k<=4;k++){
            int gy=py+ph-(ph*k)/4;
            Ret(px,gy,pw,1,0xE8E8E8);
            double vv=vmin+span*k/4;
            char nb[24];Formatar_Valor(nb,sizeof(nb),vv,0);
            int tw=TextoW(nb);
            Texto(px-tw-6,gy-4,nb,C_MUTED);
        }

        int n=graf.n;
        if(graf.tipo==GR_BARRAS){
            int slot=pw/n;
            if(slot<4)slot=4;
            int bw=slot-6;
            if(bw<2)bw=2;
            for(int i=0;i<n;i++){
                double v=graf.val[i];
                int alt=(int)(((v-vmin)/span)*ph);
                if(alt<1)alt=1;
                int bx2=px+i*slot+3;
                int by2=py+ph-alt;
                Ret(bx2,by2,bw,alt,cores[i%8]);
                Ret(bx2,by2,bw,2,Mix_claro(cores[i%8]));
                Ret(bx2,by2,1,alt,C_PRETO);
                Ret(bx2+bw-1,by2,1,alt,C_PRETO);
                /* rotulo por baixo, truncado */
                char rb[8];
                s_copy(rb,sizeof(rb),graf.rotulo[i]);
                if((int)strlen(rb)>slot/8)rb[slot/8>0?slot/8:1]='\0';
                Texto(bx2,py+ph+5,rb,C_MUTED);
            }
        }else{
            /* linhas */
            int passo=(n>1)?(pw/(n-1)):pw;
            int antx=0,anty=0;
            for(int i=0;i<n;i++){
                double v=graf.val[i];
                int gx=px+(n>1?i*passo:pw/2);
                int gy=py+ph-(int)(((v-vmin)/span)*ph);
                if(i>0){
                    /* linha de antx,anty a gx,gy */
                    int dx=gx-antx,dy=gy-anty;
                    int sx=dx>0?1:-1,sy=dy>0?1:-1;
                    int adx=dx<0?-dx:dx,ady=dy<0?-dy:dy;
                    int err=adx-ady;
                    int cx2=antx,cy2=anty;
                    int guard=pw+ph+10;
                    while(guard-->0){
                        Ret(cx2,cy2,2,2,0x2050A0);
                        if(cx2==gx&&cy2==gy)break;
                        int e2=err*2;
                        if(e2>-ady){err-=ady;cx2+=sx;}
                        if(e2<adx){err+=adx;cy2+=sy;}
                    }
                }
                Ret(gx-3,gy-3,7,7,cores[i%8]);
                Ret(gx-3,gy-3,7,1,C_PRETO);
                Ret(gx-3,gy+3,7,1,C_PRETO);
                Ret(gx-3,gy-3,1,7,C_PRETO);
                Ret(gx+3,gy-3,1,7,C_PRETO);
                antx=gx;anty=gy;
                if(n<=16){
                    char rb[8];
                    s_copy(rb,sizeof(rb),graf.rotulo[i]);
                    if((int)strlen(rb)>4)rb[4]='\0';
                    Texto(gx-8,py+ph+5,rb,C_MUTED);
                }
            }
        }
    }

    /* rodape com estatisticas */
    char b[128];b[0]='\0';
    s_cat(b,sizeof(b),"n=");num_cat(b,sizeof(b),graf.n);
    s_cat(b,sizeof(b),"  min=");
    char v1[24];Formatar_Valor(v1,sizeof(v1),vmin,2);s_cat(b,sizeof(b),v1);
    s_cat(b,sizeof(b),"  max=");
    char v2[24];Formatar_Valor(v2,sizeof(v2),vmax,2);s_cat(b,sizeof(b),v2);
    s_cat(b,sizeof(b),"  soma=");
    char v3[24];Formatar_Valor(v3,sizeof(v3),soma,2);s_cat(b,sizeof(b),v3);
    Texto(x+12,y+h-24,b,C_MUTED);
}

/* helper de realce, definido antes do uso no grafico */
static uint32_t Mix_claro(uint32_t c){
    int r=(c>>16)&0xFF,g=(c>>8)&0xFF,b=c&0xFF;
    r=r+(255-r)/2;g=g+(255-g)/2;b=b+(255-b)/2;
    return ((uint32_t)r<<16)|((uint32_t)g<<8)|(uint32_t)b;
}

static int Graf_Hit(int mx,int my){
    if(!graf_visivel)return 0;
    int x,y,w,h;Graf_Rect(&x,&y,&w,&h);
    int bx=x+w-24,by=y+5;
    if(mx>=bx&&mx<bx+18&&my>=by&&my<by+18)return 1;
    if(mx>=x&&mx<x+w&&my>=y&&my<y+h)return 2;
    return 3;
}

/* ============================================================================
   [12] FICHEIROS
   
   Formato v2:
     LBFPLAN;2;cols;rows;nfolhas
     larguras da folha 0
     ...
     F;indice;nome
     C;folha;ref;tipo;negrito;alin;dec;conteudo
     R;folha;tipo;v1;v2;txt;coridx;c0;r0;c1;r1
============================================================================ */

#define FILE_BUF (N_FOLHAS*N_ROWS*N_COLS*12)
static char file_buf[FILE_BUF];

static void Salvar(void){
    char caminho[PATH_CAP];
    s_copy(caminho,sizeof(caminho),edit_text(EditPath));
    if(!caminho[0]){Set_Status("Escreva o nome em Arquivo.");return;}

    int w=0,cap=(int)sizeof(file_buf)-2;
    #define PUT(s) do{const char* _s=(s);while(*_s&&w<cap)file_buf[w++]=*_s++;}while(0)
    #define NUM(v) do{char _b[16];int _k=0;int _v=(v); \
        unsigned int _u;bool _ng=false; \
        if(_v<0){_ng=true;_u=(unsigned int)(-_v);}else _u=(unsigned int)_v; \
        if(_u==0)_b[_k++]='0'; \
        else{char _t[16];int _j=0;while(_u>0&&_j<15){_t[_j++]=(char)('0'+(_u%10));_u/=10;} \
             if(_ng)_b[_k++]='-';while(_j>0&&_k<15)_b[_k++]=_t[--_j];} \
        _b[_k]='\0';PUT(_b);}while(0)
    #define DBL(v) do{char _b[32];Formatar_Valor(_b,sizeof(_b),(v),6);PUT(_b);}while(0)

    PUT("LBFPLAN;2;");NUM(N_COLS);PUT(";");NUM(N_ROWS);PUT(";");
    NUM(folhas_usadas);PUT("\n");

    for(int f=0;f<folhas_usadas;f++){
        for(int c=0;c<N_COLS;c++){
            NUM(folhas[f].col_w[c]);
            PUT(c==N_COLS-1?"\n":";");
        }
    }
    for(int f=0;f<folhas_usadas;f++){
        PUT("F;");NUM(f);PUT(";");PUT(folhas[f].nome);PUT("\n");
    }

    for(int f=0;f<folhas_usadas;f++)
        for(int r=0;r<N_ROWS;r++)
            for(int c=0;c<N_COLS;c++){
                Celula* ce=&folhas[f].cel[r][c];
                if(ce->tipo==CT_VAZIA&&!ce->negrito&&!ce->alin&&ce->dec<0)continue;
                char ref[8];Ref_Nome(c,r,ref,sizeof(ref));
                PUT("C;");NUM(f);PUT(";");PUT(ref);PUT(";");
                NUM(ce->tipo);PUT(";");
                NUM(ce->negrito);PUT(";");
                NUM(ce->alin);PUT(";");
                NUM(ce->dec);PUT(";");
                for(int i=0;ce->raw[i]&&w<cap;i++){
                    char ch=ce->raw[i];
                    if(ch==';')ch=1;
                    if(ch=='\n')ch=2;
                    file_buf[w++]=ch;
                }
                PUT("\n");
            }

    for(int i=0;i<fc_n;i++){
        RegraFC* g=&fc[i];
        if(!g->activa)continue;
        PUT("R;");NUM(g->folha);PUT(";");
        NUM(g->tipo);PUT(";");
        DBL(g->v1);PUT(";");
        DBL(g->v2);PUT(";");
        for(int k=0;g->txt[k]&&w<cap;k++){
            char ch=g->txt[k];
            if(ch==';')ch=1;
            file_buf[w++]=ch;
        }
        PUT(";");
        /* indice da cor */
        int ci=0;
        for(int k=0;k<6;k++)if(fc_paleta[k]==g->cor_fundo)ci=k;
        NUM(ci);PUT(";");
        NUM(g->c0);PUT(";");NUM(g->r0);PUT(";");
        NUM(g->c1);PUT(";");NUM(g->r1);PUT("\n");
    }
    #undef PUT
    #undef NUM
    #undef DBL
    file_buf[w]='\0';

    int rc=sys_fat_write(caminho,(void*)file_buf,(uint32_t)w);
    char m[96];m[0]='\0';
    if(rc==0){
        s_cat(m,sizeof(m),"Salvo ");num_cat(m,sizeof(m),w);
        s_cat(m,sizeof(m)," bytes.");
        modificado=false;
        s_copy(caminho_atual,sizeof(caminho_atual),caminho);
    }else{
        s_cat(m,sizeof(m),"ERRO ao gravar rc=");num_cat(m,sizeof(m),rc);
    }
    Set_Status(m);
    campo_activo=0;salvando_como=false;
    MyApp.ActiveFocus=NULL;
    Sincronizar_Campos();
}

static void Exportar_CSV(void){
    int w=0,cap=(int)sizeof(file_buf)-2;
    for(int r=0;r<N_ROWS;r++){
        bool vazia=true;
        for(int c=0;c<N_COLS;c++)if(PLAN[r][c].tipo!=CT_VAZIA){vazia=false;break;}
        if(vazia&&r>0)continue;
        for(int c=0;c<N_COLS;c++){
            char buf[CEL_CAP];
            Cel_Texto_Visivel(c,r,buf,sizeof(buf));
            bool aspas=false;
            for(int i=0;buf[i];i++)if(buf[i]==';'||buf[i]=='"')aspas=true;
            if(aspas&&w<cap)file_buf[w++]='"';
            for(int i=0;buf[i]&&w<cap;i++){
                if(buf[i]=='"'&&w<cap)file_buf[w++]='"';
                file_buf[w++]=buf[i];
            }
            if(aspas&&w<cap)file_buf[w++]='"';
            if(c<N_COLS-1&&w<cap)file_buf[w++]=';';
        }
        if(w<cap)file_buf[w++]='\n';
    }
    file_buf[w]='\0';
    int rc=sys_fat_write("C:/EXPORT.CSV",(void*)file_buf,(uint32_t)w);
    Set_Status(rc==0?"Exportado C:/EXPORT.CSV":"ERRO ao exportar.");
}

static void Abrir(void){
    char caminho[PATH_CAP];
    s_copy(caminho,sizeof(caminho),edit_text(EditPath));
    if(!caminho[0]){Set_Status("Informe o caminho.");return;}

    int n=sys_fat_read(caminho,(void*)file_buf,sizeof(file_buf)-1);
    if(n<=0){Set_Status("Vazio ou nao encontrado.");return;}
    if(n>(int)sizeof(file_buf)-1)n=(int)sizeof(file_buf)-1;
    file_buf[n]='\0';

    for(int f=0;f<N_FOLHAS;f++)Init_Folha(f);
    folhas_usadas=1;
    for(int f=0;f<N_FOLHAS;f++){
        char nm[20];nm[0]='\0';
        s_cat(nm,sizeof(nm),"Folha");num_cat(nm,sizeof(nm),f+1);
        s_copy(folhas[f].nome,sizeof(folhas[f].nome),nm);
    }
    fc_n=0;
    for(int i=0;i<FC_MAX;i++)fc[i].activa=false;
    graf_visivel=false;

    char* p=file_buf;
    char* nl=strchr(p,'\n');
    if(!nl){Set_Status("Formato invalido.");return;}
    *nl='\0';

    int vers=1;
    if(strncmp(p,"LBFPLAN;2",9)==0)vers=2;
    else if(strncmp(p,"LBFPLAN",7)!=0){
        /* CSV puro */
        *nl='\n';
        int r=0;char* lin=p;
        while(lin&&*lin&&r<N_ROWS){
            char* fim=strchr(lin,'\n');
            if(fim)*fim='\0';
            int c=0;char* cel=lin;
            while(cel&&c<N_COLS){
                char* sep=strchr(cel,';');
                if(sep)*sep='\0';
                if(cel[0])Cel_Definir(c,r,cel);
                c++;cel=sep?sep+1:NULL;
            }
            r++;lin=fim?fim+1:NULL;
        }
        s_copy(caminho_atual,sizeof(caminho_atual),caminho);
        modificado=false;folha_actual=0;
        Recalcular_Tudo();Sincronizar_Campos();
        Set_Status("CSV importado.");
        campo_activo=0;salvando_como=false;
        MyApp.ActiveFocus=NULL;
        return;
    }
    p=nl+1;

    if(vers==2){
        /* numero de folhas na assinatura */
        char* q=file_buf;
        int campo=0;
        char* tok=q;
        while(tok&&campo<4){
            char* sep=strchr(tok,';');
            if(!sep)break;
            *sep='\0';
            if(campo==3){
                int nf=atoi(tok);
                if(nf>=1&&nf<=N_FOLHAS)folhas_usadas=nf;
            }
            campo++;tok=sep+1;
        }
        /* restaura o ';' que cortamos */
        q=file_buf;
        for(int i=0;q[i];i++)if(q[i]=='\0'){q[i]=';';break;}
    }

    /* larguras: uma linha por folha */
    int nlarg=(vers==2)?folhas_usadas:1;
    for(int f=0;f<nlarg;f++){
        nl=strchr(p,'\n');
        if(!nl)break;
        *nl='\0';
        int c=0;char* q=p;
        while(q&&c<N_COLS){
            char* sep=strchr(q,';');
            if(sep)*sep='\0';
            int v=atoi(q);
            if(v>=30&&v<=300)folhas[f].col_w[c]=v;
            c++;q=sep?sep+1:NULL;
        }
        p=nl+1;
    }

    /* registos */
    while(p&&*p){
        nl=strchr(p,'\n');
        if(nl)*nl='\0';
        if(p[0]){
            if(p[0]=='F'&&p[1]==';'){
                char* f[3];int nf=0;
                char* q=p;
                for(int i=0;i<2;i++){
                    char* sep=strchr(q,';');
                    if(!sep)break;
                    *sep='\0';f[nf++]=q;q=sep+1;
                }
                if(nf==2){
                    f[nf++]=q;
                    int fi=atoi(f[1]);
                    if(fi>=0&&fi<N_FOLHAS)
                        s_copy(folhas[fi].nome,sizeof(folhas[fi].nome),f[2]);
                }
            }
            else if(p[0]=='C'&&p[1]==';'){
                char* f[8];int nf=0;
                char* q=p;
                for(int i=0;i<7;i++){
                    char* sep=strchr(q,';');
                    if(!sep)break;
                    *sep='\0';f[nf++]=q;q=sep+1;
                }
                if(nf==7){
                    f[nf++]=q;
                    int fi=atoi(f[1]);
                    int c,r;
                    if(fi>=0&&fi<N_FOLHAS&&Ref_Parse(f[2],&c,&r)){
                        Celula* ce=&folhas[fi].cel[r][c];
                        ce->tipo=(uint8_t)atoi(f[3]);
                        ce->negrito=(uint8_t)atoi(f[4]);
                        ce->alin=(uint8_t)atoi(f[5]);
                        ce->dec=(int8_t)atoi(f[6]);
                        char raw[CEL_CAP];int k=0;
                        for(int i=0;f[7][i]&&k<CEL_CAP-1;i++){
                            char ch=f[7][i];
                            if(ch==1)ch=';';
                            if(ch==2)ch='\n';
                            raw[k++]=ch;
                        }
                        raw[k]='\0';
                        s_copy(ce->raw,CEL_CAP,raw);
                        if(ce->tipo==CT_NUM)ce->valor=Str_Para_Num(raw);
                    }
                }
            }
            else if(p[0]=='R'&&p[1]==';'&&fc_n<FC_MAX){
                char* f[11];int nf=0;
                char* q=p;
                for(int i=0;i<10;i++){
                    char* sep=strchr(q,';');
                    if(!sep)break;
                    *sep='\0';f[nf++]=q;q=sep+1;
                }
                if(nf==10){
                    f[nf++]=q;
                    RegraFC* g=&fc[fc_n];
                    g->activa=true;
                    g->folha=atoi(f[1]);
                    g->tipo=(uint8_t)atoi(f[2]);
                    g->v1=Str_Para_Num(f[3]);
                    g->v2=Str_Para_Num(f[4]);
                    char tx[32];int k=0;
                    for(int i=0;f[5][i]&&k<31;i++){
                        char ch=f[5][i];
                        if(ch==1)ch=';';
                        tx[k++]=ch;
                    }
                    tx[k]='\0';
                    s_copy(g->txt,sizeof(g->txt),tx);
                    int ci=atoi(f[6]);
                    if(ci<0||ci>5)ci=0;
                    g->cor_fundo=fc_paleta[ci];
                    g->cor_texto=fc_texto[ci];
                    g->c0=atoi(f[7]);g->r0=atoi(f[8]);
                    g->c1=atoi(f[9]);g->r1=atoi(f[10]);
                    fc_n++;
                }
            }
            else if(vers==1){
                /* formato antigo: ref;tipo;negrito;alin;dec;conteudo */
                char* f[6];int nf=0;
                char* q=p;
                for(int i=0;i<5;i++){
                    char* sep=strchr(q,';');
                    if(!sep)break;
                    *sep='\0';f[nf++]=q;q=sep+1;
                }
                if(nf==5){
                    f[nf++]=q;
                    int c,r;
                    if(Ref_Parse(f[0],&c,&r)){
                        Celula* ce=&folhas[0].cel[r][c];
                        ce->tipo=(uint8_t)atoi(f[1]);
                        ce->negrito=(uint8_t)atoi(f[2]);
                        ce->alin=(uint8_t)atoi(f[3]);
                        ce->dec=(int8_t)atoi(f[4]);
                        char raw[CEL_CAP];int k=0;
                        for(int i=0;f[5][i]&&k<CEL_CAP-1;i++){
                            char ch=f[5][i];
                            if(ch==1)ch=';';
                            if(ch==2)ch='\n';
                            raw[k++]=ch;
                        }
                        raw[k]='\0';
                        s_copy(ce->raw,CEL_CAP,raw);
                        if(ce->tipo==CT_NUM)ce->valor=Str_Para_Num(raw);
                    }
                }
            }
        }
        p=nl?nl+1:NULL;
    }

    s_copy(caminho_atual,sizeof(caminho_atual),caminho);
    modificado=false;folha_actual=0;
    Recalcular_Tudo();Sincronizar_Campos();
    Set_Status("Planilha carregada.");
    campo_activo=0;salvando_como=false;
    MyApp.ActiveFocus=NULL;
}

static void Abrir_Campo_Path(bool salvar){
    campo_activo=3;salvando_como=salvar;
    MyApp.ActiveFocus=EditPath;
    if(EditPath&&EditPath->KernelHandle)
        g_focused_control=(void*)EditPath->KernelHandle;
    Set_Status(salvar?"Arquivo: digite o nome e Enter para salvar."
                     :"Arquivo: digite o nome e Enter para abrir.");
}

static void FC_Abrir(void){
    Sel_Normalizar();
    if(SEL_C0==SEL_C1&&SEL_R0==SEL_R1){
        Set_Status("Seleccione um intervalo para a regra.");
        return;
    }
    dialogo=DLG_FC;
    fc_tipo_sel=0;fc_cor_sel=0;
    if(EditFC1)GUI_Edit_SetText(EditFC1,"");
    if(EditFC2)GUI_Edit_SetText(EditFC2,"");
    campo_activo=4;
    MyApp.ActiveFocus=EditFC1;
    if(EditFC1&&EditFC1->KernelHandle)
        g_focused_control=(void*)EditFC1->KernelHandle;
    Set_Status("Escolha o tipo, o valor e a cor. Enter confirma.");
}

static void Executar_Accao(int ac){
    switch(ac){
        case AC_NOVO:Novo();break;
        case AC_ABRIR:Abrir_Campo_Path(false);break;
        case AC_SALVAR:Salvar();break;
        case AC_SALVARCOMO:Abrir_Campo_Path(true);break;
        case AC_EXPORTAR:Exportar_CSV();break;
        case AC_FECHAR:
            if(my_app_slot>=0)IPC_WINDOW_LIST[my_app_slot].is_active=0;
            break;
        case AC_COPIAR:Copiar();break;
        case AC_RECORTAR:Recortar();break;
        case AC_COLAR:Colar();break;
        case AC_LIMPAR:Limpar_Sel();break;
        case AC_TUDO:Selecionar_Tudo();break;
        case AC_NEGRITO:case AC_ALINESQ:case AC_ALINCENT:case AC_ALINDIR:
        case AC_DECMAIS:case AC_DECMENOS:
            Aplicar_Formato(ac);Set_Status("Formatacao aplicada.");break;
        case AC_ORDENAR_A:Ordenar(true);break;
        case AC_ORDENAR_D:Ordenar(false);break;
        case AC_INS_LINHA:Inserir_Linha();break;
        case AC_DEL_LINHA:Remover_Linha();break;
        case AC_INS_COL:Inserir_Coluna();break;
        case AC_DEL_COL:Remover_Coluna();break;
        case AC_RECALC:Recalcular_Tudo();Sincronizar_Campos();
                       Set_Status("Recalculado.");break;
        case AC_LARG_AUTO:Largura_Auto();break;
        case AC_PROPS:dialogo=DLG_PROPS;break;
        case AC_SOBRE:dialogo=DLG_SOBRE;break;
        case AC_GRAF_BARRAS:Grafico_Criar(GR_BARRAS);break;
        case AC_GRAF_LINHAS:Grafico_Criar(GR_LINHAS);break;
        case AC_GRAF_CIRC:Grafico_Criar(GR_CIRC);break;
        case AC_GRAF_FECHAR:Grafico_Fechar();break;
        case AC_FC_NOVA:FC_Abrir();break;
        case AC_FC_LIMPAR:FC_Limpar();break;
        case AC_FC_LISTAR:dialogo=DLG_FCLISTA;break;
        case AC_FOLHA_NOVA:
            if(folhas_usadas<N_FOLHAS){
                int f=folhas_usadas;
                Init_Folha(f);
                Mudar_Folha(f);
                modificado=true;
                Set_Status("Nova folha criada.");
            }else Set_Status("Maximo de 4 folhas.");
            break;
        case AC_FOLHA_RENOME:
            dialogo=DLG_NOME;
            if(EditNome)GUI_Edit_SetText(EditNome,folhas[folha_actual].nome);
            campo_activo=6;
            MyApp.ActiveFocus=EditNome;
            if(EditNome&&EditNome->KernelHandle)
                g_focused_control=(void*)EditNome->KernelHandle;
            Set_Status("Novo nome da folha. Enter confirma.");
            break;
        default:
            if(ac>=AC_FOLHA_BASE&&ac<AC_FOLHA_BASE+N_FOLHAS)
                Mudar_Folha(ac-AC_FOLHA_BASE);
            break;
    }
}

/* ============================================================================
   [13] DESENHO
============================================================================ */

static void Montar_Toolbar(void){
    tb_n=0;
    int x=MX,y=LY_TOOLBAR+3,h=22;
    struct{const char* r;int ac;int w;}defs[]={
        {"NOVO",AC_NOVO,54},{"ABRIR",AC_ABRIR,58},{"SALVAR",AC_SALVAR,64},
        {"COPIAR",AC_COPIAR,64},{"COLAR",AC_COLAR,58},
        {"LIMPAR",AC_LIMPAR,64},{"RECALC",AC_RECALC,68},
        {"GRAFICO",AC_GRAF_BARRAS,74},{"CONDIC",AC_FC_NOVA,68}
    };
    for(int i=0;i<9;i++){
        if(tb_n>=TB_MAX)break;
        tb[tb_n].x=x;tb[tb_n].y=y;tb[tb_n].w=defs[i].w;tb[tb_n].h=h;
        tb[tb_n].accao=defs[i].ac;tb[tb_n].rot=defs[i].r;
        tb_n++;
        x+=defs[i].w+4;
    }
}

static int TB_Hit(int mx,int my){
    for(int i=0;i<tb_n;i++){
        TbBtn* b=&tb[i];
        if(mx>=b->x&&mx<b->x+b->w&&my>=b->y&&my<b->y+b->h)return i;
    }
    return -1;
}

static void Desenhar_MenuBar(void){
    Ret(0,LY_MENU,WIN_W,MENU_H,C_CINZA);
    Ret(0,LY_MENU+MENU_H-1,WIN_W,1,C_SOMBRA);
    Menu_Geometria();
    for(int i=0;i<N_MENUS;i++){
        if(menu_aberto==i){
            Ret(menu_x[i],LY_MENU+2,menu_w[i],MENU_H-4,C_AZUL_SEL);
            Texto(menu_x[i]+7,LY_MENU+6,menu_tit[i],C_BRANCO);
        }else Texto(menu_x[i]+7,LY_MENU+6,menu_tit[i],C_TEXTO);
    }
}

static void Desenhar_Toolbar(void){
    Ret(0,LY_TOOLBAR,WIN_W,TOOLBAR_H,C_CINZA);
    Ret(0,LY_TOOLBAR,WIN_W,1,C_BRANCO);
    Ret(0,LY_TOOLBAR+TOOLBAR_H-1,WIN_W,1,C_SOMBRA);
    for(int i=0;i<tb_n;i++){
        TbBtn* b=&tb[i];
        bool pr=(g_tb_press==i);
        Ret(b->x,b->y,b->w,b->h,pr?C_CINZA_CL:C_CINZA);
        Moldura95(b->x,b->y,b->w,b->h,pr);
        int tx=b->x+(b->w-TextoW(b->rot))/2+(pr?1:0);
        Texto(tx,b->y+7+(pr?1:0),b->rot,C_TEXTO);
    }
}

static void Desenhar_Info(void){
    Ret(0,LY_INFO,WIN_W,INFO_H,C_CINZA);
    Ret(0,LY_INFO,WIN_W,1,C_BRANCO);
    Ret(0,LY_INFO+INFO_H-1,WIN_W,1,C_SOMBRA);

    Celula* ce=&PLAN[CUR_R][CUR_C];
    char b[160];b[0]='\0';
    s_cat(b,sizeof(b),folhas[folha_actual].nome);
    s_cat(b,sizeof(b),"  |  ");
    const char* tn[]={"vazia","numero","texto","formula"};
    s_cat(b,sizeof(b),tn[ce->tipo]);
    if(ce->negrito)s_cat(b,sizeof(b),"  |  negrito");
    if(ce->alin){
        const char* an[]={"","esquerda","centro","direita"};
        s_cat(b,sizeof(b),"  |  ");s_cat(b,sizeof(b),an[ce->alin]);
    }
    if(ce->dec>=0){
        s_cat(b,sizeof(b),"  |  ");num_cat(b,sizeof(b),ce->dec);
        s_cat(b,sizeof(b)," dec");
    }
    s_cat(b,sizeof(b),"  |  larg ");
    num_cat(b,sizeof(b),COLW[CUR_C]);s_cat(b,sizeof(b),"px");
    if(fc_n>0){
        s_cat(b,sizeof(b),"  |  ");num_cat(b,sizeof(b),fc_n);
        s_cat(b,sizeof(b)," regras FC");
    }
    if(ce->erro[0]){s_cat(b,sizeof(b),"  |  ");s_cat(b,sizeof(b),ce->erro);}
    Texto(MX+4,LY_INFO+7,b,ce->erro[0]?C_ERRO:C_MUTED);
}

static void Desenhar_Campos(void){
    Ret(0,LY_CONT,WIN_W,CAMPO_H+2,C_CINZA);
    Ret(0,LY_CONT,WIN_W,1,C_BRANCO);

    char ref[8];Ref_Nome(CUR_C,CUR_R,ref,sizeof(ref));
    Ret(MX,LY_CONT+2,REF_BOX_W,CAMPO_H-2,C_BRANCO);
    Moldura95(MX,LY_CONT+2,REF_BOX_W,CAMPO_H-2,true);
    Texto(MX+(REF_BOX_W-TextoW(ref))/2,LY_CONT+8,ref,C_TEXTO);
    Texto(MX+REF_BOX_W+8,LY_CONT+8,"Conteudo:",C_TEXTO);

    Ret(0,LY_FORM,WIN_W,CAMPO_H+2,C_CINZA);
    Ret(0,LY_FORM+CAMPO_H+1,WIN_W,1,C_SOMBRA);
    Celula* ce=&PLAN[CUR_R][CUR_C];
    Texto(MX+REF_BOX_W+8,LY_FORM+8,"Formula:",
          ce->tipo==CT_FORM?C_FORM:C_MUTED);
}

static void Desenhar_Grid(void){
    Calc_Visiveis();
    Ret(GX,GY,GW,GH,C_BRANCO);

    Ret(GX,GY,HDR_W,HDR_H,C_HDR);
    Moldura95(GX,GY,HDR_W,HDR_H,false);

    int x=CEL_X;
    for(int k=0;k<vis_cols;k++){
        int c=LEFT_C+k;
        bool sel=(c==CUR_C)||(TEMSEL&&c>=SEL_C0&&c<=SEL_C1);
        Ret(x,GY,COLW[c],HDR_H,sel?C_HDR_SEL:C_HDR);
        Moldura95(x,GY,COLW[c],HDR_H,false);
        char l[2];l[0]=(char)('A'+c);l[1]='\0';
        Texto(x+(COLW[c]-TextoW(l))/2,GY+6,l,C_TEXTO);
        x+=COLW[c];
    }

    for(int k=0;k<VIS_ROWS;k++){
        int r=TOP_R+k;
        if(r>=N_ROWS)break;
        int y=CEL_Y+k*ROW_H;
        bool sel=(r==CUR_R)||(TEMSEL&&r>=SEL_R0&&r<=SEL_R1);
        Ret(GX,y,HDR_W,ROW_H,sel?C_HDR_SEL:C_HDR);
        Moldura95(GX,y,HDR_W,ROW_H,false);
        char n[8];n[0]='\0';num_cat(n,sizeof(n),r+1);
        Texto(GX+(HDR_W-TextoW(n))/2,y+5,n,C_TEXTO);
    }

    char buf[CEL_CAP];
    for(int k=0;k<VIS_ROWS;k++){
        int r=TOP_R+k;
        if(r>=N_ROWS)break;
        int y=CEL_Y+k*ROW_H;
        int cx=CEL_X;
        for(int j=0;j<vis_cols;j++){
            int c=LEFT_C+j;
            int cw=COLW[c];
            Celula* ce=&PLAN[r][c];
            bool na=Na_Sel(c,r);
            bool cursor=(c==CUR_C&&r==CUR_R);

            /* fundo: condicional tem prioridade sobre seleccao */
            uint32_t fg=C_TEXTO,bg=0;
            bool fc_ok=FC_Cores(folha_actual,c,r,&fg,&bg);
            if(fc_ok)Ret(cx,y,cw,ROW_H,bg);
            else if(na&&!cursor)Ret(cx,y,cw,ROW_H,C_AZUL_CL);

            Cel_Texto_Visivel(c,r,buf,sizeof(buf));
            if(buf[0]){
                uint32_t cor=fg;
                if(!fc_ok){
                    if(ce->erro[0])cor=C_ERRO;
                    else if(ce->tipo==CT_FORM)cor=C_FORM;
                    else if(ce->tipo==CT_NUM)cor=C_NUM;
                }

                int al=ce->alin;
                if(al==0)al=(ce->tipo==CT_TEXTO)?1:3;

                int maxch=(cw-6)/8;
                if(maxch<1)maxch=1;
                char vis[CEL_CAP];
                s_copy(vis,sizeof(vis),buf);
                if((int)strlen(vis)>maxch){
                    if(ce->tipo!=CT_TEXTO&&al!=1)s_copy(vis,sizeof(vis),"####");
                    else vis[maxch]='\0';
                }
                int tw2=TextoW(vis);
                int tx;
                if(al==1)tx=cx+3;
                else if(al==2)tx=cx+(cw-tw2)/2;
                else tx=cx+cw-tw2-3;
                if(tx<cx+1)tx=cx+1;

                if(ce->negrito)TextoBold(tx,y+5,vis,cor);
                else Texto(tx,y+5,vis,cor);
            }

            Ret(cx+cw-1,y,1,ROW_H,C_GRADE);
            Ret(cx,y+ROW_H-1,cw,1,C_GRADE);
            cx+=cw;
        }
    }

    if(CUR_C>=LEFT_C&&CUR_C<LEFT_C+vis_cols&&
       CUR_R>=TOP_R&&CUR_R<TOP_R+VIS_ROWS){
        int cx=Col_X(CUR_C);
        int cy=CEL_Y+(CUR_R-TOP_R)*ROW_H;
        int cw=COLW[CUR_C];
        Ret(cx,cy,cw,2,C_PRETO);
        Ret(cx,cy+ROW_H-2,cw,2,C_PRETO);
        Ret(cx,cy,2,ROW_H,C_PRETO);
        Ret(cx+cw-2,cy,2,ROW_H,C_PRETO);
        Ret(cx+cw-4,cy+ROW_H-4,4,4,C_PRETO);
    }

    sbv_on=(N_ROWS>VIS_ROWS);
    sbv_x=GX+GW-SB_W;sbv_y=CEL_Y;sbv_h=CEL_H;
    Ret(sbv_x,sbv_y,SB_W,sbv_h,C_CINZA_CL);
    Ret(sbv_x,sbv_y,SB_W,12,C_CINZA);
    Moldura95(sbv_x,sbv_y,SB_W,12,false);
    for(int k=0;k<3;k++)Ret(sbv_x+4+k,sbv_y+7-k,6-k*2,1,C_PRETO);
    Ret(sbv_x,sbv_y+sbv_h-12,SB_W,12,C_CINZA);
    Moldura95(sbv_x,sbv_y+sbv_h-12,SB_W,12,false);
    for(int k=0;k<3;k++)Ret(sbv_x+4+k,sbv_y+sbv_h-7+k,6-k*2,1,C_PRETO);
    if(sbv_on){
        int pista=sbv_h-24;
        int th=pista*VIS_ROWS/N_ROWS;if(th<16)th=16;
        int curso=pista-th;
        int mx=N_ROWS-VIS_ROWS;if(mx<1)mx=1;
        thv_y=sbv_y+12+(curso*TOP_R)/mx;
        thv_h=th;
        Ret(sbv_x+1,thv_y,SB_W-2,th,C_CINZA);
        Moldura95(sbv_x+1,thv_y,SB_W-2,th,false);
    }

    sbh_on=(LEFT_C+vis_cols<N_COLS)||(LEFT_C>0);
    sbh_x=CEL_X;sbh_y=GY+GH-SB_W;sbh_w=CEL_W;
    Ret(sbh_x,sbh_y,sbh_w,SB_W,C_CINZA_CL);
    Ret(sbh_x,sbh_y,12,SB_W,C_CINZA);
    Moldura95(sbh_x,sbh_y,12,SB_W,false);
    for(int k=0;k<3;k++)Ret(sbh_x+7-k,sbh_y+4+k,1,6-k*2,C_PRETO);
    Ret(sbh_x+sbh_w-12,sbh_y,12,SB_W,C_CINZA);
    Moldura95(sbh_x+sbh_w-12,sbh_y,12,SB_W,false);
    for(int k=0;k<3;k++)Ret(sbh_x+sbh_w-7+k,sbh_y+4+k,1,6-k*2,C_PRETO);
    if(sbh_on){
        int pista=sbh_w-24;
        int th=pista*vis_cols/N_COLS;if(th<16)th=16;
        int curso=pista-th;
        int mx=N_COLS-vis_cols;if(mx<1)mx=1;
        thh_x=sbh_x+12+(curso*LEFT_C)/mx;
        thh_w=th;
        Ret(thh_x,sbh_y+1,th,SB_W-2,C_CINZA);
        Moldura95(thh_x,sbh_y+1,th,SB_W-2,false);
    }

    Moldura95(GX,GY,GW,GH,true);
}

static int Hit_SBV(int mx,int my){
    if(mx<sbv_x||mx>=sbv_x+SB_W)return 0;
    if(my<sbv_y||my>=sbv_y+sbv_h)return 0;
    if(my<sbv_y+12)return 1;
    if(my>=sbv_y+sbv_h-12)return 2;
    if(!sbv_on)return 0;
    if(my>=thv_y&&my<thv_y+thv_h)return 5;
    return my<thv_y?3:4;
}
static int Hit_SBH(int mx,int my){
    if(my<sbh_y||my>=sbh_y+SB_W)return 0;
    if(mx<sbh_x||mx>=sbh_x+sbh_w)return 0;
    if(mx<sbh_x+12)return 1;
    if(mx>=sbh_x+sbh_w-12)return 2;
    if(!sbh_on)return 0;
    if(mx>=thh_x&&mx<thh_x+thh_w)return 5;
    return mx<thh_x?3:4;
}

static void Desenhar_Abas(void){
    Ret(0,LY_ABAS,WIN_W,ABAS_H,C_CINZA);
    Ret(0,LY_ABAS,WIN_W,1,C_SOMBRA);

    int x=MX;
    for(int f=0;f<folhas_usadas;f++){
        int w=TextoW(folhas[f].nome)+24;
        bool on=(f==folha_actual);
        int y=LY_ABAS+(on?2:5);
        int h=ABAS_H-(on?2:5);
        Ret(x,y,w,h,on?C_ABA_ON:C_ABA_OFF);
        Moldura95(x,y,w,h,!on);
        Texto(x+12,y+(on?7:5),folhas[f].nome,on?C_TEXTO:C_MUTED);
        if(on)Ret(x,y,w,2,C_AZUL_SEL);
        x+=w+2;
    }
    if(folhas_usadas<N_FOLHAS){
        Ret(x,LY_ABAS+5,26,ABAS_H-5,C_CINZA);
        Moldura95(x,LY_ABAS+5,26,ABAS_H-5,false);
        Texto(x+9,LY_ABAS+10,"+",C_TEXTO);
    }
}

static int Aba_Mais_Hit(int mx,int my){
    if(folhas_usadas>=N_FOLHAS)return 0;
    if(my<LY_ABAS||my>=LY_ABAS+ABAS_H)return 0;
    int x=MX;
    for(int f=0;f<folhas_usadas;f++)x+=TextoW(folhas[f].nome)+24+2;
    return (mx>=x&&mx<x+26)?1:0;
}

static void Desenhar_Status(void){
    int y=LY_STATUS;
    Ret(0,y,WIN_W,WIN_H-y-2,C_CINZA);
    Ret(0,y,WIN_W,1,C_SOMBRA);
    Ret(0,y+1,WIN_W,1,C_BRANCO);

    int p1=MX,w1=330;
    int p2=p1+w1+4,w2=180;
    int p3=p2+w2+4,w3=150;
    int p4=p3+w3+4,w4=WIN_W-p4-MX;

    Moldura95(p1,y+4,w1,18,true);
    Moldura95(p2,y+4,w2,18,true);
    Moldura95(p3,y+4,w3,18,true);
    Moldura95(p4,y+4,w4,18,true);

    Texto(p1+6,y+9,status_msg,C_TEXTO);

    char b[96];b[0]='\0';
    if(conta_seleccao>0){
        s_cat(b,sizeof(b),"Soma ");
        char v[32];Formatar_Valor(v,sizeof(v),soma_seleccao,2);
        s_cat(b,sizeof(b),v);
        s_cat(b,sizeof(b),"  n=");num_cat(b,sizeof(b),conta_seleccao);
    }else s_cat(b,sizeof(b),"(sem numeros)");
    Texto(p2+6,y+9,b,C_TEXTO);

    b[0]='\0';
    num_cat(b,sizeof(b),total_formulas);s_cat(b,sizeof(b)," form");
    if(total_erros){
        s_cat(b,sizeof(b)," | ");num_cat(b,sizeof(b),total_erros);
        s_cat(b,sizeof(b)," erro");
    }
    Texto(p3+6,y+9,b,total_erros?C_ERRO:C_MUTED);

    b[0]='\0';
    if(modificado)s_cat(b,sizeof(b),"[MOD] ");
    if(caminho_atual[0])s_cat(b,sizeof(b),caminho_atual);
    else s_cat(b,sizeof(b),"(sem nome)");
    if(strlen(b)>28)b[28]='\0';
    Texto(p4+6,y+9,b,modificado?0x802020:C_MUTED);

    Texto(MX,y+28,"F2 edita | Ctrl+C X V S O N B | Del limpa | Chart faz grafico da seleccao",
          C_MUTED);
}

static void Desenhar_MenuAberto(void){
    if(menu_aberto<0)return;
    int mi=menu_aberto;
    int x,y,w,h;Menu_Rect(mi,&x,&y,&w,&h);
    Ret(x+3,y+3,w,h,C_SOMBRA_ES);
    Ret(x,y,w,h,C_CINZA);
    Moldura95(x,y,w,h,false);
    for(int i=0;i<menu_n[mi];i++){
        int iy=y+3+i*MENU_ITEM_H;
        const char* t=menus[mi][i].texto;
        if(strcmp(t,"-")==0){
            Ret(x+6,iy+MENU_ITEM_H/2,w-12,1,C_SOMBRA);
            Ret(x+6,iy+MENU_ITEM_H/2+1,w-12,1,C_BRANCO);
            continue;
        }
        if(menu_hover==i){
            Ret(x+3,iy,w-6,MENU_ITEM_H,C_AZUL_SEL);
            Texto(x+16,iy+7,t,C_BRANCO);
        }else Texto(x+16,iy+7,t,C_TEXTO);
        int ac=menus[mi][i].accao;
        bool mk=(ac==AC_NEGRITO&&PLAN[CUR_R][CUR_C].negrito);
        if(mk)Texto(x+5,iy+7,"*",menu_hover==i?C_BRANCO:C_TEXTO);
    }
}

/* --- rectangulos dos dialogos --- */
static void Dlg_Rect(int* x,int* y,int* w,int* h){
    if(dialogo==DLG_PROPS){*w=420;*h=250;}
    else if(dialogo==DLG_SOBRE){*w=440;*h=210;}
    else if(dialogo==DLG_FC){*w=460;*h=280;}
    else if(dialogo==DLG_FCLISTA){*w=480;*h=300;}
    else {*w=340;*h=130;}
    *x=(WIN_W-*w)/2;
    *y=(WIN_H-*h)/2-20;
}

static void Desenhar_Dialogo(void){
    if(dialogo==DLG_NENHUM)return;
    int x,y,w,h;Dlg_Rect(&x,&y,&w,&h);
    Ret(x+4,y+4,w,h,C_SOMBRA_ES);
    Ret(x,y,w,h,C_CINZA);
    Moldura95(x,y,w,h,false);
    Ret(x+2,y+2,w-4,22,C_AZUL_SEL);
    const char* tit="Dialogo";
    if(dialogo==DLG_PROPS)tit="Propriedades";
    else if(dialogo==DLG_SOBRE)tit="Sobre a Planilha";
    else if(dialogo==DLG_FC)tit="Nova regra condicional";
    else if(dialogo==DLG_FCLISTA)tit="Regras condicionais";
    else if(dialogo==DLG_NOME)tit="Renomear folha";
    Texto(x+8,y+8,tit,C_BRANCO);

    if(dialogo==DLG_PROPS){
        char b[128];int yy=y+36;
        int usadas=0;
        for(int f=0;f<folhas_usadas;f++)
            for(int r=0;r<N_ROWS;r++)
                for(int c=0;c<N_COLS;c++)
                    if(folhas[f].cel[r][c].tipo!=CT_VAZIA)usadas++;
        b[0]='\0';s_cat(b,sizeof(b),"Ficheiro: ");
        s_cat(b,sizeof(b),caminho_atual[0]?caminho_atual:"(sem nome)");
        Texto(x+12,yy,b,C_TEXTO);yy+=20;
        b[0]='\0';s_cat(b,sizeof(b),"Folhas: ");num_cat(b,sizeof(b),folhas_usadas);
        s_cat(b,sizeof(b)," de ");num_cat(b,sizeof(b),N_FOLHAS);
        Texto(x+12,yy,b,C_TEXTO);yy+=18;
        b[0]='\0';s_cat(b,sizeof(b),"Grelha por folha: ");
        num_cat(b,sizeof(b),N_COLS);s_cat(b,sizeof(b)," x ");
        num_cat(b,sizeof(b),N_ROWS);
        Texto(x+12,yy,b,C_TEXTO);yy+=18;
        b[0]='\0';s_cat(b,sizeof(b),"Celulas usadas: ");num_cat(b,sizeof(b),usadas);
        Texto(x+12,yy,b,C_TEXTO);yy+=18;
        b[0]='\0';s_cat(b,sizeof(b),"Formulas: ");num_cat(b,sizeof(b),total_formulas);
        Texto(x+12,yy,b,C_TEXTO);yy+=18;
        b[0]='\0';s_cat(b,sizeof(b),"Erros: ");num_cat(b,sizeof(b),total_erros);
        Texto(x+12,yy,b,total_erros?C_ERRO:C_TEXTO);yy+=18;
        b[0]='\0';s_cat(b,sizeof(b),"Regras condicionais: ");num_cat(b,sizeof(b),fc_n);
        Texto(x+12,yy,b,C_TEXTO);yy+=18;
        b[0]='\0';s_cat(b,sizeof(b),"Soma da seleccao: ");
        char v[32];Formatar_Valor(v,sizeof(v),soma_seleccao,2);
        s_cat(b,sizeof(b),v);
        Texto(x+12,yy,b,C_TEXTO);yy+=18;
        Texto(x+12,yy,modificado?"Estado: modificado":"Estado: guardado",
              modificado?0x802020:0x206020);
    }
    else if(dialogo==DLG_SOBRE){
        Texto(x+16,y+40,"Planilha LBF v2.0",C_TEXTO);
        Texto(x+16,y+60,"Folha de calculo do LBF-OS 64 bits",C_MUTED);
        Texto(x+16,y+80,"4 folhas, graficos, formatacao condicional.",C_MUTED);
        Texto(x+16,y+96,"Formulas: =B2*C2  =SOMA(D2:D4)",C_MUTED);
        Texto(x+16,y+112,"Entre folhas: =Folha2!A1",C_MUTED);
        Texto(x+16,y+128,"Funcoes: SOMA MEDIA MIN MAX CONT ABS",C_MUTED);
        Texto(x+16,y+144,"         RAIZ POT ARRED INT SE NEG",C_MUTED);
        Texto(x+16,y+160,"Chart: seleccione e escolha o tipo.",C_MUTED);
    }
    else if(dialogo==DLG_FC){
        static const char* tipos[6]={
            "Maior que","Menor que","Igual a","Entre","Texto contem","Duplicados"
        };
        Texto(x+12,y+34,"Tipo de regra:",C_TEXTO);
        for(int i=0;i<6;i++){
            int bx=x+12+(i%3)*146;
            int by=y+52+(i/3)*28;
            bool on=(fc_tipo_sel==i);
            Ret(bx,by,140,24,on?C_AZUL_SEL:C_CINZA);
            Moldura95(bx,by,140,24,!on);
            Texto(bx+8,by+8,tipos[i],on?C_BRANCO:C_TEXTO);
        }
        Texto(x+12,y+118,"Valor 1 / texto:",C_TEXTO);
        Texto(x+12,y+148,"Valor 2 (Entre):",C_TEXTO);
        Texto(x+12,y+178,"Cor:",C_TEXTO);
        for(int i=0;i<6;i++){
            int bx=x+60+i*36;
            int by=y+174;
            Ret(bx,by,30,22,fc_paleta[i]);
            Moldura95(bx,by,30,22,true);
            if(fc_cor_sel==i){
                Ret(bx-2,by-2,34,2,C_PRETO);
                Ret(bx-2,by+22,34,2,C_PRETO);
                Ret(bx-2,by-2,2,26,C_PRETO);
                Ret(bx+30,by-2,2,26,C_PRETO);
            }
            Texto(bx+11,by+7,"A",fc_texto[i]);
        }
        char b[96];b[0]='\0';
        s_cat(b,sizeof(b),"Intervalo: ");
        char a[8],bb[8];
        Ref_Nome(SEL_C0,SEL_R0,a,sizeof(a));
        Ref_Nome(SEL_C1,SEL_R1,bb,sizeof(bb));
        s_cat(b,sizeof(b),a);s_cat(b,sizeof(b),":");s_cat(b,sizeof(b),bb);
        Texto(x+12,y+208,b,C_MUTED);
    }
    else if(dialogo==DLG_FCLISTA){
        static const char* tipos[6]={
            "Maior","Menor","Igual","Entre","Contem","Duplic"
        };
        if(fc_n==0){
            Texto(x+16,y+50,"Nenhuma regra definida.",C_MUTED);
            Texto(x+16,y+70,"Format > Condicional: nova regra",C_MUTED);
        }else{
            int yy=y+36;
            for(int i=0;i<fc_n&&i<10;i++){
                RegraFC* g=&fc[i];
                char b[128];b[0]='\0';
                num_cat(b,sizeof(b),i+1);s_cat(b,sizeof(b),". ");
                s_cat(b,sizeof(b),folhas[g->folha].nome);
                s_cat(b,sizeof(b)," ");
                char a[8],bb[8];
                Ref_Nome(g->c0,g->r0,a,sizeof(a));
                Ref_Nome(g->c1,g->r1,bb,sizeof(bb));
                s_cat(b,sizeof(b),a);s_cat(b,sizeof(b),":");s_cat(b,sizeof(b),bb);
                s_cat(b,sizeof(b),"  ");
                s_cat(b,sizeof(b),tipos[g->tipo<6?g->tipo:0]);
                s_cat(b,sizeof(b)," ");
                if(g->tipo==FC_CONTEM||g->tipo==FC_DUPLIC){
                    s_cat(b,sizeof(b),g->txt);
                }else{
                    char v[24];Formatar_Valor(v,sizeof(v),g->v1,2);
                    s_cat(b,sizeof(b),v);
                    if(g->tipo==FC_ENTRE){
                        s_cat(b,sizeof(b),"..");
                        Formatar_Valor(v,sizeof(v),g->v2,2);
                        s_cat(b,sizeof(b),v);
                    }
                }
                Ret(x+12,yy,14,12,g->cor_fundo);
                Moldura95(x+12,yy,14,12,true);
                Texto(x+32,yy+2,b,C_TEXTO);
                yy+=20;
            }
        }
    }
    else if(dialogo==DLG_NOME){
        Texto(x+12,y+38,"Nome da folha:",C_TEXTO);
        Texto(x+12,y+78,"Enter confirma, Esc cancela.",C_MUTED);
    }

    /* botoes */
    int bw=90,bh=26;
    int bx=x+w-bw-12,by=y+h-bh-12;
    if(dialogo==DLG_FC){
        int cx=bx-bw-8;
        Ret(cx,by,bw,bh,C_CINZA);
        Moldura95(cx,by,bw,bh,false);
        Texto(cx+(bw-TextoW("Aplicar"))/2,by+9,"Aplicar",C_TEXTO);
    }
    Ret(bx,by,bw,bh,C_CINZA);
    Moldura95(bx,by,bw,bh,false);
    Texto(bx+(bw-TextoW("Fechar"))/2,by+9,"Fechar",C_TEXTO);
}

/* devolve: 1 fechar, 2 aplicar, 3 tipo(idx em out), 4 cor(idx), 5 dentro, 6 fora */
static int Hit_Dialogo(int mx,int my,int* out){
    if(dialogo==DLG_NENHUM)return 0;
    int x,y,w,h;Dlg_Rect(&x,&y,&w,&h);
    int bw=90,bh=26;
    int bx=x+w-bw-12,by=y+h-bh-12;

    if(dialogo==DLG_FC){
        int cx=bx-bw-8;
        if(mx>=cx&&mx<cx+bw&&my>=by&&my<by+bh)return 2;
        for(int i=0;i<6;i++){
            int tx=x+12+(i%3)*146;
            int ty=y+52+(i/3)*28;
            if(mx>=tx&&mx<tx+140&&my>=ty&&my<ty+24){if(out)*out=i;return 3;}
        }
        for(int i=0;i<6;i++){
            int cx2=x+60+i*36;
            int cy2=y+174;
            if(mx>=cx2&&mx<cx2+30&&my>=cy2&&my<cy2+22){if(out)*out=i;return 4;}
        }
    }
    if(mx>=bx&&mx<bx+bw&&my>=by&&my<by+bh)return 1;
    if(mx>=x&&mx<x+w&&my>=y&&my<y+h)return 5;
    return 6;
}

static void Draw_Edit_Manual(int x,int y,int w,int h,const char* txt,bool foco){
    Ret(x,y,w,h,C_BRANCO);
    Moldura95(x,y,w,h,true);
    int maxch=(w-12)/8;
    if(maxch<1)maxch=1;
    if(maxch>150)maxch=150;
    char buf[160];
    s_copy(buf,sizeof(buf),txt?txt:"");
    int ln=(int)strlen(buf);
    if(ln>maxch){
        int off=ln-maxch;
        for(int i=0;i<maxch;i++)buf[i]=buf[off+i];
        buf[maxch]='\0';
    }
    Texto(x+5,y+(h-8)/2,buf,C_TEXTO);
    if(foco){
        int cx=x+5+TextoW(buf);
        if(cx<x+w-5)Ret(cx,y+3,1,h-6,C_PRETO);
    }
}

static void Repor_Campos(void){
    if(EditConteudo)
        Draw_Edit_Manual(EditConteudo->Left,EditConteudo->Top,
                         EditConteudo->Width,EditConteudo->Height,
                         edit_text(EditConteudo),
                         MyApp.ActiveFocus==EditConteudo);
    if(EditFormula)
        Draw_Edit_Manual(EditFormula->Left,EditFormula->Top,
                         EditFormula->Width,EditFormula->Height,
                         edit_text(EditFormula),
                         MyApp.ActiveFocus==EditFormula);
    if(campo_activo==3&&EditPath)
        Draw_Edit_Manual(EditPath->Left,EditPath->Top,
                         EditPath->Width,EditPath->Height,
                         edit_text(EditPath),true);
    if(dialogo==DLG_FC){
        if(EditFC1)
            Draw_Edit_Manual(EditFC1->Left,EditFC1->Top,
                             EditFC1->Width,EditFC1->Height,
                             edit_text(EditFC1),MyApp.ActiveFocus==EditFC1);
        if(EditFC2)
            Draw_Edit_Manual(EditFC2->Left,EditFC2->Top,
                             EditFC2->Width,EditFC2->Height,
                             edit_text(EditFC2),MyApp.ActiveFocus==EditFC2);
    }
    if(dialogo==DLG_NOME&&EditNome)
        Draw_Edit_Manual(EditNome->Left,EditNome->Top,
                         EditNome->Width,EditNome->Height,
                         edit_text(EditNome),true);
}

static void Flush_Grafico(void){
    if(my_app_slot<0||!MyApp.MainWindow)return;
    gui_draw_form((TForm*)MyApp.MainWindow);
    gui_render_form((TForm*)MyApp.MainWindow);

    Desenhar_MenuBar();
    Desenhar_Toolbar();
    Desenhar_Info();
    Desenhar_Campos();
    Desenhar_Grid();
    Desenhar_Abas();
    Desenhar_Status();

    Repor_Campos();

    Desenhar_MenuAberto();
    Desenhar_Grafico();
    Desenhar_Dialogo();
    if(dialogo!=DLG_NENHUM)Repor_Campos();

    OS_IPC_FlipBuffers(my_app_slot,WIN_W,WIN_H);
}

static void Renderizar(void){
    Clamp_Scroll();
    Actualizar_Resumo();
    Flush_Grafico();
}

/* ============================================================================
   [14] TECLADO
============================================================================ */

static void Mover_Cursor(int dc,int dr,bool estender){
    int nc=CUR_C+dc,nr=CUR_R+dr;
    if(nc<0)nc=0;if(nc>=N_COLS)nc=N_COLS-1;
    if(nr<0)nr=0;if(nr>=N_ROWS)nr=N_ROWS-1;
    if(estender||shift_on){
        if(!TEMSEL){SEL_C0=CUR_C;SEL_R0=CUR_R;TEMSEL=true;}
        SEL_C1=nc;SEL_R1=nr;
    }else{
        TEMSEL=false;
        SEL_C0=SEL_C1=nc;SEL_R0=SEL_R1=nr;
    }
    CUR_C=nc;CUR_R=nr;
    Scroll_Para_Cursor();
    Sincronizar_Campos();
    Actualizar_Resumo();
}

static bool Handle_Key(char key){
    if(key==0)return false;
    unsigned char k=(unsigned char)key;

    if(k==K_SHIFT_ON){shift_on=true;return true;}
    if(k==K_SHIFT_OFF){shift_on=false;return true;}
    if(k==K_CTRL_ON){ctrl_on=true;return true;}
    if(k==K_CTRL_OFF){ctrl_on=false;return true;}

    if(ctrl_on){
        unsigned char b=k;
        if(b>='a'&&b<='z')b-=32;
        if(b>='A'&&b<='Z'){
            switch(b){
                case 'C':Copiar();return true;
                case 'X':Recortar();return true;
                case 'V':Colar();return true;
                case 'A':Selecionar_Tudo();return true;
                case 'S':Salvar();return true;
                case 'O':Abrir_Campo_Path(false);return true;
                case 'N':Novo();return true;
                case 'B':Aplicar_Formato(AC_NEGRITO);return true;
                case 'G':Grafico_Criar(GR_BARRAS);return true;
                default:break;
            }
        }
        else if(k>=1&&k<=26&&k!=8&&k!=9&&k!=10&&k!=13){
            switch(k){
                case 3:Copiar();return true;
                case 24:Recortar();return true;
                case 22:Colar();return true;
                case 1:Selecionar_Tudo();return true;
                case 19:Salvar();return true;
                case 15:Abrir_Campo_Path(false);return true;
                case 14:Novo();return true;
                default:break;
            }
        }
        return true;
    }

    if(k==K_ESC){
        if(graf_visivel){Grafico_Fechar();return true;}
        if(dialogo!=DLG_NENHUM){
            dialogo=DLG_NENHUM;campo_activo=0;MyApp.ActiveFocus=NULL;
            Sincronizar_Campos();return true;
        }
        if(menu_aberto>=0){Menu_Fechar();return true;}
        if(campo_activo){Cancelar_Edicao();return true;}
        TEMSEL=false;Actualizar_Resumo();return true;
    }

    if(k==13||k==10){
        if(dialogo==DLG_FC){FC_Confirmar();return true;}
        if(dialogo==DLG_NOME){
            char nm[20];
            s_copy(nm,sizeof(nm),edit_text(EditNome));
            if(nm[0]){
                s_copy(folhas[folha_actual].nome,sizeof(folhas[folha_actual].nome),nm);
                modificado=true;
                Set_Status("Folha renomeada.");
            }
            dialogo=DLG_NENHUM;campo_activo=0;MyApp.ActiveFocus=NULL;
            return true;
        }
        if(dialogo!=DLG_NENHUM){
            dialogo=DLG_NENHUM;campo_activo=0;MyApp.ActiveFocus=NULL;
            return true;
        }
        if(campo_activo==3){
            if(salvando_como)Salvar();else Abrir();
            return true;
        }
        if(campo_activo){Confirmar_Edicao();return true;}
        Comecar_Edicao(1);return true;
    }

    if(k==K_F2){Comecar_Edicao(1);return true;}

    if(campo_activo)return false;
    if(dialogo!=DLG_NENHUM)return true;
    if(graf_visivel)return true;

    switch(k){
        case K_LEFT:Mover_Cursor(-1,0,false);return true;
        case K_RIGHT:Mover_Cursor(1,0,false);return true;
        case K_UP:Mover_Cursor(0,-1,false);return true;
        case K_DOWN:Mover_Cursor(0,1,false);return true;
        case K_HOME:CUR_C=0;TEMSEL=false;Scroll_Para_Cursor();
                    Sincronizar_Campos();return true;
        case K_END:CUR_C=N_COLS-1;TEMSEL=false;Scroll_Para_Cursor();
                   Sincronizar_Campos();return true;
        case K_PGUP:Mover_Cursor(0,-VIS_ROWS,false);return true;
        case K_PGDN:Mover_Cursor(0,VIS_ROWS,false);return true;
        case K_DELETE:Limpar_Sel();return true;
        case 9:Mover_Cursor(1,0,false);return true;
        default:break;
    }

    /* Alt-like: F1..F4 nao existem, usamos Tab com ctrl para folhas */
    if(k=='='){Comecar_Edicao(2);return true;}

    if((k>=32&&k<=126)||k>=0x80){
        char b[2]={(char)k,'\0'};
        campo_activo=1;
        if(EditConteudo){
            GUI_Edit_SetText(EditConteudo,b);
            MyApp.ActiveFocus=EditConteudo;
            if(EditConteudo->KernelHandle)
                g_focused_control=(void*)EditConteudo->KernelHandle;
        }
        Set_Status("Conteudo: escreva e Enter.");
        return true;
    }
    return false;
}

/* ============================================================================
   [15] IPC E LAYOUT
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
    EditConteudo=GUI_CreateEdit(&MyApp,CAMPO_X,LY_CONT+2,CAMPO_W,CAMPO_H-2,"",NULL);
    EditFormula =GUI_CreateEdit(&MyApp,CAMPO_X,LY_FORM+2,CAMPO_W,CAMPO_H-2,"",NULL);
    EditPath    =GUI_CreateEdit(&MyApp,MX+60,LY_INFO+1,WIN_W-MX*2-64,20,"",NULL);
    EditFC1     =GUI_CreateEdit(&MyApp,0,0,10,10,"",NULL);
    EditFC2     =GUI_CreateEdit(&MyApp,0,0,10,10,"",NULL);
    EditNome    =GUI_CreateEdit(&MyApp,0,0,10,10,"",NULL);
}

static void Posicionar_Campos(void){
    if(EditPath&&EditPath->KernelHandle)
        gui_set_prop((void*)EditPath->KernelHandle,PROP_VISIBLE,campo_activo==3?1:0);

    if(EditFC1&&EditFC1->KernelHandle){
        if(dialogo==DLG_FC){
            int x,y,w,h;Dlg_Rect(&x,&y,&w,&h);
            EditFC1->Left=x+140;EditFC1->Top=y+114;
            EditFC1->Width=w-156;EditFC1->Height=22;
            gui_set_prop((void*)EditFC1->KernelHandle,PROP_VISIBLE,1);
            gui_set_prop((void*)EditFC1->KernelHandle,PROP_LEFT,x+140);
            gui_set_prop((void*)EditFC1->KernelHandle,PROP_TOP,y+114);
            gui_set_prop((void*)EditFC1->KernelHandle,PROP_WIDTH,w-156);
            gui_set_prop((void*)EditFC1->KernelHandle,PROP_HEIGHT,22);
        }else gui_set_prop((void*)EditFC1->KernelHandle,PROP_VISIBLE,0);
    }
    if(EditFC2&&EditFC2->KernelHandle){
        if(dialogo==DLG_FC){
            int x,y,w,h;Dlg_Rect(&x,&y,&w,&h);
            EditFC2->Left=x+140;EditFC2->Top=y+144;
            EditFC2->Width=w-156;EditFC2->Height=22;
            gui_set_prop((void*)EditFC2->KernelHandle,PROP_VISIBLE,1);
            gui_set_prop((void*)EditFC2->KernelHandle,PROP_LEFT,x+140);
            gui_set_prop((void*)EditFC2->KernelHandle,PROP_TOP,y+144);
            gui_set_prop((void*)EditFC2->KernelHandle,PROP_WIDTH,w-156);
            gui_set_prop((void*)EditFC2->KernelHandle,PROP_HEIGHT,22);
        }else gui_set_prop((void*)EditFC2->KernelHandle,PROP_VISIBLE,0);
    }
    if(EditNome&&EditNome->KernelHandle){
        if(dialogo==DLG_NOME){
            int x,y,w,h;Dlg_Rect(&x,&y,&w,&h);
            EditNome->Left=x+120;EditNome->Top=y+34;
            EditNome->Width=w-136;EditNome->Height=22;
            gui_set_prop((void*)EditNome->KernelHandle,PROP_VISIBLE,1);
            gui_set_prop((void*)EditNome->KernelHandle,PROP_LEFT,x+120);
            gui_set_prop((void*)EditNome->KernelHandle,PROP_TOP,y+34);
            gui_set_prop((void*)EditNome->KernelHandle,PROP_WIDTH,w-136);
            gui_set_prop((void*)EditNome->KernelHandle,PROP_HEIGHT,22);
        }else gui_set_prop((void*)EditNome->KernelHandle,PROP_VISIBLE,0);
    }
}

static TGUIControl* Campo_Em(int rx,int ry){
    TGUIControl* lista[6]={EditConteudo,EditFormula,EditPath,EditFC1,EditFC2,EditNome};
    bool vis[6]={true,true,campo_activo==3,dialogo==DLG_FC,dialogo==DLG_FC,dialogo==DLG_NOME};
    for(int i=0;i<6;i++){
        TGUIControl* c=lista[i];
        if(!c||!vis[i])continue;
        if(rx>=c->Left&&rx<c->Left+c->Width&&
           ry>=c->Top&&ry<c->Top+c->Height)return c;
    }
    return NULL;
}

static int Campo_Indice(TGUIControl* c){
    if(c==EditConteudo)return 1;
    if(c==EditFormula)return 2;
    if(c==EditPath)return 3;
    if(c==EditFC1)return 4;
    if(c==EditFC2)return 5;
    if(c==EditNome)return 6;
    return 0;
}

/* ============================================================================
   [16] MAIN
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

    for(int f=0;f<N_FOLHAS;f++){
        Init_Folha(f);
        char nm[20];nm[0]='\0';
        s_cat(nm,sizeof(nm),"Folha");num_cat(nm,sizeof(nm),f+1);
        s_copy(folhas[f].nome,sizeof(folhas[f].nome),nm);
    }
    folhas_usadas=1;
    folha_actual=0;

    Menu_Geometria();
    Criar_Layout();
    Montar_Toolbar();
    Calc_Visiveis();

    if(argc>=2&&argv[1]&&argv[1][0]){
        GUI_Edit_SetText(EditPath,argv[1]);
        Abrir();
    }else{
        /* exemplo com dados para grafico e regra condicional */
        Cel_Definir(0,0,"Produto");Cel_Definir(1,0,"Preco");
        Cel_Definir(2,0,"Qtd");Cel_Definir(3,0,"Total");
        for(int c=0;c<4;c++)PLAN[0][c].negrito=1;
        Cel_Definir(0,1,"Caderno");Cel_Definir(1,1,"12.50");
        Cel_Definir(2,1,"3");Cel_Definir(3,1,"=B2*C2");
        Cel_Definir(0,2,"Caneta");Cel_Definir(1,2,"2.30");
        Cel_Definir(2,2,"10");Cel_Definir(3,2,"=B3*C3");
        Cel_Definir(0,3,"Mochila");Cel_Definir(1,3,"89.90");
        Cel_Definir(2,3,"1");Cel_Definir(3,3,"=B4*C4");
        Cel_Definir(0,4,"Lapis");Cel_Definir(1,4,"1.20");
        Cel_Definir(2,4,"20");Cel_Definir(3,4,"=B5*C5");
        Cel_Definir(0,6,"TOTAL");PLAN[6][0].negrito=1;
        Cel_Definir(3,6,"=SOMA(D2:D5)");PLAN[6][3].negrito=1;
        Cel_Definir(0,7,"Media");
        Cel_Definir(3,7,"=MEDIA(D2:D5)");

        /* regra condicional: totais acima de 30 ficam verdes */
        fc[0].activa=true;
        fc[0].tipo=FC_MAIOR;
        fc[0].v1=30;fc[0].v2=0;
        fc[0].txt[0]='\0';
        fc[0].cor_fundo=fc_paleta[1];
        fc[0].cor_texto=fc_texto[1];
        fc[0].c0=3;fc[0].c1=3;
        fc[0].r0=1;fc[0].r1=4;
        fc[0].folha=0;
        fc_n=1;

        /* segunda folha com referencia cruzada */
        folhas_usadas=2;
        folha_actual=1;
        Cel_Definir(0,0,"Resumo");PLAN[0][0].negrito=1;
        Cel_Definir(0,2,"Total da Folha1");
        Cel_Definir(1,2,"=Folha1!D7");
        folha_actual=0;

        Recalcular_Tudo();
        Set_Status("Exemplo. Seleccione A1:D5 e Chart > barras.");
    }

    campo_activo=0;
    MyApp.ActiveFocus=NULL;
    Sincronizar_Campos();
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
                arrastando_sel=false;arrastando_sb=false;
                arrastando_col=-1;ctrl_on=false;shift_on=false;
                g_clique_nosso=false;g_press_ativa=false;
            }
            redraw=true;
        }

        if(arrastando_sb&&sbv_on){
            mouse_t mm;get_mouse(&mm);
            if(mm.buttons&1){
                int ly=(int)mm.y-IPC_WINDOW_LIST[my_app_slot].y;
                int alvo=ly-sb_offset;
                int pista=sbv_h-24;
                int curso=pista-thv_h;
                if(curso>0){
                    int rel=alvo-(sbv_y+12);
                    if(rel<0)rel=0;if(rel>curso)rel=curso;
                    int mx=N_ROWS-VIS_ROWS;if(mx<1)mx=1;
                    int novo=(rel*mx)/curso;
                    if(novo!=TOP_R){TOP_R=novo;Clamp_Scroll();redraw=true;}
                }
            }else arrastando_sb=false;
        }

        if(arrastando_col>=0){
            mouse_t mm;get_mouse(&mm);
            if(mm.buttons&1){
                int lx=(int)mm.x-IPC_WINDOW_LIST[my_app_slot].x;
                int nw=col_arrasto_w0+(lx-col_arrasto_x0);
                if(nw<30)nw=30;
                if(nw>300)nw=300;
                if(nw!=COLW[arrastando_col]){
                    COLW[arrastando_col]=nw;
                    Clamp_Scroll();redraw=true;
                }
            }else arrastando_col=-1;
        }

        if(menu_aberto>=0&&g_press_ativa){
            int hh=Hit_MenuItem(g_mx,g_my);
            if(hh!=menu_hover){menu_hover=hh;redraw=true;}
        }

        if(focado){
            char key=Obter_Tecla();
            if(key!=0){
                if(menu_aberto>=0){
                    unsigned char k=(unsigned char)key;
                    int n=menu_n[menu_aberto];
                    if(k==K_DOWN){
                        int i=menu_hover;
                        for(int t=0;t<n;t++){
                            i=(i+1)%n;
                            if(strcmp(menus[menu_aberto][i].texto,"-")!=0)break;
                        }
                        menu_hover=i;
                    }else if(k==K_UP){
                        int i=menu_hover<0?0:menu_hover;
                        for(int t=0;t<n;t++){
                            i=(i-1+n)%n;
                            if(strcmp(menus[menu_aberto][i].texto,"-")!=0)break;
                        }
                        menu_hover=i;
                    }else if(k==K_LEFT)Menu_Abrir((menu_aberto-1+N_MENUS)%N_MENUS);
                    else if(k==K_RIGHT)Menu_Abrir((menu_aberto+1)%N_MENUS);
                    else if(k==13||k==10){
                        if(menu_hover>=0){
                            int ac=menus[menu_aberto][menu_hover].accao;
                            Menu_Fechar();Executar_Accao(ac);
                        }
                    }else if(k==K_ESC)Menu_Fechar();
                }
                else if(!Handle_Key(key))GUI_ProcessKeyboard(&MyApp,key);
                redraw=true;
            }
        }

        if(IPC_WINDOW_LIST[my_app_slot].has_click_event==1){
            IPC_WINDOW_LIST[my_app_slot].has_click_event=0;
            g_quiet=0;

            if(focado){
                int rx=IPC_WINDOW_LIST[my_app_slot].local_click_x;
                int ry=IPC_WINDOW_LIST[my_app_slot].local_click_y;
                g_ultimo_x=rx;g_ultimo_y=ry;g_mx=rx;g_my=ry;

                if(g_press_ativa){
                    /* reenvio: so arrastos */
                    if(arrastando_sel){
                        int gc,gr;
                        if(Grid_Hit(rx,ry,&gc,&gr)){
                            SEL_C1=gc;SEL_R1=gr;
                            TEMSEL=(SEL_C0!=SEL_C1||SEL_R0!=SEL_R1);
                            Actualizar_Resumo();
                            redraw=true;
                        }
                    }
                    else if(campo_down){
                        TGUIControl* c=Campo_Em(rx,ry);
                        if(c){
                            events_process_mouse(rx,ry,1,0);
                            GUI_ProcessMouseClick(&MyApp,rx,ry);
                            redraw=true;
                        }
                    }
                }
                else{
                    g_press_ativa=true;
                    int dout=0;

                    /* 1: grafico (overlay mais alto) */
                    if(graf_visivel){
                        int z=Graf_Hit(rx,ry);
                        g_clique_nosso=true;g_hold=0;
                        if(z==1||z==3)Grafico_Fechar();
                        redraw=true;
                    }
                    /* 2: dialogo */
                    else if(dialogo!=DLG_NENHUM){
                        g_clique_nosso=true;g_hold=0;
                        int z=Hit_Dialogo(rx,ry,&dout);
                        if(z==1){
                            dialogo=DLG_NENHUM;campo_activo=0;
                            MyApp.ActiveFocus=NULL;Sincronizar_Campos();
                        }
                        else if(z==2)FC_Confirmar();
                        else if(z==3){fc_tipo_sel=dout;}
                        else if(z==4){fc_cor_sel=dout;}
                        else if(z==6){
                            dialogo=DLG_NENHUM;campo_activo=0;
                            MyApp.ActiveFocus=NULL;Sincronizar_Campos();
                        }
                        else if(z==5){
                            TGUIControl* c=Campo_Em(rx,ry);
                            if(c){
                                g_clique_nosso=false;
                                campo_down=true;
                                MyApp.ActiveFocus=c;
                                if(c->KernelHandle)
                                    g_focused_control=(void*)c->KernelHandle;
                                campo_activo=Campo_Indice(c);
                                events_process_mouse(rx,ry,1,0);
                                GUI_Edit_MousePos(c,rx-c->Left,false);
                            }
                        }
                        redraw=true;
                    }
                    /* 3: menu */
                    else if(Menu_TratarClique(rx,ry)){
                        g_clique_nosso=true;g_hold=0;redraw=true;
                    }
                    else{
                        int tbi=TB_Hit(rx,ry);
                        if(tbi>=0){
                            g_clique_nosso=true;
                            g_tb_press=tbi;g_hold=4;
                            Executar_Accao(tb[tbi].accao);
                            redraw=true;
                        }
                        else{
                            TGUIControl* c=Campo_Em(rx,ry);
                            if(c){
                                g_clique_nosso=false;
                                campo_down=true;g_hold=0;
                                MyApp.ActiveFocus=c;
                                if(c->KernelHandle)
                                    g_focused_control=(void*)c->KernelHandle;
                                campo_activo=Campo_Indice(c);
                                events_process_mouse(rx,ry,1,0);
                                GUI_Edit_MousePos(c,rx-c->Left,false);
                                redraw=true;
                            }
                            else{
                                int aba=Aba_Hit(rx,ry);
                                int mais=Aba_Mais_Hit(rx,ry);
                                int bv=Hit_SBV(rx,ry);
                                int bh=Hit_SBH(rx,ry);
                                int borda=Hdr_Borda_Hit(rx,ry);
                                int hc=Hdr_Col_Hit(rx,ry);
                                int hr=Hdr_Linha_Hit(rx,ry);
                                int gc=-1,gr=-1;
                                bool no_g=Grid_Hit(rx,ry,&gc,&gr);

                                if(aba>=0){
                                    g_clique_nosso=true;g_hold=0;
                                    Mudar_Folha(aba);redraw=true;
                                }
                                else if(mais){
                                    g_clique_nosso=true;g_hold=0;
                                    Executar_Accao(AC_FOLHA_NOVA);redraw=true;
                                }
                                else if(bv){
                                    g_clique_nosso=true;g_hold=0;
                                    int mx=N_ROWS-VIS_ROWS;if(mx<0)mx=0;
                                    if(bv==1){TOP_R--;if(TOP_R<0)TOP_R=0;}
                                    else if(bv==2){TOP_R++;if(TOP_R>mx)TOP_R=mx;}
                                    else if(bv==3){TOP_R-=VIS_ROWS;if(TOP_R<0)TOP_R=0;}
                                    else if(bv==4){TOP_R+=VIS_ROWS;if(TOP_R>mx)TOP_R=mx;}
                                    else if(bv==5){arrastando_sb=true;sb_offset=ry-thv_y;}
                                    Clamp_Scroll();redraw=true;
                                }
                                else if(bh){
                                    g_clique_nosso=true;g_hold=0;
                                    int mc=N_COLS-vis_cols;if(mc<0)mc=0;
                                    if(bh==1){LEFT_C--;if(LEFT_C<0)LEFT_C=0;}
                                    else if(bh==2){LEFT_C++;if(LEFT_C>mc)LEFT_C=mc;}
                                    else if(bh==3){LEFT_C-=vis_cols;if(LEFT_C<0)LEFT_C=0;}
                                    else if(bh==4){LEFT_C+=vis_cols;if(LEFT_C>mc)LEFT_C=mc;}
                                    else if(bh==5){
                                        int pista=sbh_w-24;
                                        int curso=pista-thh_w;
                                        if(curso>0){
                                            int rel=rx-(sbh_x+12)-thh_w/2;
                                            if(rel<0)rel=0;if(rel>curso)rel=curso;
                                            LEFT_C=(rel*mc)/curso;
                                        }
                                    }
                                    Clamp_Scroll();redraw=true;
                                }
                                else if(borda>=0){
                                    g_clique_nosso=true;g_hold=0;
                                    arrastando_col=borda;
                                    col_arrasto_x0=rx;
                                    col_arrasto_w0=COLW[borda];
                                    redraw=true;
                                }
                                else if(hc>=0){
                                    g_clique_nosso=true;g_hold=0;
                                    if(campo_activo&&campo_activo!=3)Confirmar_Edicao();
                                    CUR_C=hc;
                                    SEL_C0=SEL_C1=hc;SEL_R0=0;SEL_R1=N_ROWS-1;
                                    TEMSEL=true;
                                    Actualizar_Resumo();Sincronizar_Campos();
                                    redraw=true;
                                }
                                else if(hr>=0){
                                    g_clique_nosso=true;g_hold=0;
                                    if(campo_activo&&campo_activo!=3)Confirmar_Edicao();
                                    CUR_R=hr;
                                    SEL_R0=SEL_R1=hr;SEL_C0=0;SEL_C1=N_COLS-1;
                                    TEMSEL=true;
                                    Actualizar_Resumo();Sincronizar_Campos();
                                    redraw=true;
                                }
                                else if(no_g){
                                    g_clique_nosso=true;g_hold=0;
                                    if(campo_activo&&campo_activo!=3)Confirmar_Edicao();
                                    CUR_C=gc;CUR_R=gr;
                                    SEL_C0=SEL_C1=gc;SEL_R0=SEL_R1=gr;
                                    TEMSEL=false;
                                    arrastando_sel=true;
                                    MyApp.ActiveFocus=NULL;
                                    campo_activo=0;
                                    Scroll_Para_Cursor();
                                    Sincronizar_Campos();
                                    Actualizar_Resumo();
                                    redraw=true;
                                }
                                else{
                                    g_clique_nosso=false;
                                    if(menu_aberto<0&&!Area_Bloqueada(rx,ry)){
                                        events_process_mouse(rx,ry,1,0);
                                        GUI_ProcessMouseClick(&MyApp,rx,ry);
                                        redraw=true;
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

        if(g_hold>0){
            g_hold--;
            if(g_hold==0){g_tb_press=-1;redraw=true;}
        }

        if(g_quiet>=CLICK_QUIET&&g_press_ativa){
            if(!g_clique_nosso&&menu_aberto<0&&bloq_frames<=0&&
               !Area_Bloqueada(g_ultimo_x,g_ultimo_y)&&
               dialogo==DLG_NENHUM&&!graf_visivel){
                events_process_mouse(g_ultimo_x,g_ultimo_y,0,0);
            }
            GUI_MouseRelease(&MyApp);
            g_press_ativa=false;
            arrastando_sel=false;
            arrastando_sb=false;
            arrastando_col=-1;
            campo_down=false;
            g_clique_nosso=false;
            redraw=true;
        }

        if(bloq_frames>0)bloq_frames--;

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
