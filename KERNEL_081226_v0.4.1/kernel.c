/**
 * ============================================================================
 * KERNEL MAIN — PONTO DE ENTRADA DO SISTEMA OPERACIONAL
 * LBF-OS64  |  Kernel 4.1
 * ============================================================================
 *
 * ---------------------------------------------------------------------------
 * [FIX 4.1-A] REGRESSAO DO ECRA PRETO CORRIGIDA
 * ---------------------------------------------------------------------------
 * A revisao 4.0 separou vmm_init_identity() e heap_init() em blocos K_TRY
 * distintos, cada um com "for(;;) cli; hlt" no K_EXCEPT.
 *
 * O codigo ORIGINAL tinha os dois juntos:
 *     K_TRY { vmm_init_identity(); heap_init(); }
 *     K_EXCEPT { ... }
 *     K_END_TRY
 *     <- continua aqui mesmo se houve excepcao
 *
 * O K_TRY captura e CONTINUA depois do K_END_TRY. Se o VMM lancava excecao
 * a meio (mapeamento do framebuffer, por exemplo), o heap_init corria na
 * mesma e o sistema seguia com paginacao parcial — funcionava.
 *
 * Com os hlt, passou a morrer em silencio: ecra preto, modo VGA por
 * configurar, janela pequena quadrada. Intermitente porque a excecao do
 * VMM tambem e intermitente.
 *
 * Agora: excecao no VMM e AVISO, nao fatal. O arranque continua e o
 * boot_mark('V') no canto diz que aconteceu. So o heap e fatal — sem
 * heap nada funciona.
 *
 * ---------------------------------------------------------------------------
 * [FIX 4.1-B] boot_mark DESDE O INICIO
 * ---------------------------------------------------------------------------
 * Um caracter no canto superior direito (coluna 79, linha 0) marca cada
 * ponto do arranque. Nao depende de video, heap, serial nem string — so
 * do identity map da regiao baixa. Se o sistema parar, o caracter diz
 * exactamente onde.
 *
 *   1..5  fases da CPU        6..7  PMM e E820
 *   8     VMM ok              V     excecao no VMM (aviso)
 *   9     heap ok             H     heap falhou (fatal)
 *   A     BGA detectado       B     BGA ausente apos 3 tentativas
 *   C     video_init ok       F     fb_raw invalido
 *   D     desktop ok          P     PCI/PS2
 *   S     SATA                M     FAT32 montado
 *   U     USB                 A     audio
 *   N     rede                T     tarefas criadas
 *   Z     arranque completo
 *
 * ---------------------------------------------------------------------------
 * [FIX 4.1-C] SONDA BGA COM REPETICAO
 * ---------------------------------------------------------------------------
 * bga_is_available() le o ID pelas portas 0x01CE/0x01CF. Se a primeira
 * leitura devolver 0xFFFF (I/O ainda nao habilitado no comando PCI, ou
 * timing do emulador), o modo 1900x985 nunca era aplicado e o ecra ficava
 * em VGA texto — a "janela pequena quadrada".
 *
 * Agora tentamos 3 vezes com um intervalo curto entre elas.
 *
 * ---------------------------------------------------------------------------
 * [FIX 4.1-D] VALIDACAO DO fb_raw
 * ---------------------------------------------------------------------------
 * Se *(uint32_t*)0x508 for 0 ou 0xFFFFFFFF, o bootloader nao preencheu o
 * endereco do LFB. Nesse caso o video_init escreveria em RAM valida ou
 * em area nao mapeada. Registamos e marcamos 'F'.
 *
 * ---------------------------------------------------------------------------
 * CORRECCOES ESTRUTURAIS DE 4.0 (mantidas)
 * ---------------------------------------------------------------------------
 * [1] ADAPTADOR AHCI -> STORAGE sem cast. O cast escondia duas
 *     incompatibilidades: assinatura (3 vs 4 parametros, argumentos
 *     deslizavam e o DMA recebia lixo) e retorno (1=ok vs 0=ok).
 *     Era a causa do "[AHCI] CTBA divergente" e do "rc=0 FALHA".
 * [2] write_fn registado: era NULL, o SATA nunca teve escrita.
 * [3] ehci_bus_ready() condicional ao sucesso do init.
 * [4] fat32_mount devolve 1=sucesso; o teste == 0 estava invertido.
 * [5] hda_dma_poll so com g_audio_server != NULL.
 * ============================================================================
 */

