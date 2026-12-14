/* ============================================================================
   CALENDARIO LBF v1.1 — consulta de datas
   
   Sem banco, sem cadastro. So leitura do RTC e aritmetica de datas.
   
   ---------------------------------------------------------------------------
   NOVIDADES v1.1
   
   [1] UTF-8 EM TODO O TEXTO. Os literais estao em UTF-8 e passam por
       utf8_to_cp() antes de desenhar. A conversao acontece ANTES de medir
       a largura: um acento ocupa 2 bytes em UTF-8 mas 1 slot na fonte,
       portanto medir antes dava centragem errada.
   
   [2] SEMANA ISO 8601 CORRECTA. A versao anterior usava uma aproximacao
       que falhava nas fronteiras de ano. Agora implementa a regra real:
       a semana 1 e a que contem a primeira quinta-feira do ano. Isto
       poe 01/01/2027 na semana 53 de 2026, e 31/12/2025 na semana 1 de 2026.
   
   [3] COLUNA DE SEMANAS. Faixa estreita a esquerda com W1..W6, como o
       Outlook. Ajuda a localizar a semana rapidamente.
   
   [4] DIAS DO MES VIZINHO CLICAVEIS. Antes eram ignorados. Agora clicar
       neles salta para esse mes e selecciona o dia.
   
   [5] DUPLO CLIQUE VOLTA A HOJE.
   
   [6] RODAPE MAIS COMPLETO: dia do ano, dias restantes, trimestre,
       semana ISO, distancia ate hoje.
   
   [7] TITULO CONVERTIDO. Vai com acento correcto para a barra da janela
       e para a taskbar do Explorer.
   
   ---------------------------------------------------------------------------
   CONTROLOS
     Clique num dia            selecciona
     Clique em dia cinzento    salta para o mes vizinho
     Duplo clique              volta a hoje
     Setas                     movem o dia (±1, ±7)
     PgUp / PgDn               mes anterior / seguinte
     Home / End                primeiro / ultimo dia do mes
     H ou T                    hoje
     F5                        rele o RTC
   
   ---------------------------------------------------------------------------
   NOTA SOBRE A GRELHA
   O TStringGrid so pinta texto preto sobre branco. Para destacar HOJE
   com cor propria e numero maior, desenhamos a grelha A MAO.
============================================================================ */

#include "sdk/libgui.h"
#include "../system/graphics.h"
#include "../gui/wm.h"
#include "../system/string.h"
#include "../system/liblib.h"
#include "../system/sysutils.h"
#include "components/TOS_IPC.h"
#include "../system/utf_8.h"

void gui_draw_form(TForm* form);
void gui_render_form(TForm* form);
extern void events_process_mouse(int x, int y, int pressed, int button);

/* ============================================================================
   [1] CONFIGURACAO
============================================================================ */

#define APP_TITLE  "Calendário LBF v1.1"

#define WIN_W      600
#define WIN_H      500

/* Geometria da grelha */
#define WKW        28          /* largura da coluna de semanas */
#define GX         48          /* x da primeira coluna de dias */
#define GY         96          /* y do cabecalho */
#define CW         72          /* largura de cada dia */
#define CH         40          /* altura de cada linha */
#define HDR_H      26
#define SEMANAS    6

#define K_UP       17
#define K_DOWN     18
#define K_LEFT     19
#define K_RIGHT    20
#define K_PGUP     23
#define K_PGDN     24
#define K_HOME     25
#define K_END      26
#define K_ESC      27
#define K_F5       133

#define DBLCLICK   30          /* frames para duplo clique */

int my_app_slot = -1;
TGUIEnvironment MyApp;

static TGUIControl* BtnAnoAnt  = NULL;
static TGUIControl* BtnMesAnt  = NULL;
static TGUIControl* BtnMesProx = NULL;
static TGUIControl* BtnAnoProx = NULL;
static TGUIControl* BtnHoje    = NULL;

/* ============================================================================
   [2] ESTADO
============================================================================ */

