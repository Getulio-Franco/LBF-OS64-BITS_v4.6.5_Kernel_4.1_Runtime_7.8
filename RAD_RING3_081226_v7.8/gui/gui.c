/* ============================================================================
   GUI.C — MOTOR DE COMPONENTES VISUAIS  (v4.2)
   LBF-OS64  |  Ring 3
   
   ORGANIZACAO
   
     [1]  Includes e estado global
     [2]  Helpers de geometria e bordas
     [3]  Gestao de arvore de controlos
     [4]  Gestao de janela: estado, geometria, botoes      <- NOVO v4.2
     [5]  Barra de titulo e estilos de form
     [6]  Construtores
     [7]  Desenho: componentes basicos
     [8]  Desenho: texto (label, edit, memo)
     [9]  Desenho: listas (listview, stringgrid)
     [10] Desenho: combos
     [11] Desenho: imagens e web
     [12] Desenho: scrollbar
     [13] Fila de eventos
     [14] Propriedades: set
     [15] Propriedades: get
     [16] Ponte de strings e render
   
   ---------------------------------------------------------------------------
   NOTA SOBRE MAXIMIZAR
   
   Os apps desenham num buffer de tamanho FIXO (WIN_W x WIN_H registado no
   IPC). Por isso maximizar NAO altera Width/Height do form: altera o estado
   e a posicao, e cabe ao compositor do Explorer escalar o blit e mapear os
   cliques inversamente. Assim nenhum app precisa de saber que foi maximizado.
   ============================================================================ */

#include "gui.h"
#include "system/graphics.h"
#include "system/string.h"
#include "system/malloc.h"
#include "../system/lv_icons.h"

/* ============================================================================
   [1] ESTADO GLOBAL
============================================================================ */

#define MAX_GUI_WINDOWS 32

TForm* window_stack[MAX_GUI_WINDOWS];
int    window_count = 0;

static uint64_t gui_event_queue[32];
static int ev_head = 0;
static int ev_tail = 0;

TControl* g_focused_control = NULL;

/* ============================================================================
   [2] HELPERS DE GEOMETRIA E BORDAS
============================================================================ */

void gui_get_abs_pos(TControl* ctrl, int* x, int* y) {
    if (!ctrl) return;
    *x = ctrl->Left;
    *y = ctrl->Top;
    TWinControl* parent = ctrl->Parent;
    while (parent) {
        *x += parent->Control.Left;
        *y += parent->Control.Top;
        parent = parent->Control.Parent;
    }
}

/* Borda "para dentro": escuro em cima/esquerda, claro em baixo/direita */
void draw_sunken_border(int x, int y, int w, int h) {
    sys_draw_rect(x, y, w, 1, 0x808080);
    sys_draw_rect(x, y, 1, h, 0x808080);
    sys_draw_rect(x, y + h - 1, w, 1, 0xFFFFFF);
    sys_draw_rect(x + w - 1, y, 1, h, 0xFFFFFF);
}

/* Borda "para fora": claro em cima/esquerda, escuro em baixo/direita */
void gui_draw_raised_border(int x, int y, int w, int h) {
    sys_draw_rect(x, y, w, 1, 0xFFFFFF);
    sys_draw_rect(x, y, 1, h, 0xFFFFFF);
    sys_draw_rect(x, y + h - 1, w, 1, 0x404040);
    sys_draw_rect(x + w - 1, y, 1, h, 0x404040);
}

void draw_selection_handles(int x, int y, int w, int h) {
    int s = 4;
    uint32_t c = 0x000000;
    sys_draw_rect(x - s/2,     y - s/2,     s, s, c);
    sys_draw_rect(x + w - s/2, y - s/2,     s, s, c);
    sys_draw_rect(x - s/2,     y + h - s/2, s, s, c);
    sys_draw_rect(x + w - s/2, y + h - s/2, s, s, c);
    sys_draw_rect(x + w/2 - s/2, y - s/2,     s, s, c);
    sys_draw_rect(x + w/2 - s/2, y + h - s/2, s, s, c);
    sys_draw_rect(x - s/2,       y + h/2 - s/2, s, s, c);
    sys_draw_rect(x + w - s/2,   y + h/2 - s/2, s, s, c);
}

void gui_render_control(TControl* ctrl) {
    if (!ctrl || !ctrl->Visible) return;
    if (ctrl->OnPaint) ctrl->OnPaint(ctrl);
    if (ctrl->IsSelected)
        draw_selection_handles(ctrl->Left, ctrl->Top, ctrl->Width, ctrl->Height);
}

/* ============================================================================
   [3] ARVORE DE CONTROLOS
============================================================================ */

void gui_add_to_parent(TWinControl* parent, TControl* child) {
    if (!parent || !child) return;
    TForm* form = (TForm*)parent;
    if (form->ControlCount < 100) {
        form->Controls[form->ControlCount] = child;
        form->ControlCount++;
        child->Parent = parent;
    }
}

void gui_remove_from_parent(TWinControl* parent, TControl* child) {
    if (!parent || !child) return;
    TForm* form = (TForm*)parent;
    for (int i = 0; i < form->ControlCount; i++) {
        if (form->Controls[i] == child) {
            for (int j = i; j < form->ControlCount - 1; j++)
                form->Controls[j] = form->Controls[j + 1];
            form->Controls[--form->ControlCount] = NULL;
            child->Parent = NULL;
            return;
        }
    }
}

/* ============================================================================
   [4] GESTAO DE JANELA  (v4.2)
   
   Estado, geometria de restauro e hit-test dos botoes da barra de titulo.
============================================================================ */

void gui_form_save_geometry(TForm* form) {
    if (!form || form->GeometrySaved) return;
    form->RestoreLeft   = form->Win.Control.Left;
    form->RestoreTop    = form->Win.Control.Top;
    form->RestoreWidth  = form->Win.Control.Width;
    form->RestoreHeight = form->Win.Control.Height;
    form->GeometrySaved = true;
}

void gui_form_minimize(TForm* form) {
    if (!form) return;
    gui_form_save_geometry(form);
    form->WindowState = wsMinimized;
    /* Visible fica intacto: o compositor salta o desenho mas mantem o
       botao da taskbar. Se pusessemos Visible=false o botao desaparecia. */
}

void gui_form_maximize(TForm* form) {
    if (!form) return;
    gui_form_save_geometry(form);
    form->WindowState = wsMaximized;
    /* Width/Height NAO mudam: o buffer do app tem tamanho fixo.
       O Explorer escala no blit conforme o estado. */
}

void gui_form_restore(TForm* form) {
    if (!form) return;
    if (form->GeometrySaved) {
        form->Win.Control.Left = form->RestoreLeft;
        form->Win.Control.Top  = form->RestoreTop;
        if (form->RestoreWidth  > 0) form->Win.Control.Width  = form->RestoreWidth;
        if (form->RestoreHeight > 0) form->Win.Control.Height = form->RestoreHeight;
    }
    form->WindowState = wsNormal;
}

void gui_form_toggle_maximize(TForm* form) {
    if (!form) return;
    if (form->WindowState == wsMaximized) gui_form_restore(form);
    else                                  gui_form_maximize(form);
}

void gui_form_button_rects(TForm* form,
                           int* min_x, int* max_x, int* close_x,
                           int* btn_y, int* btn_w, int* btn_h) {
    if (btn_w) *btn_w = GUI_TB_BTN_W;
    if (btn_h) *btn_h = GUI_TB_BTN_H;
    if (btn_y) *btn_y = GUI_TB_BTN_TOP;

    if (!form) {
        if (min_x)   *min_x   = -9999;
        if (max_x)   *max_x   = -9999;
        if (close_x) *close_x = -9999;
        return;
    }

    int w  = form->Win.Control.Width;
    int cx = w - GUI_TB_RIGHT_PAD - GUI_TB_BTN_W;              /* fechar */
    int mx = cx - GUI_TB_BTN_GAP - GUI_TB_BTN_W;               /* maximizar */
    int nx = mx - GUI_TB_BTN_GAP - GUI_TB_BTN_W;               /* minimizar */

    if (close_x) *close_x = cx;
    if (max_x)   *max_x   = form->CanMaximize ? mx : -9999;
    if (min_x)   *min_x   = form->CanMinimize ? nx : -9999;
}

int gui_form_titlebar_hit(TForm* form, int lx, int ly) {
    if (!form) return GUI_TB_NADA;
    if (form->BorderStyle == bsNone) return GUI_TB_NADA;
    if (ly < GUI_TB_BTN_TOP || ly > GUI_TB_BTN_TOP + GUI_TB_BTN_H)
        return GUI_TB_NADA;

    int nx, mx, cx, by, bw, bh;
    gui_form_button_rects(form, &nx, &mx, &cx, &by, &bw, &bh);

    if (lx >= cx && lx < cx + bw) return GUI_TB_FECHAR;
    if (mx > -9000 && lx >= mx && lx < mx + bw) return GUI_TB_MAXIMIZAR;
    if (nx > -9000 && lx >= nx && lx < nx + bw) return GUI_TB_MINIMIZAR;
    return GUI_TB_NADA;
}

/* Desenha um botao da barra de titulo com o seu glifo.
   kind: 1=minimizar 2=maximizar/restaurar 3=fechar */
static void draw_title_button(int x, int y, int kind, int maximizado) {
    sys_draw_rect(x, y, GUI_TB_BTN_W, GUI_TB_BTN_H, 0xC0C0C0);
    gui_draw_raised_border(x, y, GUI_TB_BTN_W, GUI_TB_BTN_H);

    uint32_t ink = 0x000000;

    if (kind == 1) {
        /* minimizar: barra grossa em baixo */
        sys_draw_rect(x + 4, y + 10, 8, 2, ink);
    }
    else if (kind == 2) {
        if (maximizado) {
            /* restaurar: dois rectangulos sobrepostos */
            sys_draw_rect(x + 6, y + 3, 7, 5, ink);
            sys_draw_rect(x + 7, y + 4, 5, 3, 0xC0C0C0);
            sys_draw_rect(x + 3, y + 6, 7, 6, ink);
            sys_draw_rect(x + 4, y + 7, 5, 4, 0xC0C0C0);
        } else {
            /* maximizar: moldura com barra de titulo grossa */
            sys_draw_rect(x + 3, y + 3, 10, 10, ink);
            sys_draw_rect(x + 4, y + 5,  8,  7, 0xC0C0C0);
        }
    }
    else {
        /* fechar: X em dois traços diagonais de 2px */
        for (int i = 0; i < 8; i++) {
            sys_draw_rect(x + 4 + i,  y + 4 + i, 2, 2, ink);
            sys_draw_rect(x + 11 - i, y + 4 + i, 2, 2, ink);
        }
    }
}

