/* ============================================================================
   WORDPAD LBF v2.2 - Editor de texto do LBF-OS
   
   ---------------------------------------------------------------------------
   CORRECCOES v2.2
   
   [1] RATO IDENTICO AO STUDIO_CREATE. Ramos exclusivos por else if,
       com o combo aberto SEMPRE primeiro. O scrollbar e a area de texto
       juntam-se ao ramo dos campos (todos precisam de eventos continuos),
       nao sao ramos proprios que possam correr antes do teste do combo.
       cooldown=8, combo_consumiu bloqueia o events_process_mouse no release.
   
   [2] BOTOES A TODA A LARGURA. Cada linha divide os 860 px uteis pelo
       numero de botoes, com gap de 6. Preenchem as duas extremidades.
   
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

#define APP_TITLE   "WordPad LBF v2.2"

#define WIN_W       880
#define WIN_H       700

#define MAX_DOC     32768
#define CLIP_CAP    8192
#define PATH_CAP    128
#define UNDO_NIVEIS 24

#define LY_LINHA1   38
#define LY_LINHA2   70
#define LY_LINHA3   102
#define LY_CAMINHO  134
#define LY_BUSCA    166
#define LY_TEXTO    200
#define TEXTO_H     424

#define LY_INFO     636
#define LY_STATUS   654
#define LY_AJUDA    672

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

#define BTN_H       26
#define BTN_GAP     6
#define LINHA_W     (WIN_W - MX*2)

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

#define CLICK_COOLDOWN 8
#define CLICK_QUIET    3

#define C_CINZA     0xC0C0C0
#define C_BRANCO    0xFFFFFF
#define C_PRETO     0x000000
#define C_SOMBRA    0x808080
#define C_AZUL_SEL  0x000080
#define C_PAPEL     0xFFFFFF
#define C_SB_FUNDO  0xDFDFDF

int my_app_slot = -1;
TGUIEnvironment MyApp;

static TGUIControl* BtnNovo=NULL;
static TGUIControl* BtnAbrir=NULL;
static TGUIControl* BtnSalvar=NULL;
static TGUIControl* BtnProps=NULL;
static TGUIControl* BtnData=NULL;

static TGUIControl* BtnUndo=NULL;
static TGUIControl* BtnRedo=NULL;
static TGUIControl* BtnRecortar=NULL;
static TGUIControl* BtnCopiar=NULL;
static TGUIControl* BtnColar=NULL;
static TGUIControl* BtnTudo=NULL;
static TGUIControl* BtnApagar=NULL;

static TGUIControl* BtnNegrito=NULL;
static TGUIControl* BtnItalico=NULL;
static TGUIControl* BtnSublin=NULL;
static TGUIControl* BtnEsq=NULL;
static TGUIControl* BtnCentro=NULL;
static TGUIControl* BtnDir=NULL;
static TGUIControl* BtnCor=NULL;
static TGUIControl* BtnWrap=NULL;

static TGUIControl* BtnLocalizar=NULL;
static TGUIControl* BtnSubst=NULL;
static TGUIControl* BtnSubstTodos=NULL;

static TGUIControl* ComboFonte=NULL;
static TGUIControl* ComboTamanho=NULL;
static TGUIControl* EditArquivo=NULL;
static TGUIControl* EditLocalizar=NULL;
static TGUIControl* EditSubstituir=NULL;

static TGUIControl* LblInfo=NULL;
static TGUIControl* LblStatus=NULL;
static TGUIControl* LblAjuda=NULL;
static TGUIControl* LblProps=NULL;

/* ============================================================================
   [2] PROTOTIPOS
============================================================================ */

static void s_copy(char* o,size_t n,const char* i);
static void s_cat(char* o,size_t n,const char* i);
static void num_cat(char* o,size_t n,int v);
static void Set_Status(const char* m);
static const char* edit_text(TGUIControl* e);
static void Label_Set(TGUIControl* l,const char* t);

static void Ret(int x,int y,int w,int h,uint32_t c);
static void Moldura95(int x,int y,int w,int h,bool af);

static void Doc_Sanear(void);
static void Clamp_Scroll(void);
static int  Linhas_Visuais(void);
static int  Total_Linhas(void);
static int  Linha_Inicio(int p);
static int  Linha_Fim(int p);
static int  Linha_De_Pos(int p);
static bool Tem_Selecao(void);
static int  Sel_Ini(void);
static int  Sel_Fim(void);
static void Sel_Limpar(void);
static void Scroll_Para_Cursor(void);
static void Atualizar_Labels(void);
static void Flush_Grafico(void);
static void Renderizar(void);

