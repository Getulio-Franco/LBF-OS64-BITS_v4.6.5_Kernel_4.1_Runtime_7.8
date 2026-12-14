/* ============================================================================
   UART LAB v2.3 - LBF-OS64BITS
   Terminal serial nativo Ring 3 - sem libc
   
   ---------------------------------------------------------------------------
   CORRECCOES v2.3
   
   [A] CHAVE A FECHAR A MAIS em Criar_Layout. O patch da faixa de aviso
       foi colado com um '}' extra, o que fechava a funcao ali e deixava
       todo o resto do layout fora de qualquer corpo de funcao.
   
   [B] PROP_FONT_COLOR NAO EXISTE no motor GUI. O enum TGUIProperty so tem
       PROP_COLOR, e o gui_draw_label pinta o texto sempre a preto sem
       desenhar fundo:
           sys_draw_string(x, y, Caption, 0x000000, 1);
       Por isso a faixa de aviso e desenhada A MAO em Flush_Grafico_Janela,
       depois do render dos controlos. O label fica invisivel e serve
       apenas de marcador de posicao. Mesmo padrao que resolveu o relogio
       da taskbar no Explorer.
   
   [C] TEXTO DA FAIXA numa unica chamada. A versao anterior calculava o
       offset da segunda frase como 61*8, fragil se o texto mudasse.
   
   ---------------------------------------------------------------------------
   NOVIDADE v2.2 (mantida)
   
   AVISO DA COM1 PARTILHADA. O kernel escreve o seu log de debug na COM1
   (serial_putchar em 0x3F8). Ao abrir essa porta aqui, os bytes recebidos
   sao o PROPRIO LOG DO KERNEL, nao dados de um dispositivo externo.
     - faixa ambar sob o titulo quando a porta seleccionada e COM1
     - aviso no log ao seleccionar e ao abrir
     - prefixo <-KLOG em vez de <-RX para distinguir a origem
     - contador separado de bytes de kernel
     - sugestao explicita de usar COM2..COM4 para testes externos
   
   ---------------------------------------------------------------------------
   CORRECCOES v2.1 (mantidas)
   
   (1) ARRASTO DE SELECAO: EditCmd e LogMemo recebem TODO evento de mouse,
       sem click_cooldown. Antes o cooldown descartava os movimentos do
       arrasto e a ancora era resetada a cada passo. O GUI_MouseRelease
       so acontece apos CLICK_QUIET frames sem evento nenhum.
   
   (2) LACO DE RX: compara com o pedido DAQUELA chamada, nao com o resto
       recalculado depois de somar o total.
   
   (3) PRESET LINHA VAZIA: envia so o terminador, que e o proposito.
   
   (4) Del so limpa o log quando o foco esta no LogMemo.
   
   (5) ROTEAMENTO POR ESTADO DO COMBO: com a aba aberta, o clique vai SO
       ao GUI_ProcessMouseClick. O segundo caminho (events_process_mouse)
       acionava o botao que estava por baixo da aba.
   
   RECURSOS
   - ComboBoxEx para porta (COM1..4), baud (6 rates), terminador, poll
   - Auto-poll de RX (off / 100ms / 500ms / 1s)
   - Modo TEXTO ou HEX (offset + bytes + ascii)
   - Contadores TX/RX com reset
   - Timestamp relativo e direcao (TX-> / <-RX / <-KLOG)
============================================================================ */

#include "sdk/libgui.h"
#include "../system/graphics.h"
#include "../gui/wm.h"
#include "../system/string.h"
#include "../system/sysutils.h"
#include "../system/liblib.h"
#include "components/TOS_IPC.h"
#include "components/TOSSerial.h"

void gui_draw_form(TForm* form);
void gui_render_form(TForm* form);
extern void  events_process_mouse(int x, int y, int pressed, int button);
/* g_focused_control vem declarado em gui.h, incluido via libgui.h.
   NAO redeclarar aqui: o tipo e TControl*, nao void*. */
extern int64_t sys_gui_get_prop(void* handle, int prop);

/* ============================================================================
   [1] CONFIGURACAO
============================================================================ */

#define APP_TITLE   "UART Lab v2.3"

#define WIN_W       780
#define WIN_H       560

#define RX_BUF      256
#define MSG_LEN     192

#define K_DELETE    127
#define K_ESC       27
#define K_F5        133

#define CLICK_COOLDOWN  8
#define CLICK_QUIET     3

/* Faixas verticais do layout.
   Deslocadas 18px para dar lugar a faixa de aviso da COM1. */
#define FY_AVISO     30
#define FY_CFG_LBL   58
#define FY_CFG       76
#define FY_BTN       108
#define FY_TX_LBL    144
#define FY_TX        162
#define FY_PRESET    194
#define FY_LOG_LBL   228
#define FY_LOG       246
#define FY_STAT1     488
#define FY_STAT2     510
#define FY_HELP      532

/* Geometria da faixa de aviso, desenhada a mao */
#define AVISO_X      8
#define AVISO_Y      28
#define AVISO_W      (WIN_W - 16)
#define AVISO_H      22

/* Porta usada pelo log do kernel: serial_putchar escreve em 0x3F8. */
#define PORTA_DO_KERNEL   1

int my_app_slot = -1;
TGUIEnvironment MyApp;

/* --- Serial --- */
static TOSSerial* serial = NULL;
static int  porta_atual = 1;
static int  baud_atual  = 9600;