/* --- Sistema e Memoria --- */
#include "mem/gdt.h"
#include "mem/pmm.h"
#include "mem/vmm.h"
#include "mem/heap.h"
#include "mem/e820.h"

/* --- Hardware e Arquitectura --- */
#include "drivers/idt.h"
#include "drivers/timer.h"
#include "drivers/keyboard.h"
#include "drivers/syscall.h"
#include "drivers/hw/ps2.h"
#include "drivers/pci/barramento_pci.h"
#include "drivers/kernel_try.h"

/* --- Video e Interface --- */
#include "drivers/video.h"
#include "drivers/desktop.h"
#include "drivers/mouse.h"
#include "drivers/double_buffering.h"
#include "drivers/bga.h"

/* --- Processos e Apps --- */
#include "drivers/proc.h"
#include "drivers/apps.h"
#include "drivers/shell/shell.h"
#include "include/elf.h"

/* --- Armazenamento e Filesystem --- */
#include "drivers/vfs.h"
#include "fs/fat32.h"
#include "util/string.h"
#include "drivers/hw/disk.h"
#include "drivers/hw/ahci_pci.h"
#include "drivers/hw/ahci_vmm.h"
#include "drivers/hw/ahci_reset.h"
#include "drivers/hw/ahci_mem.h"
#include "drivers/hw/ahci_cmd.h"
#include "drivers/hw/ahci_hal.h"
#include "drivers/pd/storage.h"
#include "drivers/pd/ehci_pci.h"
#include "drivers/pd/ehci_core.h"
#include "drivers/pd/ehci_storage.h"

/* --- Audio e Rede --- */
#include "drivers/audio/ac97_pci.h"
#include "drivers/audio/hda_pci.h"
#include "drivers/audio/hda_corb_rirb.h"
#include "drivers/audio/hda_codec.h"
#include "drivers/audio/hda_dma.h"
#include "drivers/audio/audio_server.h"
#include "drivers/net/net_driver_e1000.h"
#include "drivers/net/net_pci.h"

/* ============================================================================
   [1] GLOBAIS
============================================================================ */

__attribute__((aligned(16))) uint8_t kernel_stack[16384];
uint64_t stack_top = (uint64_t)&kernel_stack[16384];

uint8_t boot_sector[512];
__attribute__((aligned(4096))) static uint8_t teste_mbr_buffer[512];

extern volatile int vga_ring0_enabled;
extern void db_swap_buffers(void);
extern void desktop_update(void);

extern int  fat32_mount(uint8_t dev_id);
extern void fat32_test_early_write(void);

/* ============================================================================
   [2] AUDIO
============================================================================ */

static hda_hardware_context_t hw;
static hda_corb_rirb_t        ring;
static hda_codec_t            codec;
static hda_dma_stream_t       dma;
static audio_server_t         audio_server;

audio_server_t* g_audio_server = NULL;
ac97_hardware_context_t ac97_ctx;

/* ============================================================================
   [3] ADAPTADOR AHCI -> STORAGE
   
   storage.h:  int (*)(uint32_t lba, uint32_t count, void* buf)
               1 = sucesso, 0 = falha
   ahci_hal.h: int ahci_hal_ler(uint8_t dev_id, uint64_t lba,
                                uint32_t count, void* buf)
               0 = sucesso, negativo = falha
   
   Incompativeis em argumentos E em retorno. NUNCA usar cast para adaptar
   assinaturas de funcao: silencia o aviso e desloca os argumentos.
============================================================================ */

#define SATA_DEV_LOGICO   0

static int sata_stor_read(uint32_t lba, uint32_t count, void* buffer) {
    int rc = ahci_hal_ler(SATA_DEV_LOGICO, (uint64_t)lba, count, buffer);
    return (rc == 0) ? 1 : 0;
}

static int sata_stor_write(uint32_t lba, uint32_t count, const void* buffer) {
    int rc = ahci_hal_escrever(SATA_DEV_LOGICO, (uint64_t)lba, count, buffer);
    return (rc == 0) ? 1 : 0;
}

/* ============================================================================
   [4] MARCADOR DE PROGRESSO NO CANTO
   
   [FIX 4.1-B] Um caracter na coluna 79 da linha 0. Nao depende de nada
   alem do identity map. Se o arranque parar, isto diz onde.
   
   Escrevemos tambem na coluna 78 uma barra vertical para separar do log.
============================================================================ */

#define VGA_MEM     ((volatile uint16_t*)0xB8000)
#define VGA_COLS    80