static void Undo_Push(void);
static void Apagar_Selecao(void);
static int  Doc_Inserir(int p,const char* s,int n);
static int  Contar_Palavras(void);
static void Novo(void);
static void Carregar(void);
static void Salvar(void);
static void Localizar_Proximo(void);
static void Substituir_Um(void);
static void Substituir_Todos(void);
static void Inserir_Data(void);
static void Mostrar_Props(void);
static void Sincronizar_Combos(void);
static void Atualizar_Botoes_Formato(void);

static bool Dentro(TGUIControl* c,int x,int y);
static bool Algum_Combo_Aberto(void);
static bool Clique_Em_Texto(int rx,int ry);
static bool Na_Area_Texto(int rx,int ry);
static int  Hit_SB(int mx,int my);
static int  Pos_Do_Clique(int px,int py);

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

static char status_msg[80] = "Pronto.";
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
static int g_idx_fonte=0, g_idx_tamanho=1;

static bool g_arrastando_texto=false;
static bool g_arrastando_sb=false;
static int  g_sb_offset=0;
static bool campo_mouse_down=false;

static int  g_sb_x=0,g_sb_y=0,g_sb_h=0,g_thumb_y=0,g_thumb_h=0;
static bool g_sb_activo=false;

/* estado do rato, identico ao Studio */
static int  ultimo_x=0, ultimo_y=0;
static int  mouse_hold_timer=0;
static int  click_cooldown=0;
static int  click_quiet=CLICK_QUIET;
static int  mouse_down=0;
static bool combo_consumiu=false;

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
static void Label_Set(TGUIControl* l,const char* t){
    if(l&&l->KernelHandle&&t)
        gui_set_prop((void*)l->KernelHandle,PROP_CAPTION,(uintptr_t)t);
}
static const char* edit_text(TGUIControl* e){
    const char* t=e?GUI_Edit_GetText(e):NULL; return t?t:"";
}
static void Set_Status(const char* m){
    s_copy(status_msg,sizeof(status_msg),m);
    Atualizar_Labels();
}

