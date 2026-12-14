/* ============================================================================
   CALENDARIO LBF v1.0 — agenda mensal sobre o BANCO NATIVO
   
   ESQUEMA (criar no STUDIO CREATE):
       banco:  AGENDA
       tabela: EVENTOS
       campos: codigo (I4 PK AI) | data (C10) | titulo (C30) | nota (C40)
   
   A data e guardada como AAAAMMDD em texto. Ordena lexicalmente igual a
   numericamente, e um select com prefixo "202612" traz o mes inteiro.
   
   ---------------------------------------------------------------------------
   LAYOUT
   
     [<< MES]  Dezembro 2026  [MES >>]   [HOJE]  [RECARREGAR]
     
     +--------------------------------+  +---------------------------+
     | Dom Seg Ter Qua Qui Sex Sab    |  | Eventos de 12/12/2026     |
     |  1   2   3   4   5   6   7     |  | ------------------------- |
     |  8   9  10  11 [12] 13  14     |  | 1  Reunião                |
     | 15  16  17  18  19  20  21     |  | 2  Dentista               |
     | 22  23  24  25  26  27  28     |  |                           |
     | 29  30  31                     |  | TITULO [_______________]  |
     +--------------------------------+  | NOTA   [_______________]  |
                                         | [ADD] [ALT] [DEL] [LIMPA] |
     Log: [...........................]  +---------------------------+
   
   ---------------------------------------------------------------------------
   CONTROLES
     Clique no dia      selecciona e lista os eventos
     Clique no evento   carrega nos campos para editar
     << / >>            mes anterior / seguinte
     PgUp / PgDn        mes anterior / seguinte
     F5                 recarrega do disco
     Ins                adiciona evento no dia seleccionado
     Del                apaga o evento carregado
     Enter              grava (add ou alt conforme ter codigo)
     Esc                limpa os campos
============================================================================ */

#include "Runtime_sdk/sdk/libgui.h"
#include "../system/graphics.h"
#include "../gui/wm.h"
#include "../system/string.h"
#include "../system/liblib.h"
#include "../system/sysutils.h"
#include "Runtime_sdk/components/TOS_IPC.h"
#include "Runtime_Banco/lib_banco/libbanco.h"

/* ==== CONEXAO: ajuste so aqui ==== */
#define CAL_BANCO    "AGENDA"
#define CAL_TABELA   "EVENTOS"
#define CAL_F_COD    "codigo"
#define CAL_F_DATA   "data"
/* ================================= */

#define WIN_W  900
#define WIN_H  600

#define MAX_EV     200      /* eventos carregados do mes */
#define MAX_DIA     16      /* eventos mostrados por dia */

/* Teclas */
#define K_UP      17
#define K_DOWN    18
#define K_LEFT    19
#define K_RIGHT   20
#define K_PGUP    23
#define K_PGDN    24
#define K_DELETE  127
#define K_ESC     27
#define K_F5      133
#define K_INSERT  134

#define CLICK_COOLDOWN 8
#define CLICK_QUIET    3

void gui_draw_form(TForm* form);
void gui_render_form(TForm* form);
extern void events_process_mouse(int x, int y, int pressed, int button);

int my_app_slot = -1;
TGUIEnvironment MyApp;

/* --- Controlos --- */
static TGUIControl* BtnMesAnt  = NULL;
static TGUIControl* BtnMesProx = NULL;
static TGUIControl* BtnHoje    = NULL;
static TGUIControl* BtnReload  = NULL;
static TGUIControl* LblMes     = NULL;
static TGUIControl* LblDiaSel  = NULL;
static TGUIControl* LblInfo    = NULL;
static TGUIControl* GridMes    = NULL;
static TGUIControl* GridDia    = NULL;
static TGUIControl* EditCod    = NULL;
static TGUIControl* EditTitulo = NULL;
static TGUIControl* EditNota   = NULL;
static TGUIControl* BtnAdd     = NULL;
static TGUIControl* BtnAlt     = NULL;
static TGUIControl* BtnDel     = NULL;
static TGUIControl* BtnLimpar  = NULL;
static TGUIControl* MemoLog    = NULL;

/* ============================================================================
   [1] ESTADO
============================================================================ */

typedef struct {
    char cod[16];
    char data[12];      /* AAAAMMDD */
    char titulo[36];
    char nota[48];
} Evento;

static Evento g_ev[MAX_EV];
static int    g_nev = 0;

static int g_ano = 2026, g_mes = 12, g_dia = 12;
static int g_dia_sel = 12;

/* indice em g_ev do evento carregado nos campos; -1 = nenhum */
static int g_ev_idx = -1;

static bool g_redesenho = false;

/* ============================================================================
   [2] HELPERS DE TEXTO
============================================================================ */

