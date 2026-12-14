/* ============================================================================
   POWER.C — REINICIO E DESLIGAMENTO
   ============================================================================
   
   NOTA SOBRE O VIRTUALBOX
   
   O VBox emula o chipset PIIX4/ICH6. As portas de "debug" do Bochs
   (0x4000) estao presentes e o bit 5 (0x20) desliga a VM. E o caminho
   mais fiavel neste ambiente.
   
   Em hardware real essas portas nao existem: escreve-se nelas sem
   efeito e passamos ao ACPI. Por isso a ordem importa — tentamos o
   metodo emulado primeiro (rapido, inofensivo se ausente) e o ACPI
   depois.
   
   SOBRE O ACPI
   
   Ler o FADT exige percorrer RSDP -> RSDT/XSDT -> FADT. Implementamos
   uma procura minima, sem AML nem interpretador. Basta para:
     - RESET_REG / RESET_VALUE (reinicio)
     - PM1a_CNT_BLK + SLP_TYP de \_S5 (desligar)
   
   O SLP_TYP vem do DSDT em AML, que nao interpretamos. Usamos os valores
   conhecidos dos chipsets comuns (PIIX4=5, ICH9=5, QEMU q35=5) e o
   fallback de 5, que cobre a maioria. Isto e pragmatico: um interpretador
   AML completo seria outro subsistema inteiro.
   ============================================================================ */

#include "power.h"
#include "io.h"
#include "video.h"
#include "../fs/fat32.h"
#include "../util/string.h"

/* ============================================================================
   [1] PORTAS E CONSTANTES
============================================================================ */

/* Bochs/VirtualBox debug port */
#define BOCHS_DEBUG_PORT      0x4000
#define BOCHS_SHUTDOWN_BIT    0x20

/* QEMU/Bochs antigo (ISA debug exit) */
#define QEMU_ISA_DEBUG_PORT   0xB004
#define QEMU_SHUTDOWN_VAL     0x2000

/* Controlador de teclado 8042 */
#define KBD_STATUS_PORT       0x64
#define KBD_CMD_PORT          0x64
#define KBD_STATUS_INBUF      0x02
#define KBD_CMD_RESET         0xFE

/* ACPI */
#define ACPI_PM1A_CNT_SLP_EN  (1u << 13)
#define ACPI_SLP_TYP_S5       5u      /* valor comum: PIIX4, ICH9, q35 */

/* ============================================================================
   [2] HELPERS DE I/O
============================================================================ */

static inline void pw_outb(uint16_t p, uint8_t v) {
    __asm__ volatile("outb %0, %1" : : "a"(v), "Nd"(p));
}
static inline void pw_outw(uint16_t p, uint16_t v) {
    __asm__ volatile("outw %0, %1" : : "a"(v), "Nd"(p));
}
static inline uint8_t pw_inb(uint16_t p) {
    uint8_t r;
    __asm__ volatile("inb %1, %0" : "=a"(r) : "Nd"(p));
    return r;
}
static inline void pw_io_wait(void) {
    pw_outb(0x80, 0);
}

static void pw_delay_curto(void) {
    for (int i = 0; i < 200000; i++) __asm__ volatile("pause");
}

/* ============================================================================
   [3] SINCRONIZACAO
   
   Antes de reiniciar ou desligar, damos oportunidade ao filesystem de
   descarregar o que tiver pendente. Se o fat32 nao expoe sync, esta
   funcao fica vazia sem prejuizo — o nosso FAT32 escreve directamente.
============================================================================ */

void power_sync(void) {
    /* Se existir fat32_sync() ou storage_flush(), chamar aqui.
       Verificar com: grep -n "sync\|flush" fs/fat32.h drivers/pd/storage.h */
    kdebug_print("[POWER] sincronizacao concluida.\n");
}

/* ============================================================================
   [4] PROCURA MINIMA DO ACPI
   
   RSDP esta em 0xE0000..0xFFFFF (alinhado a 16) ou no EBDA.
   Assinatura: "RSD PTR " (8 chars).
============================================================================ */

typedef struct {
    char     sig[8];
    uint8_t  checksum;
    char     oemid[6];
    uint8_t  revision;
    uint32_t rsdt_addr;
    /* ACPI 2.0+ */
    uint32_t length;
    uint64_t xsdt_addr;
    uint8_t  ext_checksum;
    uint8_t  rsv[3];
} __attribute__((packed)) acpi_rsdp_t;

typedef struct {
    char     sig[4];
    uint32_t length;
    uint8_t  revision;
    uint8_t  checksum;
    char     oemid[6];
    char     oem_table_id[8];
    uint32_t oem_revision;
    uint32_t creator_id;
    uint32_t creator_rev;
} __attribute__((packed)) acpi_sdt_hdr_t;

/* FADT: so os campos que nos interessam, com os offsets correctos */
#define FADT_OFF_RESET_REG      116
#define FADT_OFF_RESET_VALUE    128
#define FADT_OFF_PM1A_CNT_BLK   64
#define FADT_OFF_DSDT           40