/* --- Componentes --- */
static TGUIControl* CbPorta  = NULL;
static TGUIControl* CbBaud   = NULL;
static TGUIControl* CbTerm   = NULL;
static TGUIControl* CbPoll   = NULL;
static TGUIControl* BtnOpen  = NULL;
static TGUIControl* BtnClose = NULL;
static TGUIControl* BtnSend  = NULL;
static TGUIControl* BtnRead  = NULL;
static TGUIControl* BtnClear = NULL;
static TGUIControl* BtnHex   = NULL;
static TGUIControl* BtnReset = NULL;
static TGUIControl* EditCmd  = NULL;
static TGUIControl* LogMemo  = NULL;
static TGUIControl* LblStat1 = NULL;
static TGUIControl* LblStat2 = NULL;
static TGUIControl* LblAviso = NULL;   /* marcador oculto, desenho manual */

/* --- Estado --- */
static bool modo_hex   = false;
static int  poll_modo  = 1;
static int  poll_conta = 0;
static const int POLL_TICKS[4] = { 0, 6, 31, 62 };
static const char* POLL_NOME[4] = { "POLL: OFF", "POLL: 100ms", "POLL: 500ms", "POLL: 1s" };

static uint32_t tx_bytes = 0, rx_bytes = 0;
static uint32_t tick_inicio = 0;
static int  g_tick = 0;

/* Bytes recebidos enquanto na COM1: provavelmente log do kernel */
static uint32_t rx_kernel_bytes = 0;

static char status_msg[MSG_LEN] = "Pronto.";

static void Atualizar_Status(void);
static void Log_Str(const char* s);
static void Atualizar_Aviso(void);

/* Le o estado REAL: algum ComboBoxEx esta com a aba aberta?
   Quando sim, o clique e da aba — nao pode ir para o botao embaixo. */
static bool Algum_Combo_Aberto(void) {
    if (CbPorta && CbPorta->DroppedDown) return true;
    if (CbBaud  && CbBaud->DroppedDown)  return true;
    if (CbTerm  && CbTerm->DroppedDown)  return true;
    if (CbPoll  && CbPoll->DroppedDown)  return true;
    return false;
}

/* ============================================================================
   [2] HELPERS
============================================================================ */

static void s_copy(char* out, size_t n, const char* in) {
    if (!out || n == 0) return;
    if (!in) in = "";
    strncpy(out, in, n - 1);
    out[n - 1] = '\0';
}

static void s_cat(char* out, size_t n, const char* in) {
    if (!out || n == 0 || !in) return;
    size_t used = strlen(out);
    if (used >= n - 1) return;
    strncat(out, in, n - used - 1);
    out[n - 1] = '\0';
}

static void Label_SetText(TGUIControl* lbl, const char* text) {
    if (!lbl || !lbl->KernelHandle || !text) return;
    gui_set_prop((void*)lbl->KernelHandle, PROP_CAPTION, (uintptr_t)text);
}

static const char* edit_text(TGUIControl* e) {
    const char* t = e ? GUI_Edit_GetText(e) : NULL;
    return t ? t : "";
}

static void Set_Status(const char* msg) {
    s_copy(status_msg, sizeof(status_msg), msg);
    Atualizar_Status();
}

static void Hex_Byte(char* out, uint8_t v) {
    static const char hx[] = "0123456789ABCDEF";
    out[0] = hx[(v >> 4) & 0xF];
    out[1] = hx[v & 0xF];
    out[2] = '\0';
}

static void Tempo_Rel(char* out, size_t n) {
    int dec = (g_tick * 16) / 100;
    int seg = dec / 10;
    int fra = dec % 10;
    char num[16];

    out[0] = '\0';
    s_cat(out, n, "[");
    IntToStr(seg, num); s_cat(out, n, num);
    s_cat(out, n, ".");
    IntToStr(fra, num); s_cat(out, n, num);
    s_cat(out, n, "s] ");
}

/* O ponto caiu num campo de texto editavel?
   Esses precisam de TODO evento para o arrasto de selecao funcionar. */
static bool Clique_Em_Texto(int rx, int ry) {
    TGUIControl* alvos[] = { EditCmd, LogMemo };
    for (size_t i = 0; i < sizeof(alvos) / sizeof(alvos[0]); i++) {
        TGUIControl* c = alvos[i];
        if (c && rx >= c->Left && rx < c->Left + c->Width &&
                 ry >= c->Top  && ry < c->Top  + c->Height) return true;
    }
    return false;
}

/* ============================================================================
   [3] LOG
============================================================================ */

static void Log_Str(const char* s) {
    if (!LogMemo || !s) return;
    GUI_Memo_AddStr(LogMemo, s);
}

static void Log_Linha(const char* prefixo, const char* texto) {
    char buf[MSG_LEN];
    Tempo_Rel(buf, sizeof(buf));
    s_cat(buf, sizeof(buf), prefixo);
    s_cat(buf, sizeof(buf), texto);
    s_cat(buf, sizeof(buf), "\n");
    Log_Str(buf);
}

static void Log_Sistema(const char* texto) {
    Log_Linha("-- ", texto);
}

