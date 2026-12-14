/* ============================================================================
   TOS_IPC.C — REGISTO E COMPOSICAO DE JANELAS  (v4.2)
   ============================================================================
   
   CORRECCOES v4.2
   
   [FIX A] CAMPOS DE GESTAO DE JANELA NAO INICIALIZADOS.
       O AppWindowInfo ganhou 7 campos (win_state, can_min_max, restore_x/y/w/h,
       geometry_saved). O registo nao lhes tocava. Um slot reutilizado podia
       trazer win_state=1 (MINIMIZADO) de uma sessao anterior: a janela nascia
       invisivel, o botao aparecia na taskbar mas nada se desenhava.
       
       Era exactamente o sintoma "clico no menu, o botao surge, a janela nao".
       
       Agora o registo limpa o slot INTEIRO antes de preencher, e define
       explicitamente win_state=0 (normal) e can_min_max=1 (tres botoes).
   
   [FIX B] ORDEM DE PUBLICACAO.
       O Explorer corre noutro processo e le o IPC concorrentemente. O
       Coletar_Slots_Inativos saneia qualquer slot com estado inconsistente.
       Por isso is_active e o ULTIMO campo a ser escrito: enquanto ele for 0,
       o coletor considera o slot livre e nao mexe. So quando esta tudo
       preenchido e que o slot se torna visivel.
       
       Antes, width/height eram escritos primeiro e is_active por ultimo,
       mas o pid vinha no meio — havia uma janela em que o coletor via
       (pid!=0, is_active=0, width>0) e zerava tudo.
   
   [FIX C] VALIDACAO DE PARAMETROS.
       width/height <= 0 ou maiores que o buffer faziam o FlipBuffers
       escrever fora dos 8 MB. Agora recusamos no registo.
   
   [FIX D] FLIP COM CLAMP.
       O memcpy usava width*height*4 sem verificar contra APP_BUFFER_SIZE.
       Uma janela grande demais corrompia o buffer seguinte.
   
   [FIX E] SLOT REVALIDADO NO FLIP.
       Se o processo morreu e o slot foi saneado, o Flip escrevia em
       buffers zerados. Agora confirma pid e is_active antes de copiar.
   ============================================================================ */

#include "TOS_IPC.h"
#include "../system/string.h"
#include "../system/graphics.h"
#include "../system/liblib.h"

/* ============================================================================
   [1] CONSTANTES INTERNAS
============================================================================ */

/* Limite de pixels que cabem num buffer de 8 MB a 32 bpp */
#define MAX_PIXELS_POR_BUFFER  (APP_BUFFER_SIZE / 4ULL)

/* Cascata visual: cada nova janela desloca-se um pouco */
#define CASCATA_X_BASE   150
#define CASCATA_Y_BASE   100
#define CASCATA_PASSO     20
#define CASCATA_MAX      12      /* depois de 12 volta ao inicio */

/* ============================================================================
   [2] HELPERS
============================================================================ */

/* Zera o slot por completo. Fazer isto ANTES de preencher garante que
   nenhum campo traz lixo de uma sessao anterior. */
static void Limpar_Slot(int i) {
    volatile AppWindowInfo* w = &IPC_WINDOW_LIST[i];

    w->is_active       = 0;      /* primeiro: o coletor deixa de olhar */
    w->pid             = 0;
    w->buffer_ptr_0    = 0;
    w->buffer_ptr_1    = 0;
    w->active_buffer   = 0;
    w->x               = 0;
    w->y               = 0;
    w->width           = 0;
    w->height          = 0;
    w->title[0]        = '\0';

    w->local_click_x   = 0;
    w->local_click_y   = 0;
    w->has_click_event = 0;

    /* [FIX A] gestao de janela — era isto que faltava */
    w->win_state       = IPC_WS_NORMAL;
    w->can_min_max     = 0;
    w->restore_x       = 0;
    w->restore_y       = 0;
    w->restore_w       = 0;
    w->restore_h       = 0;
    w->geometry_saved  = 0;
}

/* ============================================================================
   [3] REGISTO
============================================================================ */