/* Barra de titulo completa: fundo, texto truncado e botoes activos. */
static void draw_title_bar(TForm* form, int x, int y, int w) {
    uint32_t title_color = form->ActiveFocus ? 0x000080 : 0x707070;
    uint32_t text_color  = form->ActiveFocus ? 0xFFFFFF : 0xD0D0D0;

    sys_draw_rect(x + 4, y + 4, w - 8, 20, title_color);

    /* limite do texto: antes do primeiro botao activo */
    int nx, mx, cx, by, bw, bh;
    gui_form_button_rects(form, &nx, &mx, &cx, &by, &bw, &bh);
    int limite = (nx > -9000) ? nx : ((mx > -9000) ? mx : cx);

    int max_chars = (limite - 12) / 8;
    if (max_chars < 1)  max_chars = 1;
    if (max_chars > 62) max_chars = 62;

    char tit[64];
    int n = 0;
    while (form->Win.Control.Caption[n] && n < max_chars) {
        tit[n] = form->Win.Control.Caption[n];
        n++;
    }
    tit[n] = '\0';
    sys_draw_string(x + 8, y + 6, tit, text_color, 1);

    if (form->CanMinimize) draw_title_button(x + nx, y + by, 1, 0);
    if (form->CanMaximize) draw_title_button(x + mx, y + by, 2,
                                             form->WindowState == wsMaximized);
    draw_title_button(x + cx, y + by, 3, 0);
}

/* ============================================================================
   [5] ESTILOS DE FORM
============================================================================ */

static void draw_bs_none(TForm* form) {
    TControl* c = &form->Win.Control;
    sys_draw_rect(c->Left, c->Top, c->Width, c->Height, c->Color);
    sys_draw_rect(c->Left, c->Top, c->Width, 1, 0x000000);
    sys_draw_rect(c->Left, c->Top + c->Height - 1, c->Width, 1, 0x000000);

    for (int i = 0; i < form->ControlCount; i++)
        if (form->Controls[i]) gui_render_control(form->Controls[i]);
}

static void draw_bs_single(TForm* form) {
    TControl* c = &form->Win.Control;
    int x = c->Left, y = c->Top, w = c->Width, h = c->Height;

    sys_draw_rect(x, y, w, h, c->Color);
    gui_draw_raised_border(x, y, w, h);

    if (h > GUI_TB_ALTURA) draw_title_bar(form, x, y, w);

    for (int i = 0; i < form->ControlCount; i++)
        if (form->Controls[i]) gui_render_control(form->Controls[i]);
}

static void draw_bs_dialog(TForm* form) {
    TControl* c = &form->Win.Control;
    int x = c->Left, y = c->Top, w = c->Width, h = c->Height;

    sys_draw_rect(x, y, w, h, c->Color);

    /* moldura dupla preta */
    sys_draw_rect(x, y, w, 2, 0x000000);
    sys_draw_rect(x, y + h - 2, w, 2, 0x000000);
    sys_draw_rect(x, y, 2, h, 0x000000);
    sys_draw_rect(x + w - 2, y, 2, h, 0x000000);
    gui_draw_raised_border(x + 2, y + 2, w - 4, h - 4);

    /* titulo centrado, SEM botoes: dialogos nao minimizam nem maximizam */
    if (h > GUI_TB_ALTURA) {
        uint32_t tc = form->ActiveFocus ? 0x000080 : 0x707070;
        uint32_t fc = form->ActiveFocus ? 0xFFFFFF : 0xD0D0D0;
        sys_draw_rect(x + 4, y + 4, w - 8, 20, tc);
        int len = strlen(c->Caption);
        int tx  = x + (w / 2) - (len * 4);
        if (tx < x + 6) tx = x + 6;
        sys_draw_string(tx, y + 6, c->Caption, fc, 1);
    }

    for (int i = 0; i < form->ControlCount; i++)
        if (form->Controls[i]) gui_render_control(form->Controls[i]);
}

void gui_draw_form(TForm* form) {
    if (!form || !form->Win.Control.Visible) return;
    /* [v4.2] minimizado nao desenha. O compositor externo tambem deve
       saltar, mas esta guarda protege quem chama gui_draw_form directo. */
    if (form->WindowState == wsMinimized) return;

    switch (form->BorderStyle) {
        case bsNone:   draw_bs_none(form);   break;
        case bsDialog: draw_bs_dialog(form); break;
        case bsSingle:
        case bsSizeable:
        default:       draw_bs_single(form); break;
    }
}

void gui_set_border_style(TForm* form, TBorderStyle style) {
    if (!form) return;
    form->BorderStyle = style;

    /* [v4.2] dialogos e forms sem borda nao minimizam nem maximizam */
    if (style == bsDialog || style == bsNone) {
        form->CanMinimize = false;
        form->CanMaximize = false;
    } else {
        form->CanMinimize = true;
        form->CanMaximize = true;
    }
}

/* ============================================================================
   [6] CONSTRUTORES
============================================================================ */

TForm* gui_create_form(char* name, char* caption, int pid) {
    TForm* form = (TForm*)malloc(sizeof(TForm));
    if (!form) NULL; 
    memset(form, 0, sizeof(TForm));

    form->BorderStyle = bsSingle;
    strcpy(form->Win.Control.Name, name ? name : "");
    strcpy(form->Win.Control.Caption, caption ? caption : "");

    form->Win.Control.Type    = TYPE_FORM;   /* [FIX v4.2] estava a faltar */
    form->Win.Control.Left    = 50;
    form->Win.Control.Top     = 50;
    form->Win.Control.Width   = 400;
    form->Win.Control.Height  = 300;
    form->Win.Control.Visible = true;
    form->Win.Control.Enabled = true;
    form->Win.Control.Color   = 0x00C0C0C0;
    form->Win.Control.OnPaint = (void*)gui_draw_form;
    form->Win.Draggable       = true;

    form->OwnerPID     = pid;
    form->IsDragging   = false;
    form->ControlCount = 0;

    /* [v4.2] janela normal com os tres botoes activos */
    form->WindowState   = wsNormal;
    form->CanMinimize   = true;
    form->CanMaximize   = true;
    form->GeometrySaved = false;
    form->RestoreLeft   = form->Win.Control.Left;
    form->RestoreTop    = form->Win.Control.Top;
    form->RestoreWidth  = form->Win.Control.Width;
    form->RestoreHeight = form->Win.Control.Height;

    return form;
}

TForm* gui_create_window(const char* name, const char* caption,
                         int x, int y, int w, int h) {
    TForm* form = gui_create_form((char*)name, (char*)caption, 0);
    if (form) {
        form->Win.Control.Left   = x;
        form->Win.Control.Top    = y;
        form->Win.Control.Width  = w;
        form->Win.Control.Height = h;
        form->RestoreLeft   = x;
        form->RestoreTop    = y;
        form->RestoreWidth  = w;
        form->RestoreHeight = h;
    }
    return form;
}

TButton* gui_create_button(TWinControl* parent, char* name, char* caption) {
    TButton* btn = (TButton*)malloc(sizeof(TButton));
    if (!btn) return NULL;
    memset(btn, 0, sizeof(TButton));

    strcpy(btn->Win.Control.Name, name ? name : "");
    strcpy(btn->Win.Control.Caption, caption ? caption : "");
    btn->Win.Control.Type    = TYPE_BUTTON;
    btn->Win.Control.Width   = 75;
    btn->Win.Control.Height  = 25;
    btn->Win.Control.Visible = true;
    btn->Win.Control.Enabled = true;
    btn->Win.Control.Color   = 0xC0C0C0;
    btn->Win.Control.OnPaint = (void*)gui_draw_button;

    gui_add_to_parent(parent, (TControl*)btn);
    return btn;
}

TEdit* gui_create_edit(TWinControl* parent, char* name) {
    TEdit* edit = (TEdit*)malloc(sizeof(TEdit));
    if (!edit) return NULL;
    memset(edit, 0, sizeof(TEdit));

    strcpy(edit->Win.Control.Name, name ? name : "");
    edit->Win.Control.Type    = TYPE_EDIT;
    edit->Win.Control.Width   = 120;
    edit->Win.Control.Height  = 22;
    edit->Win.Control.Visible = true;
    edit->Win.Control.Enabled = true;
    edit->Win.Control.Color   = 0xFFFFFF;
    edit->Win.Control.OnPaint = (void*)gui_draw_edit;

    edit->MaxLength = 255;
    edit->CursorPos = 0;
    edit->SelStart  = -1;      /* [v4.2] explicito: sem selecao */
    edit->ScrollX   = 0;

    gui_add_to_parent(parent, (TControl*)edit);
    return edit;
}

TMemo* gui_create_memo(TWinControl* parent, char* name) {
    TMemo* memo = (TMemo*)malloc(sizeof(TMemo));
    if (!memo) return NULL;
    memset(memo, 0, sizeof(TMemo));

    strcpy(memo->Win.Control.Name, name ? name : "");
    memo->Win.Control.Type    = TYPE_MEMO;
    memo->Win.Control.Width   = 150;
    memo->Win.Control.Height  = 100;
    memo->Win.Control.Visible = true;
    memo->Win.Control.Enabled = true;
    memo->Win.Control.Color   = 0xFFFFFF;
    memo->Win.Control.OnPaint = (void*)gui_draw_memo;
    memo->Win.Control.Caption[0] = '\0';

    memo->SelStart  = -1;
    memo->CursorPos = 0;

    gui_add_to_parent(parent, (TControl*)memo);
    return memo;
}