static void Log_Hex(const char* prefixo, const uint8_t* d, int n) {
    for (int off = 0; off < n; off += 16) {
        char linha[128], hx[4], num[16];
        Tempo_Rel(linha, sizeof(linha));
        s_cat(linha, sizeof(linha), prefixo);

        IntToStr(off, num);
        if (off < 16) s_cat(linha, sizeof(linha), "0");
        s_cat(linha, sizeof(linha), num);
        s_cat(linha, sizeof(linha), ": ");

        for (int i = 0; i < 16; i++) {
            if (off + i < n) {
                Hex_Byte(hx, d[off + i]);
                s_cat(linha, sizeof(linha), hx);
                s_cat(linha, sizeof(linha), " ");
            } else {
                s_cat(linha, sizeof(linha), "   ");
            }
        }

        s_cat(linha, sizeof(linha), " |");
        for (int i = 0; i < 16 && off + i < n; i++) {
            char c = (char)d[off + i];
            char ch[2];
            ch[0] = (c >= 0x20 && c <= 0x7E) ? c : '.';
            ch[1] = '\0';
            s_cat(linha, sizeof(linha), ch);
        }
        s_cat(linha, sizeof(linha), "|\n");
        Log_Str(linha);
    }
}

static void Limpar_Log(void) {
    if (LogMemo) GUI_Memo_Clear(LogMemo);
    Log_Sistema("Log limpo.");
}

/* ============================================================================
   [4] AVISO DA COM1
   
   O kernel escreve o debug na COM1. Receber nessa porta traz o proprio
   log, nao dados externos. O aviso fica visivel mesmo com a porta
   fechada, para o utilizador saber ANTES de abrir.
============================================================================ */

static bool Porta_Eh_Do_Kernel(void) {
    return (porta_atual == PORTA_DO_KERNEL);
}

/* [FIX v2.3] A faixa e desenhada em Flush_Grafico_Janela. Este label
   fica sempre oculto: o motor nao pinta fundo nem cor de texto nele. */
static void Atualizar_Aviso(void) {
    if (LblAviso && LblAviso->KernelHandle)
        gui_set_prop((void*)LblAviso->KernelHandle, PROP_VISIBLE, 0);
}

/* Desenhada a mao porque o gui_draw_label pinta o texto sempre a preto
   e nao desenha fundo. Fica entre o titulo e a linha de configuracao. */
static void Desenhar_Aviso_Com1(void) {
    if (!Porta_Eh_Do_Kernel()) return;

    int x = AVISO_X, y = AVISO_Y, w = AVISO_W, h = AVISO_H;

    /* fundo ambar */
    sys_draw_rect(x, y, w, h, 0xFFF4D0);

    /* moldura: clara em cima/esquerda, escura em baixo/direita */
    sys_draw_rect(x, y, w, 1, 0xFFFFFF);
    sys_draw_rect(x, y, 1, h, 0xFFFFFF);
    sys_draw_rect(x, y + h - 1, w, 1, 0xC0A050);
    sys_draw_rect(x + w - 1, y, 1, h, 0xC0A050);

    /* marca de atencao: quadrado com ponto de exclamacao */
    sys_draw_rect(x + 6,  y + 5,  12, 12, 0xE0A020);
    sys_draw_rect(x + 11, y + 7,  2,  5,  0x402800);
    sys_draw_rect(x + 11, y + 13, 2,  2,  0x402800);

    /* [FIX v2.3] texto numa unica chamada: 68 chars x 8 = 544 px,
       mais 24 de margem = 568, cabe nos 764 da faixa com folga. */
    sys_draw_string(x + 24, y + 7,
        "COM1 e a porta do log do kernel. Use COM2..COM4 para testes externos.",
        0x6A4000, 1);
}

/* ============================================================================
   [5] PORTA SERIAL
============================================================================ */

static const int BAUDS[6] = { 9600, 19200, 38400, 57600, 115200, 230400 };

static bool Porta_Aberta(void) {
    return serial && serial->Active;
}

static void Recriar_Serial(void) {
    if (serial) {
        if (serial->Active) OS_Serial_Close(serial);
    }
    serial = OS_CreateSerial(porta_atual, baud_atual);
}

static void Abrir_Porta(void) {
    if (Porta_Aberta()) { Set_Status("Porta ja esta aberta."); return; }

    if (!serial) Recriar_Serial();
    if (!serial) { Log_Sistema("ERRO: falha ao criar objeto serial."); return; }

    if (OS_Serial_Open(serial)) {
        char msg[MSG_LEN], num[16];
        msg[0] = '\0';
        s_cat(msg, sizeof(msg), "COM");
        IntToStr(porta_atual, num); s_cat(msg, sizeof(msg), num);
        s_cat(msg, sizeof(msg), " aberta a ");
        IntToStr(baud_atual, num); s_cat(msg, sizeof(msg), num);
        s_cat(msg, sizeof(msg), " bps 8N1.");
        Log_Sistema(msg);

        if (Porta_Eh_Do_Kernel()) {
            Log_Sistema("AVISO: esta e a COM1 do log do kernel (0x3F8).");
            Log_Sistema("Os bytes recebidos sao o debug do proprio sistema.");
            Log_Sistema("Para um dispositivo externo use COM2, COM3 ou COM4.");
        }

        Set_Status(Porta_Eh_Do_Kernel()
                   ? "Porta aberta (log do kernel)."
                   : "Porta aberta.");
        tick_inicio = g_tick;
    } else {
        char msg[MSG_LEN], num[16];
        msg[0] = '\0';
        s_cat(msg, sizeof(msg), "ERRO ao abrir COM");
        IntToStr(porta_atual, num); s_cat(msg, sizeof(msg), num);
        s_cat(msg, sizeof(msg), ".");
        Log_Sistema(msg);
        Set_Status("Falha ao abrir a porta.");
    }
    Atualizar_Aviso();
    Atualizar_Status();
}