static void boot_mark(char c, uint8_t attr) {
    VGA_MEM[78] = (uint16_t)((attr << 8) | '|');
    VGA_MEM[79] = (uint16_t)((attr << 8) | (uint8_t)c);
}

/* ============================================================================
   [5] SPLASH DE ARRANQUE
============================================================================ */

#define BOOT_N_FASES   11

typedef struct {
    const char* nome;
    uint64_t    tsc_ini;
    uint64_t    tsc_fim;
    int         estado;      /* 0 pendente, 1 ok, 2 falhou, 3 ausente */
} boot_fase_t;

static boot_fase_t g_boot[BOOT_N_FASES] = {
    { "Arquitectura da CPU",        0,0,0 },
    { "Memoria fisica e paginacao", 0,0,0 },
    { "Heap do kernel",             0,0,0 },
    { "Video e interface",          0,0,0 },
    { "Barramentos PCI e PS2",      0,0,0 },
    { "Discos SATA",                0,0,0 },
    { "Sistema de arquivos",        0,0,0 },
    { "Discos USB",                 0,0,0 },
    { "Audio",                      0,0,0 },
    { "Rede",                       0,0,0 },
    { "Tarefas do sistema",         0,0,0 }
};

static uint64_t g_boot_tsc0 = 0;
static int      g_boot_video_pronto = 0;

static inline uint64_t boot_tsc(void) {
    uint32_t lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}

/* --- helpers locais, sem depender do util/string --- */
static void bs_num(char* d, int cap, uint64_t v) {
    char t[24]; int n = 0;
    if (cap < 2) return;
    if (v == 0) { d[0]='0'; d[1]='\0'; return; }
    while (v > 0 && n < 23) { t[n++] = (char)('0' + (v % 10)); v /= 10; }
    int i = 0;
    while (n > 0 && i < cap-1) d[i++] = t[--n];
    d[i] = '\0';
}
static int bs_strlen(const char* s) { int i=0; while(s&&s[i])i++; return i; }

/* ---------------------------------------------------------------------------
   5.1 VGA TEXTO — cobre a janela antes do video existir
--------------------------------------------------------------------------- */

static void vga_linha(int linha, const char* txt, uint8_t attr) {
    if (linha < 0 || linha > 24) return;
    volatile uint16_t* p = VGA_MEM + linha * VGA_COLS;
    int c = 0;
    for (; c < VGA_COLS; c++) p[c] = (uint16_t)((attr << 8) | ' ');
    c = 0;
    while (txt[c] && c < VGA_COLS - 1) {
        p[c] = (uint16_t)((attr << 8) | (uint8_t)txt[c]);
        c++;
    }
}

static void splash_texto(int fase, const char* extra) {
    char l[80];
    int i = 0;

    vga_linha(22, "LBF-OS 64  |  Kernel 4.1  |  a iniciar o sistema", 0x1F);

    /* linha 23: fase actual */
    {
        char n[16];
        const char* pre = "  [";
        while (*pre && i<78) l[i++] = *pre++;
        bs_num(n,sizeof(n),(uint64_t)fase);
        for (int k=0; n[k] && i<78; k++) l[i++]=n[k];
        if (i<78) l[i++]='/';
        bs_num(n,sizeof(n),BOOT_N_FASES);
        for (int k=0; n[k] && i<78; k++) l[i++]=n[k];
        if (i<78) l[i++]=']';
        if (i<78) l[i++]=' ';
        const char* nm = g_boot[fase-1].nome;
        while (*nm && i<78) l[i++] = *nm++;
        if (extra && *extra) {
            if (i<78) l[i++]=' ';
            if (i<78) l[i++]='-';
            if (i<78) l[i++]=' ';
            while (*extra && i<78) l[i++] = *extra++;
        }
        l[i]='\0';
    }
    vga_linha(23, l, 0x1E);

    /* linha 24: barra em caracteres */
    {
        int feitos = (fase * 60) / BOOT_N_FASES;
        char b[80];
        int k = 0;
        b[k++]=' '; b[k++]=' '; b[k++]='[';
        for (int j=0;j<60;j++) b[k++] = (j<feitos) ? '#' : '.';
        b[k++]=']'; b[k++]=' ';
        char n[16];
        bs_num(n,sizeof(n),(uint64_t)(fase*100/BOOT_N_FASES));
        for (int j=0;n[j]&&k<78;j++) b[k++]=n[j];
        if (k<78) b[k++]='%';
        b[k]='\0';
        vga_linha(24, b, 0x1B);
    }
}

