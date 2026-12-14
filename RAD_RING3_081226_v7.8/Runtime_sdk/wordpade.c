/* ============================================================================
   WORDPADE LBF v2.1 - Editor de texto com icones e regua
   VERSAO EXEMPLO para programadores do LBF-OS64
   
   ---------------------------------------------------------------------------
   CORRECCOES v2.1 (padrao validado na Planilha)
   
   [1] g_press_ativa. O Explorer REENVIA has_click_event a cada frame
       enquanto o botao esta down. Cada reenvio chamava o handler outra
       vez: o primeiro abria o menu, o segundo executava o item e o
       Motor_Cancelar disparava o botao por baixo.
       Agora so o PRIMEIRO clique de cada pressao age. Os reenvios
       apenas alimentam os arrastos legitimos.
   
   [2] Motor_Cancelar NAO envia events_process_mouse. Esse envio era
       o que accionava o controlo do SDK por baixo do menu.
   
   [3] g_clique_nosso mantido durante TODA a pressao, decidido no
       primeiro clique. O release consulta-o antes de enviar qualquer
       evento ao motor.
   
   ---------------------------------------------------------------------------
   PROPÓSITO DESTE FICHEIRO
   
   Demonstra uma aplicação com interface própria:
     menus desenhados, toolbar de icones, regua com marcadores,
     area de texto com cursor/seleccao/wrap, dialogos modais.
   
   O WordPad.c (sem 'e') usa apenas componentes do SDK.
   
   ---------------------------------------------------------------------------
   ORDEM DE PRECEDENCIA (exclusiva, por else if)
   
     1. combo aberto      -> so o roteador
     2. dialogo modal     -> botoes e campos do dialogo
     3. menu              -> titulo ou item
     4. toolbar/formatacao-> botoes nossos
     5. combos fechados   -> roteador
     6. regua             -> marcadores
     7. scrollbar/texto   -> desenho proprio
     8. campos SDK        -> todo evento, para arrasto
     9. resto             -> portao do motor
   
   ---------------------------------------------------------------------------
   NUCLEO herdado do editor.c v2.3, intacto.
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
void GUI_Edit_MousePos(TGUIControl* edit, int local_x, bool arrasto);

/* ============================================================================
   [1] CONFIGURACAO E LAYOUT
============================================================================ */

#define APP_TITLE   "WordPade LBF v2.1"

#define WIN_W       880
#define WIN_H       680

#define MAX_DOC     32768
#define CLIP_CAP    8192
#define PATH_CAP    128
#define UNDO_NIVEIS 24

#define LY_MENU     28
#define MENU_H      20
#define LY_TOOLBAR  50
#define TOOLBAR_H   30
#define LY_FORMAT   82
#define FORMAT_H    28
#define LY_CAMINHO  110
#define CAMINHO_H   24
#define LY_REGUA    136
#define REGUA_H     22
#define LY_TEXTO    160
#define TEXTO_H     454
#define LY_STATUS   620

#define MX          10
#define TXT_X       MX
#define TXT_W       (WIN_W - MX*2)
#define SB_W        16
#define PAD_X       6
#define PAD_Y       5

#define CH_W        8
#define CH_H        12

#define VIEW_COLS   ((TXT_W - SB_W - PAD_X*2) / CH_W)
#define VIEW_ROWS   ((TEXTO_H - PAD_Y*2) / CH_H)
#define AREA_PX     (VIEW_COLS*CH_W)

#define MARGEM_MAX  (AREA_PX/4)
#define INDENT_MAX  (AREA_PX/4)
#define COLS_MIN    20

#define CF_X        MX
#define CF_W        120
#define CT_X        (MX+126)
#define CT_W        60
#define CTRL_Y      (LY_FORMAT+3)
#define CTRL_H      22

#define EC_X        (MX+80)
#define EC_Y        (LY_CAMINHO+1)
#define EC_W        (WIN_W-MX*2-80)
#define EC_H        22

#define N_MENUS     6
#define MENU_ITEM_H 22
#define MENU_W      200
#define MENU_TOGGLE_MS   220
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
#define K_SHIFT_ON  28
#define K_SHIFT_OFF 29
#define K_CTRL_ON   30
#define K_CTRL_OFF  31

#define CLICK_QUIET    3

#define C_CINZA     0xC0C0C0
#define C_CINZA_CL  0xDFDFDF
#define C_BRANCO    0xFFFFFF
#define C_PRETO     0x000000
#define C_SOMBRA    0x808080
#define C_SOMBRA_ES 0x404040
#define C_AZUL_SEL  0x000080
#define C_TEXTO     0x000000
#define C_MUTED     0x606060
#define C_PAPEL     0xFFFFFF
#define C_SB_FUNDO  0xDFDFDF
#define C_REGUA     0xFFFFFF
#define C_REGUA_FORA 0xA8A8A8

#define AC_NOVO 1
#define AC_ABRIR 2
#define AC_SALVAR 3
#define AC_SALVARCOMO 4
#define AC_FECHAR 5
#define AC_UNDO 6
#define AC_REDO 7
#define AC_RECORTAR 8
#define AC_COPIAR 9
#define AC_COLAR 10
#define AC_TUDO 11
#define AC_APAGAR 12
#define AC_WRAP 13
#define AC_REGUA 14
#define AC_STATUS 15
#define AC_LOCALIZAR 16
#define AC_SUBSTITUIR 17
#define AC_DATA 18
#define AC_NEGRITO 19
#define AC_ITALICO 20
#define AC_SUBLINH 21
#define AC_ALINESQ 22
#define AC_ALINCENT 23
#define AC_ALINDIR 24
#define AC_PROPS 25
#define AC_SOBRE 26
#define AC_TAB 27
#define AC_COR 28
#define AC_REGRESET 29

#define IC_NOVO 0
#define IC_ABRIR 1
#define IC_SALVAR 2
#define IC_INFO 3
#define IC_RECORTAR 4
#define IC_COPIAR 5
#define IC_COLAR 6
#define IC_UNDO 7
#define IC_REDO 8
#define IC_LOCALIZAR 9
#define IC_NEGRITO 10
#define IC_ITALICO 11
#define IC_SUBLINH 12
#define IC_ALINESQ 13
#define IC_ALINCENT 14
#define IC_ALINDIR 15
#define IC_COR 16
#define IC_WRAP 17

#define DLG_NENHUM 0
#define DLG_LOCALIZAR 1
#define DLG_SUBSTITUIR 2
#define DLG_PROPS 3
#define DLG_SOBRE 4

int my_app_slot = -1;
TGUIEnvironment MyApp;

static TGUIControl* EditArquivo = NULL;
static TGUIControl* EditLocalizar = NULL;
static TGUIControl* EditSubstituir = NULL;
static TGUIControl* ComboFonte = NULL;
static TGUIControl* ComboTamanho = NULL;
static TGUIControl* LabelStatus = NULL;

/* ============================================================================
   [2] PROTOTIPOS
============================================================================ */

static void s_copy(char* o,size_t n,const char* i);
static void s_cat(char* o,size_t n,const char* i);
static void num_cat(char* o,size_t n,int v);
static void Set_Status(const char* m);
static uint64_t agora_ms(void);
static const char* edit_text(TGUIControl* e);
static void Label_SetText(TGUIControl* l,const char* t);

static void Ret(int x,int y,int w,int h,uint32_t c);
static void Moldura95(int x,int y,int w,int h,bool af);
static void Texto(int x,int y,const char* s,uint32_t c);
static int  TextoW(const char* s);

static void Doc_Sanear(void);
static void Clamp_Scroll(void);
static int  Linhas_Visuais(void);
static int  Cols_Uteis(void);
static int  Total_Linhas(void);
static int  Linha_Inicio(int p);
static int  Linha_Fim(int p);
static int  Linha_De_Pos(int p);
static int  Pos_De_Linha(int n);
static bool Tem_Selecao(void);
static int  Sel_Ini(void);
static int  Sel_Fim(void);
static void Sel_Limpar(void);
static void Scroll_Para_Cursor(void);
static void Atualizar_Status(void);
static void Renderizar(void);
static void Flush_Grafico(void);

static bool Algum_Combo_Aberto(void);
static bool Area_Bloqueada(int mx,int my);
static bool Clique_Em_Campo(int rx,int ry);
static bool Dentro(TGUIControl* c,int x,int y);
static void Motor_Cancelar(void);
static bool Motor_Recebe_Clique(int rx,int ry);

static void Menu_Geometria(void);
static void Menu_Rect(int mi,int*x,int*y,int*w,int*h);
static void Menu_Fechar(void);
static bool Menu_TratarClique(int rx,int ry);
static int  Hit_MenuItem(int mx,int my);

static void Dlg_Rect(int*x,int*y,int*w,int*h);
static void Executar_Accao(int ac);
static void Posicionar_Campos(void);
static void Montar_Botoes(void);
static bool Botao_Marcado(int tipo);
static void Draw_Icone(int tipo,int x,int y,bool en);
static void Desenhar_Toolbar(void);
static void Desenhar_Formatacao(void);
static void Desenhar_Caminho(void);
static void Desenhar_Regua(void);
static void Desenhar_Texto(void);
static void Desenhar_Status(void);
static void Desenhar_Dialogo(void);
static int  Hit_Dialogo(int mx,int my);
static int  Hit_SB(int mx,int my);
static int  Hit_Regua(int mx,int my);
static void Regua_Arrastar(int local_x);
static void Regua_Sanear(void);
static int  Pos_Do_Clique(int px,int py);
static void Localizar_Proximo(void);
static void Substituir_Um(void);
static void Substituir_Todos(void);
static void Novo(void);
static void Carregar(void);
static void Salvar(void);
static void Abrir_Campo_Caminho(bool salvar);
static void Undo_Push(void);
static void Apagar_Selecao(void);
static int  Doc_Inserir(int p,const char* s,int n);
static int  Contar_Palavras(void);
static void Delete(void);
static void Selecionar_Tudo(void);
static void Copiar(void);
static void Recortar(void);
static void Colar(void);
static void Undo(void);
static void Redo(void);

static void Draw_Edit_Manual(int x,int y,int w,int h,const char* txt,bool foco);
static void Draw_Combo_Manual(int x,int y,int w,int h,const char* txt);
static void Draw_Combo_Aba(int x,int y,int w,int n,const char** itens,int sel);
static void Repor_Controlos(void);
static void Sincronizar_Combos(void);

/* ============================================================================
   [3] ESTADO
============================================================================ */

static char doc[MAX_DOC + 8];
static int  doc_len = 0;
static int  cur = 0;
static int  anchor = -1;
static int  top_line = 0;
static bool modificado = false;
static bool shift_on = false;
static bool ctrl_on = false;

static char clip[CLIP_CAP + 8];
static int  clip_len = 0;

static char status_msg[96] = "Pronto";
static char caminho_atual[PATH_CAP] = "";

typedef struct { char txt[MAX_DOC+8]; int len; int cursor; } Snapshot;
static Snapshot g_undo[UNDO_NIVEIS];
static int g_undo_n = 0;
static Snapshot g_redo[UNDO_NIVEIS];
static int g_redo_n = 0;

static bool fmt_negrito = false;
static bool fmt_italico = false;
static bool fmt_sublinhado = false;
static int  fmt_alinhamento = 0;
static uint32_t fmt_cor = 0x000000;
static bool wrap_on = true;

static const char* g_fontes[4]={"Arial","Courier","Times","System"};
static const char* g_tamanhos[4]={"8","10","12","14"};
static int g_idx_fonte = 0;
static int g_idx_tamanho = 1;

static int  reg_margem_esq = 0;
static int  reg_indent = 0;
static int  reg_margem_dir = 0;
static int  reg_arrasto = 0;
static bool g_mostra_regua = true;
static bool g_mostra_status = true;

static bool editando_caminho = false;
static bool salvando_como = false;
static bool campo_mouse_down = false;
static int  g_mx = 0, g_my = 0;
static int  g_ultimo_x = 0, g_ultimo_y = 0;
static int  g_mouse_hold = 0;
static int  g_quiet = CLICK_QUIET;
static bool g_arrastando_texto = false;
static bool g_arrastando_sb = false;
static int  g_sb_offset = 0;