static void Fechar_Porta(void) {
    if (!Porta_Aberta()) { Set_Status("Porta ja esta fechada."); return; }

    OS_Serial_Close(serial);

    char msg[MSG_LEN], num[16];
    msg[0] = '\0';
    s_cat(msg, sizeof(msg), "COM");
    IntToStr(porta_atual, num); s_cat(msg, sizeof(msg), num);
    s_cat(msg, sizeof(msg), " fechada.");
    Log_Sistema(msg);
    Set_Status("Porta fechada.");
    Atualizar_Status();
}

static void Aplicar_Baud(void) {
    if (!CbBaud) return;

    int idx = GUI_ComboBoxEx_GetIndex(CbBaud);
    if (idx < 0 || idx >= 6) idx = 0;

    int novo = BAUDS[idx];
    if (novo == baud_atual) return;

    baud_atual = novo;

    char msg[MSG_LEN], num[16];
    msg[0] = '\0';
    s_cat(msg, sizeof(msg), "Baud alterado para ");
    IntToStr(baud_atual, num); s_cat(msg, sizeof(msg), num);
    s_cat(msg, sizeof(msg), " bps.");
    Log_Sistema(msg);

    if (serial) {
        OS_Serial_SetBaud(serial, baud_atual);
        if (serial->Active) Log_Sistema("Porta reiniciada com o novo baud.");
    }

    /* Na COM1 o baud do kernel e fixo: mudar aqui pode corromper o log */
    if (Porta_Eh_Do_Kernel() && Porta_Aberta())
        Log_Sistema("Nota: o kernel usa baud fixo na COM1; o log pode sair ilegivel.");

    Set_Status(msg);
    Atualizar_Status();
}

static void Aplicar_Porta(void) {
    if (!CbPorta) return;

    int idx = GUI_ComboBoxEx_GetIndex(CbPorta);
    if (idx < 0 || idx >= 4) idx = 0;

    int nova = idx + 1;
    if (nova == porta_atual) return;

    bool estava_aberta = Porta_Aberta();
    if (estava_aberta) Fechar_Porta();

    porta_atual = nova;
    Recriar_Serial();

    char msg[MSG_LEN], num[16];
    msg[0] = '\0';
    s_cat(msg, sizeof(msg), "Porta selecionada: COM");
    IntToStr(porta_atual, num); s_cat(msg, sizeof(msg), num);
    Log_Sistema(msg);

    if (Porta_Eh_Do_Kernel())
        Log_Sistema("COM1 e partilhada com o log do kernel.");
    else
        Log_Sistema("Porta livre para dispositivo externo.");

    if (estava_aberta) Abrir_Porta();

    Set_Status(msg);
    Atualizar_Aviso();
    Atualizar_Status();
}

/* ============================================================================
   [6] TX / RX
============================================================================ */

/* Terminador: 0=nenhum 1=CR 2=LF 3=CRLF
   Aceita texto vazio: envia so o terminador (preset linha vazia). */
static void Enviar_Texto(void) {
    if (!Porta_Aberta()) { Set_Status("Abra a porta antes de transmitir."); return; }

    char cmd[MSG_LEN];
    s_copy(cmd, sizeof(cmd), edit_text(EditCmd));

    int term = CbTerm ? GUI_ComboBoxEx_GetIndex(CbTerm) : 3;
    if (term < 0 || term > 3) term = 3;

    size_t len = strlen(cmd);

    if (len == 0 && term == 0) { Set_Status("Digite algo para enviar."); return; }

    if (term == 1 && len < sizeof(cmd) - 1) {
        cmd[len] = '\r'; cmd[len+1] = '\0';
    }
    else if (term == 2 && len < sizeof(cmd) - 1) {
        cmd[len] = '\n'; cmd[len+1] = '\0';
    }
    else if (term == 3 && len < sizeof(cmd) - 2) {
        cmd[len] = '\r'; cmd[len+1] = '\n'; cmd[len+2] = '\0';
    }

    int n = OS_Serial_Write(serial, cmd);

    if (n > 0) {
        tx_bytes += (uint32_t)n;

        if (modo_hex) {
            Log_Hex("TX-> ", (const uint8_t*)cmd, n);
        } else {
            char visivel[MSG_LEN];
            s_copy(visivel, sizeof(visivel), edit_text(EditCmd));
            if (term == 1) s_cat(visivel, sizeof(visivel), "\\r");
            else if (term == 2) s_cat(visivel, sizeof(visivel), "\\n");
            else if (term == 3) s_cat(visivel, sizeof(visivel), "\\r\\n");
            Log_Linha("TX-> ", visivel);
        }

        char st[64], num[16];
        st[0] = '\0';
        IntToStr(n, num);
        s_cat(st, sizeof(st), num);
        s_cat(st, sizeof(st), " bytes enviados.");
        Set_Status(st);
    } else {
        Log_Sistema("ERRO: falha na transmissao.");
        Set_Status("Falha ao transmitir.");
    }

    Atualizar_Status();
}