static void s_copy(char* o, size_t n, const char* i){
    if(!o||n==0) return;
    if(!i) i="";
    strncpy(o,i,n-1); o[n-1]='\0';
}
static void s_cat(char* o, size_t n, const char* i){
    if(!o||n==0||!i) return;
    size_t u=strlen(o);
    if(u>=n-1) return;
    strncat(o,i,n-u-1); o[n-1]='\0';
}
static void num_cat(char* o, size_t n, int v){
    char b[16]; itoa((uint64_t)(uint32_t)v,b,10); s_cat(o,n,b);
}
static void trim(char* s){
    if(!s) return;
    int i=0; while(s[i]==' ') i++;
    int n=(int)strlen(s);
    while(n>i && s[n-1]==' ') n--;
    int j=0; while(i<n) s[j++]=s[i++];
    s[j]=0;
}
/* Sanitiza para o formato pipe do banco: remove '|' e controlos */
static void san(char* d, const char* s, int max){
    int i=0;
    if(s){
        while(i<max-1){
            unsigned char c=(unsigned char)s[i];
            if(c==0) break;
            bool ok=((c>=0x20 && c<=0x7E && c!='|') || c>=0x80);
            if(!ok) break;
            d[i++]=(char)c;
        }
    }
    d[i]=0;
}

static void Label_Set(TGUIControl* l, const char* t){
    if(!l||!l->KernelHandle||!t) return;
    gui_set_prop((void*)l->KernelHandle, PROP_CAPTION, (uintptr_t)t);
}
static void Focus_Set(TGUIControl* c){
    if(!c||!c->KernelHandle) return;
    MyApp.ActiveFocus=c;
    g_focused_control=(TControl*)(uintptr_t)c->KernelHandle;
    gui_set_prop((void*)c->KernelHandle, PROP_SET_FOCUS, 1);
}
static bool Focus_Is(TGUIControl* c){ return c && MyApp.ActiveFocus==c; }

static void log_line(const char* m){
    char b[320];
    s_copy(b,sizeof(b),m); s_cat(b,sizeof(b),"\n");
    if(MemoLog) GUI_Memo_AddStr(MemoLog,b);
    sys_debug(m);
    g_redesenho=true;
}

/* ============================================================================
   [3] ARITMETICA DE DATAS
   
   Sem libc: calculamos o dia da semana por Zeller e os dias do mes
   com a regra de bissexto completa.
============================================================================ */

static bool bissexto(int a){
    return ((a%4==0 && a%100!=0) || a%400==0);
}

static int dias_do_mes(int a, int m){
    static const int d[12]={31,28,31,30,31,30,31,31,30,31,30,31};
    if(m<1||m>12) return 30;
    if(m==2 && bissexto(a)) return 29;
    return d[m-1];
}

/* Dia da semana: 0=Dom .. 6=Sab (Zeller adaptado) */
static int dia_semana(int a, int m, int d){
    int aa=a, mm=m;
    if(mm<3){ mm+=12; aa--; }
    int k=aa%100, j=aa/100;
    int h=(d + (13*(mm+1))/5 + k + k/4 + j/4 + 5*j) % 7;
    /* h: 0=Sab 1=Dom 2=Seg ... converte para 0=Dom */
    return (h+6)%7;
}

static const char* nome_mes(int m){
    static const char* n[12]={
        "Janeiro","Fevereiro","Marco","Abril","Maio","Junho",
        "Julho","Agosto","Setembro","Outubro","Novembro","Dezembro"
    };
    if(m<1||m>12) return "?";
    return n[m-1];
}

/* Formata AAAAMMDD com zeros a esquerda */
static void data_str(char* o, size_t n, int a, int m, int d){
    o[0]='\0';
    char b[16];
    itoa((uint64_t)(uint32_t)a,b,10);
    while(strlen(b)<4){ char t[16]; t[0]='0'; t[1]='\0'; s_cat(t,sizeof(t),b); s_copy(b,sizeof(b),t); }
    s_cat(o,n,b);
    o[4]='\0';
    if(m<10) s_cat(o,n,"0");
    num_cat(o,n,m);
    if(d<10) s_cat(o,n,"0");
    num_cat(o,n,d);
}

/* Prefixo AAAAMM para filtrar o mes */
static void mes_prefixo(char* o, size_t n, int a, int m){
    char full[16];
    data_str(full,sizeof(full),a,m,1);
    full[6]='\0';
    s_copy(o,n,full);
}

static void data_legivel(char* o, size_t n, const char* aaaammdd){
    o[0]='\0';
    if(strlen(aaaammdd)<8){ s_copy(o,n,aaaammdd); return; }
    char d[3]={aaaammdd[6],aaaammdd[7],0};
    char m[3]={aaaammdd[4],aaaammdd[5],0};
    char a[5]={aaaammdd[0],aaaammdd[1],aaaammdd[2],aaaammdd[3],0};
    s_cat(o,n,d); s_cat(o,n,"/");
    s_cat(o,n,m); s_cat(o,n,"/");
    s_cat(o,n,a);
}

/* ============================================================================
   [4] LEITURA DO RTC — para o botao HOJE
============================================================================ */

static void Hoje_Do_RTC(void){
    rtc_time_t t;
    if(sys_get_rtc(&t)){
        g_ano=t.year; g_mes=t.month; g_dia=t.day;
        if(g_ano<2000) g_ano=2026;
        if(g_mes<1||g_mes>12) g_mes=1;
        if(g_dia<1||g_dia>31) g_dia=1;
    }
    g_dia_sel=g_dia;
}

/* ============================================================================
   [5] CARREGAMENTO DO BANCO
============================================================================ */