static int g_ano = 2026, g_mes = 12;
static int g_sel_ano = 2026, g_sel_mes = 12, g_sel_dia = 12;
static int g_hoje_ano = 2026, g_hoje_mes = 12, g_hoje_dia = 12;

static bool g_redesenho = true;
static unsigned int g_tick = 0;
static unsigned int g_ultimo_clique = 0;
static int g_ultimo_dia_clicado = -1;

/* ============================================================================
   [3] HELPERS DE TEXTO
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
static void dois(char* o, size_t n, int v){
    if(v<10) s_cat(o,n,"0");
    num_cat(o,n,v);
}

static void Ret(int x,int y,int w,int h,uint32_t c){
    if(w>0&&h>0) sys_draw_rect(x,y,w,h,c);
}
static void Borda(int x,int y,int w,int h,uint32_t c){
    Ret(x,y,w,1,c); Ret(x,y+h-1,w,1,c);
    Ret(x,y,1,h,c); Ret(x+w-1,y,1,h,c);
}

/* ---------------------------------------------------------------------------
   TEXTO COM CONVERSAO UTF-8
   
   Os literais deste ficheiro estao em UTF-8. A fonte 8x8 usa codepage
   propria, portanto convertemos sempre antes de desenhar E antes de medir.
--------------------------------------------------------------------------- */
static void Texto(int x,int y,const char* s,uint32_t c,int sc){
    if(!s) return;
    char cp[256];
    utf8_to_cp(s, cp, sizeof(cp));
    sys_draw_string(x,y,cp,c,sc);
}
static void TextoCentro(int cx,int y,const char* s,uint32_t c,int sc){
    if(!s) return;
    char cp[256];
    utf8_to_cp(s, cp, sizeof(cp));
    int w=sys_draw_string_width(cp,sc);
    sys_draw_string(cx-w/2,y,cp,c,sc);
}
/*static int LarguraTexto(const char* s,int sc){
    if(!s) return 0;
    char cp[256];
    utf8_to_cp(s, cp, sizeof(cp));
    return sys_draw_string_width(cp,sc);
}*/

static int LarguraTexto(const char* s,int sc){
    if(!s) return 0;
    return utf8_len_cp(s) * 8 * sc;
}

/* ============================================================================
   [4] ARITMETICA DE DATAS
============================================================================ */

static bool bissexto(int a){
    return ((a%4==0 && a%100!=0) || a%400==0);
}

static int dias_mes(int a,int m){
    static const int d[12]={31,28,31,30,31,30,31,31,30,31,30,31};
    if(m<1||m>12) return 30;
    if(m==2 && bissexto(a)) return 29;
    return d[m-1];
}

static int dias_ano(int a){ return bissexto(a)?366:365; }

/* 0=Dom 1=Seg ... 6=Sab (Zeller adaptado) */
static int dia_semana(int a,int m,int d){
    int aa=a, mm=m;
    if(mm<3){ mm+=12; aa--; }
    int k=aa%100, j=aa/100;
    int h=(d + (13*(mm+1))/5 + k + k/4 + j/4 + 5*j) % 7;
    return (h+6)%7;
}

/* 1=Seg ... 7=Dom (ISO) */
static int dow_iso(int a,int m,int d){
    int ds=dia_semana(a,m,d);
    return (ds==0)?7:ds;
}

static int dia_do_ano(int a,int m,int d){
    int n=d;
    for(int i=1;i<m;i++) n+=dias_mes(a,i);
    return n;
}

/* Numero de dias desde 01/01/0001 ate a data — para diferencas exactas.
   Usa a formula do calendario gregoriano proléptico. */
static long dias_absolutos(int a,int m,int d){
    long aa=a, mm=m;
    if(mm<3){ mm+=12; aa--; }
    return 365*aa + aa/4 - aa/100 + aa/400
           + (153*(mm-3)+2)/5 + d - 1;
}