static int Ler_RX(bool avisar_vazio) {
    if (!Porta_Aberta()) {
        if (avisar_vazio) Set_Status("Porta inativa.");
        return 0;
    }

    uint8_t buf[RX_BUF];
    int total = 0;

    /* Compara com o pedido DAQUELA chamada, nao com o resto recalculado
       depois de somar. */
    while (total < RX_BUF) {
        int pedido = RX_BUF - total;
        int n = OS_Serial_Read(serial, buf + total, pedido);
        if (n <= 0) break;
        if (n > pedido) n = pedido;      /* clamp defensivo */
        total += n;
        if (n < pedido) break;           /* buffer esvaziou */
    }

    if (total == 0) {
        if (avisar_vazio) Set_Status("Buffer RX vazio.");
        return 0;
    }

    rx_bytes += (uint32_t)total;

    /* Na COM1 estes bytes sao quase certamente log do kernel */
    bool eh_klog = Porta_Eh_Do_Kernel();
    if (eh_klog) rx_kernel_bytes += (uint32_t)total;

    const char* prefixo = eh_klog ? "<-KLOG " : "<-RX ";

    if (modo_hex) {
        Log_Hex(prefixo, buf, total);
    } else {
        char linha[MSG_LEN];
        Tempo_Rel(linha, sizeof(linha));
        s_cat(linha, sizeof(linha), prefixo);

        for (int i = 0; i < total; i++) {
            char c = (char)buf[i];
            if (c == '\r') s_cat(linha, sizeof(linha), "\\r");
            else if (c == '\n') s_cat(linha, sizeof(linha), "\\n");
            else if (c == '\t') s_cat(linha, sizeof(linha), "\\t");
            else if ((unsigned char)c >= 0x20) {
                char ch[2] = { c, '\0' };
                s_cat(linha, sizeof(linha), ch);
            } else {
                char hx[4], esc[8];
                Hex_Byte(hx, buf[i]);
                esc[0] = '\\'; esc[1] = 'x';
                esc[2] = hx[0]; esc[3] = hx[1]; esc[4] = '\0';
                s_cat(linha, sizeof(linha), esc);
            }
        }
        s_cat(linha, sizeof(linha), "\n");
        Log_Str(linha);
    }

    char st[80], num[16];
    st[0] = '\0';
    IntToStr(total, num);
    s_cat(st, sizeof(st), num);
    s_cat(st, sizeof(st), eh_klog ? " bytes do log do kernel."
                                  : " bytes recebidos.");
    Set_Status(st);

    Atualizar_Status();
    return total;
}

/* ============================================================================
   [7] STATUS
============================================================================ */

static void Atualizar_Status(void) {
    char buf[MSG_LEN], num[16];

    buf[0] = '\0';
    s_cat(buf, sizeof(buf), Porta_Aberta() ? "ABERTA " : "FECHADA ");
    s_cat(buf, sizeof(buf), " COM");
    IntToStr(porta_atual, num); s_cat(buf, sizeof(buf), num);
    s_cat(buf, sizeof(buf), "  ");
    IntToStr(baud_atual, num); s_cat(buf, sizeof(buf), num);
    s_cat(buf, sizeof(buf), " bps 8N1  ");
    s_cat(buf, sizeof(buf), modo_hex ? "HEX" : "TEXTO");
    if (Porta_Eh_Do_Kernel()) s_cat(buf, sizeof(buf), "  [LOG DO KERNEL]");
    Label_SetText(LblStat1, buf);

    buf[0] = '\0';
    s_cat(buf, sizeof(buf), "TX ");
    IntToStr((int)tx_bytes, num); s_cat(buf, sizeof(buf), num);
    s_cat(buf, sizeof(buf), " B  RX ");
    IntToStr((int)rx_bytes, num); s_cat(buf, sizeof(buf), num);
    s_cat(buf, sizeof(buf), " B");
    if (rx_kernel_bytes > 0) {
        s_cat(buf, sizeof(buf), " (klog ");
        IntToStr((int)rx_kernel_bytes, num); s_cat(buf, sizeof(buf), num);
        s_cat(buf, sizeof(buf), " B)");
    }
    s_cat(buf, sizeof(buf), "   ");
    s_cat(buf, sizeof(buf), status_msg);
    Label_SetText(LblStat2, buf);
}

/* ============================================================================
   [8] CALLBACKS
============================================================================ */

static void OnOpen(void* s)  { (void)s; Abrir_Porta(); }
static void OnClose(void* s) { (void)s; Fechar_Porta(); }
static void OnSend(void* s)  { (void)s; Enviar_Texto(); }
static void OnRead(void* s)  { (void)s; Ler_RX(true); }
static void OnClear(void* s) { (void)s; Limpar_Log(); }

static void OnHex(void* s) {
    (void)s;
    modo_hex = !modo_hex;
    Log_Sistema(modo_hex ? "Modo HEX ativado." : "Modo TEXTO ativado.");
    if (BtnHex && BtnHex->KernelHandle)
        gui_set_prop((void*)BtnHex->KernelHandle, PROP_CAPTION,
                     (uintptr_t)(modo_hex ? "MODO: HEX" : "MODO: TEXTO"));
    Atualizar_Status();
}

static void OnReset(void* s) {
    (void)s;
    tx_bytes = 0; rx_bytes = 0; rx_kernel_bytes = 0;
    Log_Sistema("Contadores zerados.");
    Atualizar_Status();
}

static void OnComboChange(void* sender) {
    TGUIControl* c = (TGUIControl*)sender;
    if (!c) return;
    if (c == CbBaud)       Aplicar_Baud();
    else if (c == CbPorta) Aplicar_Porta();
}

static void OnPollChange(void* sender) {
    (void)sender;
    if (!CbPoll) return;
    int idx = GUI_ComboBoxEx_GetIndex(CbPoll);
    if (idx < 0 || idx > 3) idx = 0;
    poll_modo = idx;
    poll_conta = 0;
    Log_Sistema(POLL_NOME[poll_modo]);
    Set_Status(POLL_NOME[poll_modo]);
}

static void Enviar_Preset(const char* txt) {
    GUI_Edit_SetText(EditCmd, txt);
    Enviar_Texto();
}
static void OnP1(void* s) { (void)s; Enviar_Preset("AT"); }
static void OnP2(void* s) { (void)s; Enviar_Preset("AT+GMR"); }
static void OnP3(void* s) { (void)s; Enviar_Preset("teste"); }
static void OnP4(void* s) { (void)s; Enviar_Preset(""); }