static int contar_eventos_dia(int d){
    char alvo[16];
    data_str(alvo,sizeof(alvo),g_ano,g_mes,d);
    int n=0;
    for(int i=0;i<g_nev;i++)
        if(strcmp(g_ev[i].data,alvo)==0) n++;
    return n;
}

static int recarregar_mes(void){
    g_nev=0; g_ev_idx=-1;

    char pref[12];
    mes_prefixo(pref,sizeof(pref),g_ano,g_mes);

    static char out[8192];
    int n = sys_banco_select(CAL_BANCO, CAL_TABELA, CAL_F_DATA, pref,
                             out, sizeof(out));
    if(n<0) return n;

    char* p=out;
    while(p && *p && g_nev<MAX_EV){
        char* nl=strchr(p,'\n');
        if(nl) *nl=0;

        Evento* e=&g_ev[g_nev];
        memset(e,0,sizeof(*e));

        char* t=p; int idx=0;
        while(t && *t && idx<4){
            char* bar=strchr(t,'|');
            if(bar) *bar=0;
            char* eq=strchr(t,'=');
            const char* v = eq ? eq+1 : t;
            while(*v==' ') v++;
            char vb[80];
            s_copy(vb,sizeof(vb),v);
            trim(vb);
            /* corta no primeiro caractere de controlo */
            {
                int k=0; unsigned char uc;
                while((uc=(unsigned char)vb[k])!=0 &&
                      ((uc>=0x20 && uc<=0x7E)||uc>=0x80)) k++;
                vb[k]=0;
            }
            if(idx==0)      s_copy(e->cod,   sizeof(e->cod),   vb);
            else if(idx==1) s_copy(e->data,  sizeof(e->data),  vb);
            else if(idx==2) s_copy(e->titulo,sizeof(e->titulo),vb);
            else            s_copy(e->nota,  sizeof(e->nota),  vb);
            idx++;
            t = bar ? bar+1 : 0;
        }
        if(e->data[0]) g_nev++;
        p = nl ? nl+1 : 0;
    }
    return g_nev;
}

/* ============================================================================
   [6] GRELHA DO MES
   
   7 colunas x 6 semanas + cabecalho. Cada celula mostra o numero do dia
   e, se houver eventos, a contagem entre parenteses.
============================================================================ */

static void preencher_grid_mes(void){
    if(!GridMes) return;

    int total_linhas = 7;   /* 1 cabecalho + 6 semanas */
    GridMes->RowCount = total_linhas;
    gui_set_prop((void*)GridMes->KernelHandle, PROP_STATE, (uint64_t)total_linhas);

    static const char* dow[7]={"Dom","Seg","Ter","Qua","Qui","Sex","Sab"};
    for(int c=0;c<7;c++) GUI_Grid_SetCells(GridMes,c,0,dow[c]);

    /* limpa tudo */
    for(int r=1;r<total_linhas;r++)
        for(int c=0;c<7;c++)
            GUI_Grid_SetCells(GridMes,c,r,"");

    int primeiro = dia_semana(g_ano,g_mes,1);
    int ndias    = dias_do_mes(g_ano,g_mes);

    for(int d=1;d<=ndias;d++){
        int pos = primeiro + (d-1);
        int col = pos % 7;
        int lin = pos / 7 + 1;
        if(lin>=total_linhas) break;

        char cel[24];
        cel[0]='\0';
        num_cat(cel,sizeof(cel),d);

        int nev = contar_eventos_dia(d);
        if(nev>0){
            s_cat(cel,sizeof(cel)," (");
            num_cat(cel,sizeof(cel),nev);
            s_cat(cel,sizeof(cel),")");
        }
        /* marca o dia seleccionado e o de hoje */
        if(d==g_dia_sel) s_cat(cel,sizeof(cel)," *");

        GUI_Grid_SetCells(GridMes,col,lin,cel);
    }

    /* realca a celula do dia seleccionado */
    if(g_dia_sel>=1 && g_dia_sel<=ndias){
        int pos=primeiro+(g_dia_sel-1);
        GUI_Grid_SelectCell(GridMes, pos/7+1, pos%7);
    }
    g_redesenho=true;
}

/* ============================================================================
   [7] LISTA DE EVENTOS DO DIA
============================================================================ */

static int g_dia_lista[MAX_DIA];   /* indices em g_ev */
static int g_dia_n = 0;