/* ---------------------------------------------------------------------------
   [FIX 1 e 3] CONTROLO DE PRESSAO
   
   g_press_ativa   true desde o primeiro clique ate ao release.
                   Enquanto activa, os reenvios do Explorer sao ignorados.
   
   g_clique_nosso  decidido no PRIMEIRO clique: true se foi num elemento
                   desenhado por nos. O release consulta-o e nao envia
                   nada ao motor nesse caso.
--------------------------------------------------------------------------- */
static bool g_press_ativa = false;
static bool g_clique_nosso = false;

static int  g_sb_x=0,g_sb_y=0,g_sb_h=0,g_thumb_y=0,g_thumb_h=0;
static bool g_sb_activo=false;

static int  g_dialogo = DLG_NENHUM;
static int  g_dlg_hover = 0;
static char termo_busca[64]="";
static char termo_subst[64]="";

static bool g_campo_arquivo_vis=false;
static bool g_campo_busca_vis=false;
static bool g_campo_subst_vis=false;

typedef struct { const char* texto; int accao; } ItemMenu;

static const char* g_menu_tit[N_MENUS]={"File","Edit","View","Insert","Format","Help"};
static int g_menu_x[N_MENUS],g_menu_w[N_MENUS];
static int g_menu_aberto=-1,g_menu_hover=-1;
static uint64_t g_menu_ms=0;

static const ItemMenu m_file[]={
    {"Novo",AC_NOVO},{"Abrir...",AC_ABRIR},{"Salvar",AC_SALVAR},
    {"Salvar como...",AC_SALVARCOMO},{"-",0},{"Propriedades",AC_PROPS},
    {"-",0},{"Fechar",AC_FECHAR}
};
static const ItemMenu m_edit[]={
    {"Desfazer",AC_UNDO},{"Refazer",AC_REDO},{"-",0},
    {"Recortar",AC_RECORTAR},{"Copiar",AC_COPIAR},{"Colar",AC_COLAR},
    {"-",0},{"Seleccionar tudo",AC_TUDO},{"Apagar",AC_APAGAR}
};
static const ItemMenu m_view[]={
    {"Quebra de linha",AC_WRAP},{"Regua",AC_REGUA},
    {"Barra de estado",AC_STATUS},{"-",0},{"Localizar...",AC_LOCALIZAR}
};
static const ItemMenu m_insert[]={
    {"Data e hora",AC_DATA},{"Tabulacao",AC_TAB},{"-",0},
    {"Substituir...",AC_SUBSTITUIR}
};
static const ItemMenu m_format[]={
    {"Negrito",AC_NEGRITO},{"Italico",AC_ITALICO},
    {"Sublinhado",AC_SUBLINH},{"-",0},
    {"Alinhar a esquerda",AC_ALINESQ},{"Centrar",AC_ALINCENT},
    {"Alinhar a direita",AC_ALINDIR},{"-",0},
    {"Cor do texto",AC_COR},{"Repor margens",AC_REGRESET}
};
static const ItemMenu m_help[]={{"Sobre o WordPade",AC_SOBRE}};

static const ItemMenu* g_menus[N_MENUS]={m_file,m_edit,m_view,m_insert,m_format,m_help};
static const int g_menu_n[N_MENUS]={8,9,5,4,10,1};

static int g_bloq_frames=0,g_bloq_x=0,g_bloq_y=0,g_bloq_w=0,g_bloq_h=0;