/* ============================================================================
   [9] TECLADO
============================================================================ */

static bool Handle_Key(char key) {
    if (key == 0) return false;
    unsigned char k = (unsigned char)key;

    if (k == K_F5) {
        if (Porta_Aberta()) Fechar_Porta(); else Abrir_Porta();
        return true;
    }

    /* Del so limpa o log com foco no LogMemo */
    if (k == K_DELETE && MyApp.ActiveFocus == LogMemo) {
        Limpar_Log();
        return true;
    }

    if ((k == 13 || k == 10) && MyApp.ActiveFocus == EditCmd) {
        Enviar_Texto();
        return true;
    }

    return false;
}

/* ============================================================================
   [10] IPC / JANELA
============================================================================ */

typedef struct {
    uint8_t dummy[sizeof(IPC_WINDOW_LIST[0])];
    volatile uint8_t fila_teclado_virtual;
    volatile uint8_t tem_evento_teclado;
} __attribute__((packed)) AppWindowInfoExtended;

static char Obter_Tecla_Entrada(void) {
    if (my_app_slot < 0) return 0;
    AppWindowInfoExtended* ext = (AppWindowInfoExtended*)&IPC_WINDOW_LIST[my_app_slot];
    if (ext->tem_evento_teclado == 1) {
        char key = (char)ext->fila_teclado_virtual;
        ext->tem_evento_teclado = 0;
        return key;
    }
    return get_key();
}

static void Flush_Grafico_Janela(void) {
    if (my_app_slot < 0 || !MyApp.MainWindow) return;
    gui_draw_form((TForm*)MyApp.MainWindow);
    gui_render_form((TForm*)MyApp.MainWindow);

    /* Por cima dos controlos: o motor nao pinta fundo de label.
       Mesmo padrao do relogio da taskbar no Explorer. */
    Desenhar_Aviso_Com1();

    OS_IPC_FlipBuffers(my_app_slot, WIN_W, WIN_H);
}

static void Tratar_Fechamento_Software(void) {
    if (my_app_slot < 0) return;

    if (serial && serial->Active) OS_Serial_Close(serial);

    if (MyApp.MainWindow) gui_set_prop(MyApp.MainWindow, PROP_VISIBLE, 0);
    uint32_t* b0 = (uint32_t*)(uintptr_t)IPC_WINDOW_LIST[my_app_slot].buffer_ptr_0;
    uint32_t* b1 = (uint32_t*)(uintptr_t)IPC_WINDOW_LIST[my_app_slot].buffer_ptr_1;
    if (b0) memset(b0, 0, WIN_W * WIN_H * 4);
    if (b1) memset(b1, 0, WIN_W * WIN_H * 4);
    IPC_WINDOW_LIST[my_app_slot].is_active = 0;
    sys_sleep(50);
}

static TGUIControl* Botoes[16];
static int n_botoes = 0;

static void Reg(TGUIControl* b) { if (b && n_botoes < 16) Botoes[n_botoes++] = b; }

static void Buttons_Release(void) {
    for (int i = 0; i < n_botoes; i++)
        if (Botoes[i] && Botoes[i]->KernelHandle)
            gui_set_prop((void*)Botoes[i]->KernelHandle, PROP_STATE, 0);
}

static void Button_Press(TGUIControl* b) {
    if (b && b->KernelHandle)
        gui_set_prop((void*)b->KernelHandle, PROP_STATE, 2);
}

/* ============================================================================
   [11] LAYOUT
   
   [FIX v2.3] A chave extra que fechava a funcao aqui foi removida.
============================================================================ */