static void preencher_grid_dia(void){
    if(!GridDia) return;

    g_dia_n=0;
    char alvo[16];
    data_str(alvo,sizeof(alvo),g_ano,g_mes,g_dia_sel);
    for(int i=0;i<g_nev && g_dia_n<MAX_DIA;i++)
        if(strcmp(g_ev[i].data,alvo)==0)
            g_dia_lista[g_dia_n++]=i;

    int linhas = g_dia_n+1;
    if(linhas<2) linhas=2;
    GridDia->RowCount=linhas;
    gui_set_prop((void*)GridDia->KernelHandle, PROP_STATE, (uint64_t)linhas);

    GUI_Grid_SetCells(GridDia,0,0,"#");
    GUI_Grid_SetCells(GridDia,1,0,"TITULO");
    GUI_Grid_SetCells(GridDia,2,0,"NOTA");

    for(int r=1;r<linhas;r++){
        GUI_Grid_SetCells(GridDia,0,r,"");
        GUI_Grid_SetCells(GridDia,1,r,"");
        GUI_Grid_SetCells(GridDia,2,r,"");
    }

    for(int k=0;k<g_dia_n;k++){
        int i=g_dia_lista[k];
        char n[8];
        if(i==g_ev_idx) s_copy(n,sizeof(n),">");
        else { itoa((uint64_t)(uint32_t)(k+1),n,10); }
        GUI_Grid_SetCells(GridDia,0,k+1,n);
        GUI_Grid_SetCells(GridDia,1,k+1,g_ev[i].titulo);
        GUI_Grid_SetCells(GridDia,2,k+1,g_ev[i].nota);
    }

    if(g_ev_idx>=0){
        for(int k=0;k<g_dia_n;k++)
            if(g_dia_lista[k]==g_ev_idx){
                GUI_Grid_SelectCell(GridDia,k+1,1);
                break;
            }
    }
    g_redesenho=true;
}

/* ============================================================================
   [8] ROTULOS
============================================================================ */

static void actualizar_rotulos(void){
    char b[128];

    b[0]='\0';
    s_cat(b,sizeof(b),nome_mes(g_mes));
    s_cat(b,sizeof(b)," ");
    num_cat(b,sizeof(b),g_ano);
    Label_Set(LblMes,b);

    char ds[16], leg[24];
    data_str(ds,sizeof(ds),g_ano,g_mes,g_dia_sel);
    data_legivel(leg,sizeof(leg),ds);
    b[0]='\0';
    s_cat(b,sizeof(b),"Eventos de ");
    s_cat(b,sizeof(b),leg);
    Label_Set(LblDiaSel,b);

    b[0]='\0';
    num_cat(b,sizeof(b),g_nev);
    s_cat(b,sizeof(b)," no mes | ");
    num_cat(b,sizeof(b),g_dia_n);
    s_cat(b,sizeof(b)," neste dia");
    Label_Set(LblInfo,b);
}

static void Limpar_Campos(void){
    GUI_Edit_SetText(EditCod,"");
    GUI_Edit_SetText(EditTitulo,"");
    GUI_Edit_SetText(EditNota,"");
    g_ev_idx=-1;
    preencher_grid_dia();
    actualizar_rotulos();
}

static void carregar_evento(int i){
    if(i<0||i>=g_nev) return;
    g_ev_idx=i;
    GUI_Edit_SetText(EditCod,   g_ev[i].cod);
    GUI_Edit_SetText(EditTitulo,g_ev[i].titulo);
    GUI_Edit_SetText(EditNota,  g_ev[i].nota);
    preencher_grid_dia();
    actualizar_rotulos();
    g_redesenho=true;
}

/* ============================================================================
   [9] NAVEGACAO DE MESES
============================================================================ */

static void ir_para_mes(int a, int m){
    while(m<1){ m+=12; a--; }
    while(m>12){ m-=12; a++; }
    if(a<1970) a=1970;
    if(a>2999) a=2999;
    g_ano=a; g_mes=m;

    int nd=dias_do_mes(g_ano,g_mes);
    if(g_dia_sel>nd) g_dia_sel=nd;

    int n=recarregar_mes();
    if(n<0) log_line("Mes carregado sem dados: tabela nao encontrada.");
    Limpar_Campos();
    preencher_grid_mes();
    preencher_grid_dia();
    actualizar_rotulos();
}

static void Mes_Anterior(void){ ir_para_mes(g_ano,g_mes-1); }
static void Mes_Seguinte(void){ ir_para_mes(g_ano,g_mes+1); }

static void Ir_Hoje(void){
    Hoje_Do_RTC();
    int n=recarregar_mes();
    (void)n;
    Limpar_Campos();
    preencher_grid_mes();
    preencher_grid_dia();
    actualizar_rotulos();
    log_line("Saltou para a data de hoje.");
}

static void Recarregar(void){
    int n=recarregar_mes();
    if(n<0){ log_line("Recarregar: tabela nao encontrada."); return; }
    char b[80];
    b[0]='\0';
    s_cat(b,sizeof(b),"Recarregado: ");
    num_cat(b,sizeof(b),n);
    s_cat(b,sizeof(b)," evento(s) no mes.");
    log_line(b);
    Limpar_Campos();
    preencher_grid_mes();
    preencher_grid_dia();
    actualizar_rotulos();
}

/* ============================================================================
   [10] CRUD
============================================================================ */

