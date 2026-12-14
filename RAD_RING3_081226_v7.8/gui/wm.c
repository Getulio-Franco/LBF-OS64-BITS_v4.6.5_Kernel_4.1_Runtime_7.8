/* ============================================================================
   WM.C — GESTOR DE JANELAS  (v4.2)
   LBF-OS64
   
   ORGANIZACAO
   
     [1] Includes e estado
     [2] Ciclo de vida: init, add, remove, desktop
     [3] Gestao de janela INTERNA (TForm)
     [4] Gestao de janela EXTERNA (IPC)
     [5] Rato: down / move / up
     [6] Teclado
     [7] Render
   
   ---------------------------------------------------------------------------
   CORRECCOES v4.2
   
   [A] HIT-TEST CENTRAL. O teste dos botoes era hardcoded:
           if (local_y >= 6 && local_y <= 22 && local_x >= win_w-22 ...)
       Isso so conhecia o [X]. Agora usa gui_form_titlebar_hit(), que
       devolve qual dos tres botoes foi atingido.
   
   [B] MINIMIZAR. Janela interna: WindowState=wsMinimized e o pipeline
       salta. O foco passa para a proxima janela visivel.
   
   [C] MAXIMIZAR. Guarda a geometria normal antes de mudar o estado.
       Para janelas internas o Width/Height mantem-se (o buffer do app
       tem tamanho fixo); quem escala e o compositor.
   
   [D] ARRASTO BLOQUEADO EM MAXIMIZADO. Arrastar uma janela maximizada
       nao faz sentido e produzia comportamento estranho.
   
   [E] REMOVIDO O HOTFIX QUE MOVIA FORMS PARA 0,0. Aquele bloco:
           if (g_active && !g_active->Win.Draggable && ...) { Left=0; Top=0; }
       reposicionava qualquer form nao-arrastavel a cada movimento do
       rato. Era um efeito colateral perigoso; agora so o modal e
       protegido, e por nao ser arrastavel — nao por teleport.
   ============================================================================ */

#include <stddef.h>
#include "wm.h"
#include "z_order.h"
#include "../gui/gui.h"
#include "../system/graphics.h"
#include "../events/cursor_engine.h"

/* Prototipos do motor de eventos do GUI */
extern void gui_process_press(TForm* form, int x, int y);
extern void gui_process_hover(TForm* form, int x, int y);
extern void gui_process_release(TForm* form, int x, int y);
extern void gui_process_key(TForm* form, char key);
extern void gui_render_control(TControl* ctrl);

extern int screen_w;
extern int screen_h;

/* ============================================================================
   [1] ESTADO
============================================================================ */

static TForm* g_desktop = NULL;
TForm* g_active     = NULL;
TForm* g_modal_form = NULL;

static int dragging = 0;
static int drag_offset_x = 0;
static int drag_offset_y = 0;

int wm_mouse_x = 0;
int wm_mouse_y = 0;
int wm_mouse_show = 1;

/* ============================================================================
   [2] CICLO DE VIDA
============================================================================ */

void wm_init(void) {
    z_order_init();
    g_desktop    = NULL;
    g_active     = NULL;
    g_modal_form = NULL;
    dragging     = 0;
    drag_offset_x = 0;
    drag_offset_y = 0;
}

void wm_set_desktop(TForm* form) {
    if (!form) return;
    g_desktop = form;
}

void wm_add_window(TForm* form) {
    if (!form || form == g_desktop) return;
    z_order_add(form);
    g_active = form;
}

/* Escolhe a proxima janela activa, saltando as minimizadas. */
static void Escolher_Proximo_Foco(TForm* excluida) {
    g_active = NULL;
    int count = z_order_get_count();
    for (int i = count - 1; i >= 0; i--) {
        TForm* f = z_order_get_at(i);
        if (!f || f == excluida || f == g_desktop) continue;
        if (!f->Win.Control.Visible) continue;
        if (f->WindowState == wsMinimized) continue;
        g_active = f;
        return;
    }
}