int OS_IPC_RegisterApp(const char* title, int width, int height) {
    /* [FIX C] validacao de parametros */
    if (width <= 0 || height <= 0) return -1;
    if ((unsigned long long)width * (unsigned long long)height
        > MAX_PIXELS_POR_BUFFER) return -1;
    if (!title) title = "Aplicacao";

    int meu_pid = sys_get_pid();
    if (meu_pid <= 0) return -1;

    ipc_lock(&IPC_CONTROL->lock);

    for (int i = IPC_SLOT_APP_MIN; i < MAX_EXTERNAL_APPS; i++) {
        /* Um slot esta livre se nao tem processo dono. Testamos pid
           primeiro porque is_active pode estar 1 com pid 0 (estado
           inconsistente que o coletor ainda nao saneou). */
        if (IPC_WINDOW_LIST[i].pid != 0) continue;
        if (IPC_WINDOW_LIST[i].is_active) continue;

        /* --- [FIX B] limpa tudo antes de preencher --- */
        Limpar_Slot(i);

        volatile AppWindowInfo* w = &IPC_WINDOW_LIST[i];

        /* geometria em cascata */
        int vi = (i - IPC_SLOT_APP_MIN) % CASCATA_MAX;
        w->x      = CASCATA_X_BASE + vi * CASCATA_PASSO;
        w->y      = CASCATA_Y_BASE + vi * CASCATA_PASSO;
        w->width  = width;
        w->height = height;

        /* buffers de VRAM */
        uint64_t base = VRAM_SHARED_BASE + ((uint64_t)i * APP_TOTAL_MEM);
        w->buffer_ptr_0  = base;
        w->buffer_ptr_1  = base + APP_BUFFER_SIZE;
        w->active_buffer = 0;

        /* interacao */
        w->local_click_x   = 0;
        w->local_click_y   = 0;
        w->has_click_event = 0;

        /* [FIX A] gestao de janela: nasce NORMAL e com os tres botoes */
        w->win_state      = IPC_WS_NORMAL;
        w->can_min_max    = 1;
        w->geometry_saved = 0;
        w->restore_x      = w->x;
        w->restore_y      = w->y;
        w->restore_w      = width;
        w->restore_h      = height;

        /* identidade */
        strncpy((char*)w->title, title, 31);
        w->title[31] = '\0';
        w->pid = meu_pid;

        /* barreira: garante que tudo acima chegou a memoria antes de
           publicar o slot. Sem isto o compositor podia ver is_active=1
           com os outros campos ainda em cache de escrita. */
        __asm__ volatile("mfence" ::: "memory");

        /* [FIX B] PUBLICACAO: ultimo campo a ser escrito */
        w->is_active = 1;

        __asm__ volatile("mfence" ::: "memory");

        graphics_set_slot(i);

        ipc_unlock(&IPC_CONTROL->lock);
        return i;
    }

    ipc_unlock(&IPC_CONTROL->lock);
    return -1;
}

/* ============================================================================
   [4] FLIP DE BUFFERS
============================================================================ */

void OS_IPC_FlipBuffers(int slot, int width, int height) {
    if (slot < IPC_SLOT_APP_MIN || slot >= MAX_EXTERNAL_APPS) return;

    /* [FIX E] revalida: o slot pode ter sido saneado se o processo morreu */
    if (!IPC_WINDOW_LIST[slot].is_active) return;
    if (IPC_WINDOW_LIST[slot].pid != sys_get_pid()) return;

    if (width <= 0 || height <= 0) return;

    /* [FIX D] clamp ao tamanho do buffer */
    unsigned long long bytes =
        (unsigned long long)width * (unsigned long long)height * 4ULL;
    if (bytes > APP_BUFFER_SIZE) bytes = APP_BUFFER_SIZE;

    int back_idx = (IPC_WINDOW_LIST[slot].active_buffer == 0) ? 1 : 0;

    uint8_t* shared = (back_idx == 0)
        ? (uint8_t*)(uintptr_t)IPC_WINDOW_LIST[slot].buffer_ptr_0
        : (uint8_t*)(uintptr_t)IPC_WINDOW_LIST[slot].buffer_ptr_1;

    uint8_t* local = graphics_get_buffer();
    if (!shared || !local) return;

    memcpy(shared, local, (size_t)bytes);

    /* barreira antes de publicar o novo indice: o compositor so deve ler
       o buffer depois de os pixels estarem todos la. */
    __asm__ volatile("mfence" ::: "memory");

    IPC_WINDOW_LIST[slot].active_buffer = back_idx;
}