static void Op_Add(void){
    char tit[36], nota[48];
    san(tit, GUI_Edit_GetText(EditTitulo), sizeof(tit));
    san(nota,GUI_Edit_GetText(EditNota),   sizeof(nota));
    if(!tit[0]){ log_line("Informe o TITULO do evento."); return; }

    char ds[16];
    data_str(ds,sizeof(ds),g_ano,g_mes,g_dia_sel);

    char val[160];
    val[0]='\0';
    s_cat(val,sizeof(val),"0|");
    s_cat(val,sizeof(val),ds);   s_cat(val,sizeof(val),"|");
    s_cat(val,sizeof(val),tit);  s_cat(val,sizeof(val),"|");
    s_cat(val,sizeof(val),nota);

    int rc=sys_banco_insert(CAL_BANCO,CAL_TABELA,val);
    if(rc==BCO_OK){
        char b[120], leg[24];
        data_legivel(leg,sizeof(leg),ds);
        b[0]='\0';
        s_cat(b,sizeof(b),"Evento gravado em ");
        s_cat(b,sizeof(b),leg);
        s_cat(b,sizeof(b),".");
        log_line(b);
        recarregar_mes();
        Limpar_Campos();
        preencher_grid_mes();
        preencher_grid_dia();
        actualizar_rotulos();
        Focus_Set(EditTitulo);
    }
    else if(rc==BCO_ERR_NOTFOUND)
        log_line("Tabela nao encontrada. Crie AGENDA/EVENTOS no STUDIO CREATE.");
    else if(rc==BCO_ERR_FULL)
        log_line("Tabela cheia (limite de 32KB).");
    else
        log_line("Erro ao gravar o evento.");
}

static void Op_Alt(void){
    char cod[16];
    s_copy(cod,sizeof(cod),GUI_Edit_GetText(EditCod));
    trim(cod);
    if(!cod[0]){ log_line("Seleccione um evento para alterar."); return; }

    char tit[36], nota[48];
    san(tit, GUI_Edit_GetText(EditTitulo), sizeof(tit));
    san(nota,GUI_Edit_GetText(EditNota),   sizeof(nota));
    if(!tit[0]){ log_line("O TITULO nao pode ficar vazio."); return; }

    char ds[16];
    data_str(ds,sizeof(ds),g_ano,g_mes,g_dia_sel);

    char val[160];
    val[0]='\0';
    s_cat(val,sizeof(val),"0|");
    s_cat(val,sizeof(val),ds);   s_cat(val,sizeof(val),"|");
    s_cat(val,sizeof(val),tit);  s_cat(val,sizeof(val),"|");
    s_cat(val,sizeof(val),nota);

    int rc=sys_banco_update(CAL_BANCO,CAL_TABELA,cod,val);
    if(rc==1){
        log_line("Evento alterado.");
        int pos=g_ev_idx;
        recarregar_mes();
        if(pos>=g_nev) pos=g_nev-1;
        preencher_grid_mes();
        preencher_grid_dia();
        if(pos>=0) carregar_evento(pos);
        else Limpar_Campos();
        actualizar_rotulos();
    }
    else if(rc==BCO_ERR_NOTFOUND) log_line("Codigo nao encontrado.");
    else log_line("Erro ao alterar.");
}

static void Op_Del(void){
    char cod[16];
    s_copy(cod,sizeof(cod),GUI_Edit_GetText(EditCod));
    trim(cod);
    if(!cod[0]){ log_line("Seleccione um evento para apagar."); return; }

    int rc=sys_banco_delete(CAL_BANCO,CAL_TABELA,cod);
    if(rc==1){
        log_line("Evento apagado.");
        recarregar_mes();
        Limpar_Campos();
        preencher_grid_mes();
        preencher_grid_dia();
        actualizar_rotulos();
        Focus_Set(EditTitulo);
    }
    else if(rc==BCO_ERR_NOTFOUND) log_line("Codigo nao encontrado.");
    else log_line("Erro ao apagar.");
}

/* ============================================================================
   [11] CALLBACKS
============================================================================ */

static void OnMesAnt(void* s)   { (void)s; Mes_Anterior(); }
static void OnMesProx(void* s)  { (void)s; Mes_Seguinte(); }
static void OnHoje(void* s)     { (void)s; Ir_Hoje(); }
static void OnReload(void* s)   { (void)s; Recarregar(); }
static void OnAdd(void* s)      { (void)s; Op_Add(); }
static void OnAlt(void* s)      { (void)s; Op_Alt(); }
static void OnDel(void* s)      { (void)s; Op_Del(); }
static void OnLimpar(void* s)   { (void)s; Limpar_Campos(); Focus_Set(EditTitulo); }

/* Clique numa celula do mes: descobre o dia pela posicao */
static void OnGridMesClick(void* sender, int row){
    (void)sender;
    if(row<=0) return;                 /* cabecalho */

    int col = GridMes ? GridMes->SelectedCol : -1;
    if(col<0||col>6) return;

    int primeiro = dia_semana(g_ano,g_mes,1);
    int pos = (row-1)*7 + col;
    int d = pos - primeiro + 1;
    int nd = dias_do_mes(g_ano,g_mes);
    if(d<1||d>nd) return;

    g_dia_sel=d;
    g_ev_idx=-1;
    GUI_Edit_SetText(EditCod,"");
    GUI_Edit_SetText(EditTitulo,"");
    GUI_Edit_SetText(EditNota,"");
    preencher_grid_mes();
    preencher_grid_dia();
    actualizar_rotulos();
    Focus_Set(EditTitulo);
}

/* Clique num evento da lista do dia */
static void OnGridDiaClick(void* sender, int row){
    (void)sender;
    if(row<=0) return;
    int k=row-1;
    if(k>=0 && k<g_dia_n){
        carregar_evento(g_dia_lista[k]);
        Focus_Set(EditTitulo);
    }
}

/* ============================================================================
   [12] TECLADO
============================================================================ */