/* ---------------------------------------------------------------------------
   SEMANA ISO 8601
   
   Regra: a semana 1 e a que contem a primeira quinta-feira do ano.
   Equivalente: a semana que contem 4 de Janeiro.
   
   Algoritmo: deslocar a data para a quinta-feira da mesma semana
   (dia ISO 4), e calcular o numero pela posicao dessa quinta no ano.
   Isto resolve automaticamente as fronteiras: 01/01 pode pertencer a
   semana 52/53 do ano anterior, e 31/12 a semana 1 do seguinte.
--------------------------------------------------------------------------- */
static int semana_iso(int a,int m,int d,int* ano_iso){
    int doy = dia_do_ano(a,m,d);
    int dw  = dow_iso(a,m,d);          /* 1=Seg .. 7=Dom */

    /* quinta-feira desta semana, em dias-do-ano */
    int qui = doy + (4 - dw);

    int ay = a;
    if(qui < 1){
        /* pertence ao ano anterior */
        ay = a-1;
        qui += dias_ano(ay);
    } else if(qui > dias_ano(a)){
        qui -= dias_ano(a);
        ay = a+1;
    }

    /* numero da semana: quintas-feiras ocorrem a cada 7 dias,
       e a primeira esta entre 1 e 7 */
    int sem = (qui - 1)/7 + 1;
    if(ano_iso) *ano_iso = ay;
    return sem;
}

static const char* nome_mes(int m){
    static const char* n[12]={
        "Janeiro","Fevereiro","Março","Abril","Maio","Junho",
        "Julho","Agosto","Setembro","Outubro","Novembro","Dezembro"};
    if(m<1||m>12) return "?";
    return n[m-1];
}

static const char* nome_semana(int ds){
    static const char* n[7]={
        "domingo","segunda-feira","terça-feira","quarta-feira",
        "quinta-feira","sexta-feira","sábado"};
    if(ds<0||ds>6) return "?";
    return n[ds];
}

static int trimestre(int m){ return (m-1)/3 + 1; }

/* ============================================================================
   [5] RTC
============================================================================ */

static void Ler_Hoje(void){
    rtc_time_t t;
    if(sys_get_rtc(&t)){
        /* fuso -3, como o relogio do Explorer */
        int h=(int)t.hour-3;
        int a=t.year, m=t.month, d=t.day;
        if(h<0){
            d--;
            if(d<1){
                m--;
                if(m<1){ m=12; a--; }
                d=dias_mes(a,m);
            }
        }
        if(a<1970) a=2026;
        if(a>2999) a=2026;
        if(m<1||m>12) m=1;
        if(d<1||d>dias_mes(a,m)) d=1;
        g_hoje_ano=a; g_hoje_mes=m; g_hoje_dia=d;
    }
}

static void Ir_Hoje(void){
    Ler_Hoje();
    g_ano=g_hoje_ano; g_mes=g_hoje_mes;
    g_sel_ano=g_hoje_ano; g_sel_mes=g_hoje_mes; g_sel_dia=g_hoje_dia;
    g_redesenho=true;
}

/* ============================================================================
   [6] NAVEGACAO
============================================================================ */

static void Mostrar_Mes(int a,int m){
    while(m<1){ m+=12; a--; }
    while(m>12){ m-=12; a++; }
    if(a<1970){ a=1970; m=1; }
    if(a>2999){ a=2999; m=12; }
    g_ano=a; g_mes=m;
    g_redesenho=true;
}

static void Mover_Dia(int delta){
    int a=g_sel_ano, m=g_sel_mes, d=g_sel_dia+delta;
    while(d<1){
        m--;
        if(m<1){ m=12; a--; }
        if(a<1970){ a=1970; m=1; d=1; break; }
        d+=dias_mes(a,m);
    }
    while(d>dias_mes(a,m)){
        d-=dias_mes(a,m);
        m++;
        if(m>12){ m=1; a++; }
        if(a>2999){ a=2999; m=12; d=31; break; }
    }
    g_sel_ano=a; g_sel_mes=m; g_sel_dia=d;
    g_ano=a; g_mes=m;
    g_redesenho=true;
}