TCheckBox* gui_create_checkbox(TWinControl* parent, char* name, char* caption) {
    TCheckBox* cb = (TCheckBox*)malloc(sizeof(TCheckBox));
    if (!cb) return NULL;
    memset(cb, 0, sizeof(TCheckBox));

    strcpy(cb->Win.Control.Name, name ? name : "");
    strcpy(cb->Win.Control.Caption, caption ? caption : "");
    cb->Win.Control.Type    = TYPE_CHECKBOX;
    cb->Win.Control.Width   = 100;
    cb->Win.Control.Height  = 20;
    cb->Win.Control.Visible = true;
    cb->Win.Control.Enabled = true;
    cb->Win.Control.OnPaint = (void*)gui_draw_checkbox;

    gui_add_to_parent(parent, (TControl*)cb);
    return cb;
}

TRadioButton* gui_create_radiobutton(TWinControl* parent, char* name, char* caption) {
    TRadioButton* rb = (TRadioButton*)malloc(sizeof(TRadioButton));
    if (!rb) return NULL;
    memset(rb, 0, sizeof(TRadioButton));

    strcpy(rb->Win.Control.Name, name ? name : "");
    strcpy(rb->Win.Control.Caption, caption ? caption : "");
    rb->Win.Control.Type    = TYPE_RADIOBUTTON;
    rb->Win.Control.Width   = 100;
    rb->Win.Control.Height  = 20;
    rb->Win.Control.Visible = true;
    rb->Win.Control.Enabled = true;
    rb->Win.Control.OnPaint = (void*)gui_draw_radiobutton;

    gui_add_to_parent(parent, (TControl*)rb);
    return rb;
}

TRadioButton* gui_create_radio(TWinControl* parent, int x, int y, const char* text) {
    TRadioButton* rb = gui_create_radiobutton(parent, "Radio", (char*)text);
    if (rb) {
        rb->Win.Control.Left = x;
        rb->Win.Control.Top  = y;
    }
    return rb;
}

TComboBox* gui_create_combobox(TWinControl* parent, char* name) {
    TComboBox* combo = (TComboBox*)malloc(sizeof(TComboBox));
    if (!combo) return NULL;
    memset(combo, 0, sizeof(TComboBox));

    strcpy(combo->Win.Control.Name, name ? name : "");
    combo->Win.Control.Type    = TYPE_COMBOBOX;
    combo->Win.Control.Width   = 100;
    combo->Win.Control.Height  = 22;
    combo->Win.Control.Visible = true;
    combo->Win.Control.Enabled = true;
    combo->Win.Control.Color   = 0xFFFFFF;
    combo->Win.Control.OnPaint = (void*)gui_draw_combobox;
    combo->Win.Control.Caption[0] = '\0';

    gui_add_to_parent(parent, (TControl*)combo);
    return combo;
}

TComboBoxEx* gui_create_combobox_ex(TWinControl* parent, char* name) {
    TComboBoxEx* cb = (TComboBoxEx*)malloc(sizeof(TComboBoxEx));
    if (!cb) return NULL;
    memset(cb, 0, sizeof(TComboBoxEx));

    strcpy(cb->Win.Control.Name, name ? name : "");
    cb->Win.Control.Type    = TYPE_COMBOBOX_EX;
    cb->Win.Control.Width   = 120;
    cb->Win.Control.Height  = 22;
    cb->Win.Control.Visible = true;
    cb->Win.Control.Enabled = true;
    cb->Win.Control.Color   = 0xFFFFFF;
    cb->Win.Control.OnPaint = (void*)gui_draw_combobox_ex;
    cb->ItemCount   = 0;
    cb->ItemIndex   = 0;
    cb->DroppedDown = false;

    gui_add_to_parent(parent, (TControl*)cb);
    return cb;
}

TLabel* gui_create_label(TWinControl* parent, char* name, char* caption) {
    TLabel* lbl = (TLabel*)malloc(sizeof(TLabel));
    if (!lbl) return NULL;
    memset(lbl, 0, sizeof(TLabel));

    strcpy(lbl->Graphic.Control.Name, name ? name : "");
    strcpy(lbl->Graphic.Control.Caption, caption ? caption : "");
    lbl->Graphic.Control.Type    = TYPE_LABEL;
    lbl->Graphic.Control.Visible = true;
    lbl->Graphic.Control.Enabled = true;
    lbl->Graphic.Control.OnPaint = (void*)gui_draw_label;
    /* Color=0 e FontColor=0: transparente e preto, como sempre foi */
    lbl->Transparent = true;

    gui_add_to_parent(parent, (TControl*)lbl);
    return lbl;
}

TPanel* gui_create_panel(TWinControl* parent, char* name) {
    TPanel* pnl = (TPanel*)malloc(sizeof(TPanel));
    if (!pnl) return NULL;
    memset(pnl, 0, sizeof(TPanel));

    strcpy(pnl->Win.Control.Name, name ? name : "");
    pnl->Win.Control.Type    = TYPE_PANEL;
    pnl->Win.Control.Width   = 150;
    pnl->Win.Control.Height  = 100;
    pnl->Win.Control.Visible = true;
    pnl->Win.Control.Enabled = true;
    pnl->Win.Control.Color   = 0xC0C0C0;
    pnl->Win.Control.OnPaint = (void*)gui_draw_panel;

    gui_add_to_parent(parent, (TControl*)pnl);
    return pnl;
}

TImage* gui_create_image(TWinControl* parent, char* name) {
    TImage* img = (TImage*)malloc(sizeof(TImage));
    if (!img) return NULL;
    memset(img, 0, sizeof(TImage));

    strcpy(img->Graphic.Control.Name, name ? name : "");
    img->Graphic.Control.Type    = TYPE_IMAGE;
    img->Graphic.Control.Visible = true;
    img->Graphic.Control.Enabled = true;
    img->Graphic.Control.Color   = 0xFFFFFF;
    img->Graphic.Control.OnPaint = (void*)gui_draw_image;

    img->Pixels   = NULL;
    img->PixW     = 0;
    img->PixH     = 0;
    img->Stretch  = true;
    img->PixOwned = false;

    gui_add_to_parent(parent, (TControl*)img);
    return img;
}

TWebImage* gui_create_webimage(TWinControl* parent, char* name) {
    TWebImage* img = (TWebImage*)malloc(sizeof(TWebImage));
    if (!img) return NULL;
    memset(img, 0, sizeof(TWebImage));

    strcpy(img->Win.Control.Name, name ? name : "");
    img->Win.Control.Type    = TYPE_WEBIMAGE;
    img->Win.Control.Width   = 100;
    img->Win.Control.Height  = 100;
    img->Win.Control.Visible = true;
    img->Win.Control.Enabled = true;
    img->Win.Control.Color   = 0x000000;
    img->Win.Control.OnPaint = (void*)gui_draw_webimage;

    img->Pixels = NULL;
    img->PixW = 0;
    img->PixH = 0;

    gui_add_to_parent(parent, (TControl*)img);
    return img;
}

TWebPage* gui_create_webpage(TWinControl* parent, char* name) {
    TWebPage* pg = (TWebPage*)malloc(sizeof(TWebPage));
    if (!pg) return NULL;
    memset(pg, 0, sizeof(TWebPage));

    strcpy(pg->Win.Control.Name, name ? name : "");
    pg->Win.Control.Type    = TYPE_WEBPAGE;
    pg->Win.Control.Width   = 400;
    pg->Win.Control.Height  = 300;
    pg->Win.Control.Visible = true;
    pg->Win.Control.Enabled = true;
    pg->Win.Control.Color   = 0xFFFFFF;
    pg->Win.Control.OnPaint = (void*)gui_draw_webpage;

    pg->Doc        = NULL;
    pg->ScrollY    = 0;
    pg->VScrollBar = NULL;

    gui_add_to_parent(parent, (TControl*)pg);
    return pg;
}

TStringGrid* gui_create_stringgrid(TWinControl* parent, char* name,
                                   int cols, int rows) {
    TStringGrid* grid = (TStringGrid*)malloc(sizeof(TStringGrid));
    if (!grid) return NULL;
    memset(grid, 0, sizeof(TStringGrid));

    strcpy(grid->Win.Control.Name, name ? name : "");
    grid->Win.Control.Type    = TYPE_STRINGGRID;
    grid->Win.Control.Width   = 300;
    grid->Win.Control.Height  = 180;
    grid->Win.Control.Visible = true;
    grid->Win.Control.Enabled = true;
    grid->Win.Control.Color   = 0xFFFFFF;
    grid->Win.Control.OnPaint = (void*)gui_draw_stringgrid;

    grid->ColCount        = (cols > 0) ? cols : 4;
    grid->RowCount        = (rows > 0) ? rows : 4;
    grid->FixedCols       = 1;
    grid->FixedRows       = 1;
    grid->DefaultColWidth = 60;
    grid->DefaultRowHeight= 20;
    grid->ScrollX         = 0;
    grid->ScrollY         = 0;
    grid->ReadOnly        = true;
    grid->EditRow         = -1;
    grid->EditCol         = -1;
    grid->EditText        = NULL;

    gui_add_to_parent(parent, (TControl*)grid);
    return grid;
}

TScrollBar* gui_create_scrollbar(TWinControl* parent, char* name,
                                 TScrollOrientation orientation) {
    TScrollBar* sb = (TScrollBar*)malloc(sizeof(TScrollBar));
    if (!sb) return NULL;
    memset(sb, 0, sizeof(TScrollBar));

    strcpy(sb->Win.Control.Name, name ? name : "");
    sb->Win.Control.Type    = TYPE_SCROLLBAR;
    sb->Win.Control.Width   = 16;
    sb->Win.Control.Height  = 100;
    sb->Win.Control.Visible = true;
    sb->Win.Control.Enabled = true;
    sb->Win.Control.Color   = 0xC0C0C0;
    sb->Win.Control.OnPaint = (void*)gui_draw_scrollbar;
    sb->Orientation         = orientation;

    gui_add_to_parent(parent, (TControl*)sb);
    return sb;
}

TListView* gui_create_listview(TWinControl* parent, char* name) {
    TListView* lv = (TListView*)malloc(sizeof(TListView));
    if (!lv) return NULL;
    memset(lv, 0, sizeof(TListView));

    strcpy(lv->Win.Control.Name, name ? name : "");
    lv->Win.Control.Type    = TYPE_LISTVIEW;
    lv->Win.Control.Width   = 200;
    lv->Win.Control.Height  = 150;
    lv->Win.Control.Visible = true;
    lv->Win.Control.Enabled = true;
    lv->Win.Control.Color   = 0xFFFFFF;
    lv->Win.Control.OnPaint = (void*)gui_draw_listview;
    lv->ItemIndex           = -1;

    gui_add_to_parent(parent, (TControl*)lv);
    return lv;
}