static bool Handle_Key(char key){
    if(key==0) return false;
    unsigned char k=(unsigned char)key;

    if(k==K_F5){ Recarregar(); return true; }
    if(k==K_PGUP){ Mes_Anterior(); return true; }
    if(k==K_PGDN){ Mes_Seguinte(); return true; }
    if(k==K_INSERT){ Op_Add(); return true; }

    if(k==K_DELETE){
        /* dentro de campo de texto o Del apaga caractere */
        if(Focus_Is(EditCod)||Focus_Is(EditTitulo)||
           Focus_Is(EditNota)||Focus_Is(MemoLog)) return false;
        Op_Del();
        return true;
    }

    if(k==13||k==10){
        if(Focus_Is(EditTitulo)||Focus_Is(EditNota)){
            char cod[16];
            s_copy(cod,sizeof(cod),GUI_Edit_GetText(EditCod));
            trim(cod);
            if(cod[0]) Op_Alt(); else Op_Add();
            return true;
        }
    }

    if(k==K_ESC){
        if(Focus_Is(MemoLog)) return false;
        Limpar_Campos();
        Focus_Set(EditTitulo);
        return true;
    }

    /* setas na grelha do mes movem o dia seleccionado */
    if(Focus_Is(GridMes)){
        int nd=dias_do_mes(g_ano,g_mes);
        int d=g_dia_sel;
        if(k==K_LEFT)  d--;
        if(k==K_RIGHT) d++;
        if(k==K_UP)    d-=7;
        if(k==K_DOWN)  d+=7;
        if(d<1) d=1;
        if(d>nd) d=nd;
        if(d!=g_dia_sel){
            g_dia_sel=d;
            g_ev_idx=-1;
            preencher_grid_mes();
            preencher_grid_dia();
            actualizar_rotulos();
        }
        return true;
    }

    /* setas na lista do dia navegam eventos */
    if(Focus_Is(GridDia) && g_dia_n>0){
        int pos=-1;
        for(int i=0;i<g_dia_n;i++)
            if(g_dia_lista[i]==g_ev_idx){ pos=i; break; }
        if(k==K_UP)   pos = (pos<=0) ? 0 : pos-1;
        if(k==K_DOWN) pos = (pos<0) ? 0 : (pos>=g_dia_n-1 ? g_dia_n-1 : pos+1);
        if(pos>=0 && pos<g_dia_n) carregar_evento(g_dia_lista[pos]);
        return true;
    }

    return false;
}

/* ============================================================================
   [13] IPC / JANELA
============================================================================ */

typedef struct {
    uint8_t dummy[sizeof(IPC_WINDOW_LIST[0])];
    volatile uint8_t fila_teclado_virtual;
    volatile uint8_t tem_evento_teclado;
} __attribute__((packed)) AppWindowInfoExtended;

static char Obter_Tecla(void){
    if(my_app_slot<0) return 0;
    AppWindowInfoExtended* e=(AppWindowInfoExtended*)&IPC_WINDOW_LIST[my_app_slot];
    if(e->tem_evento_teclado==1){
        char k=(char)e->fila_teclado_virtual;
        e->tem_evento_teclado=0;
        return k;
    }
    return get_key();
}

static void Flush(void){
    if(my_app_slot<0||!MyApp.MainWindow) return;
    gui_draw_form((TForm*)MyApp.MainWindow);
    gui_render_form((TForm*)MyApp.MainWindow);
    OS_IPC_FlipBuffers(my_app_slot,WIN_W,WIN_H);
}

static void Fechar(void){
    if(my_app_slot<0) return;
    if(MyApp.MainWindow) gui_set_prop(MyApp.MainWindow,PROP_VISIBLE,0);
    uint32_t* b0=(uint32_t*)(uintptr_t)IPC_WINDOW_LIST[my_app_slot].buffer_ptr_0;
    uint32_t* b1=(uint32_t*)(uintptr_t)IPC_WINDOW_LIST[my_app_slot].buffer_ptr_1;
    if(b0) memset(b0,0,WIN_W*WIN_H*4);
    if(b1) memset(b1,0,WIN_W*WIN_H*4);
    IPC_WINDOW_LIST[my_app_slot].is_active=0;
    sys_sleep(50);
}

/* ============================================================================
   [14] FEEDBACK DOS BOTOES E ROUTING DO RATO
============================================================================ */

static TGUIControl* Botoes[10];
static int n_botoes=0;
static void Reg(TGUIControl* b){ if(b&&n_botoes<10) Botoes[n_botoes++]=b; }

static void Buttons_Release(void){
    for(int i=0;i<n_botoes;i++)
        if(Botoes[i]&&Botoes[i]->KernelHandle)
            gui_set_prop((void*)Botoes[i]->KernelHandle,PROP_STATE,0);
}

static bool Em_Texto(int x,int y){
    TGUIControl* a[]={EditCod,EditTitulo,EditNota,MemoLog};
    for(size_t i=0;i<sizeof(a)/sizeof(a[0]);i++){
        TGUIControl* c=a[i];
        if(c && x>=c->Left && x<c->Left+c->Width &&
                y>=c->Top  && y<c->Top+c->Height) return true;
    }
    return false;
}