static void Criar_Layout(void) {
    /* --- Faixa de aviso da COM1 ---
       Label oculto: serve so de marcador. O desenho real esta em
       Desenhar_Aviso_Com1(), chamado depois do render dos controlos. */
    LblAviso = GUI_CreateLabel(&MyApp, 10, FY_AVISO, "");
    if (LblAviso && LblAviso->KernelHandle)
        gui_set_prop((void*)LblAviso->KernelHandle, PROP_VISIBLE, 0);

    /* --- Configuracao: 4 combos --- */
    GUI_CreateLabel(&MyApp, 10, FY_CFG_LBL, "Porta:");
    CbPorta = GUI_CreateComboBoxEx(&MyApp, 56, FY_CFG, 80, 22, OnComboChange);
    GUI_ComboBoxEx_AddItem(CbPorta, "COM1");
    GUI_ComboBoxEx_AddItem(CbPorta, "COM2");
    GUI_ComboBoxEx_AddItem(CbPorta, "COM3");
    GUI_ComboBoxEx_AddItem(CbPorta, "COM4");
    GUI_ComboBoxEx_SetIndex(CbPorta, 0);

    GUI_CreateLabel(&MyApp, 148, FY_CFG_LBL, "Baud:");
    CbBaud = GUI_CreateComboBoxEx(&MyApp, 190, FY_CFG, 100, 22, OnComboChange);
    GUI_ComboBoxEx_AddItem(CbBaud, "9600");
    GUI_ComboBoxEx_AddItem(CbBaud, "19200");
    GUI_ComboBoxEx_AddItem(CbBaud, "38400");
    GUI_ComboBoxEx_AddItem(CbBaud, "57600");
    GUI_ComboBoxEx_AddItem(CbBaud, "115200");
    GUI_ComboBoxEx_AddItem(CbBaud, "230400");
    GUI_ComboBoxEx_SetIndex(CbBaud, 0);

    GUI_CreateLabel(&MyApp, 302, FY_CFG_LBL, "Fim de linha:");
    CbTerm = GUI_CreateComboBoxEx(&MyApp, 400, FY_CFG, 90, 22, OnComboChange);
    GUI_ComboBoxEx_AddItem(CbTerm, "nenhum");
    GUI_ComboBoxEx_AddItem(CbTerm, "CR");
    GUI_ComboBoxEx_AddItem(CbTerm, "LF");
    GUI_ComboBoxEx_AddItem(CbTerm, "CRLF");
    GUI_ComboBoxEx_SetIndex(CbTerm, 3);

    GUI_CreateLabel(&MyApp, 502, FY_CFG_LBL, "Leitura automatica:");
    CbPoll = GUI_CreateComboBoxEx(&MyApp, 640, FY_CFG, 130, 22, OnPollChange);
    GUI_ComboBoxEx_AddItem(CbPoll, "OFF");
    GUI_ComboBoxEx_AddItem(CbPoll, "100 ms");
    GUI_ComboBoxEx_AddItem(CbPoll, "500 ms");
    GUI_ComboBoxEx_AddItem(CbPoll, "1 s");
    GUI_ComboBoxEx_SetIndex(CbPoll, 1);

    /* --- Botoes de acao --- */
    BtnOpen  = GUI_CreateButton(&MyApp, 10,  FY_BTN, 100, 26, "ABRIR",       OnOpen);
    BtnClose = GUI_CreateButton(&MyApp, 116, FY_BTN, 100, 26, "FECHAR",      OnClose);
    BtnRead  = GUI_CreateButton(&MyApp, 222, FY_BTN, 110, 26, "LER RX",      OnRead);
    BtnHex   = GUI_CreateButton(&MyApp, 338, FY_BTN, 130, 26, "MODO: TEXTO", OnHex);
    BtnReset = GUI_CreateButton(&MyApp, 474, FY_BTN, 130, 26, "ZERAR CONT",  OnReset);
    BtnClear = GUI_CreateButton(&MyApp, 610, FY_BTN, 160, 26, "LIMPAR LOG",  OnClear);

    /* --- Envio --- */
    GUI_CreateLabel(&MyApp, 10, FY_TX_LBL, "Texto para envio (Enter transmite):");
    EditCmd = GUI_CreateEdit(&MyApp, 10, FY_TX, 640, 25, "AT", NULL);
    BtnSend = GUI_CreateButton(&MyApp, 658, FY_TX, 112, 25, "ENVIAR", OnSend);

    /* --- Presets --- */
    TGUIControl* p1 = GUI_CreateButton(&MyApp, 10,  FY_PRESET, 80,  24, "AT",          OnP1);
    TGUIControl* p2 = GUI_CreateButton(&MyApp, 96,  FY_PRESET, 110, 24, "AT+GMR",      OnP2);
    TGUIControl* p3 = GUI_CreateButton(&MyApp, 212, FY_PRESET, 100, 24, "teste",       OnP3);
    TGUIControl* p4 = GUI_CreateButton(&MyApp, 318, FY_PRESET, 130, 24, "linha vazia", OnP4);

    GUI_CreateLabel(&MyApp, 460, FY_PRESET + 4, "Presets: clique envia direto");

    /* --- Log --- */
    GUI_CreateLabel(&MyApp, 10, FY_LOG_LBL,
        "Terminal (TX e RX) - arraste para selecionar, Ctrl C copia:");
    LogMemo = GUI_CreateMemo(&MyApp, 10, FY_LOG, 760, 232);
    if (LogMemo && LogMemo->KernelHandle)
        gui_set_prop((void*)LogMemo->KernelHandle, PROP_COLOR, 0xFFFFFF);

    /* --- Status --- */
    LblStat1 = GUI_CreateLabel(&MyApp, 10, FY_STAT1,
        "FECHADA  COM1  9600 bps 8N1  TEXTO  [LOG DO KERNEL]");
    LblStat2 = GUI_CreateLabel(&MyApp, 10, FY_STAT2, "TX 0 B  RX 0 B   Pronto.");

    GUI_CreateLabel(&MyApp, 10, FY_HELP,
        "F5 abre/fecha | Enter envia | Del no log limpa | Poll le RX sozinho");

    Reg(BtnOpen); Reg(BtnClose); Reg(BtnRead); Reg(BtnHex);
    Reg(BtnReset); Reg(BtnClear); Reg(BtnSend);
    Reg(p1); Reg(p2); Reg(p3); Reg(p4);
}

/* ============================================================================
   [12] MAIN
============================================================================ */