void wm_remove_window(TForm* form) {
    if (!form || form == g_desktop) return;
    if (g_modal_form == form) g_modal_form = NULL;
    z_order_remove_form(form);
    if (g_active == form) Escolher_Proximo_Foco(form);
}

/* ============================================================================
   [3] GESTAO DE JANELA INTERNA (TForm)
============================================================================ */

static void Form_Minimizar(TForm* f) {
    if (!f || !f->CanMinimize) return;
    gui_form_minimize(f);
    if (g_active == f) Escolher_Proximo_Foco(f);
}

static void Form_Toggle_Maximizar(TForm* f) {
    if (!f || !f->CanMaximize) return;
    gui_form_toggle_maximize(f);
    /* ao maximizar ganha foco; ao restaurar mantem */
    g_active = f;
    z_order_bring_to_front(f);
}

/* ============================================================================
   [4] GESTAO DE JANELA EXTERNA (IPC)
   
   O app desenha num buffer de tamanho FIXO. Por isso:
     - minimizar: so muda o estado; o Explorer salta o desenho
     - maximizar: guarda a geometria e muda o estado; o Explorer
                  escala o blit e mapeia os cliques inversamente
   
   Em nenhum caso mexemos em width/height do buffer.
============================================================================ */

static bool Slot_Valido(int slot) {
    if (slot < 0 || slot >= MAX_EXTERNAL_APPS) return false;
    if (IPC_WINDOW_LIST[slot].pid == 0) return false;
    if (!IPC_WINDOW_LIST[slot].is_active) return false;
    return true;
}

static void IPC_Guardar_Geometria(int slot) {
    volatile AppWindowInfo* w = &IPC_WINDOW_LIST[slot];
    if (w->geometry_saved) return;
    w->restore_x = w->x;
    w->restore_y = w->y;
    w->restore_w = w->width;
    w->restore_h = w->height;
    w->geometry_saved = 1;
}

void wm_ipc_minimize(int slot) {
    if (!Slot_Valido(slot)) return;
    ipc_lock(&IPC_CONTROL->lock);
    IPC_Guardar_Geometria(slot);
    IPC_WINDOW_LIST[slot].win_state = IPC_WS_MINIMIZED;
    /* is_active fica 1: o botao da taskbar tem de continuar a existir */
    if (IPC_CONTROL->active_focus_slot == slot)
        IPC_CONTROL->active_focus_slot = -1;
    ipc_unlock(&IPC_CONTROL->lock);
}

void wm_ipc_maximize(int slot) {
    if (!Slot_Valido(slot)) return;
    ipc_lock(&IPC_CONTROL->lock);
    IPC_Guardar_Geometria(slot);
    IPC_WINDOW_LIST[slot].win_state = IPC_WS_MAXIMIZED;
    IPC_CONTROL->active_focus_slot = slot;
    ipc_unlock(&IPC_CONTROL->lock);
}

void wm_ipc_restore(int slot) {
    if (!Slot_Valido(slot)) return;
    ipc_lock(&IPC_CONTROL->lock);
    volatile AppWindowInfo* w = &IPC_WINDOW_LIST[slot];
    if (w->geometry_saved) {
        w->x = w->restore_x;
        w->y = w->restore_y;
        /* width/height do buffer nunca mudaram, mas repomos por seguranca */
        if (w->restore_w > 0) w->width  = w->restore_w;
        if (w->restore_h > 0) w->height = w->restore_h;
    }
    w->win_state = IPC_WS_NORMAL;
    IPC_CONTROL->active_focus_slot = slot;
    ipc_unlock(&IPC_CONTROL->lock);
}

void wm_ipc_toggle_maximize(int slot) {
    if (!Slot_Valido(slot)) return;
    if (IPC_WINDOW_LIST[slot].win_state == IPC_WS_MAXIMIZED)
        wm_ipc_restore(slot);
    else
        wm_ipc_maximize(slot);
}

