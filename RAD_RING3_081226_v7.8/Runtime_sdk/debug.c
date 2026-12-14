/* ============================================================================
   KERNEL LOG MONITOR v2.1 - LBF-OS64BITS
   Receptor Ring 3 do buffer de debug do kernel (syscall 69)
   
   ---------------------------------------------------------------------------
   SIMPLES: so componentes do SDK. Sem menus, sem desenho manual.
   
   Botoes:  LIMPAR  PAUSAR  EXPORTAR  AUTO-SCROLL
   Campo:   filtro de texto (so passa quem contem o texto)
   Memo:    as linhas
   Labels:  contadores e estado
   
   O historico em anel guarda 3000 linhas. Ao mudar o filtro, o Memo
   e reconstruido a partir dele — nada do que chegou se perde.
   
   Juncao de fragmentos: o kernel parte linhas a meio. Guardamos o
   pedaco sem \n e juntamos com o seguinte antes de mostrar.
============================================================================ */

#include "sdk/libgui.h"
#include "../system/graphics.h"
#include "../gui/wm.h"
#include "../system/string.h"
#include "../system/liblib.h"
#include "components/TOS_IPC.h"

void gui_draw_form(TForm* form);
void gui_render_form(TForm* form);
extern void events_process_mouse(int x, int y, int pressed, int button);
extern int64_t sys_gui_get_prop(void* handle, int prop);
extern void GUI_Memo_AddStr(TGUIControl* memo, const char* str);
extern void GUI_Memo_Clear(TGUIControl* memo);

/* ============================================================================
   [1] CONFIGURACAO
============================================================================ */

#define APP_TITLE   "Kernel Log Monitor v2.1"

#define WIN_W       780
#define WIN_H       580

#define KLOG_CAP    1024
#define LINHA_CAP   384
#define HIST_MAX    3000
#define FILTRO_CAP  48

#define PATH_EXPORT "C:/KERNEL.LOG"

#define CLICK_QUIET 3

int my_app_slot = -1;
TGUIEnvironment MyApp;

static TGUIControl* BtnLimpar   = NULL;
static TGUIControl* BtnPausar   = NULL;
static TGUIControl* BtnExportar = NULL;
static TGUIControl* BtnScroll   = NULL;
static TGUIControl* EditFiltro  = NULL;
static TGUIControl* LogMemo     = NULL;
static TGUIControl* LblConta    = NULL;
static TGUIControl* LblBytes    = NULL;
static TGUIControl* LblErros    = NULL;
static TGUIControl* LblStatus   = NULL;

/* ============================================================================
   [2] ESTADO
============================================================================ */

static char klog_buf[KLOG_CAP];

/* fragmento incompleto à espera do resto */
static char frag[LINHA_CAP];
static int  frag_n = 0;

/* historico em anel */
typedef struct { char txt[LINHA_CAP]; bool problema; } LinhaLog;
static LinhaLog hist[HIST_MAX];
static int hist_n = 0;
static int hist_ini = 0;

static int total_linhas = 0;
static int total_bytes  = 0;
static int total_erros  = 0;
static int mostradas    = 0;

static bool pausado     = false;
static bool auto_scroll = true;

static char filtro[FILTRO_CAP] = "";
static char status_msg[96] = "Ligado ao buffer do kernel.";

static int  g_ultimo_x=0, g_ultimo_y=0;
static int  g_quiet=CLICK_QUIET;
static bool g_mouse_solto=true;
static int  g_hold=0;

static void Flush_Grafico(void);
static void Atualizar_Labels(void);
static void Reconstruir(void);