static void Selecionar_Dia(int d){
    int nd=dias_mes(g_ano,g_mes);
    if(d<1) d=1;
    if(d>nd) d=nd;
    g_sel_ano=g_ano; g_sel_mes=g_mes; g_sel_dia=d;
    g_redesenho=true;
}

/* Selecciona uma data completa, mudando o mes mostrado se preciso */
static void Selecionar_Data(int a,int m,int d){
    if(a<1970||a>2999) return;
    int nd=dias_mes(a,m);
    if(d<1) d=1;
    if(d>nd) d=nd;
    g_ano=a; g_mes=m;
    g_sel_ano=a; g_sel_mes=m; g_sel_dia=d;
    g_redesenho=true;
}

/* ============================================================================
   [7] DESENHO DA GRELHA
============================================================================ */

#define COR_FUNDO      0xF4F6F8
#define COR_CABECALHO  0x2E5C8A
#define COR_CELULA     0xFFFFFF
#define COR_CEL_FIMSEM 0xE8EEF4
#define COR_GRADE      0xC8D0D8
#define COR_TEXTO      0x202830
#define COR_TEXTO_FDS  0x8A3030
#define COR_HOJE       0xD04030
#define COR_SEL        0x1C4E8A
#define COR_FORA       0xB0B8C0
#define COR_SEMANA_BG  0xDCE4EC
#define COR_SEMANA_TX  0x506878