void wm_ipc_button_rects(int slot,
                         int* min_x, int* max_x, int* close_x,
                         int* btn_y, int* btn_w, int* btn_h) {
    if (btn_w) *btn_w = GUI_TB_BTN_W;
    if (btn_h) *btn_h = GUI_TB_BTN_H;
    if (btn_y) *btn_y = GUI_TB_BTN_TOP;

    if (slot < 0 || slot >= MAX_EXTERNAL_APPS) {
        if (min_x) *min_x = -9999;
        if (max_x) *max_x = -9999;
        if (close_x) *close_x = -9999;
        return;
    }

    int w  = IPC_WINDOW_LIST[slot].width;
    int cx = w - GUI_TB_RIGHT_PAD - GUI_TB_BTN_W;
    int mx = cx - GUI_TB_BTN_GAP - GUI_TB_BTN_W;
    int nx = mx - GUI_TB_BTN_GAP - GUI_TB_BTN_W;

    /* can_min_max decide se os dois botoes extra aparecem.
       Valor 0 (apps antigos, estrutura a zeros) mantem so o [X],
       para compatibilidade com binarios nao recompilados. */
    int pode = IPC_WINDOW_LIST[slot].can_min_max;

    if (close_x) *close_x = cx;
    if (max_x)   *max_x   = pode ? mx : -9999;
    if (min_x)   *min_x   = pode ? nx : -9999;
}

int wm_ipc_titlebar_hit(int slot, int lx, int ly) {
    if (slot < 0 || slot >= MAX_EXTERNAL_APPS) return GUI_TB_NADA;
    if (ly < GUI_TB_BTN_TOP || ly > GUI_TB_BTN_TOP + GUI_TB_BTN_H)
        return GUI_TB_NADA;

    int nx, mx, cx, by, bw, bh;
    wm_ipc_button_rects(slot, &nx, &mx, &cx, &by, &bw, &bh);

    if (lx >= cx && lx < cx + bw) return GUI_TB_FECHAR;
    if (mx > -9000 && lx >= mx && lx < mx + bw) return GUI_TB_MAXIMIZAR;
    if (nx > -9000 && lx >= nx && lx < nx + bw) return GUI_TB_MINIMIZAR;
    return GUI_TB_NADA;
}

/* ============================================================================
   [5] RATO
============================================================================ */

/* Resolve o alvo do evento, respeitando o bloqueio modal.
   Devolve NULL se o evento deve ser consumido sem agir. */
static TForm* Resolver_Alvo(int x, int y, int event) {
    TForm* target = z_order_find_at(x, y);

    if (!target && g_desktop) {
        int dx = g_desktop->Win.Control.Left;
        int dy = g_desktop->Win.Control.Top;
        int dw = g_desktop->Win.Control.Width;
        int dh = g_desktop->Win.Control.Height;
        if (x >= dx && x <= dx + dw && y >= dy && y <= dy + dh)
            target = g_desktop;
    }

    /* Bloqueio modal: fora do rect consome, dentro so o modal existe */
    if (g_modal_form) {
        int mx = g_modal_form->Win.Control.Left;
        int my = g_modal_form->Win.Control.Top;
        int mw = g_modal_form->Win.Control.Width;
        int mh = g_modal_form->Win.Control.Height;
        bool inside = (x >= mx && x <= mx + mw && y >= my && y <= my + mh);

        if (!inside) {
            if (event == EVENT_MOUSE_UP) {
                dragging = 0;
                if (g_active) g_active->IsDragging = 0;
            }
            return NULL;
        }
        return g_modal_form;
    }

    return target;
}