int main(int argc, char* argv[]) {
    (void)argc; (void)argv;

    static int mouse_hold_timer = 0;
    static int click_cooldown = 0, click_quiet = CLICK_QUIET, mouse_down = 0;
    static int ultimo_x = 0, ultimo_y = 0;
    static bool combo_consumiu = false;
    bool primeiro_desenho = true;
    bool ultimo_estado_foco = false;

    graphics_init_app(WIN_W, WIN_H);
    wm_init();

    my_app_slot = OS_IPC_RegisterApp(APP_TITLE, WIN_W, WIN_H);
    if (my_app_slot == -1) return -1;

    graphics_set_slot(my_app_slot);
    GUI_InitApplication(&MyApp, my_app_slot, APP_TITLE, WIN_W, WIN_H);

    if (MyApp.MainWindow)
        gui_set_prop(MyApp.MainWindow, PROP_COLOR, 0xC0C0C0);

    Criar_Layout();

    serial = OS_CreateSerial(porta_atual, baud_atual);

    Log_Sistema("UART Lab v2.3 iniciado.");
    Log_Sistema("Escolha porta e baud, clique ABRIR, depois envie.");
    Log_Sistema("Arraste no log para selecionar; Ctrl C copia pro clipboard.");
    Log_Sistema("NOTA: COM1 e usada pelo log do kernel. Para um dispositivo");
    Log_Sistema("externo (modem, MCU, outro PC) escolha COM2, COM3 ou COM4.");

    if (EditCmd && EditCmd->KernelHandle) {
        MyApp.ActiveFocus = EditCmd;
        g_focused_control = (void*)EditCmd->KernelHandle;
        gui_set_prop((void*)EditCmd->KernelHandle, PROP_SET_FOCUS, 1);
    }

    Atualizar_Aviso();
    Atualizar_Status();
    Flush_Grafico_Janela();

    while (1) {
        g_tick++;

        if (IPC_WINDOW_LIST[my_app_slot].is_active == 0) {
            Tratar_Fechamento_Software();
            break;
        }

        bool redraw = false;
        if (primeiro_desenho) { primeiro_desenho = false; redraw = true; }

        bool focado = (IPC_CONTROL->active_focus_slot == my_app_slot);
        if (focado != ultimo_estado_foco) {
            ultimo_estado_foco = focado;
            if (MyApp.MainWindow)
                ((TForm*)MyApp.MainWindow)->ActiveFocus = focado;
            redraw = true;
        }

        /* --- AUTO-POLL do RX: roda mesmo sem foco --- */
        if (POLL_TICKS[poll_modo] > 0 && Porta_Aberta()) {
            poll_conta++;
            if (poll_conta >= POLL_TICKS[poll_modo]) {
                poll_conta = 0;
                if (Ler_RX(false) > 0) redraw = true;
            }
        }

        /* --- TECLADO --- */
        if (focado) {
            char key = Obter_Tecla_Entrada();
            if (key != 0) {
                if (!Handle_Key(key)) GUI_ProcessKeyboard(&MyApp, key);
                redraw = true;
            }
        }

        /* ================================================================
           MOUSE — decisao por ESTADO REAL do combo:
           A) Algum combo ABERTO -> overlay topmost. So GUI_ProcessMouseClick.
              SEM events_process_mouse, SEM feedback de botao — era esse
              segundo caminho que acionava o botao embaixo da aba.
           B) Nenhum aberto + campo de texto -> todo evento (arrasto).
           C) Nenhum aberto + botao/combo fechado -> debounce normal.
           ================================================================ */
        if (click_cooldown > 0) click_cooldown--;

        if (IPC_WINDOW_LIST[my_app_slot].has_click_event == 1) {
            IPC_WINDOW_LIST[my_app_slot].has_click_event = 0;
            click_quiet = 0;

            if (focado) {
                int rx = IPC_WINDOW_LIST[my_app_slot].local_click_x;
                int ry = IPC_WINDOW_LIST[my_app_slot].local_click_y;
                ultimo_x = rx; ultimo_y = ry;

                /* --- A: combo aberto consome o clique --- */
                if (Algum_Combo_Aberto()) {
                    if (click_cooldown == 0) {
                        click_cooldown   = CLICK_COOLDOWN;
                        combo_consumiu   = true;
                        mouse_down       = 1;
                        mouse_hold_timer = 0;
                        if (GUI_ProcessMouseClick(&MyApp, rx, ry)) redraw = true;
                    }
                    /* durante o cooldown ignora o repeat: a aba continua dona */
                }
                /* --- B: campo de texto, arrasto --- */
                else if (Clique_Em_Texto(rx, ry)) {
                    combo_consumiu   = false;
                    mouse_down       = 1;
                    mouse_hold_timer = 0;
                    events_process_mouse(rx, ry, 1, 0);
                    if (GUI_ProcessMouseClick(&MyApp, rx, ry)) redraw = true;
                }
                /* --- C: botao ou combo fechado, debounce --- */
                else if (click_cooldown == 0) {
                    click_cooldown   = CLICK_COOLDOWN;
                    combo_consumiu   = false;
                    mouse_hold_timer = 3;
                    mouse_down       = 1;

                    for (int i = 0; i < n_botoes; i++) {
                        TGUIControl* b = Botoes[i];
                        if (b && rx >= b->Left && rx < b->Left + b->Width &&
                                 ry >= b->Top  && ry < b->Top  + b->Height) {
                            Button_Press(b);
                            break;
                        }
                    }

                    events_process_mouse(rx, ry, 1, 0);
                    if (GUI_ProcessMouseClick(&MyApp, rx, ry)) redraw = true;
                }
            }
        } else {
            if (click_quiet < CLICK_QUIET) click_quiet++;
        }

        if (mouse_hold_timer > 0) {
            mouse_hold_timer--;
            if (mouse_hold_timer == 0) { Buttons_Release(); redraw = true; }
        }

        /* Release real: alguns frames SEM evento nenhum */
        if (click_quiet >= CLICK_QUIET && mouse_down) {
            if (!combo_consumiu)
                events_process_mouse(ultimo_x, ultimo_y, 0, 0);
            GUI_MouseRelease(&MyApp);
            mouse_down = 0;
            combo_consumiu = false;
            redraw = true;
        }

        if (redraw) Flush_Grafico_Janela();
        sys_sleep(focado ? 16 : 32);
    }

    sys_exit();
    return 0;
}