static void Desenhar_Grelha(void){
    int primeiro = dia_semana(g_ano,g_mes,1);
    int nd       = dias_mes(g_ano,g_mes);
    int a_ant = (g_mes==1)?g_ano-1:g_ano;
    int m_ant = (g_mes==1)?12:g_mes-1;
    int nd_ant = dias_mes(a_ant,m_ant);
    int a_prox = (g_mes==12)?g_ano+1:g_ano;
    int m_prox = (g_mes==12)?1:g_mes+1;

    int total_w = WKW + CW*7;

    /* moldura geral */
    Ret(GX-WKW-2, GY-2, total_w+4, HDR_H+CH*SEMANAS+4, COR_GRADE);

    /* canto superior esquerdo: rotulo "Sm" */
    Ret(GX-WKW, GY, WKW, HDR_H, COR_SEMANA_BG);
    Borda(GX-WKW, GY, WKW, HDR_H, COR_GRADE);
    TextoCentro(GX-WKW+WKW/2, GY+8, "Sm", COR_SEMANA_TX, 1);

    /* cabecalho dos dias */
    static const char* dow[7]={"Dom","Seg","Ter","Qua","Qui","Sex","Sáb"};
    for(int c=0;c<7;c++){
        int x=GX+c*CW;
        Ret(x,GY,CW,HDR_H,COR_CABECALHO);
        Borda(x,GY,CW,HDR_H,0x1C3A5E);
        uint32_t tc = (c==0||c==6) ? 0xFFD0C0 : 0xFFFFFF;
        TextoCentro(x+CW/2, GY+8, dow[c], tc, 1);
    }

    /* linhas */
    for(int s=0;s<SEMANAS;s++){
        int y = GY+HDR_H+s*CH;

        /* --- coluna de semana ISO ---
           Calculamos pela quinta-feira desta linha, que e o dia 4 da
           semana ISO. Assim o numero e o mesmo para toda a linha. */
        {
            int d_ref = s*7 + 4 - primeiro + 1;   /* quinta desta linha */
            int a_ref=g_ano, m_ref=g_mes, dd_ref=d_ref;
            if(dd_ref<1){
                a_ref=a_ant; m_ref=m_ant; dd_ref=nd_ant+dd_ref;
            } else if(dd_ref>nd){
                a_ref=a_prox; m_ref=m_prox; dd_ref=dd_ref-nd;
            }
            int sem = semana_iso(a_ref,m_ref,dd_ref,0);

            Ret(GX-WKW, y, WKW, CH, COR_SEMANA_BG);
            Borda(GX-WKW, y, WKW, CH, COR_GRADE);
            char sb[8]; sb[0]='\0'; num_cat(sb,sizeof(sb),sem);
            TextoCentro(GX-WKW+WKW/2, y+CH/2-4, sb, COR_SEMANA_TX, 1);
        }

        /* --- celulas dos dias --- */
        for(int c=0;c<7;c++){
            int pos = s*7+c;
            int d   = pos - primeiro + 1;
            int x   = GX+c*CW;

            bool fora = (d<1 || d>nd);
            bool fds  = (c==0||c==6);

            int mostrar, a_cel=g_ano, m_cel=g_mes;
            if(d<1){
                mostrar = nd_ant + d;
                a_cel=a_ant; m_cel=m_ant;
            } else if(d>nd){
                mostrar = d - nd;
                a_cel=a_prox; m_cel=m_prox;
            } else {
                mostrar = d;
            }

            bool hoje = (a_cel==g_hoje_ano && m_cel==g_hoje_mes &&
                         mostrar==g_hoje_dia);
            bool sel  = (a_cel==g_sel_ano && m_cel==g_sel_mes &&
                         mostrar==g_sel_dia);

            uint32_t bg;
            if(sel)       bg = COR_SEL;
            else if(hoje) bg = 0xFFE8E0;
            else if(fora) bg = COR_FUNDO;
            else if(fds)  bg = COR_CEL_FIMSEM;
            else          bg = COR_CELULA;

            Ret(x,y,CW,CH,bg);
            Borda(x,y,CW,CH,COR_GRADE);

            char nb[8]; nb[0]='\0';
            num_cat(nb,sizeof(nb),mostrar);

            uint32_t tc;
            if(sel)       tc = 0xFFFFFF;
            else if(hoje) tc = COR_HOJE;
            else if(fora) tc = COR_FORA;
            else if(fds)  tc = COR_TEXTO_FDS;
            else          tc = COR_TEXTO;

            /* hoje e seleccionado em tamanho 2, mas os de fora ficam
               pequenos para nao confundir com o mes actual */
            int escala = ((sel||hoje) && !fora) ? 2 : 1;
            int ty = y + (CH - 8*escala)/2 - (escala>1?3:0);
            TextoCentro(x+CW/2, ty, nb, tc, escala);

                        /* --------------------------------------------------------
               ETIQUETA INFERIOR
               
               Uma so, escolhida por prioridade. Antes havia tres ifs
               independentes e, quando o dia era hoje E seleccionado,
               dois textos eram desenhados na mesma coordenada —
               ficavam sobrepostos e ilegíveis.
               
               Prioridade: hoje+sel > hoje > sel
            -------------------------------------------------------- */
            if(!fora){
                const char* etq = NULL;
                uint32_t cor_etq = 0;

                if(hoje && sel){
                    etq = "hoje";
                    cor_etq = 0xFFE0D0;      /* claro sobre o azul da seleccao */
                } else if(hoje){
                    etq = "hoje";
                    cor_etq = COR_HOJE;
                } else if(sel){
                    etq = "sel";
                    cor_etq = 0xC0D8F0;
                }

                if(etq)
                    TextoCentro(x+CW/2, y+CH-12, etq, cor_etq, 1);
            }
        }
    }
}

/* ---------------------------------------------------------------------------
   HIT-TEST
   
   Devolve o dia e preenche ano/mes, para permitir clicar nos dias
   cinzentos do mes vizinho. Devolve 0 se fora da grelha.
--------------------------------------------------------------------------- */
static int Hit_Dia(int mx,int my,int* ano,int* mes){
    if(mx<GX || mx>=GX+CW*7) return 0;
    int y0=GY+HDR_H;
    if(my<y0 || my>=y0+CH*SEMANAS) return 0;

    int c=(mx-GX)/CW;
    int s=(my-y0)/CH;
    int primeiro=dia_semana(g_ano,g_mes,1);
    int d=s*7+c-primeiro+1;
    int nd=dias_mes(g_ano,g_mes);

    if(d<1){
        int a=(g_mes==1)?g_ano-1:g_ano;
        int m=(g_mes==1)?12:g_mes-1;
        if(ano)*ano=a;
        if(mes)*mes=m;
        return dias_mes(a,m)+d;
    }
    if(d>nd){
        int a=(g_mes==12)?g_ano+1:g_ano;
        int m=(g_mes==12)?1:g_mes+1;
        if(ano)*ano=a;
        if(mes)*mes=m;
        return d-nd;
    }
    if(ano)*ano=g_ano;
    if(mes)*mes=g_mes;
    return d;
}