/* ============================================================================
   [7] DESENHO — COMPONENTES BASICOS
============================================================================ */

void gui_draw_panel(TPanel* panel) {
    if (!panel) return;
    int x, y;
    gui_get_abs_pos((TControl*)panel, &x, &y);
    int w = panel->Win.Control.Width, h = panel->Win.Control.Height;
    sys_draw_rect(x, y, w, h, panel->Win.Control.Color);
    gui_draw_raised_border(x, y, w, h);
}

void gui_draw_button(TButton* btn) {
    if (!btn) return;
    int x, y;
    gui_get_abs_pos((TControl*)btn, &x, &y);
    int w = btn->Win.Control.Width;
    int h = btn->Win.Control.Height;

    sys_draw_rect(x, y, w, h, btn->Win.Control.Color);
    if (btn->Win.Control.State == 2) draw_sunken_border(x, y, w, h);
    else                             gui_draw_raised_border(x, y, w, h);

    /* texto centrado */
    int tw = sys_draw_string_width(btn->Win.Control.Caption, 1);
    int tx = x + (w - tw) / 2;
    if (tx < x + 3) tx = x + 3;
    int ty = y + (h - 8) / 2;
    int off = (btn->Win.Control.State == 2) ? 1 : 0;
    uint32_t fc = btn->Win.Control.FontColor ? btn->Win.Control.FontColor : 0x000000;
    sys_draw_string(tx + off, ty + off, btn->Win.Control.Caption, fc, 1);
}

void gui_draw_checkbox(TCheckBox* cb) {
    if (!cb) return;
    int x, y;
    gui_get_abs_pos((TControl*)cb, &x, &y);

    sys_draw_rect(x, y + 2, 14, 14, 0xFFFFFF);
    draw_sunken_border(x, y + 2, 14, 14);
    if (cb->Checked) sys_draw_string(x + 3, y + 3, "X", 0x000000, 1);

    uint32_t fc = cb->Win.Control.FontColor ? cb->Win.Control.FontColor : 0x000000;
    sys_draw_string(x + 20, y + 3, cb->Win.Control.Caption, fc, 1);
}

void gui_draw_radiobutton(TRadioButton* rb) {
    if (!rb) return;
    int x, y;
    gui_get_abs_pos((TControl*)rb, &x, &y);

    int cx = x + 6, cy = y + 8;
    sys_draw_rect(cx - 3, cy - 6,  6, 1, 0xFFFFFF);
    sys_draw_rect(cx - 5, cy - 5, 10, 2, 0xFFFFFF);
    sys_draw_rect(cx - 6, cy - 3, 12, 6, 0xFFFFFF);
    sys_draw_rect(cx - 5, cy + 3, 10, 2, 0xFFFFFF);
    sys_draw_rect(cx - 3, cy + 5,  6, 1, 0xFFFFFF);

    if (rb->Checked) {
        sys_draw_rect(cx - 2, cy - 3, 4, 1, 0x000000);
        sys_draw_rect(cx - 3, cy - 2, 6, 4, 0x000000);
        sys_draw_rect(cx - 2, cy + 2, 4, 1, 0x000000);
    }

    uint32_t fc = rb->Win.Control.FontColor ? rb->Win.Control.FontColor : 0x000000;
    sys_draw_string(x + 20, y + 3, rb->Win.Control.Caption, fc, 1);
}

/* ============================================================================
   [8] DESENHO — TEXTO
============================================================================ */

/* [v4.2] Labels com cor opcional. Color=0 mantem transparencia, portanto
   todo o codigo existente continua a funcionar exactamente como antes. */
void gui_draw_label(TLabel* label) {
    if (!label) return;
    TControl* c = &label->Graphic.Control;
    int x, y;
    gui_get_abs_pos(c, &x, &y);

    if (c->Color != 0 && c->Width > 0 && c->Height > 0)
        sys_draw_rect(x, y, c->Width, c->Height, c->Color);

    uint32_t fc = c->FontColor ? c->FontColor : 0x000000;
    sys_draw_string(x, y, c->Caption, fc, 1);
}

void gui_draw_edit(TEdit* edit) {
    if (!edit) return;

    int x, y;
    gui_get_abs_pos((TControl*)edit, &x, &y);
    int w = edit->Win.Control.Width;
    int h = edit->Win.Control.Height;
    bool focado = (g_focused_control == (TControl*)edit);

    sys_draw_rect(x, y, w, h, edit->Win.Control.Color);
    draw_sunken_border(x, y, w, h);

    const char* txt = edit->Text ? edit->Text : edit->Win.Control.Caption;
    if (!txt) return;

    int n = (int)strlen(txt);
    int pad = 5, cw = 8;
    int vis = (w - pad * 2 - 2) / cw;
    if (vis < 1) vis = 1;

    int sx = edit->ScrollX;
    if (sx < 0) sx = 0;
    if (sx > n) sx = n;

    int cur = edit->CursorPos;
    if (cur < 0) cur = 0;
    if (cur > n) cur = n;

    int sa = -1, sb = -1;
    if (edit->SelStart >= 0 && edit->SelStart != cur) {
        sa = (edit->SelStart < cur) ? edit->SelStart : cur;
        sb = (edit->SelStart > cur) ? edit->SelStart : cur;
    }

    int ty = y + 4;

    if (sa >= 0) {
        int a = (sa > sx) ? sa : sx;
        int b = (sb < sx + vis) ? sb : sx + vis;
        if (b > a)
            sys_draw_rect(x + pad + (a - sx) * cw, ty - 1,
                          (b - a) * cw, h - 6, 0x000080);
    }

    for (int i = 0; i < vis && sx + i < n; i++) {
        int idx = sx + i;
        unsigned char ch = (unsigned char)txt[idx];
        if (ch < 32) ch = ' ';
        bool dentro = (sa >= 0 && idx >= sa && idx < sb);
        sys_draw_char(x + pad + i * cw, ty, ch,
                      dentro ? 0xFFFFFF : 0x000000, 1);
    }

    if (focado && cur >= sx && cur <= sx + vis) {
        int cx = x + pad + (cur - sx) * cw;
        if (cx < x + w - 2) sys_draw_rect(cx, ty - 1, 2, h - 6, 0x000000);
    }
}

void gui_draw_memo(TMemo* memo) {
    if (!memo) return;

    int x, y;
    gui_get_abs_pos((TControl*)memo, &x, &y);
    int w = memo->Win.Control.Width;
    int h = memo->Win.Control.Height;

    sys_draw_rect(x, y, w, h, memo->Win.Control.Color);
    draw_sunken_border(x, y, w, h);

    int sb_w = 16;
    int sb_x = x + w - sb_w - 2;
    int sb_y = y + 2;
    int sb_h = h - 4;

    int cols = (w - sb_w - 15) / 8;
    if (cols < 1) cols = 1;
    int rows = (h - 10) / 16;
    if (rows < 1) rows = 1;

    const char* txt = memo->TextPointer;
    int n = (txt && txt[0]) ? (int)strlen(txt) : 0;

    /* conta linhas visuais (mesma regra do SDK) */
    int total = 1;
    {
        int col = 0;
        for (int i = 0; i < n; i++) {
            if (txt[i] == '\n') { total++; col = 0; }
            else { col++; if (col >= cols) { total++; col = 0; } }
        }
    }

    int max_scroll = total - rows;
    if (max_scroll < 0) max_scroll = 0;
    if (memo->ScrollY > max_scroll) memo->ScrollY = max_scroll;
    if (memo->ScrollY < 0) memo->ScrollY = 0;

    int cur = memo->CursorPos;
    if (cur < 0) cur = 0;
    if (cur > n) cur = n;

    int sa = -1, sb = -1;
    if (memo->SelStart >= 0 && memo->SelStart != cur) {
        sa = (memo->SelStart < cur) ? memo->SelStart : cur;
        sb = (memo->SelStart > cur) ? memo->SelStart : cur;
    }

    int ln = 0, col = 0, i = 0;
    int ini = 0;
    int cur_x = -1, cur_y = -1;

    while (i <= n) {
        bool quebra = (i == n) || (txt[i] == '\n') || (col >= cols);

        if (quebra) {
            int vis = ln - memo->ScrollY;
            if (vis >= 0 && vis < rows) {
                int dy = y + 5 + vis * 16;

                if (sa >= 0) {
                    int a = (sa > ini) ? sa : ini;
                    int b = (sb < i)   ? sb : i;
                    if (b > a)
                        sys_draw_rect(x + 5 + (a - ini) * 8, dy - 1,
                                      (b - a) * 8, 14, 0x000080);
                }

                for (int k = ini; k < i; k++) {
                    unsigned char ch = (unsigned char)txt[k];
                    if (ch < 32) ch = ' ';
                    bool dentro = (sa >= 0 && k >= sa && k < sb);
                    sys_draw_char(x + 5 + (k - ini) * 8, dy, ch,
                                  dentro ? 0xFFFFFF : 0x000000, 1);
                }

                if (cur >= ini && cur <= i) {
                    cur_x = x + 5 + (cur - ini) * 8;
                    cur_y = dy;
                }
            }

            if (i == n) break;

            ln++;
            if (txt[i] == '\n') { i++; ini = i; col = 0; }
            else { ini = i; col = 0; }
            continue;
        }

        col++;
        i++;
    }

    /* barra de rolagem */
    sys_draw_rect(sb_x, sb_y, sb_w, sb_h, 0xD4D0C8);
    sys_draw_rect(sb_x, sb_y, 1, sb_h, 0x808080);

    int th_h = sb_h, th_y = sb_y;
    if (total > rows) {
        th_h = (rows * sb_h) / total;
        if (th_h < 15) th_h = 15;
        int track = sb_h - th_h;
        if (max_scroll > 0) th_y = sb_y + (memo->ScrollY * track) / max_scroll;
    }
    sys_draw_rect(sb_x, th_y, sb_w, th_h, 0xC0C0C0);
    sys_draw_rect(sb_x, th_y, sb_w, 1, 0xFFFFFF);
    sys_draw_rect(sb_x, th_y, 1, th_h, 0xFFFFFF);
    sys_draw_rect(sb_x, th_y + th_h - 1, sb_w, 1, 0x404040);
    sys_draw_rect(sb_x + sb_w - 1, th_y, 1, th_h, 0x404040);

    if (g_focused_control == (TControl*)memo && cur_x >= 0 && cur_y >= 0) {
        if (cur_x < sb_x - 2) sys_draw_rect(cur_x, cur_y - 1, 2, 14, 0x000000);
    }
}