/* ---------------------------------------------------------------------------
   5.2 GRAFICO — a partir do video_init
--------------------------------------------------------------------------- */

static void bs_ret(int x,int y,int w,int h,uint32_t c){
    if(w>0&&h>0) draw_rect(x,y,w,h,c);
}
static void bs_borda(int x,int y,int w,int h,uint32_t c){
    bs_ret(x,y,w,1,c); bs_ret(x,y+h-1,w,1,c);
    bs_ret(x,y,1,h,c); bs_ret(x+w-1,y,1,h,c);
}
static void bs_centro(int cx,int y,const char* s,uint32_t c,int sc){
    draw_string(cx - bs_strlen(s)*8*sc/2, y, (char*)s, c, sc);
}
static uint32_t bs_mix(uint32_t a,uint32_t b,int pct){
    int ar=(a>>16)&0xFF, ag=(a>>8)&0xFF, ab=a&0xFF;
    int br=(b>>16)&0xFF, bg=(b>>8)&0xFF, bb=b&0xFF;
    int r=ar+(br-ar)*pct/100;
    int g=ag+(bg-ag)*pct/100;
    int l=ab+(bb-ab)*pct/100;
    return ((uint32_t)r<<16)|((uint32_t)g<<8)|(uint32_t)l;
}

static void splash_grafico(int fase, const char* extra) {
    int sw = video_get_width();
    int sh = video_get_height();

    /* [FIX 4.1] Proteccao: se o modo de video falhou, as dimensoes podem
       ser as do VGA texto ou zero. Nao desenhar fora do ecra. */
    if (!ram_buffer || sw < 640 || sh < 400) return;
    if (fase < 1 || fase > BOOT_N_FASES) return;

    int bw = 600, bh = 210;
    if (bw > sw - 40) bw = sw - 40;
    if (bh > sh - 40) bh = sh - 40;

    int bx = (sw - bw)/2;
    int by = (sh - bh)/2;
    int cx = bx + bw/2;

    bs_ret(bx+5,by+5,bw,bh,0x05080C);

    for (int i=0;i<8;i++){
        int fh = bh/8;
        int fy = by + i*fh;
        if (i==7) fh = bh - 7*(bh/8);
        bs_ret(bx,fy,bw,fh, bs_mix(0x16233C,0x0A1220,i*100/7));
    }
    bs_borda(bx,by,bw,bh,0x4080D0);
    bs_borda(bx+2,by+2,bw-4,bh-4,0x1C3050);
    bs_ret(bx+3,by+3,bw-6,4,0xFF9030);

    int y = by + 20;

    bs_centro(cx,y,"LBF-OS 64",0xFF9030,3);   y += 34;
    bs_centro(cx,y,"KERNEL 4.1",0x607890,1);  y += 22;

    {
        char l[96]; int i=0;
        const char* nm = g_boot[fase-1].nome;
        while (*nm && i<94) l[i++]=*nm++;
        if (extra && *extra) {
            if(i<94) l[i++]=' ';
            if(i<94) l[i++]='-';
            if(i<94) l[i++]=' ';
            while (*extra && i<94) l[i++]=*extra++;
        }
        l[i]='\0';
        bs_centro(cx,y,l,0xFFFFFF,1);
    }
    y += 20;

    int px = bx+34, pw = bw-68, ph = 16;
    bs_ret(px,y,pw,ph,0x18242F);
    bs_borda(px,y,pw,ph,0x405878);

    int wf = (pw-2) * fase / BOOT_N_FASES;
    if (wf > 0) {
        bs_ret(px+1,y+1,wf,ph-2,0x2E86C8);
        bs_ret(px+1,y+1,wf,(ph-2)/2,0x4FA8E8);
    }
    for (int k=1;k<BOOT_N_FASES;k++)
        bs_ret(px + (pw*k)/BOOT_N_FASES, y+1, 1, ph-2, 0x101C28);
    y += ph + 10;

    {
        char l[64]; int i=0;
        char n[16];
        bs_num(n,sizeof(n),(uint64_t)(fase*100/BOOT_N_FASES));
        for (int k=0;n[k]&&i<62;k++) l[i++]=n[k];
        l[i++]='%'; l[i++]=' '; l[i++]=' ';
        const char* f="fase ";
        while(*f&&i<62) l[i++]=*f++;
        bs_num(n,sizeof(n),(uint64_t)fase);
        for (int k=0;n[k]&&i<62;k++) l[i++]=n[k];
        l[i++]='/';
        bs_num(n,sizeof(n),BOOT_N_FASES);
        for (int k=0;n[k]&&i<62;k++) l[i++]=n[k];
        l[i]='\0';
        bs_centro(cx,y,l,0x8FA8C0,1);
    }
    y += 18;

    {
        int gap = 22;
        int total = BOOT_N_FASES * gap;
        int sx = cx - total/2 + gap/2;
        for (int k=0;k<BOOT_N_FASES;k++){
            uint32_t c;
            switch (g_boot[k].estado) {
                case 1:  c = 0x40C070; break;
                case 2:  c = 0xD05040; break;
                case 3:  c = 0x706878; break;
                default: c = (k == fase-1) ? 0xFFC040 : 0x28323C; break;
            }
            bs_ret(sx + k*gap - 4, y, 9, 9, c);
            bs_borda(sx + k*gap - 4, y, 9, 9, 0x0C141C);
        }
    }

    video_flush();
}