static void Ret(int x,int y,int w,int h,uint32_t c){ if(w>0&&h>0)sys_draw_rect(x,y,w,h,c); }
static void Moldura95(int x,int y,int w,int h,bool af){
    uint32_t cl=af?C_SOMBRA:C_BRANCO, es=af?C_BRANCO:C_SOMBRA;
    Ret(x,y,w,1,cl); Ret(x,y,1,h,cl);
    Ret(x,y+h-1,w,1,es); Ret(x+w-1,y,1,h,es);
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
    Clamp_Scroll();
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
static int Total_Linhas(void){
    int ln=1;
    for(int i=0;i<doc_len;i++)if(doc[i]=='\n')ln++;
    return ln;
}
static int Linhas_Visuais(void){
    if(!wrap_on)return Total_Linhas();
    int total=0,p=0;
    while(p<=doc_len){
        int fim=Linha_Fim(p),n=fim-p;
        int us=(n+VIEW_COLS-1)/VIEW_COLS; if(us<1)us=1;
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

static int Off_Segmento(int ini,int fs){
    int larg=(fs-ini)*CH_W;
    int off=0;
    if(fmt_alinhamento==1)off=(AREA_PX-larg)/2;
    else if(fmt_alinhamento==2)off=AREA_PX-larg;
    if(off<0)off=0;
    return off;
}

static int Pos_Do_Clique(int px,int py){
    int row=(py-LY_TEXTO-PAD_Y)/CH_H;
    if(row<0)row=0;
    if(row>=VIEW_ROWS)row=VIEW_ROWS-1;
    int p=0,vis=0;
    while(p<=doc_len){
        int fim=Linha_Fim(p),n=fim-p;
        int us=wrap_on?((n+VIEW_COLS-1)/VIEW_COLS):1;
        if(us<1)us=1;
        for(int sg=0;sg<us;sg++){
            if(vis==top_line+row){
                int ini=p+sg*VIEW_COLS;
                int fs=ini+VIEW_COLS; if(fs>fim)fs=fim;
                int off=Off_Segmento(ini,fs);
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
    int p=0,l=0;
    while(p<=doc_len&&l<ln){
        int fim=Linha_Fim(p);
        if(fim>=doc_len)break;
        p=fim+1;l++;
    }
    int fim=Linha_Fim(p);
    int a=p+col; if(a>fim)a=fim;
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
    if(EditArquivo)GUI_Edit_SetText(EditArquivo,"C:/DOC1.TXT");
    Set_Status("Novo documento.");
    MyApp.ActiveFocus=NULL;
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

    char m[80];m[0]='\0';
    if(tam_real>(uint32_t)MAX_DOC){
        s_cat(m,sizeof(m),"Truncado 32KB de ");
        num_cat(m,sizeof(m),(int)tam_real);s_cat(m,sizeof(m)," B");
    }else if(doc_len==0) s_cat(m,sizeof(m),"Vazio ou nao encontrado.");
    else{
        s_cat(m,sizeof(m),"Carregado ");
        num_cat(m,sizeof(m),doc_len);s_cat(m,sizeof(m)," bytes.");
    }
    Set_Status(m);
    MyApp.ActiveFocus=NULL;
}

static void Salvar(void){
    char caminho[PATH_CAP];
    s_copy(caminho,sizeof(caminho),edit_text(EditArquivo));
    if(!caminho[0]){Set_Status("Informe o caminho.");return;}
    Doc_Sanear();
    int rc=sys_fat_write(caminho,(void*)doc,(uint32_t)doc_len);
    char m[80];m[0]='\0';
    if(rc==0){
        s_cat(m,sizeof(m),"Salvo ");
        num_cat(m,sizeof(m),doc_len);s_cat(m,sizeof(m)," bytes.");
        modificado=false;
        s_copy(caminho_atual,sizeof(caminho_atual),caminho);
    }else{
        s_cat(m,sizeof(m),"ERRO ao gravar rc=");
        num_cat(m,sizeof(m),rc);
    }
    Set_Status(m);
    MyApp.ActiveFocus=NULL;
}

/* ============================================================================
   [12] LOCALIZAR / SUBSTITUIR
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
    char termo[64];
    s_copy(termo,sizeof(termo),edit_text(EditLocalizar));
    int n=(int)strlen(termo);
    if(n<=0){Set_Status("Indique o texto a localizar.");return;}
    int inicio=Tem_Selecao()?Sel_Fim():cur;
    for(int p=inicio;p<=doc_len-n;p++){
        if(Casa_Em(p,termo,n)){
            anchor=p;cur=p+n;
            Scroll_Para_Cursor();Doc_Sanear();
            Set_Status("Encontrado.");return;
        }
    }
    for(int p=0;p<inicio&&p<=doc_len-n;p++){
        if(Casa_Em(p,termo,n)){
            anchor=p;cur=p+n;
            Scroll_Para_Cursor();Doc_Sanear();
            Set_Status("Encontrado (do topo).");return;
        }
    }
    Set_Status("Nao encontrado.");
}

static void Substituir_Um(void){
    char termo[64],subst[64];
    s_copy(termo,sizeof(termo),edit_text(EditLocalizar));
    s_copy(subst,sizeof(subst),edit_text(EditSubstituir));
    int n=(int)strlen(termo);
    if(n<=0){Set_Status("Indique o texto.");return;}
    if(!Tem_Selecao()||(Sel_Fim()-Sel_Ini())!=n){Localizar_Proximo();return;}
    int a=Sel_Ini(),b=Sel_Fim();
    Undo_Push();
    Doc_Apagar(a,b);
    int k=Doc_Inserir(a,subst,(int)strlen(subst));
    cur=a+k;Sel_Limpar();modificado=true;Doc_Sanear();
    Set_Status("Substituido.");
    Localizar_Proximo();
}

static void Substituir_Todos(void){
    char termo[64],subst[64];
    s_copy(termo,sizeof(termo),edit_text(EditLocalizar));
    s_copy(subst,sizeof(subst),edit_text(EditSubstituir));
    int n=(int)strlen(termo),ns=(int)strlen(subst);
    if(n<=0){Set_Status("Indique o texto.");return;}
    Undo_Push();
    int conta=0,p=0;
    while(p<=doc_len-n){
        if(Casa_Em(p,termo,n)){
            Doc_Apagar(p,p+n);
            int k=Doc_Inserir(p,subst,ns);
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

static void Inserir_Data(void){
    rtc_time_t t;
    int rc=sys_get_rtc(&t);
    (void)rc;
    bool ok=(t.year>=2000&&t.year<2100&&t.month>=1&&t.month<=12&&
             t.day>=1&&t.day<=31&&t.hour<24&&t.min<60);
    if(!ok){Set_Status("RTC indisponivel.");return;}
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
}

static void Mostrar_Props(void){
    char m[112];m[0]='\0';
    num_cat(m,sizeof(m),doc_len);s_cat(m,sizeof(m)," car | ");
    num_cat(m,sizeof(m),Contar_Palavras());s_cat(m,sizeof(m)," pal | ");
    num_cat(m,sizeof(m),Total_Linhas());s_cat(m,sizeof(m)," ln | ");
    num_cat(m,sizeof(m),Linhas_Visuais());s_cat(m,sizeof(m)," vis");
    Label_Set(LblProps,m);
    Set_Status("Propriedades actualizadas.");
}

/* ============================================================================
   [13] CALLBACKS
============================================================================ */

static void OnNovo(void* s){(void)s;Novo();Renderizar();}
static void OnAbrir(void* s){(void)s;Carregar();Renderizar();}
static void OnSalvar(void* s){(void)s;Salvar();Renderizar();}
static void OnUndo(void* s){(void)s;Undo();Renderizar();}
static void OnRedo(void* s){(void)s;Redo();Renderizar();}
static void OnRecortar(void* s){(void)s;Recortar();Renderizar();}
static void OnCopiar(void* s){(void)s;Copiar();Renderizar();}
static void OnColar(void* s){(void)s;Colar();Renderizar();}
static void OnTudo(void* s){(void)s;Selecionar_Tudo();Renderizar();}
static void OnApagar(void* s){(void)s;Delete();Renderizar();}
static void OnData(void* s){(void)s;Inserir_Data();Renderizar();}
static void OnLocalizar(void* s){(void)s;Localizar_Proximo();Renderizar();}
static void OnSubst(void* s){(void)s;Substituir_Um();Renderizar();}
static void OnSubstTodos(void* s){(void)s;Substituir_Todos();Renderizar();}
static void OnProps(void* s){(void)s;Mostrar_Props();Renderizar();}

static void OnNegrito(void* s){
    (void)s;fmt_negrito=!fmt_negrito;
    Set_Status(fmt_negrito?"Negrito ligado.":"Negrito desligado.");
    Atualizar_Botoes_Formato();Renderizar();
}
static void OnItalico(void* s){
    (void)s;fmt_italico=!fmt_italico;
    Set_Status(fmt_italico?"Italico ligado.":"Italico desligado.");
    Atualizar_Botoes_Formato();Renderizar();
}
static void OnSublin(void* s){
    (void)s;fmt_sublinhado=!fmt_sublinhado;
    Set_Status(fmt_sublinhado?"Sublinhado ligado.":"Sublinhado desligado.");
    Atualizar_Botoes_Formato();Renderizar();
}
static void OnEsq(void* s){
    (void)s;fmt_alinhamento=0;Set_Status("Alinhado a esquerda.");
    Atualizar_Botoes_Formato();Renderizar();
}
static void OnCentro(void* s){
    (void)s;fmt_alinhamento=1;Set_Status("Centrado.");
    Atualizar_Botoes_Formato();Renderizar();
}
static void OnDir(void* s){
    (void)s;fmt_alinhamento=2;Set_Status("Alinhado a direita.");
    Atualizar_Botoes_Formato();Renderizar();
}
static void OnCor(void* s){
    (void)s;
    static const uint32_t pal[8]={0x000000,0x802020,0x206020,0x204080,
                                  0x804020,0x602080,0x206060,0x606060};
    static int idx=0;
    idx=(idx+1)%8;fmt_cor=pal[idx];
    Set_Status("Cor do texto alterada.");
    Renderizar();
}
static void OnWrap(void* s){
    (void)s;wrap_on=!wrap_on;top_line=0;Clamp_Scroll();
    Set_Status(wrap_on?"Quebra de linha ligada.":"Quebra desligada.");
    Atualizar_Botoes_Formato();Renderizar();
}
static void OnCombo(void* s){(void)s;Sincronizar_Combos();}

static void Atualizar_Botoes_Formato(void){
    Label_Set(BtnNegrito, fmt_negrito   ?"[B] NEGRITO":"B Negrito");
    Label_Set(BtnItalico, fmt_italico   ?"[I] ITALICO":"I Italico");
    Label_Set(BtnSublin,  fmt_sublinhado?"[U] SUBLINH":"U Sublinhado");
    Label_Set(BtnEsq,     fmt_alinhamento==0?"[ESQ]":"Esq");
    Label_Set(BtnCentro,  fmt_alinhamento==1?"[CENTRO]":"Centro");
    Label_Set(BtnDir,     fmt_alinhamento==2?"[DIR]":"Dir");
    Label_Set(BtnWrap,    wrap_on?"[WRAP] ON":"Wrap off");
}

/* ============================================================================
   [14] LABELS
============================================================================ */

static void Atualizar_Labels(void){
    Doc_Sanear();
    char b[128];
    int ini=Linha_Inicio(cur);

    b[0]='\0';
    s_cat(b,sizeof(b),"Ln ");
    num_cat(b,sizeof(b),Linha_De_Pos(cur)+1);
    s_cat(b,sizeof(b)," Col ");
    num_cat(b,sizeof(b),cur-ini+1);
    s_cat(b,sizeof(b)," | ");
    num_cat(b,sizeof(b),doc_len);
    s_cat(b,sizeof(b)," B | ");
    num_cat(b,sizeof(b),Total_Linhas());
    s_cat(b,sizeof(b)," ln | ");
    num_cat(b,sizeof(b),Contar_Palavras());
    s_cat(b,sizeof(b)," pal | ");
    s_cat(b,sizeof(b),wrap_on?"wrap":"no-wrap");
    if(Tem_Selecao()){
        s_cat(b,sizeof(b)," | sel ");
        num_cat(b,sizeof(b),Sel_Fim()-Sel_Ini());
    }
    if(modificado)s_cat(b,sizeof(b)," | MOD");
    Label_Set(LblInfo,b);

    b[0]='\0';
    s_cat(b,sizeof(b),status_msg);
    if(caminho_atual[0]){
        s_cat(b,sizeof(b)," | ");
        s_cat(b,sizeof(b),caminho_atual);
    }
    if(strlen(b)>100)b[100]='\0';
    Label_Set(LblStatus,b);
}

/* ============================================================================
   [15] AREA DE TEXTO
============================================================================ */

static void Desenhar_Texto(void){
    int area_w=TXT_W-SB_W;
    Ret(TXT_X,LY_TEXTO,TXT_W,TEXTO_H,C_PAPEL);
    Moldura95(TXT_X,LY_TEXTO,TXT_W,TEXTO_H,true);

    int sel_a=Sel_Ini(),sel_b=Sel_Fim();
    bool tem_sel=Tem_Selecao();

    int p=0,vis=0,row=0;
    while(p<=doc_len&&row<VIEW_ROWS){
        int fim=Linha_Fim(p),n=fim-p;
        int us=wrap_on?((n+VIEW_COLS-1)/VIEW_COLS):1;
        if(us<1)us=1;

        for(int sg=0;sg<us&&row<VIEW_ROWS;sg++){
            if(vis<top_line){vis++;continue;}
            int ini=p+sg*VIEW_COLS;
            int fs=ini+VIEW_COLS; if(fs>fim)fs=fim;
            int py=LY_TEXTO+PAD_Y+row*CH_H;
            int off=Off_Segmento(ini,fs);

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
    }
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

static void Flush_Grafico(void){
    if(my_app_slot<0||!MyApp.MainWindow)return;
    gui_draw_form((TForm*)MyApp.MainWindow);
    gui_render_form((TForm*)MyApp.MainWindow);
    Desenhar_Texto();
    OS_IPC_FlipBuffers(my_app_slot,WIN_W,WIN_H);
}

static void Renderizar(void){
    Doc_Sanear();Scroll_Para_Cursor();Atualizar_Labels();Flush_Grafico();
}

/* ============================================================================
   [16] TECLADO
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
                case 'O':Carregar();return true;
                case 'N':Novo();return true;
                case 'Z':Undo();return true;
                case 'Y':Redo();return true;
                case 'F':Localizar_Proximo();return true;
                case 'B':OnNegrito(NULL);return true;
                case 'I':OnItalico(NULL);return true;
                case 'U':OnSublin(NULL);return true;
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
                case 15:Carregar();return true;
                case 14:Novo();return true;
                case 26:Undo();return true;
                case 25:Redo();return true;
                case 6:Localizar_Proximo();return true;
                default:break;
            }
        }
        return true;
    }

    if(k==13||k==10){
        if(MyApp.ActiveFocus==EditArquivo){Carregar();return true;}
        if(MyApp.ActiveFocus==EditLocalizar){Localizar_Proximo();return true;}
        if(MyApp.ActiveFocus==EditSubstituir){Substituir_Um();return true;}
    }
    /* Esc: deixa o motor fechar a aba do combo primeiro */
    if(k==K_ESC){
        if(Algum_Combo_Aberto())return false;
        if(Foco_Em_Campo()){MyApp.ActiveFocus=NULL;Set_Status("Campo fechado.");return true;}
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
   [17] IPC E LAYOUT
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

#define MAX_BTN 32
static TGUIControl* Botoes[MAX_BTN];
static int n_botoes=0;
static void Reg(TGUIControl* b){if(b&&n_botoes<MAX_BTN)Botoes[n_botoes++]=b;}

static void Button_Press(TGUIControl* b){
    if(b&&b->KernelHandle)
        gui_set_prop((void*)b->KernelHandle,PROP_STATE,2);
}
static void Buttons_Release(void){
    for(int i=0;i<n_botoes;i++)
        if(Botoes[i]&&Botoes[i]->KernelHandle)
            gui_set_prop((void*)Botoes[i]->KernelHandle,PROP_STATE,0);
}

/* Edits recebem TODO evento. Combos NAO entram aqui. */
static bool Clique_Em_Texto(int rx,int ry){
    TGUIControl* alvos[]={EditArquivo,EditLocalizar,EditSubstituir};
    for(int i=0;i<3;i++)
        if(Dentro(alvos[i],rx,ry))return true;
    return false;
}

/* ---------------------------------------------------------------------------
   [2] DISTRIBUICAO DOS BOTOES
   
   Cada linha divide a largura util pelo numero de elementos. Assim
   preenchem das duas extremidades, sem espaco morto a direita.
--------------------------------------------------------------------------- */
static int Largura_Por_Item(int n){
    if(n<1)n=1;
    int total_gap=(n-1)*BTN_GAP;
    return (LINHA_W-total_gap)/n;
}

static void Criar_Layout(void){
    int w,x,i;

    /* --- linha 1: 5 botoes de ficheiro --- */
    w=Largura_Por_Item(5);
    x=MX;
    BtnNovo  =GUI_CreateButton(&MyApp,x,LY_LINHA1,w,BTN_H,"NOVO",OnNovo);        x+=w+BTN_GAP;
    BtnAbrir =GUI_CreateButton(&MyApp,x,LY_LINHA1,w,BTN_H,"ABRIR",OnAbrir);       x+=w+BTN_GAP;
    BtnSalvar=GUI_CreateButton(&MyApp,x,LY_LINHA1,w,BTN_H,"SALVAR",OnSalvar);     x+=w+BTN_GAP;
    BtnProps =GUI_CreateButton(&MyApp,x,LY_LINHA1,w,BTN_H,"PROPRIEDADES",OnProps);x+=w+BTN_GAP;
    BtnData  =GUI_CreateButton(&MyApp,x,LY_LINHA1,w,BTN_H,"DATA E HORA",OnData);

    /* --- linha 2: 7 botoes de edicao --- */
    w=Largura_Por_Item(7);
    x=MX;
    BtnUndo    =GUI_CreateButton(&MyApp,x,LY_LINHA2,w,BTN_H,"DESFAZER",OnUndo);    x+=w+BTN_GAP;
    BtnRedo    =GUI_CreateButton(&MyApp,x,LY_LINHA2,w,BTN_H,"REFAZER",OnRedo);     x+=w+BTN_GAP;
    BtnRecortar=GUI_CreateButton(&MyApp,x,LY_LINHA2,w,BTN_H,"RECORTAR",OnRecortar);x+=w+BTN_GAP;
    BtnCopiar  =GUI_CreateButton(&MyApp,x,LY_LINHA2,w,BTN_H,"COPIAR",OnCopiar);    x+=w+BTN_GAP;
    BtnColar   =GUI_CreateButton(&MyApp,x,LY_LINHA2,w,BTN_H,"COLAR",OnColar);      x+=w+BTN_GAP;
    BtnTudo    =GUI_CreateButton(&MyApp,x,LY_LINHA2,w,BTN_H,"SEL. TUDO",OnTudo);   x+=w+BTN_GAP;
    BtnApagar  =GUI_CreateButton(&MyApp,x,LY_LINHA2,w,BTN_H,"APAGAR",OnApagar);

    /* --- linha 3: 2 combos + 8 botoes = 10 elementos --- */
    w=Largura_Por_Item(10);
    x=MX;
    ComboFonte=GUI_CreateComboBoxEx(&MyApp,x,LY_LINHA3+2,w,22,OnCombo);
    GUI_ComboBoxEx_AddItem(ComboFonte,"Arial");
    GUI_ComboBoxEx_AddItem(ComboFonte,"Courier");
    GUI_ComboBoxEx_AddItem(ComboFonte,"Times");
    GUI_ComboBoxEx_AddItem(ComboFonte,"System");
    GUI_ComboBoxEx_SetIndex(ComboFonte,0);
    x+=w+BTN_GAP;

    ComboTamanho=GUI_CreateComboBoxEx(&MyApp,x,LY_LINHA3+2,w,22,OnCombo);
    GUI_ComboBoxEx_AddItem(ComboTamanho,"8");
    GUI_ComboBoxEx_AddItem(ComboTamanho,"10");
    GUI_ComboBoxEx_AddItem(ComboTamanho,"12");
    GUI_ComboBoxEx_AddItem(ComboTamanho,"14");
    GUI_ComboBoxEx_SetIndex(ComboTamanho,1);
    x+=w+BTN_GAP;

    BtnNegrito=GUI_CreateButton(&MyApp,x,LY_LINHA3,w,BTN_H,"B Negrito",OnNegrito); x+=w+BTN_GAP;
    BtnItalico=GUI_CreateButton(&MyApp,x,LY_LINHA3,w,BTN_H,"I Italico",OnItalico); x+=w+BTN_GAP;
    BtnSublin =GUI_CreateButton(&MyApp,x,LY_LINHA3,w,BTN_H,"U Sublinh",OnSublin);  x+=w+BTN_GAP;
    BtnEsq    =GUI_CreateButton(&MyApp,x,LY_LINHA3,w,BTN_H,"Esq",OnEsq);           x+=w+BTN_GAP;
    BtnCentro =GUI_CreateButton(&MyApp,x,LY_LINHA3,w,BTN_H,"Centro",OnCentro);     x+=w+BTN_GAP;
    BtnDir    =GUI_CreateButton(&MyApp,x,LY_LINHA3,w,BTN_H,"Dir",OnDir);           x+=w+BTN_GAP;
    BtnCor    =GUI_CreateButton(&MyApp,x,LY_LINHA3,w,BTN_H,"COR",OnCor);           x+=w+BTN_GAP;
    BtnWrap   =GUI_CreateButton(&MyApp,x,LY_LINHA3,w,BTN_H,"[WRAP] ON",OnWrap);

    /* --- linha 4: label + edit do caminho, largura toda --- */
    GUI_CreateLabel(&MyApp,MX,LY_CAMINHO+5,"Arquivo:");
    EditArquivo=GUI_CreateEdit(&MyApp,MX+70,LY_CAMINHO,LINHA_W-70,24,
                               "C:/DOC1.TXT",NULL);

    /* --- linha 5: busca e troca ---
       Botoes de largura FIXA; os Edits ficam com o que sobra.
       Antes os botoes usavam Largura_Por_Item(3)=282 cada, o que
       consumia 846 px e deixava largura negativa para os campos. */
    {
        int lbl1 = 52;          /* "Buscar:" */
        int lbl2 = 52;          /* "Trocar:" */
        int b_loc = 90;         /* LOCALIZAR */
        int b_tr1 = 90;         /* TROCAR 1 */
        int b_all = 110;        /* TROCAR TODOS */
        int gaps  = BTN_GAP*4;  /* 4 separacoes */

        int fixo = lbl1 + lbl2 + b_loc + b_tr1 + b_all + gaps;
        int ew = (LINHA_W - fixo)/2;
        if(ew < 60) ew = 60;    /* piso de seguranca */

        int xx = MX;
        GUI_CreateLabel(&MyApp,xx,LY_BUSCA+5,"Buscar:"); xx+=lbl1;
        EditLocalizar=GUI_CreateEdit(&MyApp,xx,LY_BUSCA,ew,24,"",NULL); xx+=ew+BTN_GAP;
        BtnLocalizar=GUI_CreateButton(&MyApp,xx,LY_BUSCA,b_loc,BTN_H,"LOCALIZAR",OnLocalizar);
        xx+=b_loc+BTN_GAP;
        GUI_CreateLabel(&MyApp,xx,LY_BUSCA+5,"Trocar:"); xx+=lbl2;
        EditSubstituir=GUI_CreateEdit(&MyApp,xx,LY_BUSCA,ew,24,"",NULL); xx+=ew+BTN_GAP;
        BtnSubst=GUI_CreateButton(&MyApp,xx,LY_BUSCA,b_tr1,BTN_H,"TROCAR 1",OnSubst);
        xx+=b_tr1+BTN_GAP;
        BtnSubstTodos=GUI_CreateButton(&MyApp,xx,LY_BUSCA,b_all,BTN_H,"TROCAR TODOS",OnSubstTodos);
    }

    /* --- labels de estado, 18 px entre si --- */
    LblInfo  =GUI_CreateLabel(&MyApp,MX,LY_INFO,  "Ln 1 Col 1 | 0 B");
    LblStatus=GUI_CreateLabel(&MyApp,MX,LY_STATUS,"Pronto.");
    LblAjuda =GUI_CreateLabel(&MyApp,MX,LY_AJUDA,
        "Ctrl S O N Z Y A C X V F B I U | Enter executa | Esc sai");
    LblProps =GUI_CreateLabel(&MyApp,MX+430,LY_INFO,"");

    Reg(BtnNovo);Reg(BtnAbrir);Reg(BtnSalvar);Reg(BtnProps);Reg(BtnData);
    Reg(BtnUndo);Reg(BtnRedo);Reg(BtnRecortar);Reg(BtnCopiar);Reg(BtnColar);
    Reg(BtnTudo);Reg(BtnApagar);
    Reg(BtnNegrito);Reg(BtnItalico);Reg(BtnSublin);
    Reg(BtnEsq);Reg(BtnCentro);Reg(BtnDir);Reg(BtnCor);Reg(BtnWrap);
    Reg(BtnLocalizar);Reg(BtnSubst);Reg(BtnSubstTodos);

    (void)i;
}

/* ============================================================================
   [18] MAIN
============================================================================ */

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

    Criar_Layout();
    Atualizar_Botoes_Formato();

    if(argc>=2&&argv[1]&&argv[1][0]){
        GUI_Edit_SetText(EditArquivo,argv[1]);
        Carregar();
    }else{
        Doc_Limpar();
        Set_Status("Pronto. Digite ou abra um ficheiro.");
    }
    MyApp.ActiveFocus=NULL;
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
                g_arrastando_sb=false;g_arrastando_texto=false;
                ctrl_on=false;shift_on=false;
                combo_consumiu=false;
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
                Doc_Sanear();Scroll_Para_Cursor();Atualizar_Labels();
                redraw=true;
            }
        }

        if(click_cooldown>0)click_cooldown--;

        /* ==============================================================
           RATO — estrutura IDENTICA ao Studio_Create
           
           A) combo ABERTO   -> so GUI_ProcessMouseClick, cooldown 8,
                                combo_consumiu=true, sem events_process_mouse
           B) area continua  -> scrollbar, canvas, edits: todo evento
           C) resto          -> debounce 8, feedback de botao
           
           Ramos exclusivos por else if. O combo e SEMPRE o primeiro.
        ============================================================== */
        if(IPC_WINDOW_LIST[my_app_slot].has_click_event==1){
            IPC_WINDOW_LIST[my_app_slot].has_click_event=0;
            click_quiet=0;

            if(focado){
                int rx=IPC_WINDOW_LIST[my_app_slot].local_click_x;
                int ry=IPC_WINDOW_LIST[my_app_slot].local_click_y;
                ultimo_x=rx;ultimo_y=ry;

                /* --- A: combo aberto consome o clique --- */
                if(Algum_Combo_Aberto()){
                    if(click_cooldown==0){
                        click_cooldown   = CLICK_COOLDOWN;
                        combo_consumiu   = true;
                        mouse_down       = 1;
                        mouse_hold_timer = 0;
                        if(GUI_ProcessMouseClick(&MyApp,rx,ry))redraw=true;
                        Sincronizar_Combos();
                    }
                    /* durante o cooldown ignora o repeat */
                }
                /* --- B: areas que precisam de eventos continuos --- */
                else if(Hit_SB(rx,ry) || Na_Area_Texto(rx,ry) ||
                        Clique_Em_Texto(rx,ry)){
                    combo_consumiu   = false;
                    mouse_down       = 1;
                    mouse_hold_timer = 0;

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
                        redraw=true;
                    }
                    else if(Na_Area_Texto(rx,ry)){
                        int nova=Pos_Do_Clique(rx,ry);
                        if(!g_arrastando_texto){
                            cur=nova;anchor=nova;
                            g_arrastando_texto=true;
                            MyApp.ActiveFocus=NULL;
                        }else cur=nova;
                        Scroll_Para_Cursor();Doc_Sanear();Atualizar_Labels();
                        redraw=true;
                    }
                    else{
                        bool prim=!campo_mouse_down;
                        campo_mouse_down=true;
                        TGUIControl* alvo=NULL;
                        if(Dentro(EditArquivo,rx,ry))alvo=EditArquivo;
                        else if(Dentro(EditLocalizar,rx,ry))alvo=EditLocalizar;
                        else if(Dentro(EditSubstituir,rx,ry))alvo=EditSubstituir;
                        if(alvo&&alvo->KernelHandle){
                            MyApp.ActiveFocus=alvo;
                            g_focused_control=(void*)alvo->KernelHandle;
                            events_process_mouse(rx,ry,1,0);
                            if(prim)GUI_Edit_MousePos(alvo,rx-alvo->Left,false);
                            else GUI_ProcessMouseClick(&MyApp,rx,ry);
                        }
                        redraw=true;
                    }
                }
                /* --- C: botoes e combos fechados, debounce --- */
                else if(click_cooldown==0){
                    click_cooldown   = CLICK_COOLDOWN;
                    combo_consumiu   = false;
                    mouse_hold_timer = 3;
                    mouse_down       = 1;

                    for(int i=0;i<n_botoes;i++)
                        if(Dentro(Botoes[i],rx,ry)){Button_Press(Botoes[i]);break;}

                    events_process_mouse(rx,ry,1,0);
                    if(GUI_ProcessMouseClick(&MyApp,rx,ry))redraw=true;
                }
            }
        }else{
            if(click_quiet<CLICK_QUIET)click_quiet++;
        }

        if(mouse_hold_timer>0){
            mouse_hold_timer--;
            if(mouse_hold_timer==0){Buttons_Release();redraw=true;}
        }

        /* release real: alguns frames SEM evento nenhum.
           Se o clique foi da aba, NAO envia events_process_mouse. */
        if(click_quiet>=CLICK_QUIET&&mouse_down){
            if(!combo_consumiu)
                events_process_mouse(ultimo_x,ultimo_y,0,0);
            GUI_MouseRelease(&MyApp);
            mouse_down=0;
            combo_consumiu=false;
            g_arrastando_sb=false;
            g_arrastando_texto=false;
            campo_mouse_down=false;
            if(anchor==cur)anchor=-1;
            Atualizar_Labels();
            redraw=true;
        }

        if(redraw){
            Atualizar_Botoes_Formato();
            Flush_Grafico();
        }
        sys_sleep(focado?16:32);
    }

    sys_exit();
    return 0;
}