/* ============================================================================
   [8] RODAPE INFORMATIVO
============================================================================ */

static void Desenhar_Rodape(void){
    int y=GY+HDR_H+CH*SEMANAS+12;
    char b[224];

    /* --- hoje --- */
    b[0]='\0';
    s_cat(b,sizeof(b),"Hoje: ");
    s_cat(b,sizeof(b),nome_semana(dia_semana(g_hoje_ano,g_hoje_mes,g_hoje_dia)));
    s_cat(b,sizeof(b),", ");
    num_cat(b,sizeof(b),g_hoje_dia);
    s_cat(b,sizeof(b)," de ");
    s_cat(b,sizeof(b),nome_mes(g_hoje_mes));
    s_cat(b,sizeof(b)," de ");
    num_cat(b,sizeof(b),g_hoje_ano);
    Texto(GX-WKW,y,b,COR_HOJE,1);
    y+=17;

    /* --- seleccionado --- */
    b[0]='\0';
    s_cat(b,sizeof(b),"Selecionado: ");
    dois(b,sizeof(b),g_sel_dia); s_cat(b,sizeof(b),"/");
    dois(b,sizeof(b),g_sel_mes); s_cat(b,sizeof(b),"/");
    num_cat(b,sizeof(b),g_sel_ano);
    s_cat(b,sizeof(b)," - ");
    s_cat(b,sizeof(b),nome_semana(dia_semana(g_sel_ano,g_sel_mes,g_sel_dia)));
    Texto(GX-WKW,y,b,COR_SEL,1);
    y+=17;

    /* --- metricas do ano --- */
    int doy = dia_do_ano(g_sel_ano,g_sel_mes,g_sel_dia);
    int tot = dias_ano(g_sel_ano);
    int ais = 0;
    int sem = semana_iso(g_sel_ano,g_sel_mes,g_sel_dia,&ais);

    b[0]='\0';
    s_cat(b,sizeof(b),"Dia ");
    num_cat(b,sizeof(b),doy);
    s_cat(b,sizeof(b),"/");
    num_cat(b,sizeof(b),tot);
    s_cat(b,sizeof(b),"  |  faltam ");
    num_cat(b,sizeof(b),tot-doy);
    s_cat(b,sizeof(b),"  |  ");
    num_cat(b,sizeof(b),trimestre(g_sel_mes));
    s_cat(b,sizeof(b),"º trim.  |  semana ");
    num_cat(b,sizeof(b),sem);
    if(ais != g_sel_ano){
        s_cat(b,sizeof(b)," de ");
        num_cat(b,sizeof(b),ais);
    }
    Texto(GX-WKW,y,b,0x505860,1);
    y+=17;

    /* --- distancia ate hoje --- */
    long dh = dias_absolutos(g_hoje_ano,g_hoje_mes,g_hoje_dia);
    long ds = dias_absolutos(g_sel_ano,g_sel_mes,g_sel_dia);
    long dif = ds - dh;

    b[0]='\0';
    if(dif==0){
        s_cat(b,sizeof(b),"É hoje.");
    } else if(dif>0){
        s_cat(b,sizeof(b),"Daqui a ");
        num_cat(b,sizeof(b),(int)dif);
        s_cat(b,sizeof(b),(dif==1)?" dia.":" dias.");
    } else {
        s_cat(b,sizeof(b),"Há ");
        num_cat(b,sizeof(b),(int)(-dif));
        s_cat(b,sizeof(b),(-dif==1)?" dia.":" dias.");
    }
    s_cat(b,sizeof(b),"  ");
    s_cat(b,sizeof(b),bissexto(g_sel_ano)?"Ano bissexto.":"Ano comum.");
    Texto(GX-WKW,y,b,0x707880,1);
}