typedef struct { int x,y,w,h; int accao; int tipo; bool activo; } Botao;
#define TB_MAX 24
static Botao g_tb[TB_MAX];
static int g_tb_n=0;
static int g_tb_press_idx=-1;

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
static void Label_SetText(TGUIControl* l,const char* t){
    if(l&&l->KernelHandle&&t) gui_set_prop((void*)l->KernelHandle,PROP_CAPTION,(uintptr_t)t);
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

static void Doc_Sanear(void){
    if(doc_len<0)doc_len=0;
    if(doc_len>MAX_DOC)doc_len=MAX_DOC;
    doc[doc_len]='\0';
    if(cur<0)cur=0;
    if(cur>doc_len)cur=doc_len;
    if(anchor<-1)anchor=-1;
    if(anchor>doc_len)anchor=doc_len;
    if(clip_len<0)clip_len=0;
    if(clip_len>CLIP_CAP)clip_len=CLIP_CAP;
    Regua_Sanear();
    Clamp_Scroll();
}

static bool Dentro(TGUIControl* c,int x,int y){
    return c&&x>=c->Left&&x<c->Left+c->Width&&y>=c->Top&&y<c->Top+c->Height;
}

static bool Algum_Combo_Aberto(void){
    if(ComboFonte&&ComboFonte->DroppedDown)return true;
    if(ComboTamanho&&ComboTamanho->DroppedDown)return true;
    return false;
}

static void Sincronizar_Combos(void){
    if(ComboFonte){
        const char* t=GUI_ComboBoxEx_GetText(ComboFonte);
        if(t&&t[0])for(int i=0;i<4;i++)
            if(strcmp(t,g_fontes[i])==0){g_idx_fonte=i;break;}
    }
    if(ComboTamanho){
        const char* t=GUI_ComboBoxEx_GetText(ComboTamanho);
        if(t&&t[0])for(int i=0;i<4;i++)
            if(strcmp(t,g_tamanhos[i])==0){g_idx_tamanho=i;break;}
    }
}

/* ============================================================================
   [4b] REPOSICAO DOS CONTROLOS DO MOTOR
============================================================================ */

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

static void Draw_Combo_Manual(int x,int y,int w,int h,const char* txt){
    Ret(x,y,w,h,C_BRANCO);
    Moldura95(x,y,w,h,true);
    Texto(x+5,y+(h-8)/2,txt,C_TEXTO);
    int bw=h-4;
    int bx=x+w-bw-2;
    Ret(bx,y+2,bw,bw,C_CINZA);
    Moldura95(bx,y+2,bw,bw,false);
    int cy=y+h/2;
    for(int k=0;k<3;k++)Ret(bx+4+k,cy-1+k,7-k*2,1,C_PRETO);
}

static void Draw_Combo_Aba(int x,int y,int w,int n,const char** itens,int sel){
    int ih=18;
    int h=n*ih+4;
    Ret(x+2,y+2,w,h,C_SOMBRA_ES);
    Ret(x,y,w,h,C_BRANCO);
    Moldura95(x,y,w,h,false);
    for(int i=0;i<n;i++){
        int iy=y+2+i*ih;
        if(i==sel){
            Ret(x+2,iy,w-4,ih,C_AZUL_SEL);
            Texto(x+6,iy+5,itens[i],C_BRANCO);
        }else Texto(x+6,iy+5,itens[i],C_TEXTO);
    }
}

static void Repor_Controlos(void){
    Sincronizar_Combos();
    Draw_Combo_Manual(CF_X,CTRL_Y,CF_W,CTRL_H,g_fontes[g_idx_fonte]);
    Draw_Combo_Manual(CT_X,CTRL_Y,CT_W,CTRL_H,g_tamanhos[g_idx_tamanho]);
    if(editando_caminho)
        Draw_Edit_Manual(EC_X,EC_Y,EC_W,EC_H,edit_text(EditArquivo),
                         MyApp.ActiveFocus==EditArquivo);
}

/* ============================================================================
   [5] GEOMETRIA DE LINHAS
============================================================================ */

static int Linha_Inicio(int p){
    if(p<0)p=0; if(p>doc_len)p=doc_len;
    while(p>0&&doc[p-1]!='\n')p--;
    return p;
}
static int Linha_Fim(int p){
    if(p<0)p=0; if(p>doc_len)p=doc_len;
    while(p<doc_len&&doc[p]!='\n')p++;
    return p;
}
static int Linha_De_Pos(int p){
    int ln=0; if(p<0)p=0; if(p>doc_len)p=doc_len;
    for(int i=0;i<p;i++)if(doc[i]=='\n')ln++;
    return ln;
}
static int Pos_De_Linha(int n){
    if(n<=0)return 0;
    int ln=0;
    for(int i=0;i<doc_len;i++)if(doc[i]=='\n'){ln++;if(ln==n)return i+1;}
    return doc_len;
}
static int Total_Linhas(void){
    int ln=1;
    for(int i=0;i<doc_len;i++)if(doc[i]=='\n')ln++;
    return ln;
}

static void Regua_Sanear(void){
    int tecto=(AREA_PX - COLS_MIN*CH_W)/2;
    if(tecto<0)tecto=0;
    if(tecto>MARGEM_MAX)tecto=MARGEM_MAX;

    if(reg_margem_esq<0)reg_margem_esq=0;
    if(reg_margem_esq>tecto)reg_margem_esq=tecto;
    if(reg_margem_dir<0)reg_margem_dir=0;
    if(reg_margem_dir>tecto)reg_margem_dir=tecto;

    if(reg_indent < -reg_margem_esq) reg_indent = -reg_margem_esq;
    if(reg_indent > INDENT_MAX) reg_indent = INDENT_MAX;
}

static int Cols_Uteis(void){
    int c=(AREA_PX-reg_margem_esq-reg_margem_dir)/CH_W;
    if(c<COLS_MIN)c=COLS_MIN;
    if(c>VIEW_COLS)c=VIEW_COLS;
    return c;
}

static int Linhas_Visuais(void){
    if(!wrap_on)return Total_Linhas();
    int cu=Cols_Uteis(),total=0,p=0;
    while(p<=doc_len){
        int fim=Linha_Fim(p),n=fim-p;
        int us=(n+cu-1)/cu; if(us<1)us=1;
        total+=us;
        if(fim>=doc_len)break;
        p=fim+1;
    }
    return total;
}

static void Clamp_Scroll(void){
    int total=Linhas_Visuais();
    int mx=total-VIEW_ROWS; if(mx<0)mx=0;
    if(top_line>mx)top_line=mx;
    if(top_line<0)top_line=0;
}

static int Off_Segmento(int ini_seg,int fim_seg,bool primeira){
    int cu=Cols_Uteis();
    int base=reg_margem_esq;
    if(primeira)base+=reg_indent;
    if(base<0)base=0;
    int larg=(fim_seg-ini_seg)*CH_W;
    int espaco=cu*CH_W;
    if(fmt_alinhamento==1)base+=(espaco-larg)/2;
    else if(fmt_alinhamento==2)base+=(espaco-larg);
    if(base<0)base=0;
    int max_off=AREA_PX-larg;
    if(max_off<0)max_off=0;
    if(base>max_off)base=max_off;
    return base;
}

static int Pos_Do_Clique(int px,int py){
    int row=(py-LY_TEXTO-PAD_Y)/CH_H;
    if(row<0)row=0;
    if(row>=VIEW_ROWS)row=VIEW_ROWS-1;
    int cu=Cols_Uteis();
    int p=0,vis=0;
    while(p<=doc_len){
        int fim=Linha_Fim(p),n=fim-p;
        int us=wrap_on?((n+cu-1)/cu):1;
        if(us<1)us=1;
        for(int sg=0;sg<us;sg++){
            if(vis==top_line+row){
                int ini=p+sg*cu;
                int fs=ini+cu; if(fs>fim)fs=fim;
                int off=Off_Segmento(ini,fs,sg==0);
                int col=(px-TXT_X-PAD_X-off+CH_W/2)/CH_W;
                if(col<0)col=0;
                int alvo=ini+col;
                return alvo>fim?fim:alvo;
            }
            vis++;
        }
        if(fim>=doc_len)break;
        p=fim+1;
    }
    return doc_len;
}

/* ============================================================================
   [6] SELECCAO
============================================================================ */

static bool Tem_Selecao(void){ return anchor>=0&&anchor!=cur; }
static int Sel_Ini(void){ return !Tem_Selecao()?cur:(anchor<cur?anchor:cur); }
static int Sel_Fim(void){ return !Tem_Selecao()?cur:(anchor>cur?anchor:cur); }
static void Sel_Limpar(void){ anchor=-1; }
static void Sel_Iniciar(void){ if(anchor<0)anchor=cur; }

/* ============================================================================
   [7] UNDO / REDO
============================================================================ */

static void Undo_Push(void){
    if(g_undo_n>=UNDO_NIVEIS){
        for(int i=1;i<UNDO_NIVEIS;i++)g_undo[i-1]=g_undo[i];
        g_undo_n=UNDO_NIVEIS-1;
    }
    Snapshot* s=&g_undo[g_undo_n];
    for(int i=0;i<doc_len;i++)s->txt[i]=doc[i];
    s->txt[doc_len]='\0'; s->len=doc_len; s->cursor=cur;
    g_undo_n++; g_redo_n=0;
}

static void Undo(void){
    if(g_undo_n<=0){Set_Status("Nada para desfazer.");return;}
    if(g_redo_n<UNDO_NIVEIS){
        Snapshot* r=&g_redo[g_redo_n];
        for(int i=0;i<doc_len;i++)r->txt[i]=doc[i];
        r->len=doc_len;r->cursor=cur;g_redo_n++;
    }
    g_undo_n--;
    Snapshot* s=&g_undo[g_undo_n];
    for(int i=0;i<s->len;i++)doc[i]=s->txt[i];
    doc_len=s->len;cur=s->cursor;
    Sel_Limpar();modificado=true;Doc_Sanear();
    Set_Status("Desfeito.");
}

static void Redo(void){
    if(g_redo_n<=0){Set_Status("Nada para refazer.");return;}
    g_redo_n--;
    Snapshot* r=&g_redo[g_redo_n];
    if(g_undo_n<UNDO_NIVEIS){
        Snapshot* s=&g_undo[g_undo_n];
        for(int i=0;i<doc_len;i++)s->txt[i]=doc[i];
        s->len=doc_len;s->cursor=cur;g_undo_n++;
    }
    for(int i=0;i<r->len;i++)doc[i]=r->txt[i];
    doc_len=r->len;cur=r->cursor;
    Sel_Limpar();modificado=true;Doc_Sanear();
    Set_Status("Refeito.");
}

/* ============================================================================
   [8] EDICAO
============================================================================ */

static void Doc_Apagar(int a,int b){
    if(a<0)a=0; if(b>doc_len)b=doc_len;
    if(a>=b)return;
    int n=b-a;
    for(int i=a;i+n<=doc_len;i++)doc[i]=doc[i+n];
    doc_len-=n; if(doc_len<0)doc_len=0;
    doc[doc_len]='\0';
}

static int Doc_Inserir(int p,const char* s,int n){
    if(!s||n<=0)return 0;
    if(p<0)p=0; if(p>doc_len)p=doc_len;
    int livre=MAX_DOC-doc_len; if(livre<0)livre=0;
    if(n>livre)n=livre;
    if(n<=0)return 0;
    for(int i=doc_len-1;i>=p;i--)doc[i+n]=doc[i];
    for(int i=0;i<n;i++)doc[p+i]=s[i];
    doc_len+=n; doc[doc_len]='\0';
    return n;
}

static void Apagar_Selecao(void){
    if(!Tem_Selecao())return;
    int a=Sel_Ini(),b=Sel_Fim();
    Doc_Apagar(a,b); cur=a; Sel_Limpar();
    modificado=true; Doc_Sanear();
}

static void Inserir_Char(char c){
    if(Tem_Selecao())Apagar_Selecao();
    if(doc_len>=MAX_DOC){Set_Status("Limite de 32 KB atingido.");return;}
    char t[2]={c,'\0'};
    if(Doc_Inserir(cur,t,1)==1){cur++;modificado=true;}
    Sel_Limpar(); Doc_Sanear();
}

static void Backspace(void){
    if(Tem_Selecao()){Undo_Push();Apagar_Selecao();return;}
    if(cur<=0)return;
    Undo_Push(); Doc_Apagar(cur-1,cur); cur--;
    modificado=true; Doc_Sanear();
}

static void Delete(void){
    if(Tem_Selecao()){Undo_Push();Apagar_Selecao();return;}
    if(cur>=doc_len)return;
    Undo_Push(); Doc_Apagar(cur,cur+1);
    modificado=true; Doc_Sanear();
}

/* ============================================================================
   [9] CLIPBOARD
============================================================================ */

static void Copiar(void){
    if(!Tem_Selecao()){Set_Status("Nada seleccionado.");return;}
    int a=Sel_Ini(),b=Sel_Fim(),n=b-a;
    if(n>CLIP_CAP)n=CLIP_CAP;
    if(n<=0)return;
    for(int i=0;i<n;i++)clip[i]=doc[a+i];
    clip[n]='\0'; clip_len=n;
    char m[64];m[0]='\0';num_cat(m,sizeof(m),n);
    s_cat(m,sizeof(m)," bytes copiados.");Set_Status(m);
}

static void Recortar(void){
    if(!Tem_Selecao()){Set_Status("Nada seleccionado.");return;}
    Copiar(); Undo_Push(); Apagar_Selecao(); Set_Status("Recortado.");
}

static void Colar(void){
    if(clip_len<=0){Set_Status("Clipboard vazio.");return;}
    Undo_Push();
    if(Tem_Selecao())Apagar_Selecao();
    int n=Doc_Inserir(cur,clip,clip_len);
    cur+=n; modificado=true; Doc_Sanear();
    char m[64];m[0]='\0';num_cat(m,sizeof(m),n);
    s_cat(m,sizeof(m)," bytes colados.");Set_Status(m);
}

static void Selecionar_Tudo(void){
    anchor=0;cur=doc_len;Set_Status("Tudo seleccionado.");
}

/* ============================================================================
   [10] MOVIMENTO
============================================================================ */

static void Mover(int novo,bool est){
    if(novo<0)novo=0; if(novo>doc_len)novo=doc_len;
    if(est||shift_on)Sel_Iniciar(); else Sel_Limpar();
    cur=novo;
}
static void Esquerda(bool e){
    if(!e&&!shift_on&&Tem_Selecao()){cur=Sel_Ini();Sel_Limpar();return;}
    Mover(cur-1,e);
}
static void Direita(bool e){
    if(!e&&!shift_on&&Tem_Selecao()){cur=Sel_Fim();Sel_Limpar();return;}
    Mover(cur+1,e);
}
static void Cima(bool e){
    int ini=Linha_Inicio(cur),col=cur-ini;
    if(ini==0){Mover(0,e);return;}
    int ia=Linha_Inicio(ini-1),fa=Linha_Fim(ia);
    int a=ia+col; if(a>fa)a=fa;
    Mover(a,e);
}
static void Baixo(bool e){
    int ini=Linha_Inicio(cur),col=cur-ini;
    int fim=Linha_Fim(cur);
    if(fim>=doc_len){Mover(doc_len,e);return;}
    int ip=fim+1,fp=Linha_Fim(ip);
    int a=ip+col; if(a>fp)a=fp;
    Mover(a,e);
}
static void Home(bool e){ Mover(Linha_Inicio(cur),e); }
static void End(bool e){ Mover(Linha_Fim(cur),e); }
static void Pagina(int d,bool e){
    int ln=Linha_De_Pos(cur),ini=Linha_Inicio(cur),col=cur-ini;
    ln+=d; if(ln<0)ln=0;
    int base=Pos_De_Linha(ln),fim=Linha_Fim(base);
    int a=base+col; if(a>fim)a=fim;
    Mover(a,e);
}

static void Scroll_Para_Cursor(void){
    int ln=Linha_De_Pos(cur);
    if(ln<top_line)top_line=ln;
    if(ln>=top_line+VIEW_ROWS)top_line=ln-VIEW_ROWS+1;
    Clamp_Scroll();
}

/* ============================================================================
   [11] FICHEIROS
============================================================================ */

static void Doc_Limpar(void){
    doc_len=0;doc[0]='\0';
    cur=0;anchor=-1;top_line=0;
    g_undo_n=0;g_redo_n=0;
    Doc_Sanear();
}

static void Novo(void){
    Doc_Limpar();
    modificado=false;
    caminho_atual[0]='\0';
    if(EditArquivo)GUI_Edit_SetText(EditArquivo,"");
    Set_Status("Novo documento. Escreva o nome em Arquivo.");
    editando_caminho=true;
    salvando_como=true;
    MyApp.ActiveFocus=EditArquivo;
    if(EditArquivo&&EditArquivo->KernelHandle)
        g_focused_control=(void*)EditArquivo->KernelHandle;
}

static void Carregar(void){
    char caminho[PATH_CAP];
    s_copy(caminho,sizeof(caminho),edit_text(EditArquivo));
    if(!caminho[0]){Set_Status("Informe o caminho.");return;}

    file_info_t fi;
    uint32_t tam_real=0;
    if(sys_fat_stat(caminho,&fi)==0)tam_real=fi.size;

    static char buf[MAX_DOC+8];
    int n=sys_fat_read(caminho,(void*)buf,MAX_DOC);
    if(n<0)n=0;
    if(n>MAX_DOC)n=MAX_DOC;

    Doc_Limpar();
    int w=0;
    for(int i=0;i<n&&w<MAX_DOC;i++){
        char c=buf[i];
        if(c=='\r'||c=='\0')continue;
        doc[w++]=c;
    }
    doc_len=w;doc[doc_len]='\0';

    s_copy(caminho_atual,sizeof(caminho_atual),caminho);
    modificado=false;cur=0;anchor=-1;top_line=0;
    Doc_Sanear();

    char m[96];m[0]='\0';
    if(tam_real>(uint32_t)MAX_DOC){
        s_cat(m,sizeof(m),"Truncado 32KB de ");
        num_cat(m,sizeof(m),(int)tam_real);s_cat(m,sizeof(m)," B");
    }else if(doc_len==0) s_cat(m,sizeof(m),"Vazio ou nao encontrado.");
    else{
        s_cat(m,sizeof(m),"Carregado ");
        num_cat(m,sizeof(m),doc_len);s_cat(m,sizeof(m)," bytes.");
    }
    Set_Status(m);
    editando_caminho=false;salvando_como=false;
    MyApp.ActiveFocus=NULL;
}

static void Salvar(void){
    char caminho[PATH_CAP];
    s_copy(caminho,sizeof(caminho),edit_text(EditArquivo));
    if(!caminho[0]){Set_Status("Escreva o nome do ficheiro em Arquivo.");return;}
    Doc_Sanear();
    int rc=sys_fat_write(caminho,(void*)doc,(uint32_t)doc_len);
    char m[96];m[0]='\0';
    if(rc==0){
        s_cat(m,sizeof(m),"Salvo ");
        num_cat(m,sizeof(m),doc_len);s_cat(m,sizeof(m)," bytes.");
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

static void Abrir_Campo_Caminho(bool salvar){
    editando_caminho=true;
    salvando_como=salvar;
    MyApp.ActiveFocus=EditArquivo;
    if(EditArquivo&&EditArquivo->KernelHandle)
        g_focused_control=(void*)EditArquivo->KernelHandle;
    Set_Status(salvar?"Digite o caminho e Enter para salvar."
                     :"Digite o caminho e Enter para abrir.");
}

/* ============================================================================
   [11b] LOCALIZAR / SUBSTITUIR
============================================================================ */

static bool Casa_Em(int p,const char* t,int n){
    if(p+n>doc_len)return false;
    for(int i=0;i<n;i++){
        char a=doc[p+i],b=t[i];
        if(a>='A'&&a<='Z')a+=32;
        if(b>='A'&&b<='Z')b+=32;
        if(a!=b)return false;
    }
    return true;
}

static void Localizar_Proximo(void){
    s_copy(termo_busca,sizeof(termo_busca),edit_text(EditLocalizar));
    int n=(int)strlen(termo_busca);
    if(n<=0){Set_Status("Indique o texto a localizar.");return;}
    int inicio=Tem_Selecao()?Sel_Fim():cur;
    for(int p=inicio;p<=doc_len-n;p++){
        if(Casa_Em(p,termo_busca,n)){
            anchor=p;cur=p+n;
            Scroll_Para_Cursor();Doc_Sanear();
            Set_Status("Encontrado.");return;
        }
    }
    for(int p=0;p<inicio&&p<=doc_len-n;p++){
        if(Casa_Em(p,termo_busca,n)){
            anchor=p;cur=p+n;
            Scroll_Para_Cursor();Doc_Sanear();
            Set_Status("Encontrado (do topo).");return;
        }
    }
    Set_Status("Nao encontrado.");
}

static void Substituir_Um(void){
    s_copy(termo_busca,sizeof(termo_busca),edit_text(EditLocalizar));
    s_copy(termo_subst,sizeof(termo_subst),edit_text(EditSubstituir));
    int n=(int)strlen(termo_busca);
    if(n<=0)return;
    if(!Tem_Selecao()||(Sel_Fim()-Sel_Ini())!=n){Localizar_Proximo();return;}
    int a=Sel_Ini(),b=Sel_Fim();
    Undo_Push();
    Doc_Apagar(a,b);
    int k=Doc_Inserir(a,termo_subst,(int)strlen(termo_subst));
    cur=a+k;Sel_Limpar();modificado=true;Doc_Sanear();
    Set_Status("Substituido.");
    Localizar_Proximo();
}

static void Substituir_Todos(void){
    s_copy(termo_busca,sizeof(termo_busca),edit_text(EditLocalizar));
    s_copy(termo_subst,sizeof(termo_subst),edit_text(EditSubstituir));
    int n=(int)strlen(termo_busca),ns=(int)strlen(termo_subst);
    if(n<=0){Set_Status("Indique o texto.");return;}
    Undo_Push();
    int conta=0,p=0;
    while(p<=doc_len-n){
        if(Casa_Em(p,termo_busca,n)){
            Doc_Apagar(p,p+n);
            int k=Doc_Inserir(p,termo_subst,ns);
            p+=k;conta++;modificado=true;
        }else p++;
    }
    cur=0;Sel_Limpar();Doc_Sanear();
    char m[64];m[0]='\0';num_cat(m,sizeof(m),conta);
    s_cat(m,sizeof(m)," substituicoes.");Set_Status(m);
}

static int Contar_Palavras(void){
    int n=0;bool dentro=false;
    for(int i=0;i<doc_len;i++){
        char c=doc[i];
        bool sep=(c==' '||c=='\n'||c=='\t'||c=='\r');
        if(!sep&&!dentro){n++;dentro=true;}
        else if(sep)dentro=false;
    }
    return n;
}

/* ============================================================================
   [12] MENUS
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

/* ---------------------------------------------------------------------------
   [FIX 2] Motor_Cancelar NAO envia events_process_mouse.
   Esse envio era o que accionava o controlo do SDK por baixo do menu.
--------------------------------------------------------------------------- */
static void Motor_Cancelar(void){
    GUI_MouseRelease(&MyApp);
    g_mouse_hold=0;
    g_tb_press_idx=-1;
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

/* ============================================================================
   [13] TOOLBAR E FORMATACAO
============================================================================ */

static void TB_Add(int x,int y,int w,int h,int ac,int tipo,bool en){
    if(g_tb_n>=TB_MAX)return;
    g_tb[g_tb_n].x=x;g_tb[g_tb_n].y=y;
    g_tb[g_tb_n].w=w;g_tb[g_tb_n].h=h;
    g_tb[g_tb_n].accao=ac;g_tb[g_tb_n].tipo=tipo;
    g_tb[g_tb_n].activo=en;
    g_tb_n++;
}

static void Montar_Botoes(void){
    g_tb_n=0;
    int x=MX,y=LY_TOOLBAR+3,s=24;
    TB_Add(x,y,s,s,AC_NOVO,IC_NOVO,true);x+=s+1;
    TB_Add(x,y,s,s,AC_ABRIR,IC_ABRIR,true);x+=s+1;
    TB_Add(x,y,s,s,AC_SALVAR,IC_SALVAR,true);x+=s+1;
    TB_Add(x,y,s,s,AC_PROPS,IC_INFO,true);x+=s+6;
    TB_Add(x,y,s,s,AC_RECORTAR,IC_RECORTAR,Tem_Selecao());x+=s+1;
    TB_Add(x,y,s,s,AC_COPIAR,IC_COPIAR,Tem_Selecao());x+=s+1;
    TB_Add(x,y,s,s,AC_COLAR,IC_COLAR,clip_len>0);x+=s+6;
    TB_Add(x,y,s,s,AC_UNDO,IC_UNDO,g_undo_n>0);x+=s+1;
    TB_Add(x,y,s,s,AC_REDO,IC_REDO,g_redo_n>0);x+=s+6;
    TB_Add(x,y,s,s,AC_LOCALIZAR,IC_LOCALIZAR,true);x+=s+1;
    TB_Add(x,y,s,s,AC_WRAP,IC_WRAP,true);

    x=CT_X+CT_W+14;y=CTRL_Y;
    TB_Add(x,y,22,22,AC_NEGRITO,IC_NEGRITO,true);x+=23;
    TB_Add(x,y,22,22,AC_ITALICO,IC_ITALICO,true);x+=23;
    TB_Add(x,y,22,22,AC_SUBLINH,IC_SUBLINH,true);x+=23;
    TB_Add(x,y,22,22,AC_COR,IC_COR,true);x+=30;
    TB_Add(x,y,22,22,AC_ALINESQ,IC_ALINESQ,true);x+=23;
    TB_Add(x,y,22,22,AC_ALINCENT,IC_ALINCENT,true);x+=23;
    TB_Add(x,y,22,22,AC_ALINDIR,IC_ALINDIR,true);
}

static bool Botao_Marcado(int tipo){
    switch(tipo){
        case IC_WRAP:     return wrap_on;
        case IC_NEGRITO:  return fmt_negrito;
        case IC_ITALICO:  return fmt_italico;
        case IC_SUBLINH:  return fmt_sublinhado;
        case IC_ALINESQ:  return fmt_alinhamento==0;
        case IC_ALINCENT: return fmt_alinhamento==1;
        case IC_ALINDIR:  return fmt_alinhamento==2;
        default: return false;
    }
}

static void Draw_Icone(int tipo,int x,int y,bool en){
    uint32_t ink=en?0x000000:C_SOMBRA;
    switch(tipo){
        case IC_NOVO:
            Ret(x+6,y+4,10,15,C_BRANCO);
            Ret(x+6,y+4,10,1,ink);Ret(x+6,y+18,10,1,ink);
            Ret(x+5,y+4,1,15,ink);Ret(x+16,y+6,1,13,ink);
            Ret(x+13,y+4,1,3,ink);Ret(x+14,y+5,1,1,ink);Ret(x+15,y+6,1,1,ink);
            for(int k=0;k<3;k++)Ret(x+8,y+9+k*3,6,1,0xA0A0A0);
            break;
        case IC_ABRIR:
            Ret(x+4,y+8,6,2,0xC8A030);
            Ret(x+4,y+10,15,9,0xFFD860);
            Ret(x+4,y+10,15,1,0xFFF0A0);
            Ret(x+3,y+10,1,9,ink);Ret(x+19,y+10,1,9,ink);Ret(x+4,y+19,15,1,ink);
            Ret(x+6,y+12,12,5,0xFFE890);
            break;
        case IC_SALVAR:
            Ret(x+4,y+5,15,15,0x2050A0);
            Ret(x+4,y+5,15,1,0x4080D0);
            Ret(x+7,y+5,9,6,C_BRANCO);
            Ret(x+12,y+6,3,4,0x808080);
            Ret(x+7,y+13,9,7,0xD0D0D0);
            Ret(x+8,y+15,7,1,0x808080);Ret(x+8,y+17,7,1,0x808080);
            break;
        case IC_INFO:
            Ret(x+5,y+4,13,16,C_BRANCO);
            Ret(x+5,y+4,13,1,ink);Ret(x+5,y+19,13,1,ink);
            Ret(x+4,y+4,1,16,ink);Ret(x+18,y+4,1,16,ink);
            Ret(x+10,y+7,3,3,0x2050A0);
            for(int k=0;k<4;k++)Ret(x+8,y+12+k*2,7,1,0x808080);
            break;
        case IC_RECORTAR:
            Ret(x+7,y+5,2,8,ink);Ret(x+13,y+5,2,8,ink);
            Ret(x+9,y+12,4,2,ink);
            Ret(x+6,y+15,4,4,en?0x4080D0:C_SOMBRA);
            Ret(x+12,y+15,4,4,en?0x4080D0:C_SOMBRA);
            Ret(x+7,y+16,2,2,C_CINZA);Ret(x+13,y+16,2,2,C_CINZA);
            break;
        case IC_COPIAR:
            Ret(x+5,y+7,9,12,C_BRANCO);
            Ret(x+5,y+7,9,1,ink);Ret(x+4,y+7,1,12,ink);
            Ret(x+5,y+18,9,1,ink);Ret(x+13,y+7,1,12,ink);
            Ret(x+9,y+4,9,12,C_BRANCO);
            Ret(x+9,y+4,9,1,ink);Ret(x+8,y+4,1,12,ink);
            Ret(x+9,y+15,9,1,ink);Ret(x+17,y+4,1,12,ink);
            for(int k=0;k<3;k++)Ret(x+11,y+7+k*3,5,1,0xA0A0A0);
            break;
        case IC_COLAR:
            Ret(x+5,y+6,13,14,0xC8A030);
            Ret(x+8,y+4,7,3,0x808080);
            Ret(x+7,y+9,9,9,C_BRANCO);
            for(int k=0;k<3;k++)Ret(x+9,y+11+k*2,5,1,0xA0A0A0);
            break;
        case IC_UNDO:
            Ret(x+6,y+10,10,2,en?0x2050A0:C_SOMBRA);
            Ret(x+6,y+8,2,4,en?0x2050A0:C_SOMBRA);
            Ret(x+5,y+9,1,2,en?0x2050A0:C_SOMBRA);
            Ret(x+4,y+10,1,1,en?0x2050A0:C_SOMBRA);
            Ret(x+14,y+12,2,3,en?0x2050A0:C_SOMBRA);
            break;
        case IC_REDO:
            Ret(x+8,y+10,10,2,en?0x2050A0:C_SOMBRA);
            Ret(x+16,y+8,2,4,en?0x2050A0:C_SOMBRA);
            Ret(x+18,y+9,1,2,en?0x2050A0:C_SOMBRA);
            Ret(x+19,y+10,1,1,en?0x2050A0:C_SOMBRA);
            Ret(x+8,y+12,2,3,en?0x2050A0:C_SOMBRA);
            break;
        case IC_LOCALIZAR:
            Ret(x+6,y+6,8,8,C_BRANCO);
            Ret(x+6,y+6,8,1,ink);Ret(x+6,y+13,8,1,ink);
            Ret(x+5,y+6,1,8,ink);Ret(x+14,y+6,1,8,ink);
            Ret(x+13,y+13,2,2,ink);Ret(x+15,y+15,2,2,ink);Ret(x+17,y+17,2,2,ink);
            break;
        case IC_WRAP:
            Ret(x+5,y+6,13,1,ink);Ret(x+5,y+10,10,1,ink);
            Ret(x+15,y+10,1,3,ink);Ret(x+13,y+12,2,1,ink);Ret(x+5,y+14,13,1,ink);
            break;
        case IC_NEGRITO:
            Texto(x+7,y+7,"B",ink);Ret(x+8,y+7,1,9,ink);
            break;
        case IC_ITALICO:
            Ret(x+10,y+7,5,1,ink);
            Ret(x+10,y+8,2,7,ink);
            Ret(x+8,y+15,5,1,ink);
            break;
        case IC_SUBLINH:
            Texto(x+7,y+6,"U",ink);Ret(x+6,y+16,10,1,ink);
            break;
        case IC_COR:
            Ret(x+6,y+6,10,8,fmt_cor);
            Ret(x+6,y+6,10,1,ink);Ret(x+6,y+13,10,1,ink);
            Ret(x+5,y+6,1,8,ink);Ret(x+16,y+6,1,8,ink);
            Ret(x+6,y+16,10,2,0xE04040);
            break;
        case IC_ALINESQ:
            for(int k=0;k<4;k++){int w=(k%2)?8:12;Ret(x+5,y+6+k*3,w,1,ink);}
            break;
        case IC_ALINCENT:
            for(int k=0;k<4;k++){int w=(k%2)?8:12;Ret(x+11-w/2,y+6+k*3,w,1,ink);}
            break;
        case IC_ALINDIR:
            for(int k=0;k<4;k++){int w=(k%2)?8:12;Ret(x+17-w,y+6+k*3,w,1,ink);}
            break;
    }
}

static void Desenhar_Toolbar(void){
    Ret(0,LY_TOOLBAR,WIN_W,TOOLBAR_H,C_CINZA);
    Ret(0,LY_TOOLBAR,WIN_W,1,C_BRANCO);
    Ret(0,LY_TOOLBAR+TOOLBAR_H-1,WIN_W,1,C_SOMBRA);
    for(int i=0;i<g_tb_n;i++){
        Botao* b=&g_tb[i];
        if(b->y>=LY_FORMAT)continue;
        bool mk=Botao_Marcado(b->tipo);
        bool pr=(g_tb_press_idx==i);
        Ret(b->x,b->y,b->w,b->h,(pr||mk)?C_CINZA_CL:C_CINZA);
        Moldura95(b->x,b->y,b->w,b->h,pr||mk);
        Draw_Icone(b->tipo,b->x+(b->w-24)/2,b->y+(b->h-24)/2,b->activo);
    }
}

static void Desenhar_Formatacao(void){
    Ret(0,LY_FORMAT,WIN_W,FORMAT_H,C_CINZA);
    Ret(0,LY_FORMAT,WIN_W,1,C_BRANCO);
    Ret(0,LY_FORMAT+FORMAT_H-1,WIN_W,1,C_SOMBRA);
    for(int i=0;i<g_tb_n;i++){
        Botao* b=&g_tb[i];
        if(b->y<LY_FORMAT)continue;
        bool mk=Botao_Marcado(b->tipo);
        bool pr=(g_tb_press_idx==i);
        Ret(b->x,b->y,b->w,b->h,(pr||mk)?C_CINZA_CL:C_CINZA);
        Moldura95(b->x,b->y,b->w,b->h,pr||mk);
        Draw_Icone(b->tipo,b->x-1,b->y-1,true);
    }
    Texto(WIN_W-110,LY_FORMAT+10,"(documento)",C_MUTED);
}

static void Desenhar_Caminho(void){
    Ret(0,LY_CAMINHO,WIN_W,CAMINHO_H,C_CINZA);
    Ret(0,LY_CAMINHO,WIN_W,1,C_BRANCO);
    Ret(0,LY_CAMINHO+CAMINHO_H-1,WIN_W,1,C_SOMBRA);
    if(editando_caminho)
        Texto(MX+6,LY_CAMINHO+7,"Arquivo:",C_TEXTO);
    else if(caminho_atual[0])
        Texto(MX+6,LY_CAMINHO+7,caminho_atual,C_MUTED);
    else
        Texto(MX+6,LY_CAMINHO+7,"File > Abrir para carregar um ficheiro",C_MUTED);
}

/* ============================================================================
   [14] REGUA
============================================================================ */

static int Reg_Base(void){ return TXT_X+PAD_X; }

static void Marcador_Cima(int x,int y,uint32_t c){
    for(int k=0;k<5;k++)Ret(x-k,y+k,1+k*2,1,c);
    Ret(x-1,y+5,3,2,c);
}
static void Marcador_Baixo(int x,int y,uint32_t c){
    Ret(x-1,y,3,2,c);
    for(int k=0;k<5;k++)Ret(x-(4-k),y+2+k,1+(4-k)*2,1,c);
}

static void Desenhar_Regua(void){
    if(!g_mostra_regua)return;
    Regua_Sanear();

    int rw=TXT_W-SB_W;
    Ret(TXT_X,LY_REGUA,rw,REGUA_H,C_REGUA_FORA);
    Moldura95(TXT_X,LY_REGUA,rw,REGUA_H,true);

    int base=Reg_Base();
    int util_ini=base+reg_margem_esq;
    int util_fim=base+AREA_PX-reg_margem_dir;

    if(util_fim>util_ini)
        Ret(util_ini,LY_REGUA+2,util_fim-util_ini,REGUA_H-4,C_REGUA);

    for(int px=0;px<AREA_PX;px+=6){
        int x=base+px;
        if(x<util_ini||x>util_fim)continue;
        int rel=px-reg_margem_esq;
        if(rel<0)continue;
        if(rel%96==0){
            Ret(x,LY_REGUA+11,1,8,C_PRETO);
            char n[8];n[0]='\0';num_cat(n,sizeof(n),rel/96+1);
            Texto(x+3,LY_REGUA+11,n,C_TEXTO);
        }else if(rel%48==0) Ret(x,LY_REGUA+12,1,6,C_SOMBRA);
        else if(rel%24==0)  Ret(x,LY_REGUA+14,1,4,C_SOMBRA);
        else if(rel%12==0)  Ret(x,LY_REGUA+16,1,2,C_CINZA);
    }

    int xi=base+reg_margem_esq+reg_indent;
    int xe=util_ini;
    int xd=util_fim;

    Ret(xi-6,LY_REGUA+2,13,8,C_REGUA);
    Marcador_Cima(xi,LY_REGUA+2,C_PRETO);

    Ret(xe-6,LY_REGUA+11,13,9,C_REGUA);
    Marcador_Baixo(xe,LY_REGUA+11,C_PRETO);

    Ret(xd-6,LY_REGUA+11,13,9,C_REGUA);
    Marcador_Baixo(xd,LY_REGUA+11,C_PRETO);
}

static int Hit_Regua(int mx,int my){
    if(!g_mostra_regua)return 0;
    if(my<LY_REGUA||my>=LY_REGUA+REGUA_H)return 0;
    int base=Reg_Base();
    int xe=base+reg_margem_esq;
    int xi=base+reg_margem_esq+reg_indent;
    int xd=base+AREA_PX-reg_margem_dir;
    if(my<LY_REGUA+11){
        if(mx>=xi-7&&mx<=xi+7)return 2;
        return 0;
    }
    if(mx>=xe-7&&mx<=xe+7)return 1;
    if(mx>=xd-7&&mx<=xd+7)return 3;
    return 0;
}

static void Regua_Arrastar(int local_x){
    int base=Reg_Base();
    int rel=local_x-base;
    if(reg_arrasto==1)reg_margem_esq=rel;
    else if(reg_arrasto==2)reg_indent=rel-reg_margem_esq;
    else if(reg_arrasto==3)reg_margem_dir=AREA_PX-rel;
    Regua_Sanear();
    Clamp_Scroll();
}

/* ============================================================================
   [15] AREA DE TEXTO
============================================================================ */

static void Desenhar_Texto(void){
    int area_w=TXT_W-SB_W;
    Ret(TXT_X+1,LY_TEXTO+1,area_w-2,TEXTO_H-2,C_PAPEL);

    int sel_a=Sel_Ini(),sel_b=Sel_Fim();
    bool tem_sel=Tem_Selecao();
    int cu=Cols_Uteis();

    int p=0,vis=0,row=0;
    while(p<=doc_len&&row<VIEW_ROWS){
        int fim=Linha_Fim(p),n=fim-p;
        int us=wrap_on?((n+cu-1)/cu):1;
        if(us<1)us=1;

        for(int sg=0;sg<us&&row<VIEW_ROWS;sg++){
            if(vis<top_line){vis++;continue;}
            int ini=p+sg*cu;
            int fs=ini+cu; if(fs>fim)fs=fim;
            int py=LY_TEXTO+PAD_Y+row*CH_H;
            int off=Off_Segmento(ini,fs,sg==0);

            if(tem_sel){
                int a=(sel_a>ini)?sel_a:ini;
                int b=(sel_b<fs)?sel_b:fs;
                if(b>a){
                    int cx=TXT_X+PAD_X+off+(a-ini)*CH_W;
                    Ret(cx,py-1,(b-a)*CH_W,CH_H,C_AZUL_SEL);
                }
                if(sel_a<=fs&&sel_b>fs&&fs<doc_len&&!wrap_on){
                    int cx=TXT_X+PAD_X+off+(fs-ini)*CH_W;
                    if(cx<TXT_X+area_w-CH_W)Ret(cx,py-1,CH_W,CH_H,C_AZUL_SEL);
                }
            }

            for(int i=ini;i<fs;i++){
                unsigned char c=(unsigned char)doc[i];
                if(c<32)c=' ';
                bool dentro=tem_sel&&i>=sel_a&&i<sel_b;
                uint32_t cor=dentro?C_BRANCO:fmt_cor;
                int cx=TXT_X+PAD_X+off+(i-ini)*CH_W;
                if(cx>=TXT_X+area_w-CH_W)break;
                sys_draw_char(cx,py,c,cor,1);
                if(fmt_negrito)sys_draw_char(cx+1,py,c,cor,1);
                if(fmt_italico)Ret(cx+CH_W-2,py,1,2,cor);
                if(fmt_sublinhado)Ret(cx,py+CH_H-2,CH_W,1,cor);
            }

            if(cur>=ini&&cur<=fs){
                int cx=TXT_X+PAD_X+off+(cur-ini)*CH_W;
                if(cx<TXT_X+area_w-2)Ret(cx,py-1,2,CH_H,C_PRETO);
            }
            vis++;row++;
        }
        if(fim>=doc_len)break;
        p=fim+1;
    }

    int total=Linhas_Visuais();
    g_sb_activo=(total>VIEW_ROWS);
    g_sb_x=TXT_X+area_w;g_sb_y=LY_TEXTO+1;g_sb_h=TEXTO_H-2;

    Ret(g_sb_x,g_sb_y,SB_W-1,g_sb_h,C_SB_FUNDO);
    Ret(g_sb_x,g_sb_y,SB_W-1,14,C_CINZA);
    Moldura95(g_sb_x,g_sb_y,SB_W-1,14,false);
    for(int k=0;k<3;k++)Ret(g_sb_x+4+k,g_sb_y+8-k,7-k*2,1,C_PRETO);
    Ret(g_sb_x,g_sb_y+g_sb_h-14,SB_W-1,14,C_CINZA);
    Moldura95(g_sb_x,g_sb_y+g_sb_h-14,SB_W-1,14,false);
    for(int k=0;k<3;k++)Ret(g_sb_x+4+k,g_sb_y+g_sb_h-9+k,7-k*2,1,C_PRETO);

    if(g_sb_activo){
        int pista_y=g_sb_y+14,pista_h=g_sb_h-28;
        int th=pista_h*VIEW_ROWS/total;
        if(th<16)th=16;
        if(th>pista_h)th=pista_h;
        int curso=pista_h-th;
        int mt=total-VIEW_ROWS;if(mt<1)mt=1;
        int ty=pista_y+(curso*top_line)/mt;
        g_thumb_y=ty;g_thumb_h=th;
        Ret(g_sb_x+1,ty,SB_W-3,th,C_CINZA);
        Moldura95(g_sb_x+1,ty,SB_W-3,th,false);
        for(int k=0;k<3;k++){
            Ret(g_sb_x+4,ty+th/2-2+k*2,SB_W-9,1,C_BRANCO);
            Ret(g_sb_x+4,ty+th/2-1+k*2,SB_W-9,1,C_SOMBRA);
        }
    }
    Moldura95(TXT_X,LY_TEXTO,TXT_W,TEXTO_H,true);
}

static int Hit_SB(int mx,int my){
    if(mx<g_sb_x||mx>=g_sb_x+SB_W-1)return 0;
    if(my<g_sb_y||my>=g_sb_y+g_sb_h)return 0;
    if(my<g_sb_y+14)return 1;
    if(my>=g_sb_y+g_sb_h-14)return 2;
    if(!g_sb_activo)return 0;
    if(my>=g_thumb_y&&my<g_thumb_y+g_thumb_h)return 5;
    if(my<g_thumb_y)return 3;
    return 4;
}

static bool Na_Area_Texto(int rx,int ry){
    return (rx>=TXT_X&&rx<TXT_X+TXT_W-SB_W&&
            ry>=LY_TEXTO&&ry<LY_TEXTO+TEXTO_H);
}

/* ============================================================================
   [16] BARRA DE ESTADO
============================================================================ */

static void Desenhar_Status(void){
    int y=LY_STATUS;
    Ret(0,y,WIN_W,WIN_H-y-2,C_CINZA);
    Ret(0,y,WIN_W,1,C_SOMBRA);
    Ret(0,y+1,WIN_W,1,C_BRANCO);
    if(!g_mostra_status)return;

    int p1=MX,w1=360;
    int p2=p1+w1+4,w2=140;
    int p3=p2+w2+4,w3=140;
    int p4=p3+w3+4,w4=WIN_W-p4-MX;

    Moldura95(p1,y+4,w1,18,true);
    Moldura95(p2,y+4,w2,18,true);
    Moldura95(p3,y+4,w3,18,true);
    Moldura95(p4,y+4,w4,18,true);

    Texto(p1+6,y+9,status_msg,C_TEXTO);

    char b[64];
    int ini=Linha_Inicio(cur);
    b[0]='\0';s_cat(b,sizeof(b),"Ln ");
    num_cat(b,sizeof(b),Linha_De_Pos(cur)+1);
    s_cat(b,sizeof(b)," Col ");num_cat(b,sizeof(b),cur-ini+1);
    Texto(p2+6,y+9,b,C_TEXTO);

    b[0]='\0';num_cat(b,sizeof(b),doc_len);
    s_cat(b,sizeof(b)," B / ");num_cat(b,sizeof(b),Total_Linhas());
    s_cat(b,sizeof(b)," ln");
    Texto(p3+6,y+9,b,C_TEXTO);

    b[0]='\0';
    if(modificado)s_cat(b,sizeof(b),"[MOD] ");
    if(Tem_Selecao()){s_cat(b,sizeof(b),"sel ");num_cat(b,sizeof(b),Sel_Fim()-Sel_Ini());}
    else s_cat(b,sizeof(b),wrap_on?"wrap":"sem wrap");
    Texto(p4+6,y+9,b,modificado?0x802020:C_TEXTO);
}

static void Atualizar_Status(void){
    Doc_Sanear();
    if(LabelStatus)Label_SetText(LabelStatus,status_msg);
}

/* ============================================================================
   [17] DIALOGOS
============================================================================ */

static void Dlg_Rect(int*x,int*y,int*w,int*h){
    if(g_dialogo==DLG_PROPS){*w=360;*h=230;}
    else if(g_dialogo==DLG_SOBRE){*w=380;*h=180;}
    else{*w=440;*h=150;}
    *x=(WIN_W-*w)/2;*y=(WIN_H-*h)/2-20;
}
static void Dialogo_Botoes(int*ax,int*ay,int*aw,int*ah,int*bx,int*by,int*bw,int*bh){
    int x,y,w,h;Dlg_Rect(&x,&y,&w,&h);
    *aw=100;*ah=26;*bw=100;*bh=26;
    *ax=x+w-*aw-*bw-24;*ay=y+h-*ah-14;
    *bx=x+w-*bw-12;*by=*ay;
}

static void Desenhar_Dialogo(void){
    if(g_dialogo==DLG_NENHUM)return;
    int x,y,w,h;Dlg_Rect(&x,&y,&w,&h);
    Ret(x+4,y+4,w,h,C_SOMBRA_ES);
    Ret(x,y,w,h,C_CINZA);
    Moldura95(x,y,w,h,false);
    Ret(x+2,y+2,w-4,22,C_AZUL_SEL);
    const char* tit=g_dialogo==DLG_LOCALIZAR?"Localizar":
                    g_dialogo==DLG_SUBSTITUIR?"Substituir":
                    g_dialogo==DLG_PROPS?"Propriedades do documento":"Sobre o WordPade";
    Texto(x+8,y+8,tit,C_BRANCO);

    if(g_dialogo==DLG_PROPS){
        char b[96];int yy=y+36;
        b[0]='\0';s_cat(b,sizeof(b),"Ficheiro: ");
        s_cat(b,sizeof(b),caminho_atual[0]?caminho_atual:"(sem nome)");
        Texto(x+12,yy,b,C_TEXTO);yy+=20;
        b[0]='\0';s_cat(b,sizeof(b),"Caracteres: ");num_cat(b,sizeof(b),doc_len);
        Texto(x+12,yy,b,C_TEXTO);yy+=18;
        b[0]='\0';s_cat(b,sizeof(b),"Palavras: ");num_cat(b,sizeof(b),Contar_Palavras());
        Texto(x+12,yy,b,C_TEXTO);yy+=18;
        b[0]='\0';s_cat(b,sizeof(b),"Linhas: ");num_cat(b,sizeof(b),Total_Linhas());
        Texto(x+12,yy,b,C_TEXTO);yy+=18;
        b[0]='\0';s_cat(b,sizeof(b),"Linhas visuais: ");num_cat(b,sizeof(b),Linhas_Visuais());
        Texto(x+12,yy,b,C_TEXTO);yy+=18;
        b[0]='\0';s_cat(b,sizeof(b),"Margens: ");
        num_cat(b,sizeof(b),reg_margem_esq/CH_W);s_cat(b,sizeof(b)," / ");
        num_cat(b,sizeof(b),reg_margem_dir/CH_W);s_cat(b,sizeof(b)," col");
        Texto(x+12,yy,b,C_TEXTO);yy+=18;
        Texto(x+12,yy,modificado?"Estado: modificado":"Estado: guardado",
              modificado?0x802020:0x206020);
    }
    else if(g_dialogo==DLG_SOBRE){
        Texto(x+16,y+40,"WordPade LBF v2.1",C_TEXTO);
        Texto(x+16,y+60,"Editor com interface propria - exemplo",C_MUTED);
        Texto(x+16,y+80,"Nucleo derivado do Editor v2.3",C_MUTED);
        Texto(x+16,y+100,"Menus, icones, regua e dialogos desenhados.",C_MUTED);
        Texto(x+16,y+116,"Veja WordPad.c para a versao so com SDK.",C_MUTED);
    }
    else{
        Texto(x+12,y+38,"Localizar:",C_TEXTO);
        if(g_dialogo==DLG_SUBSTITUIR)Texto(x+12,y+70,"Substituir por:",C_TEXTO);
        else Texto(x+12,y+70,"(Enter localiza o proximo)",C_MUTED);

        Draw_Edit_Manual(x+120,y+34,w-136,22,edit_text(EditLocalizar),
                         MyApp.ActiveFocus==EditLocalizar);
        if(g_dialogo==DLG_SUBSTITUIR)
            Draw_Edit_Manual(x+120,y+66,w-136,22,edit_text(EditSubstituir),
                             MyApp.ActiveFocus==EditSubstituir);
    }

    int ax,ay,aw,ah,bx,by,bw,bh;
    Dialogo_Botoes(&ax,&ay,&aw,&ah,&bx,&by,&bw,&bh);
    const char* la=g_dialogo==DLG_LOCALIZAR?"Localizar":
                   g_dialogo==DLG_SUBSTITUIR?"Substituir":"OK";
    const char* lb=g_dialogo==DLG_SUBSTITUIR?"Todos":"Fechar";
    Ret(ax,ay,aw,ah,g_dlg_hover==1?C_CINZA_CL:C_CINZA);
    Moldura95(ax,ay,aw,ah,false);
    Texto(ax+(aw-TextoW(la))/2,ay+9,la,C_TEXTO);
    Ret(bx,by,bw,bh,g_dlg_hover==2?C_CINZA_CL:C_CINZA);
    Moldura95(bx,by,bw,bh,false);
    Texto(bx+(bw-TextoW(lb))/2,by+9,lb,C_TEXTO);
}

static int Hit_Dialogo(int mx,int my){
    if(g_dialogo==DLG_NENHUM)return 0;
    int ax,ay,aw,ah,bx,by,bw,bh;
    Dialogo_Botoes(&ax,&ay,&aw,&ah,&bx,&by,&bw,&bh);
    if(mx>=ax&&mx<ax+aw&&my>=ay&&my<ay+ah)return 1;
    if(mx>=bx&&mx<bx+bw&&my>=by&&my<by+bh)return 2;
    int x,y,w,h;Dlg_Rect(&x,&y,&w,&h);
    if(mx>=x&&mx<x+w&&my>=y&&my<y+h)return 3;
    return 4;
}

/* ============================================================================
   [18] ACCOES
============================================================================ */

static void Executar_Accao(int ac){
    switch(ac){
        case AC_NOVO:Novo();break;
        case AC_ABRIR:Abrir_Campo_Caminho(false);break;
        case AC_SALVAR:Salvar();break;
        case AC_SALVARCOMO:Abrir_Campo_Caminho(true);break;
        case AC_FECHAR:
            if(my_app_slot>=0)IPC_WINDOW_LIST[my_app_slot].is_active=0;
            break;
        case AC_UNDO:Undo();break;
        case AC_REDO:Redo();break;
        case AC_RECORTAR:Recortar();break;
        case AC_COPIAR:Copiar();break;
        case AC_COLAR:Colar();break;
        case AC_TUDO:Selecionar_Tudo();break;
        case AC_APAGAR:Delete();break;
        case AC_WRAP:
            wrap_on=!wrap_on;top_line=0;Clamp_Scroll();
            Set_Status(wrap_on?"Quebra de linha activa.":"Quebra desligada.");
            break;
        case AC_REGUA:g_mostra_regua=!g_mostra_regua;break;
        case AC_STATUS:g_mostra_status=!g_mostra_status;break;
        case AC_LOCALIZAR:
            g_dialogo=DLG_LOCALIZAR;g_dlg_hover=0;
            MyApp.ActiveFocus=EditLocalizar;
            if(EditLocalizar&&EditLocalizar->KernelHandle)
                g_focused_control=(void*)EditLocalizar->KernelHandle;
            Set_Status("Localizar: escreva e Enter.");
            break;
        case AC_SUBSTITUIR:
            g_dialogo=DLG_SUBSTITUIR;g_dlg_hover=0;
            MyApp.ActiveFocus=EditLocalizar;
            if(EditLocalizar&&EditLocalizar->KernelHandle)
                g_focused_control=(void*)EditLocalizar->KernelHandle;
            Set_Status("Substituir: escreva os dois campos.");
            break;
        case AC_DATA:{
            rtc_time_t t;
            int rc=sys_get_rtc(&t);
            (void)rc;
            bool valido=(t.year>=2000&&t.year<2100&&
                         t.month>=1&&t.month<=12&&
                         t.day>=1&&t.day<=31&&
                         t.hour<24&&t.min<60);
            if(valido){
                char b[48];b[0]='\0';
                if(t.day<10)s_cat(b,sizeof(b),"0");
                num_cat(b,sizeof(b),t.day);s_cat(b,sizeof(b),"/");
                if(t.month<10)s_cat(b,sizeof(b),"0");
                num_cat(b,sizeof(b),t.month);s_cat(b,sizeof(b),"/");
                num_cat(b,sizeof(b),t.year);s_cat(b,sizeof(b)," ");
                if(t.hour<10)s_cat(b,sizeof(b),"0");
                num_cat(b,sizeof(b),t.hour);s_cat(b,sizeof(b),":");
                if(t.min<10)s_cat(b,sizeof(b),"0");
                num_cat(b,sizeof(b),t.min);
                Undo_Push();
                if(Tem_Selecao())Apagar_Selecao();
                int n=Doc_Inserir(cur,b,(int)strlen(b));
                cur+=n;modificado=true;
                Doc_Sanear();Scroll_Para_Cursor();
                Set_Status("Data e hora inseridas.");
            }else Set_Status("RTC indisponivel.");
            break;}
        case AC_TAB:
            Undo_Push();
            for(int i=0;i<4;i++)Inserir_Char(' ');
            break;
        case AC_NEGRITO:
            fmt_negrito=!fmt_negrito;
            Set_Status(fmt_negrito?"Negrito ligado.":"Negrito desligado.");
            break;
        case AC_ITALICO:
            fmt_italico=!fmt_italico;
            Set_Status(fmt_italico?"Italico ligado.":"Italico desligado.");
            break;
        case AC_SUBLINH:
            fmt_sublinhado=!fmt_sublinhado;
            Set_Status(fmt_sublinhado?"Sublinhado ligado.":"Sublinhado desligado.");
            break;
        case AC_ALINESQ:fmt_alinhamento=0;Set_Status("Alinhado a esquerda.");break;
        case AC_ALINCENT:fmt_alinhamento=1;Set_Status("Centrado.");break;
        case AC_ALINDIR:fmt_alinhamento=2;Set_Status("Alinhado a direita.");break;
        case AC_COR:{
            static const uint32_t pal[8]={0x000000,0x802020,0x206020,0x204080,
                                          0x804020,0x602080,0x206060,0x606060};
            static int idx=0;
            idx=(idx+1)%8;fmt_cor=pal[idx];
            Set_Status("Cor do texto alterada.");
            break;}
        case AC_REGRESET:
            reg_margem_esq=0;reg_indent=0;reg_margem_dir=0;
            Regua_Sanear();Clamp_Scroll();
            Set_Status("Margens repostas.");
            break;
        case AC_PROPS:g_dialogo=DLG_PROPS;g_dlg_hover=0;break;
        case AC_SOBRE:g_dialogo=DLG_SOBRE;g_dlg_hover=0;break;
    }
}

/* ============================================================================
   [19] TECLADO
============================================================================ */

static bool Foco_Em_Campo(void){
    return (MyApp.ActiveFocus==EditArquivo||
            MyApp.ActiveFocus==EditLocalizar||
            MyApp.ActiveFocus==EditSubstituir);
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
                case 'A':Selecionar_Tudo();return true;
                case 'C':Copiar();return true;
                case 'X':Recortar();return true;
                case 'V':Colar();return true;
                case 'S':Salvar();return true;
                case 'O':Abrir_Campo_Caminho(false);return true;
                case 'N':Novo();return true;
                case 'Z':Undo();return true;
                case 'Y':Redo();return true;
                case 'F':Executar_Accao(AC_LOCALIZAR);return true;
                case 'H':Executar_Accao(AC_SUBSTITUIR);return true;
                case 'B':Executar_Accao(AC_NEGRITO);return true;
                case 'I':Executar_Accao(AC_ITALICO);return true;
                case 'U':Executar_Accao(AC_SUBLINH);return true;
                default:break;
            }
        }
        else if(k>=1&&k<=26&&k!=8&&k!=9&&k!=10&&k!=13){
            switch(k){
                case 1:Selecionar_Tudo();return true;
                case 3:Copiar();return true;
                case 24:Recortar();return true;
                case 22:Colar();return true;
                case 19:Salvar();return true;
                case 15:Abrir_Campo_Caminho(false);return true;
                case 14:Novo();return true;
                case 26:Undo();return true;
                case 25:Redo();return true;
                case 6:Executar_Accao(AC_LOCALIZAR);return true;
                default:break;
            }
        }
        return true;
    }

    if(k==13||k==10){
        if(MyApp.ActiveFocus==EditArquivo){
            if(salvando_como)Salvar(); else Carregar();
            return true;
        }
        if(MyApp.ActiveFocus==EditLocalizar){Localizar_Proximo();return true;}
        if(MyApp.ActiveFocus==EditSubstituir){Substituir_Um();return true;}
    }

    if(k==K_ESC){
        if(Algum_Combo_Aberto())return false;
        if(g_menu_aberto>=0){Menu_Fechar();return true;}
        if(g_dialogo!=DLG_NENHUM){
            g_dialogo=DLG_NENHUM;MyApp.ActiveFocus=NULL;
            Set_Status("Dialogo fechado.");return true;
        }
        if(Foco_Em_Campo()){
            MyApp.ActiveFocus=NULL;
            editando_caminho=false;salvando_como=false;
            Set_Status("Campo fechado.");return true;
        }
        Sel_Limpar();return true;
    }

    if(Foco_Em_Campo())return false;

    switch(k){
        case K_LEFT:Esquerda(false);return true;
        case K_RIGHT:Direita(false);return true;
        case K_UP:Cima(false);return true;
        case K_DOWN:Baixo(false);return true;
        case K_HOME:Home(false);return true;
        case K_END:End(false);return true;
        case K_PGUP:Pagina(-VIEW_ROWS,false);return true;
        case K_PGDN:Pagina(+VIEW_ROWS,false);return true;
        case K_DELETE:Delete();return true;
        case 8:Backspace();return true;
        case 13:case 10:Undo_Push();Inserir_Char('\n');return true;
        case 9:Undo_Push();for(int i=0;i<4;i++)Inserir_Char(' ');return true;
        default:break;
    }
    if((k>=32&&k<=126)||k>=0x80){Inserir_Char((char)k);return true;}
    return false;
}

/* ============================================================================
   [20] PORTAO DO MOTOR
============================================================================ */

static bool Clique_Em_Campo(int rx,int ry){
    if(g_campo_arquivo_vis&&Dentro(EditArquivo,rx,ry))return true;
    if(g_campo_busca_vis&&Dentro(EditLocalizar,rx,ry))return true;
    if(g_campo_subst_vis&&Dentro(EditSubstituir,rx,ry))return true;
    return false;
}

static bool Motor_Recebe_Clique(int rx,int ry){
    if(g_clique_nosso)return false;
    if(g_menu_aberto>=0)return false;
    if(g_dialogo!=DLG_NENHUM)return false;
    if(Algum_Combo_Aberto())return false;
    if(Area_Bloqueada(rx,ry))return false;
    events_process_mouse(rx,ry,1,0);
    GUI_ProcessMouseClick(&MyApp,rx,ry);
    return true;
}

/* ============================================================================
   [21] RENDER
============================================================================ */

static void Flush_Grafico(void){
    if(my_app_slot<0||!MyApp.MainWindow)return;

    gui_draw_form((TForm*)MyApp.MainWindow);
    gui_render_form((TForm*)MyApp.MainWindow);

    Ret(0,LY_MENU,WIN_W,MENU_H,C_CINZA);
    Ret(0,LY_MENU+MENU_H-1,WIN_W,1,C_SOMBRA);
    Menu_Geometria();
    for(int i=0;i<N_MENUS;i++){
        if(g_menu_aberto==i){
            Ret(g_menu_x[i],LY_MENU+2,g_menu_w[i],MENU_H-4,C_AZUL_SEL);
            Texto(g_menu_x[i]+7,LY_MENU+6,g_menu_tit[i],C_BRANCO);
        }else Texto(g_menu_x[i]+7,LY_MENU+6,g_menu_tit[i],C_TEXTO);
    }

    Desenhar_Toolbar();
    Desenhar_Formatacao();
    Desenhar_Caminho();
    Desenhar_Regua();
    Desenhar_Texto();
    Desenhar_Status();

    Repor_Controlos();

    if(ComboFonte&&ComboFonte->DroppedDown)
        Draw_Combo_Aba(CF_X,CTRL_Y+CTRL_H,CF_W,4,g_fontes,g_idx_fonte);
    if(ComboTamanho&&ComboTamanho->DroppedDown)
        Draw_Combo_Aba(CT_X,CTRL_Y+CTRL_H,CT_W,4,g_tamanhos,g_idx_tamanho);

    if(g_menu_aberto>=0){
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
            if(ac==AC_WRAP&&wrap_on)mk=true;
            if(ac==AC_REGUA&&g_mostra_regua)mk=true;
            if(ac==AC_STATUS&&g_mostra_status)mk=true;
            if(ac==AC_NEGRITO&&fmt_negrito)mk=true;
            if(ac==AC_ITALICO&&fmt_italico)mk=true;
            if(ac==AC_SUBLINH&&fmt_sublinhado)mk=true;
            if(ac==AC_ALINESQ&&fmt_alinhamento==0)mk=true;
            if(ac==AC_ALINCENT&&fmt_alinhamento==1)mk=true;
            if(ac==AC_ALINDIR&&fmt_alinhamento==2)mk=true;
            if(mk)Texto(x+5,iy+7,"*",g_menu_hover==i?C_BRANCO:C_TEXTO);
        }
    }

    Desenhar_Dialogo();
    OS_IPC_FlipBuffers(my_app_slot,WIN_W,WIN_H);
}