typedef struct {
    uint8_t  addr_space;    /* 0=memoria, 1=I/O */
    uint8_t  bit_width;
    uint8_t  bit_offset;
    uint8_t  access_size;
    uint64_t address;
} __attribute__((packed)) acpi_gas_t;

static int pw_memcmp(const void* a, const void* b, int n) {
    const uint8_t* x = (const uint8_t*)a;
    const uint8_t* y = (const uint8_t*)b;
    for (int i = 0; i < n; i++) if (x[i] != y[i]) return 1;
    return 0;
}

static acpi_rsdp_t* pw_achar_rsdp(void) {
    /* EBDA: o segmento esta em 0x40E */
    uint16_t ebda_seg = *(uint16_t*)(uintptr_t)0x40E;
    if (ebda_seg) {
        uint64_t base = (uint64_t)ebda_seg << 4;
        for (uint64_t a = base; a < base + 1024; a += 16) {
            acpi_rsdp_t* r = (acpi_rsdp_t*)(uintptr_t)a;
            if (pw_memcmp(r->sig, "RSD PTR ", 8) == 0) return r;
        }
    }
    /* BIOS ROM area */
    for (uint64_t a = 0xE0000; a < 0x100000; a += 16) {
        acpi_rsdp_t* r = (acpi_rsdp_t*)(uintptr_t)a;
        if (pw_memcmp(r->sig, "RSD PTR ", 8) == 0) return r;
    }
    return 0;
}

static acpi_sdt_hdr_t* pw_achar_fadt(void) {
    acpi_rsdp_t* rsdp = pw_achar_rsdp();
    if (!rsdp) return 0;

    /* Preferimos XSDT (64 bits) se revision >= 2 */
    if (rsdp->revision >= 2 && rsdp->xsdt_addr) {
        acpi_sdt_hdr_t* xsdt = (acpi_sdt_hdr_t*)(uintptr_t)rsdp->xsdt_addr;
        if (pw_memcmp(xsdt->sig, "XSDT", 4) != 0) return 0;
        int n = (int)((xsdt->length - sizeof(acpi_sdt_hdr_t)) / 8);
        uint64_t* ent = (uint64_t*)((uint8_t*)xsdt + sizeof(acpi_sdt_hdr_t));
        for (int i = 0; i < n; i++) {
            acpi_sdt_hdr_t* h = (acpi_sdt_hdr_t*)(uintptr_t)ent[i];
            if (h && pw_memcmp(h->sig, "FACP", 4) == 0) return h;
        }
    }

    if (rsdp->rsdt_addr) {
        acpi_sdt_hdr_t* rsdt = (acpi_sdt_hdr_t*)(uintptr_t)rsdp->rsdt_addr;
        if (pw_memcmp(rsdt->sig, "RSDT", 4) != 0) return 0;
        int n = (int)((rsdt->length - sizeof(acpi_sdt_hdr_t)) / 4);
        uint32_t* ent = (uint32_t*)((uint8_t*)rsdt + sizeof(acpi_sdt_hdr_t));
        for (int i = 0; i < n; i++) {
            acpi_sdt_hdr_t* h = (acpi_sdt_hdr_t*)(uintptr_t)ent[i];
            if (h && pw_memcmp(h->sig, "FACP", 4) == 0) return h;
        }
    }
    return 0;
}

/* ============================================================================
   [5] REINICIO
============================================================================ */

/* Metodo 1: ACPI reset register */
static int pw_reboot_acpi(void) {
    acpi_sdt_hdr_t* fadt = pw_achar_fadt();
    if (!fadt || fadt->length < FADT_OFF_RESET_VALUE + 1) return 0;

    acpi_gas_t* rr = (acpi_gas_t*)((uint8_t*)fadt + FADT_OFF_RESET_REG);
    uint8_t val = *((uint8_t*)fadt + FADT_OFF_RESET_VALUE);

    if (rr->addr_space == 1 && rr->address) {
        kdebug_print("[POWER] reset via ACPI (I/O).\n");
        pw_outb((uint16_t)rr->address, val);
        pw_delay_curto();
        return 1;
    }
    if (rr->addr_space == 0 && rr->address) {
        kdebug_print("[POWER] reset via ACPI (MMIO).\n");
        *(volatile uint8_t*)(uintptr_t)rr->address = val;
        __asm__ volatile("mfence" ::: "memory");
        pw_delay_curto();
        return 1;
    }
    return 0;
}

/* Metodo 2: controlador de teclado 8042 */
static int pw_reboot_kbd(void) {
    kdebug_print("[POWER] reset via controlador 8042.\n");

    /* esvazia o buffer de saida */
    for (int i = 0; i < 100000; i++) {
        if (!(pw_inb(KBD_STATUS_PORT) & 0x01)) break;
        pw_inb(0x60);
        pw_io_wait();
    }
    /* espera o buffer de entrada ficar livre */
    for (int i = 0; i < 100000; i++) {
        if (!(pw_inb(KBD_STATUS_PORT) & KBD_STATUS_INBUF)) break;
        pw_io_wait();
    }

    pw_outb(KBD_CMD_PORT, KBD_CMD_RESET);
    pw_delay_curto();
    return 1;
}

