/* ============================================================================
   WM.H — GESTOR DE JANELAS  (v4.2)
   LBF-OS64
   
   ---------------------------------------------------------------------------
   NOVIDADES v4.2
   
   [1] ESTADO DE JANELA NO IPC. Campos novos em AppWindowInfo:
         win_state    0=normal 1=minimizado 2=maximizado
         can_min_max  permissao de mostrar os botoes
         restore_*    geometria normal, para restaurar
       Assim o Explorer sabe o estado sem falar com o app.
   
   [2] HIT-TEST CENTRAL. O teste dos botoes da barra de titulo vem de
       gui_form_titlebar_hit(). O WM deixa de ter coordenadas hardcoded.
   
   [3] MINIMIZAR. Janela interna: o pipeline salta o desenho.
       Janela externa: o Explorer salta mas mantem o botao da taskbar.
   
   [4] MAXIMIZAR PREPARADO. O estado e a geometria ficam guardados.
       Falta o blit escalado no Explorer para as janelas externas —
       o app continua a desenhar no buffer de tamanho fixo.
   
   ---------------------------------------------------------------------------
   LAYOUT DO IPC COMPARTILHADO
   
     0x4000                        AppWindowInfo[32]
     0x4000 + 32*sizeof(info)      IPC_Global_Control
   
   ATENCAO: mudar sizeof(AppWindowInfo) desloca o endereco do control.
   Todos os modulos que usam IPC_CTRL_ADDR recalculam automaticamente,
   mas e preciso RECOMPILAR tudo: kernel, explorer e todos os .elf.
   ============================================================================ */

#ifndef WM_H
#define WM_H

#include "../gui/gui.h"
#include <stdint.h>

/* ============================================================================
   [1] PROTOCOLO DE COMPOSICAO
============================================================================ */

#define MAX_EXTERNAL_APPS 32

/* Zona fisica livre estavel reservada para o IPC */
#define IPC_SHARED_ADDR  ((uint64_t)0x4000)

/* Estados de janela — mesmos valores de TWindowState do gui.h */
#define IPC_WS_NORMAL     0
#define IPC_WS_MINIMIZED  1
#define IPC_WS_MAXIMIZED  2

typedef struct {
    /* --- identidade e buffers --- */
    int      is_active;
    uint64_t buffer_ptr_0;
    uint64_t buffer_ptr_1;
    int      active_buffer;
    int      pid;

    /* --- geometria actual --- */
    int x;
    int y;
    int width;
    int height;
    char title[32];

    /* --- interacao --- */
    int local_click_x;
    int local_click_y;
    int has_click_event;

    /* --- v4.2: gestao de janela --- */
    int win_state;          /* IPC_WS_* */
    int can_min_max;        /* 1 = mostra [_] e [□] */
    int restore_x;          /* geometria normal, para restaurar */
    int restore_y;
    int restore_w;
    int restore_h;
    int geometry_saved;     /* ja guardou a geometria normal */
} AppWindowInfo;

typedef struct {
    volatile int lock;
    int active_focus_slot;
    volatile int raise_request;
    uint64_t shared_fb_ptr;
    int screen_width;
    int screen_height;
    int screen_pitch;
    int reserved[3];
} IPC_Global_Control;

/* O control fica logo apos as 32 janelas */
#define IPC_CTRL_ADDR \
    (IPC_SHARED_ADDR + (uintptr_t)(sizeof(AppWindowInfo) * MAX_EXTERNAL_APPS))

#define IPC_WINDOW_LIST ((volatile AppWindowInfo*)(uintptr_t)IPC_SHARED_ADDR)
#define IPC_CONTROL     ((volatile IPC_Global_Control*)(uintptr_t)IPC_CTRL_ADDR)

/* ============================================================================
   [2] ESTADO GLOBAL
============================================================================ */

extern TForm* g_modal_form;   /* NULL = nenhum modal activo */
extern TForm* g_active;

extern int wm_mouse_x;
extern int wm_mouse_y;
extern int wm_mouse_show;

/* ============================================================================
   [3] LOCK ATOMICO PARA RING 3
============================================================================ */

static inline void ipc_lock(volatile int* lock_ptr) {
    while (__sync_lock_test_and_set(lock_ptr, 1)) {
        __asm__ volatile("pause");
    }
}

static inline void ipc_unlock(volatile int* lock_ptr) {
    __sync_lock_release(lock_ptr);
}

/* ============================================================================
   [4] CICLO GRAFICO
============================================================================ */

void wm_init(void);
void wm_set_desktop(TForm* form);
void wm_add_window(TForm* form);
void wm_remove_window(TForm* form);
void wm_handle_mouse_event(int x, int y, int event);
void wm_handle_keyboard_event(char key);
void wm_render_pipeline(void);
void gui_render_form(TForm* form);

/* ============================================================================
   [5] GESTAO DE JANELA EXTERNA (IPC)  — v4.2
   
   Chamadas pelo Explorer quando o utilizador clica nos botoes da barra
   de titulo de uma janela de aplicacao Ring 3.
============================================================================ */

/** @brief Minimiza a janela do slot. Mantem is_active para o botao existir. */
void wm_ipc_minimize(int slot);

/** @brief Maximiza: guarda geometria e marca o estado. O Explorer escala. */
void wm_ipc_maximize(int slot);

/** @brief Volta ao normal, reponto a geometria guardada. */
void wm_ipc_restore(int slot);

/** @brief Alterna maximizado/normal. */
void wm_ipc_toggle_maximize(int slot);

/**
 * @brief Hit-test dos botoes numa janela IPC.
 * @param lx, ly coordenadas LOCAIS a janela
 * @return GUI_TB_NADA / MINIMIZAR / MAXIMIZAR / FECHAR
 */
int wm_ipc_titlebar_hit(int slot, int lx, int ly);

/**
 * @brief Posicoes dos botoes em coordenadas locais da janela.
 *        Saida -9999 quando o botao esta desactivado.
 */
void wm_ipc_button_rects(int slot,
                         int* min_x, int* max_x, int* close_x,
                         int* btn_y, int* btn_w, int* btn_h);

#endif /* WM_H */