/* ============================================================================
   [3] HELPERS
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

static bool tem_ci(const char* hay,const char* needle){
    if(!hay||!needle||!needle[0])return true;
    int lh=(int)strlen(hay), ln=(int)strlen(needle);
    if(ln>lh)return false;
    for(int i=0;i<=lh-ln;i++){
        bool ok=true;
        for(int j=0;j<ln;j++){
            char a=hay[i+j],b=needle[j];
            if(a>='a'&&a<='z')a-=32;
            if(b>='a'&&b<='z')b-=32;
            if(a!=b){ok=false;break;}
        }
        if(ok)return true;
    }
    return false;
}

static bool Eh_Problema(const char* l){
    if(tem_ci(l,"FALHA"))return true;
    if(tem_ci(l,"corrompido"))return true;
    if(tem_ci(l,"divergente"))return true;
    if(tem_ci(l,"ERRO"))return true;
    if(tem_ci(l,"recusada"))return true;
    if(tem_ci(l,"invalido"))return true;
    if(tem_ci(l,"insuficiente"))return true;
    if(tem_ci(l,"falhou"))return true;
    return false;
}

/* ============================================================================
   [4] HISTORICO EM ANEL
============================================================================ */

static LinhaLog* Hist_Get(int i){
    if(i<0||i>=hist_n)return NULL;
    return &hist[(hist_ini+i)%HIST_MAX];
}

static void Hist_Push(const char* txt,bool prob){
    int pos;
    if(hist_n<HIST_MAX){
        pos=(hist_ini+hist_n)%HIST_MAX;
        hist_n++;
    }else{
        pos=hist_ini;
        hist_ini=(hist_ini+1)%HIST_MAX;
    }
    s_copy(hist[pos].txt,LINHA_CAP,txt);
    hist[pos].problema=prob;
}

static void Hist_Limpar(void){
    hist_n=0;hist_ini=0;
    total_linhas=0;total_bytes=0;total_erros=0;mostradas=0;
}

/* ============================================================================
   [5] FILTRO E RECONSTRUCAO
============================================================================ */

static bool Passa_Filtro(const char* l){
    if(!filtro[0])return true;
    return tem_ci(l,filtro);
}

static void Reconstruir(void){
    if(!LogMemo)return;
    GUI_Memo_Clear(LogMemo);
    mostradas=0;

    char cab[128]; cab[0]='\0';
    s_cat(cab,sizeof(cab),"--- ");
    num_cat(cab,sizeof(cab),hist_n);
    s_cat(cab,sizeof(cab)," linhas no buffer");
    if(filtro[0]){
        s_cat(cab,sizeof(cab),", filtro: ");
        s_cat(cab,sizeof(cab),filtro);
    }
    s_cat(cab,sizeof(cab)," ---\n");
    GUI_Memo_AddStr(LogMemo,cab);

    for(int i=0;i<hist_n;i++){
        LinhaLog* L=Hist_Get(i);
        if(!L)continue;
        if(!Passa_Filtro(L->txt))continue;
        char linha[LINHA_CAP+8]; linha[0]='\0';
        if(L->problema)s_cat(linha,sizeof(linha),"! ");
        s_cat(linha,sizeof(linha),L->txt);
        s_cat(linha,sizeof(linha),"\n");
        GUI_Memo_AddStr(LogMemo,linha);
        mostradas++;
    }
    if(auto_scroll)GUI_Memo_SetScroll(LogMemo,999999);
    Atualizar_Labels();
}

/* ============================================================================
   [6] RECEPCAO
============================================================================ */

static void Emitir(const char* l){
    if(!l||!l[0])return;
    bool prob=Eh_Problema(l);
    Hist_Push(l,prob);
    total_linhas++;
    total_bytes+=(int)strlen(l)+1;
    if(prob)total_erros++;

    if(pausado)return;
    if(!Passa_Filtro(l))return;

    if(LogMemo){
        char linha[LINHA_CAP+8]; linha[0]='\0';
        if(prob)s_cat(linha,sizeof(linha),"! ");
        s_cat(linha,sizeof(linha),l);
        s_cat(linha,sizeof(linha),"\n");
        GUI_Memo_AddStr(LogMemo,linha);
        mostradas++;
        if(auto_scroll)GUI_Memo_SetScroll(LogMemo,999999);
    }
}

static void Processar(const char* buf,int n){
    for(int i=0;i<n;i++){
        char c=buf[i];
        if(c=='\r'||c=='\0')continue;
        if(c=='\n'){
            frag[frag_n]='\0';
            Emitir(frag);
            frag_n=0;
            continue;
        }
        if(frag_n<LINHA_CAP-1)frag[frag_n++]=c;
        else{
            frag[frag_n]='\0';
            Emitir(frag);
            frag_n=0;
            frag[frag_n++]=c;
        }
    }
}