static void Tratar_Mouse_Down(TForm* target, int x, int y) {
    if (!target) return;

    if (target != g_desktop) {
        g_active = target;
        z_order_bring_to_front(target);
    } else {
        g_active = NULL;
    }

    if (target->BorderStyle == bsNone) {
        gui_process_press(target, x, y);
        return;
    }

    int topo = target->Win.Control.Top;
    if (y < topo || y > topo + GUI_TB_ALTURA) {
        gui_process_press(target, x, y);
        return;
    }

    /* --- barra de titulo --- */
    int lx = x - target->Win.Control.Left;
    int ly = y - topo;

    int hit = gui_form_titlebar_hit(target, lx, ly);

    if (hit == GUI_TB_FECHAR) {
        if (target != g_modal_form) wm_remove_window(target);
        return;
    }
    if (hit == GUI_TB_MAXIMIZAR) {
        Form_Toggle_Maximizar(target);
        return;
    }
    if (hit == GUI_TB_MINIMIZAR) {
        Form_Minimizar(target);
        return;
    }

    /* arrasto: so no estado normal */
    if (target->Win.Draggable && target->WindowState != wsMaximized) {
        dragging = 1;
        target->IsDragging = 1;
        target->DragOffsetX = lx;
        target->DragOffsetY = ly;
        drag_offset_x = lx;
        drag_offset_y = ly;
    }
}

static void Tratar_Mouse_Move(TForm* target, int x, int y) {
    if (dragging && g_active && g_active != g_desktop &&
        g_active->Win.Draggable &&
        g_active->WindowState != wsMaximized) {

        int nx = x - drag_offset_x;
        int ny = y - drag_offset_y;

        /* limita para a barra de titulo ficar sempre alcancavel */
        if (ny < 0) ny = 0;
        if (screen_h > 0 && ny > screen_h - 30) ny = screen_h - 30;
        int ww = g_active->Win.Control.Width;
        if (nx < -(ww - 60)) nx = -(ww - 60);
        if (screen_w > 0 && nx > screen_w - 60) nx = screen_w - 60;

        g_active->Win.Control.Left = nx;
        g_active->Win.Control.Top  = ny;
        return;
    }

    if (target) gui_process_hover(target, x, y);
}

static void Tratar_Mouse_Up(TForm* target, int x, int y) {
    dragging = 0;
    if (g_active) g_active->IsDragging = 0;

    if (target)       gui_process_release(target, x, y);
    else if (g_active) gui_process_release(g_active, x, y);
}

void wm_handle_mouse_event(int x, int y, int event) {
    wm_mouse_x = x;
    wm_mouse_y = y;

    TForm* target = Resolver_Alvo(x, y, event);

    switch (event) {
        case EVENT_MOUSE_DOWN: Tratar_Mouse_Down(target, x, y); break;
        case EVENT_MOUSE_MOVE: Tratar_Mouse_Move(target, x, y); break;
        case EVENT_MOUSE_UP:   Tratar_Mouse_Up(target, x, y);   break;
        default: break;
    }
}

/* ============================================================================
   [6] TECLADO
============================================================================ */

void wm_handle_keyboard_event(char key) {
    if (g_modal_form) {
        gui_process_key(g_modal_form, key);
        return;
    }
    if (!g_active) return;
    if (g_active->WindowState == wsMinimized) return;
    gui_process_key(g_active, key);
}

/* ============================================================================
   [7] RENDER
============================================================================ */

void gui_render_form(TForm* form) {
    if (!form || !form->Win.Control.Visible) return;
    if (form->WindowState == wsMinimized) return;      /* v4.2 */

    /* PASSO 1: form e filhos na ordem normal */
    gui_render_control(&form->Win.Control);
    for (int i = 0; i < form->ControlCount; i++)
        if (form->Controls[i]) gui_render_control(form->Controls[i]);

    /* PASSO 2: popups de ComboBoxEx por cima de tudo */
    for (int i = 0; i < form->ControlCount; i++) {
        TControl* c = form->Controls[i];
        if (!c || !c->Visible) continue;
        if (c->Type == TYPE_COMBOBOX_EX)
            gui_draw_combobox_ex_popup((TComboBoxEx*)c);
    }
}

void wm_render_pipeline(void) {
    if (g_desktop && g_desktop->Win.Control.Visible)
        gui_render_form(g_desktop);

    int count = z_order_get_count();
    for (int i = 0; i < count; i++) {
        TForm* f = z_order_get_at(i);
        if (!f || f == g_desktop) continue;
        if (!f->Win.Control.Visible) continue;
        if (f->WindowState == wsMinimized) continue;   /* v4.2 */
        gui_render_form(f);
    }
}