/* ---------------------------------------------------------------------------
   5.3 API interna das fases
--------------------------------------------------------------------------- */

static void boot_ini(int fase, const char* extra) {
    if (fase < 1 || fase > BOOT_N_FASES) return;
    g_boot[fase-1].tsc_ini = boot_tsc();
    if (g_boot_video_pronto) splash_grafico(fase, extra);
    else                     splash_texto(fase, extra);
}

static void boot_fim(int fase, int estado) {
    if (fase < 1 || fase > BOOT_N_FASES) return;
    g_boot[fase-1].tsc_fim = boot_tsc();
    g_boot[fase-1].estado  = estado;
    if (g_boot_video_pronto) splash_grafico(fase, 0);
}

/* Sumario final. Se o TSC ja estiver calibrado convertemos para ms;
   senao mostramos milhoes de ciclos, honesto sobre a incerteza. */
static void boot_sumario(void) {
    uint64_t total = boot_tsc() - g_boot_tsc0;
    char n[24];

    timer_stats_t ts;
    timer_get_stats(&ts);
    uint64_t hz = ts.tsc_freq_est;      /* 0 se ainda nao calibrado */

    kdebug_print("\n[BOOT] ---- sumario do arranque ----\n");
    for (int k=0;k<BOOT_N_FASES;k++){
        uint64_t d = (g_boot[k].tsc_fim > g_boot[k].tsc_ini)
                   ? (g_boot[k].tsc_fim - g_boot[k].tsc_ini) : 0;
        kdebug_print("[BOOT] ");
        kdebug_print(g_boot[k].nome);
        kdebug_print(": ");
        if (hz > 0) {
            bs_num(n,sizeof(n), (d * 1000ULL) / hz);
            kdebug_print(n);
            kdebug_print(" ms  ");
        } else {
            bs_num(n,sizeof(n), d/1000000ULL);
            kdebug_print(n);
            kdebug_print(" M ciclos  ");
        }
        switch (g_boot[k].estado) {
            case 1:  kdebug_print("OK\n");      break;
            case 2:  kdebug_print("FALHOU\n");  break;
            case 3:  kdebug_print("ausente\n"); break;
            default: kdebug_print("-\n");       break;
        }
    }
    kdebug_print("[BOOT] TOTAL: ");
    if (hz > 0) {
        bs_num(n,sizeof(n), (total * 1000ULL) / hz);
        kdebug_print(n); kdebug_print(" ms\n");
    } else {
        bs_num(n,sizeof(n), total/1000000ULL);
        kdebug_print(n); kdebug_print(" M ciclos\n");
    }
    kdebug_print("[BOOT] -----------------------------\n");
}

/* ============================================================================
   [6] SONDA BGA COM REPETICAO
   
   [FIX 4.1-C] A primeira leitura do ID pode devolver 0xFFFF se o I/O
   ainda nao estiver habilitado ou por timing do emulador. Sem repeticao,
   o modo 1900x985 nunca era aplicado e o ecra ficava em VGA texto.
============================================================================ */

static int bga_probe_retry(void) {
    for (int t = 0; t < 3; t++) {
        if (bga_is_available()) {
            if (t > 0) {
                char n[8];
                kdebug_print("[VIDEO] BGA detectado na tentativa ");
                bs_num(n,sizeof(n),(uint64_t)(t+1));
                kdebug_print(n);
                kdebug_print("\n");
            }
            return 1;
        }
        for (int k = 0; k < 200000; k++) __asm__ volatile("pause");
    }
    kdebug_print("[VIDEO] BGA ausente apos 3 tentativas — modo VBE mantido.\n");
    return 0;
}

