/* ============================================================================
   TOS_IPC.H — REGISTO E COMPOSICAO DE JANELAS DE APLICACAO  (v4.2)
   ============================================================================
   
   O wm.h e a UNICA fonte da verdade para AppWindowInfo e IPC_Global_Control.
   Este header so acrescenta o mapa de VRAM e as duas funcoes publicas.
   
   ---------------------------------------------------------------------------
   NOVIDADE v4.2
   
   Os campos de gestao de janela (win_state, can_min_max, restore_*,
   geometry_saved) passaram a existir em AppWindowInfo. O registo TEM de
   os inicializar: um slot reutilizado podia trazer win_state=1 (minimizado)
   de uma sessao anterior e a janela nascia invisivel — o botao aparecia
   na taskbar mas nada se desenhava.
   
   ---------------------------------------------------------------------------
   MAPA DE VRAM POR SLOT
   
     base = VRAM_SHARED_BASE + slot * APP_TOTAL_MEM
       +0x000000  buffer 0   8 MB
       +0x800000  buffer 1   8 MB
     
   Slot 5 -> 0x0A000000 + 5*0x1000000 = 0x0F000000
   Slot 31 -> 0x0A000000 + 31*0x1000000 = 0x29000000
   
   Total reservado: 32 * 16 MB = 512 MB de espaco virtual.
   ============================================================================ */

#ifndef TOS_IPC_H
#define TOS_IPC_H

#include "../system/liblib.h"
#include "../gui/wm.h"        /* AppWindowInfo, IPC_*, ipc_lock/unlock */

/* --- VRAM compartilhada --- */
#define VRAM_SHARED_BASE    0x0A000000ULL   /* base virtual global */
#define APP_TOTAL_MEM       0x1000000ULL    /* 16 MB por slot */
#define APP_BUFFER_SIZE     0x800000ULL     /* 8 MB por buffer */

/* Primeiro slot disponivel para aplicacoes. Os slots 0..4 sao do sistema. */
#define IPC_SLOT_APP_MIN    5

/**
 * @brief Regista a janela desta aplicacao num slot livre.
 *
 * Preenche TODOS os campos, incluindo os de gestao de janela, e so activa
 * is_active no fim — para o compositor nunca ver um slot meio preenchido.
 *
 * @param title  titulo da janela (truncado a 31 chars)
 * @param width  largura do buffer em pixels
 * @param height altura do buffer em pixels
 * @return indice do slot (>=5), ou -1 se nao houver livre
 */
int OS_IPC_RegisterApp(const char* title, int width, int height);

/**
 * @brief Copia o backbuffer local para o buffer compartilhado e troca o
 *        indice activo. O compositor do Explorer le o buffer activo.
 *
 * @param slot   indice devolvido pelo RegisterApp
 * @param width  largura em pixels
 * @param height altura em pixels
 */
void OS_IPC_FlipBuffers(int slot, int width, int height);

#endif /* TOS_IPC_H */