/* ============================================================================
   [9] DESENHO — LISTAS
============================================================================ */

void gui_draw_listview(TListView* lv) {
    if (!lv) return;

    int x, y;
    gui_get_abs_pos((TControl*)lv, &x, &y);
    int w = lv->Win.Control.Width;
    int h = lv->Win.Control.Height;

    sys_draw_rect(x, y, w, h, lv->Win.Control.Color);
    draw_sunken_border(x, y, w, h);

    int item_height = 18;
    int top_pad = 4;
    int max_visible = (h - top_pad) / item_height;

    for (int i = 0; i < max_visible; i++) {
        int idx = lv->ScrollY + i;
        if (idx >= lv->ItemCount || !lv->Items) break;

        int row_y = y + top_pad + (i * item_height);
        bool sel = (idx == lv->ItemIndex);

        if (sel) {
            sys_draw_rect(x + 2, row_y, w - 4, item_height, 0x000080);
            sys_draw_rect(x + 4, row_y + 1, 16, 16, 0xFFFFFF);
        }

        if (lv->Items[idx].IconIndex > 0) {
            lv_icon_draw(lv->Items[idx].IconIndex, x + 4, row_y + 1,
                         x + 2, y + top_pad, w - 4, max_visible * item_height);
        }

        int text_x = (lv->Items[idx].IconIndex > 0) ? (x + 24) : (x + 6);
        uint32_t fg = sel ? 0xFFFFFF : 0x000000;
        sys_draw_string(text_x, row_y + 3, lv->Items[idx].Name, fg, 1);

        if (!(lv->Items[idx].Attributes & 0x10) && lv->Items[idx].Size > 0) {
            char szbuf[24];
            uint32_t b = lv->Items[idx].Size;
            const char* u = " B";
            if (b >= 1048576)   { int_to_string(b / 1048576, szbuf); u = " MB"; }
            else if (b >= 1024) { int_to_string(b / 1024, szbuf);    u = " KB"; }
            else                { int_to_string(b, szbuf); }
            strcat(szbuf, u);

            int sw = sys_draw_string_width(szbuf, 1);
            sys_draw_string(x + w - 16 - sw - 4, row_y + 3, szbuf,
                            sel ? 0xC0C0FF : 0x606060, 1);
        }
    }
}

static void draw_sort_arrow(int cx, int cy, bool asc, uint32_t color) {
    for (int i = 0; i < 4; i++) {
        int wdt = asc ? (7 - 2 * i) : (1 + 2 * i);
        sys_draw_rect(cx - wdt / 2, cy + i, wdt, 1, color);
    }
}

void gui_draw_stringgrid(TStringGrid* grid) {
    if (!grid || !grid->Win.Control.Visible) return;

    int x, y;
    gui_get_abs_pos((TControl*)grid, &x, &y);
    int w = grid->Win.Control.Width;
    int h = grid->Win.Control.Height;

    bool enabled = grid->Win.Control.Enabled;
    uint32_t txt_color = enabled ? 0x000000 : 0x808080;

    sys_draw_rect(x, y, w, h, grid->Win.Control.Color);
    draw_sunken_border(x, y, w, h);

    int scrollbar_w  = 16;
    int hscrollbar_h = 16;
    int row_h = (grid->DefaultRowHeight > 0) ? grid->DefaultRowHeight : 20;
    int fixed_rows = grid->FixedRows;
    int fixed_cols = grid->FixedCols;

    /* ---- larguras ---- */
    int ncols = (grid->ColCount < 16) ? grid->ColCount : 16;
    int col_wdt[16], col_off[16];
    int total_w = 0;
    for (int c = 0; c < ncols; c++) {
        col_wdt[c] = (grid->ColWidths[c] > 0) ? grid->ColWidths[c]
                                              : grid->DefaultColWidth;
        col_off[c] = total_w;
        total_w += col_wdt[c];
    }
    int fixed_w = (fixed_cols <= ncols) ? col_off[fixed_cols] : total_w;
    int grid_usable_w = w - scrollbar_w - 4;

    /* ---- scroll horizontal por coluna ---- */
    int data_cols    = ncols - fixed_cols;
    int max_scroll_x = data_cols - 1;
    if (max_scroll_x < 0) max_scroll_x = 0;
    if (grid->ScrollX < 0) grid->ScrollX = 0;
    if (grid->ScrollX > max_scroll_x) grid->ScrollX = max_scroll_x;
    int start_col = fixed_cols + grid->ScrollX;

    bool show_hscroll = (total_w > grid_usable_w);

    int vtrack_h = h - 4 - (show_hscroll ? hscrollbar_h + 2 : 0);
    int visible_rows = vtrack_h / row_h;
    if (visible_rows <= 0) visible_rows = 1;

    int scrollbar_x = x + w - scrollbar_w - 2;
    int scrollbar_y = y + 2;
    int scrollbar_h = vtrack_h;

    /* ---- vertical ---- */
    int rows_total   = grid->RowCount - fixed_rows;
    int rows_visible = visible_rows - fixed_rows;
    if (rows_total < 0) rows_total = 0;
    if (rows_visible < 1) rows_visible = 1;
    if (grid->ScrollY < 0) grid->ScrollY = 0;
    if (rows_total > rows_visible) {
        if (grid->ScrollY > rows_total - rows_visible)
            grid->ScrollY = rows_total - rows_visible;
    } else grid->ScrollY = 0;

    /* ---- colunas visiveis: fixas na posicao natural, dados empacotados ---- */
    int vis_col[16], vis_x[16], vis_w[16], vis_n = 0;
    for (int c = 0; c < fixed_cols && c < ncols; c++) {
        if (col_off[c] >= grid_usable_w) break;
        int dw = col_wdt[c];
        if (col_off[c] + dw > grid_usable_w) dw = grid_usable_w - col_off[c];
        vis_col[vis_n] = c; vis_x[vis_n] = col_off[c]; vis_w[vis_n] = dw; vis_n++;
    }
    int accx = fixed_w;
    for (int c = start_col; c < ncols; c++) {
        if (accx >= grid_usable_w) break;
        int dw = col_wdt[c];
        if (accx + dw > grid_usable_w) dw = grid_usable_w - accx;
        vis_col[vis_n] = c; vis_x[vis_n] = accx; vis_w[vis_n] = dw; vis_n++;
        accx += col_wdt[c];
    }

    /* ---- celulas ---- */
    for (int r = 0; r < visible_rows; r++) {
        int actual_r;
        if (r < fixed_rows) actual_r = r;
        else {
            actual_r = fixed_rows + (r - fixed_rows) + grid->ScrollY;
            if (actual_r >= grid->RowCount) break;
        }
        int cell_y = y + 2 + (r * row_h);

        for (int i = 0; i < vis_n; i++) {
            int actual_c = vis_col[i];
            int draw_w   = vis_w[i];
            int cell_x   = x + 2 + vis_x[i];

            bool is_fixed = (actual_r < fixed_rows) || (actual_c < fixed_cols);
            bool is_selected = enabled &&
                               (actual_r == grid->SelectedRow) &&
                               (actual_c == grid->SelectedCol);

            /* celula em edicao */
            if (enabled && grid->EditText &&
                actual_r == grid->EditRow && actual_c == grid->EditCol) {
                sys_draw_rect(cell_x, cell_y, draw_w, row_h, 0xFFFFFF);
                sys_draw_rect(cell_x, cell_y, draw_w, 1, 0x808080);
                sys_draw_rect(cell_x, cell_y + row_h - 1, draw_w, 1, 0x808080);
                sys_draw_rect(cell_x, cell_y, 1, row_h, 0x808080);
                sys_draw_rect(cell_x + draw_w - 1, cell_y, 1, row_h, 0x808080);

                char tmp[64];
                int max_chars = (draw_w - 6) / 8;
                if (max_chars <= 0) max_chars = 1;
                if (max_chars > 63) max_chars = 63;
                strncpy(tmp, grid->EditText, max_chars);
                tmp[max_chars] = '\0';
                sys_draw_string(cell_x + 4, cell_y + 4, tmp, 0x000000, 1);

                int len = 0;
                while (grid->EditText[len] && len < max_chars) len++;
                sys_draw_rect(cell_x + 4 + (len * 8), cell_y + 4, 1, row_h - 8, 0x000000);
                continue;
            }

            uint32_t bg;
            if (!enabled)         bg = 0xD4D0C8;
            else if (is_selected) bg = 0x000080;
            else if (is_fixed)    bg = 0xD4D0C8;
            else                  bg = grid->Win.Control.Color;
            sys_draw_rect(cell_x, cell_y, draw_w, row_h, bg);

            if (is_fixed && enabled && !is_selected)
                gui_draw_raised_border(cell_x, cell_y, draw_w, row_h);
            else {
                sys_draw_rect(cell_x, cell_y, draw_w, 1, 0xC0C0C0);
                sys_draw_rect(cell_x, cell_y, 1, row_h, 0xC0C0C0);
            }

            uint32_t tcol = is_selected ? 0xFFFFFF : txt_color;
            if (grid->Cells && grid->Cells[actual_r] &&
                grid->Cells[actual_r][actual_c]) {
                char* t = grid->Cells[actual_r][actual_c];
                if (t && t[0]) {
                    char tmp[64];
                    int max_chars = (draw_w - 6) / 8;
                    if (max_chars <= 0) max_chars = 1;
                    if (max_chars > 63) max_chars = 63;
                    strncpy(tmp, t, max_chars);
                    tmp[max_chars] = '\0';
                    sys_draw_string(cell_x + 4, cell_y + 4, tmp, tcol, 1);
                }
            }

            if (is_fixed && actual_c == grid->SortColumn && grid->SortDirection != 0)
                draw_sort_arrow(cell_x + draw_w - 8, cell_y + 5,
                                grid->SortDirection == 1, tcol);
        }
    }

    /* ---- scrollbar vertical ---- */
    sys_draw_rect(scrollbar_x, scrollbar_y, scrollbar_w, scrollbar_h, 0xD4D0C8);
    sys_draw_rect(scrollbar_x, scrollbar_y, 1, scrollbar_h, 0x808080);
    int thumb_h = scrollbar_h, thumb_y = scrollbar_y;
    if (rows_total > rows_visible) {
        thumb_h = (rows_visible * scrollbar_h) / rows_total;
        if (thumb_h < 15) thumb_h = 15;
        int max_track = scrollbar_h - thumb_h;
        int max_val = rows_total - rows_visible;
        if (max_val > 0)
            thumb_y = scrollbar_y + ((grid->ScrollY * max_track) / max_val);
    }
    sys_draw_rect(scrollbar_x, thumb_y, scrollbar_w, thumb_h, 0xC0C0C0);
    sys_draw_rect(scrollbar_x, thumb_y, scrollbar_w, 1, 0xFFFFFFFF);
    sys_draw_rect(scrollbar_x, thumb_y, 1, thumb_h, 0xFFFFFFFF);
    sys_draw_rect(scrollbar_x, thumb_y + thumb_h - 1, scrollbar_w, 1, 0x404040);
    sys_draw_rect(scrollbar_x + scrollbar_w - 1, thumb_y, 1, thumb_h, 0x404040);

    /* ---- scrollbar horizontal ---- */
    if (show_hscroll) {
        int hx = x + 2;
        int hy = y + 2 + vtrack_h + 2;
        int hw = grid_usable_w;
        sys_draw_rect(hx, hy, hw, hscrollbar_h, 0xD4D0C8);
        sys_draw_rect(hx, hy, hw, 1, 0x808080);

        int scroll_total   = total_w - fixed_w;
        int scroll_visible = grid_usable_w - fixed_w;
        if (scroll_total < 1) scroll_total = 1;

        int thumb_w = (scroll_visible * hw) / scroll_total;
        if (thumb_w < 15) thumb_w = 15;
        if (thumb_w > hw) thumb_w = hw;

        int max_track = hw - thumb_w;
        int thumb_x = hx + (max_scroll_x > 0
                            ? (grid->ScrollX * max_track) / max_scroll_x : 0);

        sys_draw_rect(thumb_x, hy, thumb_w, hscrollbar_h, 0xC0C0C0);
        sys_draw_rect(thumb_x, hy, thumb_w, 1, 0xFFFFFFFF);
        sys_draw_rect(thumb_x, hy, 1, hscrollbar_h, 0xFFFFFFFF);
        sys_draw_rect(thumb_x, hy + hscrollbar_h - 1, thumb_w, 1, 0x404040);
        sys_draw_rect(thumb_x + thumb_w - 1, hy, 1, hscrollbar_h, 0x404040);
    }
}