static bool Dentro(TGUIControl* c,int x,int y){
    return c && x>=c->Left && x<c->Left+c->Width &&
                y>=c->Top  && y<c->Top+c->Height;
}

/* ============================================================================
   [15] VERIFICACAO DO ESQUEMA
============================================================================ */

static void verificar_schema(void){
    static char raw[512];
    log_line("--- ESQUEMA DA TABELA DE EVENTOS ---");
    if(sys_banco_list_fields(CAL_BANCO,CAL_TABELA,raw,sizeof(raw))!=BCO_OK){
        log_line("Tabela nao encontrada. Crie no STUDIO CREATE:");
        log_line("  banco AGENDA | tabela EVENTOS");
        log_line("  codigo I4 PK AI | data C10 | titulo C30 | nota C40");
        log_line("------------------------------------");
        return;
    }
    char* p=raw; int idx=0;
    while(p && *p && idx<4){
        char* bar=strchr(p,'|');
        if(bar) *bar=0;
        char* q=p; while(*q==' ') q++;
        if(*q){
            char line[112]; char n[8];
            itoa((uint64_t)(uint32_t)(idx+1),n,10);
            strcpy(line,"CAMPO "); strcat(line,n); strcat(line,": ");
            strncat(line,q,sizeof(line)-strlen(line)-1);
            log_line(line);
            /* data/titulo/nota tem de ser texto */
            char* cc=strchr(q,':');
            char tipo = cc ? cc[1] : '?';
            if(idx>=1 && tipo=='I'){
                char nm[24]; int k=0;
                while(q[k]&&q[k]!=':'&&k<23){ nm[k]=q[k]; k++; }
                nm[k]=0;
                char al[160];
                strcpy(al,"ALERTA: campo "); strcat(al,nm);
                strcat(al," esta como INT. Recrie com TIPO=text.");
                log_line(al);
            }
            idx++;
        }
        p = bar ? bar+1 : 0;
    }
    log_line("------------------------------------");
}

/* ============================================================================
   [16] MAIN
============================================================================ */