/* ============================================================================
   [7] INICIALIZACAO DE AUDIO
============================================================================ */

static int init_audio_driver(void) {
    kdebug_print("[AUDIO] Iniciando driver Intel HDA...\n");

    if (!hda_pci_init(&hw)) {
        kdebug_print("[AUDIO] HDA ausente nesta configuracao.\n");
        return 0;
    }
    if (!hda_corb_rirb_init(&ring, &hw)) {
        kdebug_print("[AUDIO] Falha na inicializacao CORB/RIRB.\n");
        return 0;
    }
    if (!(hw.codec_mask & 0x01)) {
        kdebug_print("[AUDIO] Nenhum codec detectado.\n");
        return 0;
    }
    if (!hda_codec_init(&codec, &ring, 0)) {
        kdebug_print("[AUDIO] Falha na inicializacao do Codec.\n");
        return 0;
    }
    if (!hda_dma_init(&dma, &hw, &codec)) {
        kdebug_print("[AUDIO] Falha na inicializacao do DMA.\n");
        return 0;
    }
    if (!audio_server_init(&audio_server, &dma)) {
        kdebug_print("[AUDIO] Falha na inicializacao do Audio Server.\n");
        return 0;
    }

    g_audio_server = &audio_server;
    hda_dma_start(&dma);
    kdebug_print("[AUDIO] Intel HDA operacional.\n");
    return 1;
}

static int init_audio(void) {
    if (ac97_pci_init(&ac97_ctx)) {
        kdebug_print("[AUDIO] AC97 operacional.\n");
        return 1;
    }
    return 0;
}

/* ============================================================================
   [8] SSE
============================================================================ */

void init_sse(void) {
    uint64_t cr0, cr4;

    __asm__ volatile("mov %%cr0, %0" : "=r"(cr0));
    cr0 &= ~(1ULL << 2);
    cr0 |=  (1ULL << 1);
    __asm__ volatile("mov %0, %%cr0" : : "r"(cr0));

    __asm__ volatile("mov %%cr4, %0" : "=r"(cr4));
    cr4 |= (1ULL << 9);
    cr4 |= (1ULL << 10);
    __asm__ volatile("mov %0, %%cr4" : : "r"(cr4));
}

/* ============================================================================
   [9] ENTRY POINT
============================================================================ */