/* ============================================================================
   [10] DESENHO — COMBOS
============================================================================ */

void gui_draw_combobox(TComboBox* combo) {
    if (!combo) return;
    int x, y;
    gui_get_abs_pos((TControl*)combo, &x, &y);
    int w = combo->Win.Control.Width;

    sys_draw_rect(x, y, w, 22, combo->Win.Control.Color);
    draw_sunken_border(x, y, w, 22);

    sys_draw_rect(x + w - 20, y + 2, 18, 18, 0xC0C0C0);
    gui_draw_raised_border(x + w - 20, y + 2, 18, 18);
    sys_draw_string(x + w - 15, y + 5, "v", 0x000000, 1);

    if (combo->Win.Control.Caption[0] != '\0')
        sys_draw_string(x + 5, y + 5, combo->Win.Control.Caption, 0x000000, 1);
}

void gui_draw_combobox_ex(TComboBoxEx* combo) {
    if (!combo || !combo->Win.Control.Visible) return;
    int x, y;
    gui_get_abs_pos((TControl*)combo, &x, &y);
    int w = combo->Win.Control.Width;

    sys_draw_rect(x, y, w, 22, combo->Win.Control.Color);
    draw_sunken_border(x, y, w, 22);

    int btn_x = x + w - 20;
    sys_draw_rect(btn_x, y + 2, 18, 18, 0xC0C0C0);
    gui_draw_raised_border(btn_x, y + 2, 18, 18);
    sys_draw_string(btn_x + 6, y + 7, "v", 0x000000, 1);

    if (combo->ItemCount > 0 && combo->ItemIndex >= 0 &&
        combo->ItemIndex < combo->ItemCount)
        sys_draw_string(x + 5, y + 5, combo->Items[combo->ItemIndex], 0x000000, 1);
}

/* Popup: chamada pelo overlay no wm.c, por cima de tudo */
void gui_draw_combobox_ex_popup(TComboBoxEx* combo) {
    if (!combo || !combo->Win.Control.Visible) return;
    if (!combo->DroppedDown || combo->ItemCount == 0) return;

    int x, y;
    gui_get_abs_pos((TControl*)combo, &x, &y);
    int w = combo->Win.Control.Width;
    int pop_y = y + 22;
    int pop_h = combo->ItemCount * 20;

    sys_draw_rect(x, pop_y, w, pop_h, 0xFFFFFF);
    sys_draw_rect(x, pop_y, w, 1, 0x000000);
    sys_draw_rect(x, pop_y + pop_h - 1, w, 1, 0x000000);
    sys_draw_rect(x, pop_y, 1, pop_h, 0x000000);
    sys_draw_rect(x + w - 1, pop_y, 1, pop_h, 0x000000);

    for (int i = 0; i < combo->ItemCount; i++) {
        int iy = pop_y + (i * 20);
        bool sel = (i == combo->ItemIndex);
        sys_draw_rect(x + 1, iy, w - 2, 20, sel ? 0x000080 : 0xFFFFFF);
        sys_draw_string(x + 5, iy + 4, combo->Items[i],
                        sel ? 0xFFFFFF : 0x000000, 1);
    }
}

/* ============================================================================
   [11] DESENHO — IMAGENS E WEB
============================================================================ */

void gui_draw_image(TImage* img) {
    if (!img || !img->Graphic.Control.Visible) return;

    int x, y;
    gui_get_abs_pos((TControl*)img, &x, &y);
    int w = img->Graphic.Control.Width;
    int h = img->Graphic.Control.Height;

    sys_draw_rect(x, y, w, h, img->Graphic.Control.Color);
    draw_sunken_border(x, y, w, h);

    if (!img->Pixels || img->PixW <= 0 || img->PixH <= 0) {
        sys_draw_string(x + 10, y + 10, "[Sem imagem]", 0x808080, 1);
        return;
    }

    int img_w = img->PixW, img_h = img->PixH;
    int dst_w, dst_h;

    if (img->Stretch) {
        int box_w = w - 4, box_h = h - 4;
        if (box_w < 1) box_w = 1;
        if (box_h < 1) box_h = 1;
        if ((long long)img_w * box_h > (long long)img_h * box_w) {
            dst_w = box_w;
            dst_h = (int)(((long long)img_h * box_w) / img_w);
        } else {
            dst_h = box_h;
            dst_w = (int)(((long long)img_w * box_h) / img_h);
        }
        x += (w - dst_w) / 2;
        y += (h - dst_h) / 2;
    } else {
        dst_w = img_w;
        dst_h = img_h;
        x += 2;
        y += 2;
    }

    if (dst_w < 1) dst_w = 1;
    if (dst_h < 1) dst_h = 1;

    for (int dy = 0; dy < dst_h; dy++) {
        int sy = (int)(((long long)dy * img_h) / dst_h);
        if (sy >= img_h) sy = img_h - 1;
        const uint32_t* row = &img->Pixels[sy * img_w];
        for (int dx = 0; dx < dst_w; dx++) {
            int sx = (int)(((long long)dx * img_w) / dst_w);
            if (sx >= img_w) sx = img_w - 1;
            sys_draw_rect(x + dx, y + dy, 1, 1, row[sx] & 0x00FFFFFF);
        }
    }
}

void gui_draw_webimage(TWebImage* img) {
    if (!img) return;

    int x, y;
    gui_get_abs_pos((TControl*)img, &x, &y);
    int w = img->Win.Control.Width;
    int h = img->Win.Control.Height;

    sys_draw_rect(x, y, w, h, img->Win.Control.Color);
    draw_sunken_border(x, y, w, h);

    if (!img->Pixels || img->PixW <= 0 || img->PixH <= 0) {
        sys_draw_string(x + 5, y + 5, "[Sem Imagem]", 0x808080, 1);
        return;
    }

    int box_w = w - 4, box_h = h - 4;
    if (box_w < 1 || box_h < 1) return;

    int dst_w, dst_h;
    if ((long long)img->PixW * box_h > (long long)img->PixH * box_w) {
        dst_w = box_w;
        dst_h = (int)(((long long)img->PixH * box_w) / img->PixW);
    } else {
        dst_h = box_h;
        dst_w = (int)(((long long)img->PixW * box_h) / img->PixH);
    }
    if (dst_w < 1) dst_w = 1;
    if (dst_h < 1) dst_h = 1;

    int off_x = x + 2 + (box_w - dst_w) / 2;
    int off_y = y + 2 + (box_h - dst_h) / 2;

    for (int dy = 0; dy < dst_h; dy++) {
        int sy = (int)(((long long)dy * img->PixH) / dst_h);
        if (sy >= img->PixH) sy = img->PixH - 1;
        const uint32_t* row = &img->Pixels[sy * img->PixW];
        for (int dx = 0; dx < dst_w; dx++) {
            int sx = (int)(((long long)dx * img->PixW) / dst_w);
            if (sx >= img->PixW) sx = img->PixW - 1;
            sys_draw_rect(off_x + dx, off_y + dy, 1, 1, row[sx] & 0x00FFFFFF);
        }
    }
}