/* ============================================================================
   [9] TITULO DO MES
============================================================================ */

static void Desenhar_Titulo(void){
    char b[64];
    b[0]='\0';
    s_cat(b,sizeof(b),nome_mes(g_mes));
    s_cat(b,sizeof(b)," ");
    num_cat(b,sizeof(b),g_ano);
    TextoCentro(WIN_W/2, 44, b, 0x1C3A5E, 2);
}

/* ============================================================================
   [10] FLUSH
============================================================================ */

static void Flush(void){
    if(my_app_slot<0||!MyApp.MainWindow) return;
    gui_draw_form((TForm*)MyApp.MainWindow);
    gui_render_form((TForm*)MyApp.MainWindow);

    Desenhar_Titulo();
    Desenhar_Grelha();
    Desenhar_Rodape();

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
   [11] CALLBACKS E TECLADO
============================================================================ */

static void OnAnoAnt(void* s) { (void)s; Mostrar_Mes(g_ano-1,g_mes); }
static void OnAnoProx(void* s){ (void)s; Mostrar_Mes(g_ano+1,g_mes); }
static void OnMesAnt(void* s) { (void)s; Mostrar_Mes(g_ano,g_mes-1); }
static void OnMesProx(void* s){ (void)s; Mostrar_Mes(g_ano,g_mes+1); }
static void OnHoje(void* s)   { (void)s; Ir_Hoje(); }

static bool Handle_Key(char key){
    if(key==0) return false;
    unsigned char k=(unsigned char)key;

    switch(k){
        case K_LEFT:  Mover_Dia(-1); return true;
        case K_RIGHT: Mover_Dia(+1); return true;
        case K_UP:    Mover_Dia(-7); return true;
        case K_DOWN:  Mover_Dia(+7); return true;
        case K_PGUP:  Mostrar_Mes(g_ano,g_mes-1); return true;
        case K_PGDN:  Mostrar_Mes(g_ano,g_mes+1); return true;
        case K_HOME:  Selecionar_Dia(1); return true;
        case K_END:   Selecionar_Dia(dias_mes(g_ano,g_mes)); return true;
        case K_F5:    Ler_Hoje(); g_redesenho=true; return true;
        case 'h': case 'H':
        case 't': case 'T': Ir_Hoje(); return true;
    }
    return false;
}

/* ============================================================================
   [12] IPC ESTENDIDO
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

/* ============================================================================
   [13] FEEDBACK DOS BOTOES
============================================================================ */

static TGUIControl* Botoes[6];
static int n_botoes=0;
static void Reg(TGUIControl* b){ if(b&&n_botoes<6) Botoes[n_botoes++]=b; }

static void Buttons_Release(void){
    for(int i=0;i<n_botoes;i++)
        if(Botoes[i]&&Botoes[i]->KernelHandle)
            gui_set_prop((void*)Botoes[i]->KernelHandle,PROP_STATE,0);
}

static bool Dentro(TGUIControl* c,int x,int y){
    return c && x>=c->Left && x<c->Left+c->Width &&
                y>=c->Top  && y<c->Top+c->Height;
}

/* Cria um botao com caption convertida de UTF-8 */
static TGUIControl* Botao(int x,int y,int w,int h,const char* txt,TEventClick cb){
    char cp[64];
    utf8_to_cp(txt,cp,sizeof(cp));
    return GUI_CreateButton(&MyApp,x,y,w,h,cp,cb);
}

/* ============================================================================
   [14] MAIN
============================================================================ */

int main(int argc,char** argv){
    (void)argc; (void)argv;

    static int hold=0, cooldown=0, quiet=3, down=0;
    static int ux=0, uy=0;
    static bool primeiro=true, ultimo_foco=false;

    graphics_init_app(WIN_W,WIN_H);
    wm_init();

    /* titulo convertido: vai para a barra da janela e para a taskbar */
    char titulo_cp[64];
    utf8_to_cp(APP_TITLE, titulo_cp, sizeof(titulo_cp));

    my_app_slot=OS_IPC_RegisterApp(titulo_cp,WIN_W,WIN_H);
    if(my_app_slot==-1) return -1;
    graphics_set_slot(my_app_slot);
    GUI_InitApplication(&MyApp,my_app_slot,titulo_cp,WIN_W,WIN_H);
    if(MyApp.MainWindow) gui_set_prop(MyApp.MainWindow,PROP_COLOR,0xE4E8EC);

    /* Barra de navegacao. O titulo do mes fica entre os botoes,
       desenhado a mao em Desenhar_Titulo(). */
    BtnAnoAnt  = Botao( 16, 36, 66, 26, "<< ANO", OnAnoAnt);
    BtnMesAnt  = Botao( 88, 36, 66, 26, "< MÊS",  OnMesAnt);
    BtnMesProx = Botao(446, 36, 66, 26, "MÊS >",  OnMesProx);
    BtnAnoProx = Botao(518, 36, 66, 26, "ANO >>", OnAnoProx);
    BtnHoje    = Botao(260, 66, 80, 22, "HOJE",   OnHoje);

    Reg(BtnAnoAnt); Reg(BtnMesAnt); Reg(BtnMesProx);
    Reg(BtnAnoProx); Reg(BtnHoje);

    /* Legenda em baixo, convertida */
    {
        char leg[224];
        utf8_to_cp("Setas movem | PgUp/PgDn muda mês | Home/End extremos | H hoje | duplo clique hoje",
                   leg, sizeof(leg));
        GUI_CreateLabel(&MyApp, 20, 470, leg);
    }

    Ler_Hoje();
    Ir_Hoje();
    Flush();

    while(1){
        g_tick++;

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

        /* teclado */
        if(focado){
            char k=Obter_Tecla();
            if(k!=0){
                if(!Handle_Key(k)) GUI_ProcessKeyboard(&MyApp,k);
                redraw=true;
            }
        }

        /* rato */
        if(cooldown>0) cooldown--;

        if(IPC_WINDOW_LIST[my_app_slot].has_click_event==1){
            IPC_WINDOW_LIST[my_app_slot].has_click_event=0;
            quiet=0;
            if(focado){
                int rx=IPC_WINDOW_LIST[my_app_slot].local_click_x;
                int ry=IPC_WINDOW_LIST[my_app_slot].local_click_y;
                ux=rx; uy=ry;

                if(cooldown==0){
                    cooldown=8; hold=3; down=1;

                    int a_hit=0, m_hit=0;
                    int d=Hit_Dia(rx,ry,&a_hit,&m_hit);
                    if(d>0){
                        /* duplo clique no mesmo dia volta a hoje */
                        bool duplo = (d==g_ultimo_dia_clicado &&
                                      a_hit==g_sel_ano && m_hit==g_sel_mes &&
                                      (g_tick - g_ultimo_clique) < DBLCLICK);
                        if(duplo){
                            Ir_Hoje();
                            g_ultimo_dia_clicado=-1;
                        } else {
                            Selecionar_Data(a_hit,m_hit,d);
                            g_ultimo_dia_clicado=d;
                            g_ultimo_clique=g_tick;
                        }
                        redraw=true;
                    } else {
                        for(int i=0;i<n_botoes;i++)
                            if(Dentro(Botoes[i],rx,ry)){
                                gui_set_prop((void*)Botoes[i]->KernelHandle,
                                             PROP_STATE,2);
                                break;
                            }
                        events_process_mouse(rx,ry,1,0);
                        if(GUI_ProcessMouseClick(&MyApp,rx,ry)) redraw=true;
                    }
                }
            }
        } else {
            if(quiet<3) quiet++;
        }

        if(hold>0){
            hold--;
            if(hold==0){ Buttons_Release(); redraw=true; }
        }

        if(quiet>=3 && down){
            events_process_mouse(ux,uy,0,0);
            GUI_MouseRelease(&MyApp);
            down=0; redraw=true;
        }

        if(redraw) Flush();
        sys_sleep(focado?16:32);
    }

    sys_exit();
    return 0;
}