/* ============================================================================
   [7] ACCOES
============================================================================ */

static void Limpar(void){
    Hist_Limpar();
    frag_n=0;
    if(LogMemo){
        GUI_Memo_Clear(LogMemo);
        GUI_Memo_AddStr(LogMemo,"--- limpo, a receber ---\n");
    }
    Set_Status("Buffer limpo.");
}

static void Pausar(void){
    pausado=!pausado;
    if(BtnPausar&&BtnPausar->KernelHandle)
        gui_set_prop((void*)BtnPausar->KernelHandle,PROP_CAPTION,
                     (uintptr_t)(pausado?"RETOMAR":"PAUSAR"));
    if(!pausado)Reconstruir();
    Set_Status(pausado?"Pausado: a acumular sem mostrar.":"Captura retomada.");
}

static void Alternar_Scroll(void){
    auto_scroll=!auto_scroll;
    if(BtnScroll&&BtnScroll->KernelHandle)
        gui_set_prop((void*)BtnScroll->KernelHandle,PROP_CAPTION,
                     (uintptr_t)(auto_scroll?"SCROLL: ON":"SCROLL: OFF"));
    Set_Status(auto_scroll?"Auto-scroll ligado.":"Auto-scroll desligado.");
}

static void Exportar(void){
    static char out[HIST_MAX*64];
    int w=0, cap=(int)sizeof(out)-2;
    const char* cab="=== KERNEL LOG ===\n";
    for(int i=0;cab[i]&&w<cap;i++)out[w++]=cab[i];
    for(int i=0;i<hist_n&&w<cap;i++){
        LinhaLog* L=Hist_Get(i);
        if(!L)continue;
        if(L->problema&&w<cap)out[w++]='!';
        if(L->problema&&w<cap)out[w++]=' ';
        for(int k=0;L->txt[k]&&w<cap;k++)out[w++]=L->txt[k];
        if(w<cap)out[w++]='\n';
    }
    out[w]='\0';
    int rc=sys_fat_write(PATH_EXPORT,(void*)out,(uint32_t)w);
    char m[96]; m[0]='\0';
    if(rc==0){
        s_cat(m,sizeof(m),"Exportado ");
        num_cat(m,sizeof(m),w);
        s_cat(m,sizeof(m)," B para C:/KERNEL.LOG");
    }else{
        s_cat(m,sizeof(m),"ERRO ao exportar rc=");
        num_cat(m,sizeof(m),rc);
    }
    Set_Status(m);
}

static void Aplicar_Filtro(void){
    s_copy(filtro,sizeof(filtro),edit_text(EditFiltro));
    Reconstruir();
    char m[96]; m[0]='\0';
    if(filtro[0]){
        s_cat(m,sizeof(m),"Filtro: ");
        s_cat(m,sizeof(m),filtro);
    }else s_cat(m,sizeof(m),"Filtro removido.");
    Set_Status(m);
}

static void OnLimpar(void* s)  {(void)s;Limpar();Flush_Grafico();}
static void OnPausar(void* s)  {(void)s;Pausar();Flush_Grafico();}
static void OnExportar(void* s){(void)s;Exportar();Flush_Grafico();}
static void OnScroll(void* s)  {(void)s;Alternar_Scroll();Flush_Grafico();}

/* ============================================================================
   [8] LABELS E RENDER
============================================================================ */

static void Atualizar_Labels(void){
    char b[96];

    b[0]='\0';
    num_cat(b,sizeof(b),mostradas);
    s_cat(b,sizeof(b)," / ");
    num_cat(b,sizeof(b),total_linhas);
    s_cat(b,sizeof(b)," linhas");
    Label_Set(LblConta,b);

    b[0]='\0';
    num_cat(b,sizeof(b),total_bytes);
    s_cat(b,sizeof(b)," bytes");
    Label_Set(LblBytes,b);

    b[0]='\0';
    num_cat(b,sizeof(b),total_erros);
    s_cat(b,sizeof(b)," problemas");
    Label_Set(LblErros,b);

    b[0]='\0';
    s_cat(b,sizeof(b),status_msg);
    if(pausado)s_cat(b,sizeof(b),"  [PAUSADO]");
    Label_Set(LblStatus,b);
}