static void Renderizar(void){
    Doc_Sanear();Scroll_Para_Cursor();Atualizar_Status();Flush_Grafico();
}

/* ============================================================================
   [22] IPC, LAYOUT E MAIN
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

static void OnComboNoop(void* s){(void)s;Sincronizar_Combos();}

static void Criar_Layout(void){
    EditArquivo=GUI_CreateEdit(&MyApp,EC_X,EC_Y,EC_W,EC_H,"",NULL);
    EditLocalizar=GUI_CreateEdit(&MyApp,0,0,10,10,"",NULL);
    EditSubstituir=GUI_CreateEdit(&MyApp,0,0,10,10,"",NULL);
    LabelStatus=GUI_CreateLabel(&MyApp,MX,LY_STATUS+9,"Pronto");

    ComboFonte=GUI_CreateComboBoxEx(&MyApp,CF_X,CTRL_Y,CF_W,CTRL_H,OnComboNoop);
    GUI_ComboBoxEx_AddItem(ComboFonte,"Arial");
    GUI_ComboBoxEx_AddItem(ComboFonte,"Courier");
    GUI_ComboBoxEx_AddItem(ComboFonte,"Times");
    GUI_ComboBoxEx_AddItem(ComboFonte,"System");
    GUI_ComboBoxEx_SetIndex(ComboFonte,0);

    ComboTamanho=GUI_CreateComboBoxEx(&MyApp,CT_X,CTRL_Y,CT_W,CTRL_H,OnComboNoop);
    GUI_ComboBoxEx_AddItem(ComboTamanho,"8");
    GUI_ComboBoxEx_AddItem(ComboTamanho,"10");
    GUI_ComboBoxEx_AddItem(ComboTamanho,"12");
    GUI_ComboBoxEx_AddItem(ComboTamanho,"14");
    GUI_ComboBoxEx_SetIndex(ComboTamanho,1);
}

static void Posicionar_Campos(void){
    if(EditArquivo&&EditArquivo->KernelHandle){
        g_campo_arquivo_vis=editando_caminho;
        gui_set_prop((void*)EditArquivo->KernelHandle,PROP_VISIBLE,editando_caminho?1:0);
    }
    bool dlg=(g_dialogo==DLG_LOCALIZAR||g_dialogo==DLG_SUBSTITUIR);
    if(EditLocalizar&&EditLocalizar->KernelHandle){
        if(dlg){
            int x,y,w,h;Dlg_Rect(&x,&y,&w,&h);
            EditLocalizar->Left=x+120;EditLocalizar->Top=y+34;
            EditLocalizar->Width=w-136;EditLocalizar->Height=22;
            g_campo_busca_vis=true;
            gui_set_prop((void*)EditLocalizar->KernelHandle,PROP_VISIBLE,1);
            gui_set_prop((void*)EditLocalizar->KernelHandle,PROP_LEFT,x+120);
            gui_set_prop((void*)EditLocalizar->KernelHandle,PROP_TOP,y+34);
            gui_set_prop((void*)EditLocalizar->KernelHandle,PROP_WIDTH,w-136);
            gui_set_prop((void*)EditLocalizar->KernelHandle,PROP_HEIGHT,22);
        }else{
            g_campo_busca_vis=false;
            gui_set_prop((void*)EditLocalizar->KernelHandle,PROP_VISIBLE,0);
        }
    }
    if(EditSubstituir&&EditSubstituir->KernelHandle){
        if(g_dialogo==DLG_SUBSTITUIR){
            int x,y,w,h;Dlg_Rect(&x,&y,&w,&h);
            EditSubstituir->Left=x+120;EditSubstituir->Top=y+66;
            EditSubstituir->Width=w-136;EditSubstituir->Height=22;
            g_campo_subst_vis=true;
            gui_set_prop((void*)EditSubstituir->KernelHandle,PROP_VISIBLE,1);
            gui_set_prop((void*)EditSubstituir->KernelHandle,PROP_LEFT,x+120);
            gui_set_prop((void*)EditSubstituir->KernelHandle,PROP_TOP,y+66);
            gui_set_prop((void*)EditSubstituir->KernelHandle,PROP_WIDTH,w-136);
            gui_set_prop((void*)EditSubstituir->KernelHandle,PROP_HEIGHT,22);
        }else{
            g_campo_subst_vis=false;
            gui_set_prop((void*)EditSubstituir->KernelHandle,PROP_VISIBLE,0);
        }
    }
}

int main(int argc,char* argv[]){
    (void)argc;(void)argv;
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
    Montar_Botoes();
    Regua_Sanear();

    if(argc>=2&&argv[1]&&argv[1][0]){
        GUI_Edit_SetText(EditArquivo,argv[1]);
        Carregar();
    }else{
        Doc_Limpar();
        Set_Status("Pronto. Digite ou abra um ficheiro (Ctrl+O).");
    }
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
                g_arrastando_sb=false;g_arrastando_texto=false;
                reg_arrasto=0;ctrl_on=false;shift_on=false;
                g_clique_nosso=false;g_press_ativa=false;
            }
            redraw=true;
        }

        /* arrasto do thumb */
        if(g_arrastando_sb){
            mouse_t mm;get_mouse(&mm);
            if(mm.buttons&1){
                int ly=(int)mm.y-IPC_WINDOW_LIST[my_app_slot].y;
                int alvo=ly-g_sb_offset;
                int pista_y=g_sb_y+14,pista_h=g_sb_h-28;
                int curso=pista_h-g_thumb_h;
                if(curso>0){
                    int rel=alvo-pista_y;
                    if(rel<0)rel=0;
                    if(rel>curso)rel=curso;
                    int total=Linhas_Visuais();
                    int mt=total-VIEW_ROWS;if(mt<1)mt=1;
                    int novo=(rel*mt)/curso;
                    if(novo!=top_line){top_line=novo;Clamp_Scroll();redraw=true;}
                }
            }else g_arrastando_sb=false;
        }

        /* arrasto dos marcadores da regua */
        if(reg_arrasto){
            mouse_t mm;get_mouse(&mm);
            if(mm.buttons&1){
                int lx=(int)mm.x-IPC_WINDOW_LIST[my_app_slot].x;
                Regua_Arrastar(lx);
                redraw=true;
            }else reg_arrasto=0;
        }

        /* hover do menu enquanto a pressao dura */
        if(g_menu_aberto>=0&&g_press_ativa){
            int h=Hit_MenuItem(g_mx,g_my);
            if(h!=g_menu_hover){g_menu_hover=h;redraw=true;}
        }

        if(Algum_Combo_Aberto())redraw=true;

        /* teclado */
        if(focado){
            char key=Obter_Tecla();
            if(key!=0){
                if(Algum_Combo_Aberto()){
                    GUI_ProcessKeyboard(&MyApp,key);
                    Sincronizar_Combos();
                }
                else if(!Handle_Key(key))GUI_ProcessKeyboard(&MyApp,key);
                Doc_Sanear();Scroll_Para_Cursor();Atualizar_Status();
                redraw=true;
            }
        }

        /* ==============================================================
           RATO
           
           [FIX 1] g_press_ativa detecta o reenvio do Explorer.
           Enquanto o botao esta down, so o PRIMEIRO evento age.
           Os seguintes apenas alimentam arrastos legitimos.
        ============================================================== */
        if(IPC_WINDOW_LIST[my_app_slot].has_click_event==1){
            IPC_WINDOW_LIST[my_app_slot].has_click_event=0;
            g_quiet=0;

            if(focado){
                int rx=IPC_WINDOW_LIST[my_app_slot].local_click_x;
                int ry=IPC_WINDOW_LIST[my_app_slot].local_click_y;
                g_ultimo_x=rx;g_ultimo_y=ry;g_mx=rx;g_my=ry;

                /* --- REENVIO: ignora a accao, so arrastos --- */
                if(g_press_ativa){
                    if(g_arrastando_texto&&Na_Area_Texto(rx,ry)){
                        cur=Pos_Do_Clique(rx,ry);
                        Scroll_Para_Cursor();Doc_Sanear();Atualizar_Status();
                        redraw=true;
                    }
                    else if(campo_mouse_down&&Clique_Em_Campo(rx,ry)){
                        events_process_mouse(rx,ry,1,0);
                        GUI_ProcessMouseClick(&MyApp,rx,ry);
                        redraw=true;
                    }
                    else if(Algum_Combo_Aberto()){
                        GUI_ProcessMouseClick(&MyApp,rx,ry);
                        Sincronizar_Combos();
                        redraw=true;
                    }
                }
                /* --- PRIMEIRO clique desta pressao --- */
                else{
                    g_press_ativa=true;

                    /* 1: combo aberto */
                    if(Algum_Combo_Aberto()){
                        g_clique_nosso=true;
                        g_mouse_hold=0;
                        GUI_ProcessMouseClick(&MyApp,rx,ry);
                        Sincronizar_Combos();
                        redraw=true;
                    }
                    /* 2: dialogo modal */
                    else if(g_dialogo!=DLG_NENHUM){
                        g_clique_nosso=true;
                        g_mouse_hold=0;
                        int z=Hit_Dialogo(rx,ry);
                        if(z==1){
                            if(g_dialogo==DLG_LOCALIZAR)Localizar_Proximo();
                            else if(g_dialogo==DLG_SUBSTITUIR)Substituir_Um();
                            else{g_dialogo=DLG_NENHUM;MyApp.ActiveFocus=NULL;}
                        }else if(z==2){
                            if(g_dialogo==DLG_SUBSTITUIR)Substituir_Todos();
                            else{g_dialogo=DLG_NENHUM;MyApp.ActiveFocus=NULL;}
                        }else if(z==4){
                            g_dialogo=DLG_NENHUM;MyApp.ActiveFocus=NULL;
                            Set_Status("Dialogo fechado.");
                        }else if(z==3){
                            if(Dentro(EditLocalizar,rx,ry)){
                                MyApp.ActiveFocus=EditLocalizar;
                                g_focused_control=(void*)EditLocalizar->KernelHandle;
                                campo_mouse_down=true;
                                events_process_mouse(rx,ry,1,0);
                                GUI_Edit_MousePos(EditLocalizar,
                                                  rx-EditLocalizar->Left,false);
                                g_clique_nosso=false;
                            }
                            else if(g_dialogo==DLG_SUBSTITUIR&&Dentro(EditSubstituir,rx,ry)){
                                MyApp.ActiveFocus=EditSubstituir;
                                g_focused_control=(void*)EditSubstituir->KernelHandle;
                                campo_mouse_down=true;
                                events_process_mouse(rx,ry,1,0);
                                GUI_Edit_MousePos(EditSubstituir,
                                                  rx-EditSubstituir->Left,false);
                                g_clique_nosso=false;
                            }
                        }
                        redraw=true;
                    }
                    /* 3: menu */
                    else if(Menu_TratarClique(rx,ry)){
                        g_clique_nosso=true;
                        g_mouse_hold=0;
                        redraw=true;
                    }
                    else{
                        int tb=-1;
                        for(int i=0;i<g_tb_n;i++){
                            Botao* b=&g_tb[i];
                            if(rx>=b->x&&rx<b->x+b->w&&ry>=b->y&&ry<b->y+b->h){tb=i;break;}
                        }
                        /* 4: toolbar e formatacao */
                        if(tb>=0){
                            g_clique_nosso=true;
                            if(g_tb[tb].activo){
                                g_tb_press_idx=tb;
                                g_mouse_hold=4;
                                Executar_Accao(g_tb[tb].accao);
                            }
                            redraw=true;
                        }
                        /* 5: combos fechados */
                        else if(Dentro(ComboFonte,rx,ry)||Dentro(ComboTamanho,rx,ry)){
                            g_clique_nosso=true;
                            g_mouse_hold=0;
                            GUI_ProcessMouseClick(&MyApp,rx,ry);
                            Sincronizar_Combos();
                            redraw=true;
                        }
                        /* 6: regua */
                        else if(g_mostra_regua&&ry>=LY_REGUA&&ry<LY_REGUA+REGUA_H){
                            g_clique_nosso=true;
                            g_mouse_hold=0;
                            int z=Hit_Regua(rx,ry);
                            if(z){reg_arrasto=z;Regua_Arrastar(rx);}
                            redraw=true;
                        }
                        /* 7: scrollbar e area de texto */
                        else if(Hit_SB(rx,ry)||Na_Area_Texto(rx,ry)){
                            g_clique_nosso=true;
                            g_mouse_hold=0;
                            int z=Hit_SB(rx,ry);
                            if(z){
                                int total=Linhas_Visuais();
                                int mt=total-VIEW_ROWS;if(mt<0)mt=0;
                                if(z==1){top_line--;if(top_line<0)top_line=0;}
                                else if(z==2){top_line++;if(top_line>mt)top_line=mt;}
                                else if(z==3){top_line-=VIEW_ROWS;if(top_line<0)top_line=0;}
                                else if(z==4){top_line+=VIEW_ROWS;if(top_line>mt)top_line=mt;}
                                else if(z==5){
                                    g_arrastando_sb=true;
                                    g_sb_offset=ry-g_thumb_y;
                                }
                                Clamp_Scroll();
                            }else{
                                int nova=Pos_Do_Clique(rx,ry);
                                cur=nova;anchor=nova;
                                g_arrastando_texto=true;
                                MyApp.ActiveFocus=NULL;
                                Scroll_Para_Cursor();Doc_Sanear();
                            }
                            Atualizar_Status();
                            redraw=true;
                        }
                        /* 8: campos do SDK */
                        else if(Clique_Em_Campo(rx,ry)){
                            g_clique_nosso=false;
                            campo_mouse_down=true;
                            g_mouse_hold=0;
                            TGUIControl* alvo=NULL;
                            if(g_campo_arquivo_vis&&Dentro(EditArquivo,rx,ry))
                                alvo=EditArquivo;
                            else if(g_campo_busca_vis&&Dentro(EditLocalizar,rx,ry))
                                alvo=EditLocalizar;
                            else if(g_campo_subst_vis&&Dentro(EditSubstituir,rx,ry))
                                alvo=EditSubstituir;
                            if(alvo&&alvo->KernelHandle){
                                MyApp.ActiveFocus=alvo;
                                g_focused_control=(void*)alvo->KernelHandle;
                                events_process_mouse(rx,ry,1,0);
                                GUI_Edit_MousePos(alvo,rx-alvo->Left,false);
                            }
                            redraw=true;
                        }
                        /* 9: portao do motor */
                        else{
                            g_clique_nosso=false;
                            if(Motor_Recebe_Clique(rx,ry))redraw=true;
                        }
                    }
                }
            }
        }else{
            if(g_quiet<CLICK_QUIET)g_quiet++;
        }

        if(g_mouse_hold>0){
            g_mouse_hold--;
            if(g_mouse_hold==0){g_tb_press_idx=-1;redraw=true;}
        }

        /* --------------------------------------------------------------
           RELEASE — fim da pressao
           
           [FIX 3] g_clique_nosso diz se o primeiro clique foi nosso.
           Se sim, nada vai ao motor. g_press_ativa liberta-se aqui.
        -------------------------------------------------------------- */
        if(g_quiet>=CLICK_QUIET&&g_press_ativa){
            if(!g_clique_nosso && g_menu_aberto<0 && g_bloq_frames<=0 &&
               !Area_Bloqueada(g_ultimo_x,g_ultimo_y) &&
               g_dialogo==DLG_NENHUM && !Algum_Combo_Aberto()){
                events_process_mouse(g_ultimo_x,g_ultimo_y,0,0);
            }
            GUI_MouseRelease(&MyApp);

            g_press_ativa=false;
            g_arrastando_sb=false;
            g_arrastando_texto=false;
            reg_arrasto=0;
            campo_mouse_down=false;
            g_clique_nosso=false;
            if(anchor==cur)anchor=-1;
            Atualizar_Status();
            redraw=true;
        }

        if(g_bloq_frames>0)g_bloq_frames--;

        if(redraw){
            Montar_Botoes();
            Posicionar_Campos();
            Flush_Grafico();
        }
        sys_sleep(focado?16:32);
    }

    sys_exit();
    return 0;
}