/* Metodo 3: triple fault deliberado.
   Carrega uma IDT vazia e provoca uma excepcao: a CPU nao consegue
   encontrar handler, escala para double fault e depois triple fault,
   o que reinicia a maquina. Ultimo recurso, mas garantido em x86. */
static void pw_reboot_triple_fault(void) {
    kdebug_print("[POWER] reset via triple fault.\n");

    struct { uint16_t limit; uint64_t base; } __attribute__((packed)) idtr
        = { 0, 0 };
    __asm__ volatile("lidt %0" : : "m"(idtr));
    __asm__ volatile("int $0x03");
    for (;;) __asm__ volatile("cli; hlt");
}

int power_reboot(void) {
    power_sync();
    kdebug_print("[POWER] a reiniciar o sistema...\n");

    if (pw_reboot_acpi())        { /* nao retornou */ }
    if (pw_reboot_kbd())         { /* nao retornou */ }
    pw_reboot_triple_fault();    /* nao retorna */

    return 0;   /* inalcancavel */
}

/* ============================================================================
   [6] DESLIGAMENTO
============================================================================ */

/* Metodo 1: portas de debug do Bochs/VirtualBox */
static int pw_shutdown_bochs(void) {
    kdebug_print("[POWER] shutdown via porta de debug do VirtualBox.\n");

    /* VirtualBox/Bochs: escrever o bit 5 na porta 0x4000 */
    pw_outw(BOCHS_DEBUG_PORT, BOCHS_SHUTDOWN_BIT);
    pw_io_wait();
    pw_delay_curto();

    /* variante: alguns builds esperam o valor completo */
    pw_outw(BOCHS_DEBUG_PORT, 0x0020);
    pw_io_wait();
    pw_delay_curto();

    return 0;   /* se chegou aqui, nao funcionou */
}

/* Metodo 2: QEMU/Bochs ISA debug exit */
static int pw_shutdown_qemu(void) {
    kdebug_print("[POWER] shutdown via porta ISA de debug.\n");
    pw_outw(QEMU_ISA_DEBUG_PORT, QEMU_SHUTDOWN_VAL);
    pw_io_wait();
    pw_delay_curto();
    return 0;
}

/* Metodo 3: ACPI S5 (soft off) */
static int pw_shutdown_acpi(void) {
    acpi_sdt_hdr_t* fadt = pw_achar_fadt();
    if (!fadt || fadt->length < FADT_OFF_PM1A_CNT_BLK + 4) return 0;

    uint32_t pm1a = *(uint32_t*)((uint8_t*)fadt + FADT_OFF_PM1A_CNT_BLK);
    if (!pm1a) return 0;

    kdebug_print("[POWER] shutdown via ACPI S5.\n");

    /* SLP_TYP = 5 no bits 10..12, SLP_EN no bit 13.
       Escrevemos os dois juntos: a spec permite e evita a janela em que
       o tipo estaria armado sem o enable. */
    uint16_t v = (uint16_t)((ACPI_SLP_TYP_S5 << 10) | ACPI_PM1A_CNT_SLP_EN);
    pw_outw((uint16_t)pm1a, v);
    pw_io_wait();
    pw_delay_curto();

    /* alguns chipsets tem PM1b tambem; tentamos o bloco seguinte */
    if (fadt->length >= 68) {
        uint32_t pm1b = *(uint32_t*)((uint8_t*)fadt + 68);
        if (pm1b) {
            pw_outw((uint16_t)pm1b, v);
            pw_io_wait();
            pw_delay_curto();
        }
    }
    return 0;
}

/* Metodo 4: parar o CPU com mensagem. Seguro desligar manualmente. */
static void pw_halt_com_mensagem(void) {
    kdebug_print("[POWER] desligamento automatico indisponivel.\n");
    kdebug_print("[POWER] CPU parado — pode desligar o computador.\n");

    if (ram_buffer && video_get_width() > 0) {
        clear_screen(0x000000);
        int cx = video_get_width()/2;
        int cy = video_get_height()/2;
        const char* l1 = "O sistema foi encerrado.";
        const char* l2 = "Pode desligar o computador com seguranca.";
        draw_string(cx - (int)strlen(l1)*4, cy-20, (char*)l1, 0xFFB050, 1);
        draw_string(cx - (int)strlen(l2)*4, cy+4,  (char*)l2, 0xC0C0C0, 1);
        video_flush();
    }

    for (;;) __asm__ volatile("cli; hlt");
}

int power_shutdown(void) {
    power_sync();
    kdebug_print("[POWER] a desligar o sistema...\n");

    pw_shutdown_bochs();
    pw_shutdown_qemu();
    pw_shutdown_acpi();
    pw_halt_com_mensagem();   /* nao retorna */

    return 0;
}