static void Flush_Grafico(void){
    if(my_app_slot<0||!MyApp.MainWindow)return;
    gui_draw_form((TForm*)MyApp.MainWindow);
    gui_render_form((TForm*)MyApp.MainWindow);
    OS_IPC_FlipBuffers(my_app_slot,WIN_W,WIN_H);
}

/* ============================================================================
   [9] TECLADO
============================================================================ */

static bool Handle_Key(char key){
    if(key==0)return false;
    unsigned char k=(unsigned char)key;

    /* Enter no campo aplica o filtro */
    if(k==13||k==10){
        if(MyApp.ActiveFocus==EditFiltro){Aplicar_Filtro();return true;}
        return false;
    }
    /* Esc sai do campo */
    if(k==27){
        if(MyApp.ActiveFocus==EditFiltro){
            MyApp.ActiveFocus=NULL;
            Set_Status("Filtro fechado.");
            return true;
        }
        return false;
    }
    /* no campo, tudo vai para o controlo */
    if(MyApp.ActiveFocus==EditFiltro)return false;

    switch(k){
        case 'c':case 'C':Limpar();return true;
        case 'p':case 'P':Pausar();return true;
        case 'e':case 'E':Exportar();return true;
        case 's':case 'S':Alternar_Scroll();return true;
        case 'f':case 'F':
            MyApp.ActiveFocus=EditFiltro;
            if(EditFiltro&&EditFiltro->KernelHandle)
                g_focused_control=(void*)EditFiltro->KernelHandle;
            Set_Status("Digite o filtro e Enter.");
            return true;
        default:break;
    }
    return false;
}

/* ============================================================================
   [10] IPC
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

static TGUIControl* Botoes[4];
static int n_botoes=0;
static void Reg(TGUIControl* b){if(b&&n_botoes<4)Botoes[n_botoes++]=b;}

static void Buttons_Release(void){
    for(int i=0;i<n_botoes;i++)
        if(Botoes[i]&&Botoes[i]->KernelHandle)
            gui_set_prop((void*)Botoes[i]->KernelHandle,PROP_STATE,0);
}

static bool Dentro(TGUIControl* c,int x,int y){
    return c&&x>=c->Left&&x<c->Left+c->Width&&y>=c->Top&&y<c->Top+c->Height;
}

/* campos de texto e o memo recebem TODO evento, para arrasto e scroll */
static bool Clique_Em_Texto(int rx,int ry){
    return Dentro(EditFiltro,rx,ry)||Dentro(LogMemo,rx,ry);
}

/* ============================================================================
   [11] LAYOUT
============================================================================ */

static void Criar_Layout(void){
    int x=10;
    BtnLimpar   = GUI_CreateButton(&MyApp,x,38,80,26,"LIMPAR",OnLimpar);   x+=86;
    BtnPausar   = GUI_CreateButton(&MyApp,x,38,90,26,"PAUSAR",OnPausar);   x+=96;
    BtnExportar = GUI_CreateButton(&MyApp,x,38,96,26,"EXPORTAR",OnExportar);x+=102;
    BtnScroll   = GUI_CreateButton(&MyApp,x,38,110,26,"SCROLL: ON",OnScroll);

    GUI_CreateLabel(&MyApp,10,76,"Filtro:");
    EditFiltro = GUI_CreateEdit(&MyApp,64,72,300,24,"",NULL);
    GUI_CreateLabel(&MyApp,376,76,"Enter aplica | F foca | C P E S atalhos");

    LogMemo = GUI_CreateMemo(&MyApp,10,104,760,410);
    if(LogMemo&&LogMemo->KernelHandle)
        gui_set_prop((void*)LogMemo->KernelHandle,PROP_COLOR,0xFFFFFF);

    LblConta  = GUI_CreateLabel(&MyApp,10, 522,"0 / 0 linhas");
    LblBytes  = GUI_CreateLabel(&MyApp,180,522,"0 bytes");
    LblErros  = GUI_CreateLabel(&MyApp,320,522,"0 problemas");
    LblStatus = GUI_CreateLabel(&MyApp,10, 546,"Pronto.");

    Reg(BtnLimpar);Reg(BtnPausar);Reg(BtnExportar);Reg(BtnScroll);
}