void gui_draw_webpage(TWebPage* pg) {
    if (!pg) return;

    int x, y;
    gui_get_abs_pos((TControl*)pg, &x, &y);
    int w = pg->Win.Control.Width;
    int h = pg->Win.Control.Height;

    sys_draw_rect(x, y, w, h, pg->Win.Control.Color);
    draw_sunken_border(x, y, w, h);

    if (!pg->Doc || pg->Doc->lc == 0) {
        sys_draw_string(x + 10, y + 10, "[Pagina vazia]", 0x808080, 1);
        return;
    }

    WebDoc* doc = pg->Doc;
    int scrollbar_w = 16;
    int scrollbar_x = x + w - scrollbar_w - 2;
    int scrollbar_y = y + 2;
    int scrollbar_h = h - 4;

    int max_chars = (w - scrollbar_w - 14) / 8;
    if (max_chars <= 0) max_chars = 1;
    if (max_chars > 127) max_chars = 127;

    int content_w = w - scrollbar_w - 10;
    int max_visible_lines = (h - 10) / 16;
    if (max_visible_lines <= 0) max_visible_lines = 1;

    int total_lines = doc->lc;
    if (pg->ScrollY < 0) pg->ScrollY = 0;
    if (total_lines > max_visible_lines) {
        if (pg->ScrollY > total_lines - max_visible_lines)
            pg->ScrollY = total_lines - max_visible_lines;
    } else pg->ScrollY = 0;

    int draw_y = y + 5;
    for (int i = pg->ScrollY;
         i < doc->lc && (i - pg->ScrollY) < max_visible_lines; i++) {
        WebLine* line = &doc->lines[i];

        char tmp[128];
        int len = 0;
        while (line->text[len] != '\0' && len < max_chars) {
            tmp[len] = line->text[len];
            len++;
        }
        tmp[len] = '\0';

        if (line->style == WEB_STYLE_TITLE) {
            sys_draw_string(x + 10, draw_y, tmp, 0x000000, 1);
            sys_draw_string(x + 11, draw_y, tmp, 0x000000, 1);
        }
        else if (line->style == WEB_STYLE_LINK) {
            sys_draw_string(x + 10, draw_y, tmp, 0x0000FF, 1);
            sys_draw_rect(x + 10, draw_y + 14, len * 8, 1, 0x0000FF);
        }
        else if (line->style == WEB_STYLE_IMG &&
                 line->img_slot >= 0 && line->img_slot < doc->ic) {
            WebImgSlot* im = &doc->imgs[line->img_slot];
            if (im->px && im->w > 0 && im->h > 0 && im->loaded) {
                int dst_w = im->w, dst_h = im->h;
                /* tamanho natural: so REDUZ se nao couber, nunca amplia */
                if (dst_w > content_w) {
                    dst_h = (int)(((long long)dst_h * content_w) / dst_w);
                    dst_w = content_w;
                }
                if (dst_h > 200) {
                    dst_w = (int)(((long long)dst_w * 200) / dst_h);
                    dst_h = 200;
                }
                if (dst_w < 1) dst_w = 1;
                if (dst_h < 1) dst_h = 1;

                for (int dy = 0; dy < dst_h; dy++) {
                    int sy = (int)(((long long)dy * im->h) / dst_h);
                    if (sy >= im->h) sy = im->h - 1;
                    const uint32_t* row = &im->px[sy * im->w];
                    for (int dx = 0; dx < dst_w; dx++) {
                        int sx = (int)(((long long)dx * im->w) / dst_w);
                        if (sx >= im->w) sx = im->w - 1;
                        sys_draw_rect(x + 10 + dx, draw_y + dy, 1, 1,
                                      row[sx] & 0x00FFFFFF);
                    }
                }
                draw_y += dst_h + 4;
                continue;
            }
        }
        else {
            sys_draw_string(x + 10, draw_y, tmp, 0x000000, 1);
        }

        draw_y += 16;
    }

    /* scrollbar */
    sys_draw_rect(scrollbar_x, scrollbar_y, scrollbar_w, scrollbar_h, 0xD4D0C8);
    sys_draw_rect(scrollbar_x, scrollbar_y, 1, scrollbar_h, 0x808080);

    int thumb_h = scrollbar_h, thumb_y = scrollbar_y;
    if (total_lines > max_visible_lines) {
        thumb_h = (max_visible_lines * scrollbar_h) / total_lines;
        if (thumb_h < 15) thumb_h = 15;
        int max_track = scrollbar_h - thumb_h;
        int max_val = total_lines - max_visible_lines;
        if (max_val > 0)
            thumb_y = scrollbar_y + ((pg->ScrollY * max_track) / max_val);
    }
    sys_draw_rect(scrollbar_x, thumb_y, scrollbar_w, thumb_h, 0xC0C0C0);
    sys_draw_rect(scrollbar_x, thumb_y, scrollbar_w, 1, 0xFFFFFFFF);
    sys_draw_rect(scrollbar_x, thumb_y, 1, thumb_h, 0xFFFFFFFF);
    sys_draw_rect(scrollbar_x, thumb_y + thumb_h - 1, scrollbar_w, 1, 0x404040);
    sys_draw_rect(scrollbar_x + scrollbar_w - 1, thumb_y, 1, thumb_h, 0x404040);
}

/* ============================================================================
   [12] DESENHO — SCROLLBAR
============================================================================ */

void gui_draw_scrollbar(TScrollBar* sb) {
    if (!sb) return;

    int x, y;
    gui_get_abs_pos((TControl*)sb, &x, &y);
    int w = sb->Win.Control.Width;
    int h = sb->Win.Control.Height;

    sys_draw_rect(x, y, w, h, 0xD4D0C8);
    draw_sunken_border(x, y, w, h);

    int total_content = sb->Max + sb->PageSize;
    int thumb_h = h - 4;
    int thumb_y = y + 2;

    if (total_content > 0 && sb->Max > 0) {
        thumb_h = (sb->PageSize * h) / total_content;
        if (thumb_h < 15)     thumb_h = 15;
        if (thumb_h > h - 4)  thumb_h = h - 4;
        int track_range = (h - 4) - thumb_h;
        if (track_range < 0) track_range = 0;
        thumb_y = y + 2 + ((sb->Position * track_range) / sb->Max);
    }

    sys_draw_rect(x + 1, thumb_y, w - 2, thumb_h, sb->Win.Control.Color);
    gui_draw_raised_border(x + 1, thumb_y, w - 2, thumb_h);
}

/* ============================================================================
   [13] FILA DE EVENTOS
============================================================================ */

void gui_push_event(uint64_t event_id) {
    gui_event_queue[ev_head] = event_id;
    ev_head = (ev_head + 1) % 32;
}

uint64_t gui_pop_event(void) {
    if (ev_head == ev_tail) return 0;
    uint64_t ev = gui_event_queue[ev_tail];
    ev_tail = (ev_tail + 1) % 32;
    return ev;
}

/* ============================================================================
   [14] PROPRIEDADES — SET
============================================================================ */