int main(int argc,char** argv){
    (void)argc; (void)argv;

    static int ultimo_x=0,ultimo_y=0;
    static int hold=0, cooldown=0, quiet=CLICK_QUIET, down=0;
    static bool primeiro=true, ultimo_foco=false;

    graphics_init_app(WIN_W,WIN_H);
    wm_init();
    my_app_slot=OS_IPC_RegisterApp("Calendario LBF",WIN_W,WIN_H);
    if(my_app_slot==-1) return -1;
    graphics_set_slot(my_app_slot);
    GUI_InitApplication(&MyApp,my_app_slot,"Calendario LBF v1.0",WIN_W,WIN_H);
    if(MyApp.MainWindow) gui_set_prop(MyApp.MainWindow,PROP_COLOR,0xC0C0C0);

    /* ---- Barra de navegacao ---- */
    BtnMesAnt  = GUI_CreateButton(&MyApp, 10,  38, 90, 26, "<< MES",  OnMesAnt);
    LblMes     = GUI_CreateLabel (&MyApp, 112, 44, "Mes Ano");
    BtnMesProx = GUI_CreateButton(&MyApp, 280, 38, 90, 26, "MES >>",  OnMesProx);
    BtnHoje    = GUI_CreateButton(&MyApp, 384, 38, 80, 26, "HOJE",    OnHoje);
    BtnReload  = GUI_CreateButton(&MyApp, 472, 38, 110,26, "RECARREGAR", OnReload);
    LblInfo    = GUI_CreateLabel (&MyApp, 596, 44, "0 no mes");

    /* ---- Grelha do mes: 7 colunas de 62px = 434 ---- */
    GridMes = GUI_CreateStringGrid(&MyApp, 10, 74, 452, 200, 7, 7);
    if(GridMes){
        for(int c=0;c<7;c++) GUI_Grid_SetColWidth(GridMes,c,62);
        GUI_Grid_SetRowHeight(GridMes,28);
        GUI_Grid_SetEnabled(GridMes,true);
        GUI_Grid_SetReadOnly(GridMes,true);
        GridMes->OnItemClick=OnGridMesClick;
    }

    /* ---- Painel do dia ---- */
    LblDiaSel = GUI_CreateLabel(&MyApp, 476, 74, "Eventos do dia");
    GridDia = GUI_CreateStringGrid(&MyApp, 476, 92, 414, 182, 3, MAX_DIA+1);
    if(GridDia){
        GUI_Grid_SetColWidth(GridDia,0,30);
        GUI_Grid_SetColWidth(GridDia,1,170);
        GUI_Grid_SetColWidth(GridDia,2,190);
        GUI_Grid_SetRowHeight(GridDia,20);
        GUI_Grid_SetEnabled(GridDia,true);
        GUI_Grid_SetReadOnly(GridDia,true);
        GridDia->OnItemClick=OnGridDiaClick;
    }

    /* ---- Campos do evento ---- */
    GUI_CreateLabel(&MyApp, 476, 284, "COD");
    EditCod = GUI_CreateEdit(&MyApp, 476, 300, 60, 24, "", NULL);

    GUI_CreateLabel(&MyApp, 546, 284, "TITULO");
    EditTitulo = GUI_CreateEdit(&MyApp, 546, 300, 344, 24, "", NULL);

    GUI_CreateLabel(&MyApp, 476, 330, "NOTA");
    EditNota = GUI_CreateEdit(&MyApp, 476, 346, 414, 24, "", NULL);

    BtnAdd    = GUI_CreateButton(&MyApp, 476, 378, 100, 26, "ADICIONAR", OnAdd);
    BtnAlt    = GUI_CreateButton(&MyApp, 582, 378, 100, 26, "ALTERAR",   OnAlt);
    BtnDel    = GUI_CreateButton(&MyApp, 688, 378, 100, 26, "APAGAR",    OnDel);
    BtnLimpar = GUI_CreateButton(&MyApp, 794, 378, 96,  26, "LIMPAR",    OnLimpar);

    /* ---- Legenda e log ---- */
    GUI_CreateLabel(&MyApp, 10, 284,
        "Clique num dia para seleccionar. O (*) marca o dia activo.");
    GUI_CreateLabel(&MyApp, 10, 302,
        "Entre parenteses: numero de eventos nesse dia.");

    GUI_CreateLabel(&MyApp, 10, 330, "Log:");
    MemoLog = GUI_CreateMemo(&MyApp, 10, 346, 452, 190);
    if(MemoLog && MemoLog->KernelHandle)
        gui_set_prop((void*)MemoLog->KernelHandle,PROP_COLOR,0xFFFFFF);

    GUI_CreateLabel(&MyApp, 10, 546,
        "PgUp/PgDn muda mes | F5 recarrega | Ins adiciona | Del apaga | Enter grava | Esc limpa");
    GUI_CreateLabel(&MyApp, 10, 564,
        "Setas na grelha movem o dia. Clique num evento da lista para editar.");

    Reg(BtnMesAnt); Reg(BtnMesProx); Reg(BtnHoje); Reg(BtnReload);
    Reg(BtnAdd); Reg(BtnAlt); Reg(BtnDel); Reg(BtnLimpar);

    GUI_Memo_AddStr(MemoLog,"Calendario LBF v1.0 - agenda mensal.\n");
    GUI_Memo_AddStr(MemoLog,"Banco AGENDA / tabela EVENTOS.\n\n");

    Hoje_Do_RTC();
    verificar_schema();
    recarregar_mes();
    preencher_grid_mes();
    preencher_grid_dia();
    actualizar_rotulos();
    Focus_Set(EditTitulo);
    Flush();

    while(1){
        if(IPC_WINDOW_LIST[my_app_slot].is_active==0){ Fechar(); break; }

        bool focado=(IPC_CONTROL->active_focus_slot==my_app_slot);
        bool redraw=false;

        if(primeiro){ primeiro=false; redraw=true; }
        if(g_redesenho){ g_redesenho=false; redraw=true; }
        if(focado!=ultimo_foco){
            ultimo_foco=focado;
            if(MyApp.MainWindow) ((TForm*)MyApp.MainWindow)->ActiveFocus=focado;
            redraw=true;
        }

        /* --- teclado --- */
        if(focado){
            char k=Obter_Tecla();
            if(k!=0){
                if(!Handle_Key(k)) GUI_ProcessKeyboard(&MyApp,k);
                redraw=true;
            }
        }

        /* --- rato: texto passa sempre, resto com debounce --- */
        if(cooldown>0) cooldown--;

        if(IPC_WINDOW_LIST[my_app_slot].has_click_event==1){
            IPC_WINDOW_LIST[my_app_slot].has_click_event=0;
            quiet=0;
            if(focado){
                int rx=IPC_WINDOW_LIST[my_app_slot].local_click_x;
                int ry=IPC_WINDOW_LIST[my_app_slot].local_click_y;
                ultimo_x=rx; ultimo_y=ry;

                if(Em_Texto(rx,ry)){
                    down=1; hold=0;
                    events_process_mouse(rx,ry,1,0);
                    if(GUI_ProcessMouseClick(&MyApp,rx,ry)) redraw=true;
                }
                else if(cooldown==0){
                    cooldown=CLICK_COOLDOWN;
                    hold=3; down=1;
                    for(int i=0;i<n_botoes;i++)
                        if(Dentro(Botoes[i],rx,ry)){
                            gui_set_prop((void*)Botoes[i]->KernelHandle,PROP_STATE,2);
                            break;
                        }
                    events_process_mouse(rx,ry,1,0);
                    if(GUI_ProcessMouseClick(&MyApp,rx,ry)) redraw=true;
                }
            }
        } else {
            if(quiet<CLICK_QUIET) quiet++;
        }

        if(hold>0){
            hold--;
            if(hold==0){ Buttons_Release(); redraw=true; }
        }

        if(quiet>=CLICK_QUIET && down){
            events_process_mouse(ultimo_x,ultimo_y,0,0);
            GUI_MouseRelease(&MyApp);
            down=0; redraw=true;
        }

        if(redraw) Flush();
        sys_sleep(focado?16:32);
    }

    if(GridMes){ GUI_DestroyStringGrid(GridMes); GridMes=NULL; }
    if(GridDia){ GUI_DestroyStringGrid(GridDia); GridDia=NULL; }
    sys_exit();
    return 0;
}