/* ============================================================================
   [12] MAIN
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
    if(MyApp.MainWindow)gui_set_prop(MyApp.MainWindow,PROP_COLOR,0xC0C0C0);

    Criar_Layout();

    GUI_Memo_AddStr(LogMemo,"Kernel Log Monitor v2.1\n");
    GUI_Memo_AddStr(LogMemo,"Ligado ao buffer de debug (syscall 69).\n");
    GUI_Memo_AddStr(LogMemo,"Filtro: escreve AHCI, FALHA, PROC... e Enter.\n");
    GUI_Memo_AddStr(LogMemo,"! marca linha com problema.\n");
    GUI_Memo_AddStr(LogMemo,"----------------------------------------\n");

    g_focused_control=(void*)LogMemo;
    gui_set_prop(LogMemo,PROP_SET_FOCUS,1);
    MyApp.ActiveFocus=NULL;

    Atualizar_Labels();
    Flush_Grafico();

    while(1){
        if(IPC_WINDOW_LIST[my_app_slot].is_active==0){Fechar_Software();break;}

        bool redraw=false;
        if(primeiro){primeiro=false;redraw=true;}

        bool focado=(IPC_CONTROL->active_focus_slot==my_app_slot);
        if(focado!=ultimo_foco){
            ultimo_foco=focado;
            if(MyApp.MainWindow)((TForm*)MyApp.MainWindow)->ActiveFocus=focado;
            redraw=true;
        }

        /* recepcao: corre mesmo sem foco */
        int n=sys_read_kernel_log(klog_buf,KLOG_CAP-1);
        if(n>0){
            if(n>KLOG_CAP-1)n=KLOG_CAP-1;
            klog_buf[n]='\0';
            Processar(klog_buf,n);
            Atualizar_Labels();
            redraw=true;
        }

        /* teclado */
        if(focado){
            char key=Obter_Tecla();
            if(key!=0){
                if(!Handle_Key(key))GUI_ProcessKeyboard(&MyApp,key);
                redraw=true;
            }
        }

        /* rato */
        if(IPC_WINDOW_LIST[my_app_slot].has_click_event==1){
            IPC_WINDOW_LIST[my_app_slot].has_click_event=0;
            g_quiet=0;g_mouse_solto=false;

            if(focado){
                int rx=IPC_WINDOW_LIST[my_app_slot].local_click_x;
                int ry=IPC_WINDOW_LIST[my_app_slot].local_click_y;
                g_ultimo_x=rx;g_ultimo_y=ry;

                if(Clique_Em_Texto(rx,ry)){
                    g_hold=0;
                    events_process_mouse(rx,ry,1,0);
                    if(GUI_ProcessMouseClick(&MyApp,rx,ry))redraw=true;
                }
                else if(g_hold==0){
                    g_hold=3;
                    for(int i=0;i<n_botoes;i++)
                        if(Dentro(Botoes[i],rx,ry)){
                            gui_set_prop((void*)Botoes[i]->KernelHandle,PROP_STATE,2);
                            break;
                        }
                    events_process_mouse(rx,ry,1,0);
                    if(GUI_ProcessMouseClick(&MyApp,rx,ry))redraw=true;
                }
            }
        }else{
            if(g_quiet<CLICK_QUIET)g_quiet++;
        }

        if(g_hold>0){
            g_hold--;
            if(g_hold==0){Buttons_Release();redraw=true;}
        }

        if(g_quiet>=CLICK_QUIET&&!g_mouse_solto){
            events_process_mouse(g_ultimo_x,g_ultimo_y,0,0);
            GUI_MouseRelease(&MyApp);
            g_mouse_solto=true;
            redraw=true;
        }

        if(redraw)Flush_Grafico();
        sys_sleep(focado?16:32);
    }

    sys_exit();
    return 0;
}