void gui_set_prop(void* control_ptr, TGUIProperty prop, uint64_t value) {
    /* limpar foco global aceita ponteiro nulo */
    if (prop == PROP_SET_FOCUS && control_ptr == NULL) {
        if (g_focused_control) {
            TWinControl* old = (TWinControl*)g_focused_control;
            old->Focused = false;
        }
        g_focused_control = NULL;
        return;
    }

    if (!control_ptr) return;
    TControl* ctrl = (TControl*)control_ptr;

    switch (prop) {

        case PROP_STATE: {
            ctrl->State = (int)value;
            if (ctrl->Type == TYPE_LISTVIEW) {
                ((TListView*)control_ptr)->ItemCount = (int)value;
            }
            else if (ctrl->Type == TYPE_STRINGGRID) {
                ((TStringGrid*)control_ptr)->RowCount = (int)value;
            }
            else if (ctrl->Type == TYPE_SCROLLBAR) {
                TScrollBar* sb = (TScrollBar*)control_ptr;
                sb->Max      = (int)(value & 0xFFFFFFFF);
                sb->PageSize = (int)((value >> 32) & 0xFFFFFFFF);
            }
            else if (ctrl->Type == TYPE_WEBIMAGE) {
                TWebImage* im = (TWebImage*)control_ptr;
                im->PixW = (int)(value & 0xFFFFFFFF);
                im->PixH = (int)((value >> 32) & 0xFFFFFFFF);
            }
            else if (ctrl->Type == TYPE_IMAGE) {
                TImage* im = (TImage*)control_ptr;
                im->PixW = (int)(value & 0xFFFFFFFF);
                im->PixH = (int)((value >> 32) & 0xFFFFFFFF);
            }
            break;
        }

        case PROP_LEFT:       ctrl->Left      = (int)value;      break;
        case PROP_TOP:        ctrl->Top       = (int)value;      break;
        case PROP_WIDTH:      ctrl->Width     = (int)value;      break;
        case PROP_HEIGHT:     ctrl->Height    = (int)value;      break;
        case PROP_VISIBLE:    ctrl->Visible   = (bool)value;     break;
        case PROP_COLOR:      ctrl->Color     = (uint32_t)value; break;
        case PROP_FONT_COLOR: ctrl->FontColor = (uint32_t)value; break;  /* v4.2 */
        case PROP_ENABLED:    ctrl->Enabled   = (bool)value;     break;

        case PROP_SET_FOCUS: {
            if (g_focused_control) {
                TWinControl* old = (TWinControl*)g_focused_control;
                old->Focused = false;
            }
            g_focused_control = ctrl;
            ((TWinControl*)control_ptr)->Focused = true;
            break;
        }

        case PROP_ADD_ITEM: {
            if (ctrl->Type == TYPE_COMBOBOX_EX) {
                TComboBoxEx* cb = (TComboBoxEx*)control_ptr;
                char* text = (char*)(uintptr_t)value;
                if (cb->ItemCount < 8 && text) {
                    strncpy(cb->Items[cb->ItemCount], text, 15);
                    cb->Items[cb->ItemCount][15] = '\0';
                    cb->ItemCount++;
                    if (cb->ItemCount == 1) cb->ItemIndex = 0;
                }
            }
            break;
        }

        case PROP_ITEM_INDEX: {
            if (ctrl->Type == TYPE_LISTVIEW) {
                ((TListView*)control_ptr)->ItemIndex = (int)value;
            }
            else if (ctrl->Type == TYPE_COMBOBOX_EX) {
                TComboBoxEx* cb = (TComboBoxEx*)control_ptr;
                int idx = (int)value;
                if (idx >= 0 && idx < cb->ItemCount) cb->ItemIndex = idx;
            }
            break;
        }

        case PROP_CAPTION: {
            if (ctrl->Type == TYPE_WEBPAGE) {
                ((TWebPage*)control_ptr)->Doc = (WebDoc*)(uintptr_t)value;
                break;
            }
            char* src = (char*)(uintptr_t)value;
            if (!src) break;

            if (ctrl->Type == TYPE_LABEL) {
                strncpy(((TLabel*)control_ptr)->Graphic.Control.Caption, src, 63);
                ((TLabel*)control_ptr)->Graphic.Control.Caption[63] = '\0';
            }
            else if (ctrl->Type == TYPE_MEMO) {
                ((TMemo*)control_ptr)->TextPointer = src;
            }
            else if (ctrl->Type == TYPE_LISTVIEW) {
                ((TListView*)control_ptr)->Items = (TListViewItem*)(uintptr_t)value;
            }
            else if (ctrl->Type == TYPE_WEBIMAGE) {
                ((TWebImage*)control_ptr)->Pixels = (uint32_t*)(uintptr_t)value;
            }
            else if (ctrl->Type == TYPE_IMAGE) {
                ((TImage*)control_ptr)->Pixels = (uint32_t*)(uintptr_t)value;
            }
            else if (ctrl->Type == TYPE_STRINGGRID) {
                ((TStringGrid*)control_ptr)->Cells = (char***)(uintptr_t)value;
            }
            else {
                strncpy(ctrl->Caption, src, 63);
                ctrl->Caption[63] = '\0';
            }
            break;
        }

        case PROP_SCROLL_Y: {
            if (ctrl->Type == TYPE_MEMO)
                ((TMemo*)control_ptr)->ScrollY = (int)value;
            else if (ctrl->Type == TYPE_LISTVIEW)
                ((TListView*)control_ptr)->ScrollY = (int)value;
            else if (ctrl->Type == TYPE_SCROLLBAR)
                ((TScrollBar*)control_ptr)->Position = (int)value;
            else if (ctrl->Type == TYPE_WEBPAGE)
                ((TWebPage*)control_ptr)->ScrollY = (int)value;
            else if (ctrl->Type == TYPE_STRINGGRID)
                ((TStringGrid*)control_ptr)->ScrollY = (int)value;
            break;
        }

        case PROP_SCROLL_X: {
            if (ctrl->Type == TYPE_STRINGGRID)
                ((TStringGrid*)control_ptr)->ScrollX = (int)value;
            else if (ctrl->Type == TYPE_EDIT)
                ((TEdit*)control_ptr)->ScrollX = (int)value;
            break;
        }

        case PROP_READONLY: {
            if (ctrl->Type == TYPE_STRINGGRID)
                ((TStringGrid*)control_ptr)->ReadOnly = (bool)value;
            break;
        }

        case PROP_EDIT_CELL: {
            if (ctrl->Type == TYPE_STRINGGRID) {
                TStringGrid* g = (TStringGrid*)control_ptr;
                int r = (int)(value & 0xFFFFFFFF);
                int c = (int)((value >> 32) & 0xFFFFFFFF);
                if (r == -1 || value == 0xFFFFFFFFFFFFFFFFULL) {
                    g->EditRow = -1; g->EditCol = -1; g->EditText = NULL;
                } else {
                    g->EditRow = r; g->EditCol = c;
                }
            }
            break;
        }

        case PROP_EDIT_TEXT: {
            if (ctrl->Type == TYPE_STRINGGRID)
                ((TStringGrid*)control_ptr)->EditText = (char*)(uintptr_t)value;
            break;
        }

        case PROP_COL_WIDTH: {
            if (ctrl->Type == TYPE_STRINGGRID) {
                TStringGrid* g = (TStringGrid*)control_ptr;
                int width = (int)(value & 0xFFFFFFFF);
                int col   = (int)((value >> 32) & 0xFFFFFFFF);
                if (col >= 0 && col < 16) g->ColWidths[col] = width;
            }
            break;
        }

        case PROP_ROW_HEIGHT: {
            if (ctrl->Type == TYPE_STRINGGRID)
                ((TStringGrid*)control_ptr)->DefaultRowHeight = (int)value;
            break;
        }

        case PROP_SELECTED_CELL: {
            if (ctrl->Type == TYPE_STRINGGRID) {
                TStringGrid* g = (TStringGrid*)control_ptr;
                g->SelectedRow = (int)(value & 0xFFFFFFFF);
                g->SelectedCol = (int)((value >> 32) & 0xFFFFFFFF);
            }
            break;
        }

        case PROP_SORT: {
            if (ctrl->Type == TYPE_STRINGGRID) {
                TStringGrid* g = (TStringGrid*)control_ptr;
                g->SortDirection = (int)(value & 0xFFFFFFFF);
                g->SortColumn    = (int)((value >> 32) & 0xFFFFFFFF);
            }
            break;
        }

        case PROP_DROPDOWN: {
            if (ctrl->Type == TYPE_COMBOBOX_EX)
                ((TComboBoxEx*)control_ptr)->DroppedDown = (bool)value;
            break;
        }

        /* ---- v4.2: gestao de janela ---- */
        case PROP_WINDOW_STATE: {
            if (ctrl->Type == TYPE_FORM) {
                TForm* f = (TForm*)control_ptr;
                int st = (int)value;
                if (st == wsMinimized)      gui_form_minimize(f);
                else if (st == wsMaximized) gui_form_maximize(f);
                else                        gui_form_restore(f);
            }
            break;
        }
        case PROP_MINIMIZE:
            if (ctrl->Type == TYPE_FORM) gui_form_minimize((TForm*)control_ptr);
            break;
        case PROP_MAXIMIZE:
            if (ctrl->Type == TYPE_FORM) gui_form_toggle_maximize((TForm*)control_ptr);
            break;
        case PROP_RESTORE:
            if (ctrl->Type == TYPE_FORM) gui_form_restore((TForm*)control_ptr);
            break;

        default: break;
    }
}

/* ============================================================================
   [15] PROPRIEDADES — GET
============================================================================ */

int64_t gui_get_prop(void* control_ptr, TGUIProperty prop) {
    if (!control_ptr) return 0;
    TControl* ctrl = (TControl*)control_ptr;

    switch (prop) {
        case PROP_LEFT:       return ctrl->Left;
        case PROP_TOP:        return ctrl->Top;
        case PROP_WIDTH:      return ctrl->Width;
        case PROP_HEIGHT:     return ctrl->Height;
        case PROP_VISIBLE:    return ctrl->Visible;
        case PROP_COLOR:      return ctrl->Color;
        case PROP_FONT_COLOR: return ctrl->FontColor;
        case PROP_STATE:      return ctrl->State;
        case PROP_ENABLED:    return ctrl->Enabled;

        case PROP_ITEM_INDEX: {
            if (ctrl->Type == TYPE_LISTVIEW)
                return ((TListView*)control_ptr)->ItemIndex;
            if (ctrl->Type == TYPE_COMBOBOX_EX)
                return ((TComboBoxEx*)control_ptr)->ItemIndex;
            return -1;
        }

        case PROP_SCROLL_Y: {
            if (ctrl->Type == TYPE_MEMO)       return ((TMemo*)control_ptr)->ScrollY;
            if (ctrl->Type == TYPE_LISTVIEW)   return ((TListView*)control_ptr)->ScrollY;
            if (ctrl->Type == TYPE_SCROLLBAR)  return ((TScrollBar*)control_ptr)->Position;
            if (ctrl->Type == TYPE_WEBPAGE)    return ((TWebPage*)control_ptr)->ScrollY;
            if (ctrl->Type == TYPE_STRINGGRID) return ((TStringGrid*)control_ptr)->ScrollY;
            return 0;
        }

        case PROP_SCROLL_X: {
            if (ctrl->Type == TYPE_STRINGGRID) return ((TStringGrid*)control_ptr)->ScrollX;
            if (ctrl->Type == TYPE_EDIT)       return ((TEdit*)control_ptr)->ScrollX;
            return 0;
        }

        case PROP_CAPTION: {
            if (ctrl->Type == TYPE_MEMO)
                return (int64_t)(uintptr_t)((TMemo*)control_ptr)->TextPointer;
            if (ctrl->Type == TYPE_LISTVIEW)
                return (int64_t)(uintptr_t)((TListView*)control_ptr)->Items;
            if (ctrl->Type == TYPE_WEBIMAGE)
                return (int64_t)(uintptr_t)((TWebImage*)control_ptr)->Pixels;
            if (ctrl->Type == TYPE_IMAGE)
                return (int64_t)(uintptr_t)((TImage*)control_ptr)->Pixels;
            if (ctrl->Type == TYPE_WEBPAGE)
                return (int64_t)(uintptr_t)((TWebPage*)control_ptr)->Doc;
            if (ctrl->Type == TYPE_STRINGGRID)
                return (int64_t)(uintptr_t)((TStringGrid*)control_ptr)->Cells;
            return (int64_t)(uintptr_t)ctrl->Caption;
        }

        case PROP_SET_FOCUS:
            return (g_focused_control == control_ptr) ? 1 : 0;

        case PROP_DROPDOWN:
            if (ctrl->Type == TYPE_COMBOBOX_EX)
                return ((TComboBoxEx*)control_ptr)->DroppedDown ? 1 : 0;
            return 0;

        /* v4.2 */
        case PROP_WINDOW_STATE:
            if (ctrl->Type == TYPE_FORM) return ((TForm*)control_ptr)->WindowState;
            return 0;

        default: return 0;
    }
}

/* ============================================================================
   [16] PONTE DE STRINGS E RENDER
============================================================================ */

void gui_set_prop_string(void* control_ptr, TGUIProperty prop,
                         uint64_t str_ptr, int extra_val) {
    if (!control_ptr) return;
    TControl* ctrl = (TControl*)control_ptr;
    char* texto = (char*)(uintptr_t)str_ptr;

    if (prop == PROP_CAPTION && ctrl->Type == TYPE_COMBOBOX && texto) {
        TComboBox* combo = (TComboBox*)control_ptr;
        strncpy(combo->Win.Control.Caption, texto, 15);
        combo->Win.Control.Caption[15] = '\0';
        return;
    }

    (void)extra_val;
}

void gui_render(uint64_t form_ptr) {
    TForm* form = (TForm*)(uintptr_t)form_ptr;
    if (form) gui_draw_form(form);
}