void kernel_main(void) {
    __asm__ volatile("cli");
    g_boot_tsc0 = boot_tsc();

    /* ====================================================================
       FASE 1: ARQUITECTURA BASE (sem K_TRY — a IDT ainda nao existe)
    ==================================================================== */
    boot_mark('1', 0x1F);
    boot_ini(1, "GDT, IDT, syscalls, SSE");

    gdt_init();             boot_mark('2', 0x1F);
    init_idt();             boot_mark('3', 0x1F);
    init_syscall_msrs();    boot_mark('4', 0x1F);
    init_sse();             boot_mark('5', 0x1F);

    boot_fim(1, 1);

    /* ====================================================================
       FASE 2: MEMORIA FISICA E PAGINACAO
       
       [FIX 4.1-A] A excecao no VMM deixou de ser fatal. O codigo original
       continuava depois do K_END_TRY e o heap_init corria na mesma.
       Transformar isto em hlt produzia ecra preto intermitente.
    ==================================================================== */
    boot_ini(2, "PMM, E820, identity map");

    pmm_init(4294967296ULL, (void*)0x200000);   boot_mark('6', 0x1F);
    detect_memory_from_e820();                  boot_mark('7', 0x1F);
    
    int vmm_ok = 0;
    K_TRY {
        vmm_init_identity();
        vmm_ok = 1;
        boot_mark('8', 0x1F);
    }
    K_EXCEPT {
        /* AVISO, nao fatal: seguimos como o codigo original fazia. */
        boot_mark('V', 0x4E);
        kdebug_print("[Kernel Warning] excecao no vmm_init_identity — a continuar.\n");
    }
    K_END_TRY
    boot_fim(2, vmm_ok ? 1 : 2);

    /* ====================================================================
       FASE 3: HEAP DO KERNEL
       
       Este sim e fatal: sem heap nada funciona.
    ==================================================================== */
    boot_ini(3, "kmalloc / kfree");
    int heap_ok = 0;
    K_TRY {
        heap_init();
        heap_ok = 1;
        boot_mark('9', 0x1F);
    }
    K_EXCEPT {
        boot_mark('H', 0x4F);
        kdebug_print("[Kernel Fatal] Falha no heap!\n");
        vga_linha(23, "ERRO FATAL: heap do kernel nao inicializou", 0x4F);
        for (;;) __asm__ volatile("cli; hlt");
    }
    K_END_TRY
    boot_fim(3, heap_ok ? 1 : 2);

    /* ====================================================================
       FASE 4: VIDEO E INTERFACE
       
       [FIX 4.1-C] Sonda BGA com 3 tentativas.
       [FIX 4.1-D] Validacao do fb_raw antes de usar.
    ==================================================================== */
    boot_ini(4, "BGA 1900x985x32");

    uint32_t fb_raw     = *((uint32_t*)0x508);
    uint16_t pitch_raw  = *((uint16_t*)0x50C);
    uint16_t width_raw  = *((uint16_t*)0x510);
    uint16_t height_raw = *((uint16_t*)0x514);
    uint8_t  bpp_raw    = *((uint8_t*)0x518);

    if (fb_raw == 0 || fb_raw == 0xFFFFFFFFu) {
        boot_mark('F', 0x4E);
        kdebug_print("[VIDEO] fb_raw invalido — bootloader nao preencheu 0x508.\n");
    }

    int video_ok = 0;
    K_TRY {
        if (bga_probe_retry()) {
            boot_mark('A', 0x1F);
            bga_set_video_mode(1900, 985, 32);
            width_raw  = 1900;
            height_raw = 985;
            pitch_raw  = 1900 * 4;
            bpp_raw    = 32;
        } else {
            boot_mark('B', 0x4E);
        }

        video_init((void*)(uintptr_t)fb_raw, width_raw, height_raw,
                   pitch_raw, bpp_raw);

        if (ram_buffer && video_get_width() >= 640) {
            g_boot_video_pronto = 1;
            video_ok = 1;
            boot_mark('C', 0x1F);
            splash_grafico(4, "a preparar a interface");
        }

        desktop_init(width_raw, height_raw);
        mouse_set_screen_size(width_raw, height_raw);
        boot_mark('D', 0x1F);
    }
    K_EXCEPT {
        kdebug_print("[Kernel Warning] Falha no Video/BGA.\n");
    }
    K_END_TRY
    boot_fim(4, video_ok ? 1 : 2);

    /* ====================================================================
       FASE 5: BARRAMENTOS
    ==================================================================== */
    boot_ini(5, "PS2 e varrimento PCI");
    int bus_ok = 0;
    K_TRY {
        ps2_bus_init();
        pci_iniciar_barramento();
        bus_ok = 1;
        boot_mark('P', 0x1F);
    }
    K_EXCEPT {
        kdebug_print("[Kernel Warning] Falha na busca PCI/PS2.\n");
    }
    K_END_TRY
    boot_fim(5, bus_ok ? 1 : 2);

    /* ====================================================================
       FASE 6: DISCOS SATA
       
       O reset novo sai imediatamente nas portas vazias (DET=0), o que
       removeu os ~90 segundos que o arranque levava antes.
    ==================================================================== */
    boot_ini(6, "AHCI: reset e deteccao");
    int sata_disco = 0;
    K_TRY {
        storage_init();
        if (ahci_hal_inicializar()) {
            /* SEM cast: a assinatura tem de bater exactamente */
            storage_register_device(0, "SATA HDD", 200000, 512,
                                    sata_stor_read, sata_stor_write);
            sata_disco = 1;
            boot_mark('S', 0x1F);
        }
    }
    K_EXCEPT {
        kdebug_print("[Kernel Warning] Falha no SATA.\n");
    }
    K_END_TRY
    boot_fim(6, sata_disco ? 1 : 3);

    /* ====================================================================
       FASE 7: SISTEMA DE ARQUIVOS
       
       fat32_mount devolve 1=sucesso / 0=falha, igual ao storage.
    ==================================================================== */
    boot_ini(7, "FAT32");
    int mount_ok = 0;
    K_TRY {
        if (sata_disco && fat32_mount(0)) {
            mount_ok = 1;
            fat32_mudar_disco_ativo(0);
            boot_mark('M', 0x1F);
            kdebug_print("[KERNEL] FAT32 montado no SATA.\n");
        } else if (sata_disco) {
            kdebug_print("[KERNEL] FAT32 nao montou no SATA.\n");
        }
    }
    K_EXCEPT {
        kdebug_print("[Kernel Warning] Falha no mount.\n");
    }
    K_END_TRY
    boot_fim(7, mount_ok ? 1 : 3);

    /* ====================================================================
       FASE 8: DISCOS USB
       
       Bringup em Ring 0, antes de qualquer processo existir.
    ==================================================================== */
    boot_ini(8, "EHCI e dispositivos");
    int usb_ok = 0;
    K_TRY {
        if (ehci_pci_init() && ehci_core_init()) {
            ehci_detectar_dispositivos();
            if (ehci_bus_ready()) {
                usb_ok = 1;
                boot_mark('U', 0x1F);
            }
        }
    }
    K_EXCEPT {
        kdebug_print("[Kernel Warning] Falha no USB/EHCI.\n");
    }
    K_END_TRY
    boot_fim(8, usb_ok ? 1 : 3);

    /* ====================================================================
       FASE 9: AUDIO
       
       AC97 e HDA coexistem. No VirtualBox so um esta activo por
       configuracao; o outro falha no PCI e retorna limpo.
    ==================================================================== */
    boot_ini(9, "AC97 e Intel HDA");
    int audio_ok = 0;
    K_TRY {
        if (init_audio()) audio_ok = 1;
    }
    K_EXCEPT {
        kdebug_print("[Kernel Warning] AC97 falhou.\n");
    }
    K_END_TRY
    K_TRY {
        if (init_audio_driver()) audio_ok = 1;
    }
    K_EXCEPT {
        kdebug_print("[Kernel Warning] Intel HDA falhou.\n");
    }
    K_END_TRY
    if (audio_ok) boot_mark('A', 0x1F);
    boot_fim(9, audio_ok ? 1 : 3);

    /* ====================================================================
       FASE 10: REDE
    ==================================================================== */
    boot_ini(10, "PCI / E1000");
    int net_ok = 0;
    K_TRY {
        e1000_validate_ring0();
        net_ok = 1;
        boot_mark('N', 0x1F);
    }
    K_EXCEPT {
        kdebug_print("[Kernel Warning] E1000 falhou.\n");
    }
    K_END_TRY
    boot_fim(10, net_ok ? 1 : 3);

    /* ====================================================================
       FASE 11: TAREFAS DO SISTEMA
    ==================================================================== */
    boot_ini(11, "escalonador e tarefas Ring 0");
    int tasks_ok = 0;
    K_TRY {
        scheduler_init();

        uint64_t k_cr3 = read_cr3();

        create_process(task_a, RING0, "Kernel_Task",   k_cr3);
        create_process(task_b, RING0, "Zombie_Reaper", k_cr3);

        uint64_t shell_pid = create_process(shell_task, RING0, "Shell", k_cr3);
        process_t* shell_proc = find_process_by_pid(shell_pid);
        if (shell_proc != NULL) {
            extern process_t* foreground_process;
            shell_proc->is_foreground = 1;
            foreground_process = shell_proc;
        }

        create_process(task_c, RING0, "App_Launcher", k_cr3);
        create_process(task_d, RING0, "App_Exec",     k_cr3);
        tasks_ok = 1;
        boot_mark('T', 0x1F);
    }
    K_EXCEPT {
        kdebug_print("[Kernel Error] Falha na criacao das tarefas.\n");
    }
    K_END_TRY
    boot_fim(11, tasks_ok ? 1 : 2);

    /* ====================================================================
       ARRANQUE DO ESCALONADOR
       
       1000 Hz => 1 ms por tick. Os modulos AHCI usam timer_get_frequency()
       para converter, nao assumem 100 Hz.
    ==================================================================== */
    timer_init(1000);
    __asm__ volatile("sti");

    boot_mark('Z', 0x1A);      /* verde: arranque completo */
    boot_sumario();
    kdebug_print("[KERNEL] LBF-OS 64 pronto. Kernel 4.1 operacional.\n");

    /* ====================================================================
       LOOP DE REPOUSO
       
       O hda_dma_poll so corre com g_audio_server != NULL, o que implica
       dma valido.
    ==================================================================== */
    for (;;) {
        if (g_audio_server) {
            audio_server_poll(g_audio_server);
            hda_dma_poll(&dma);
        }

        if (vga_ring0_enabled) {
            db_swap_buffers();
        }

        __asm__ volatile("hlt");
    }
}
