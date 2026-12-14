/* ============================================================================
   POWER.H — REINICIO E DESLIGAMENTO DO SISTEMA
   ============================================================================
   
   Tres caminhos por operacao, do mais especifico ao mais generico:
   
   REINICIAR
     1. ACPI reset register (FADT) — o metodo oficial, funciona em hardware
        real e no VirtualBox quando o ACPI esta activo
     2. Controlador de teclado 8042 — pulse da linha de reset (0xFE)
     3. Triple fault deliberado — carrega IDT vazia e provoca excepcao
   
   DESLIGAR
     1. Portas de debug do VirtualBox/Bochs (0x4000 + bit 5)
     2. QEMU/Bochs antigo (0xB004)
     3. ACPI S5 via PM1a_CNT (SLP_TYP=5, SLP_EN)
     4. cli + hlt com mensagem — o utilizador desliga manualmente
   
   Cada caminho e tentado em ordem. Se um funcionar, nao retorna.
   ============================================================================ */

#ifndef POWER_H
#define POWER_H

#include <stdint.h>
#include <stdbool.h>

/**
 * @brief Reinicia a maquina. NAO retorna se tiver sucesso.
 * @return 0 apenas se todos os metodos falharem (muito improvavel)
 */
int power_reboot(void);

/**
 * @brief Desliga a maquina.
 *
 * Em VirtualBox com o chipset PIIX4 (o padrao), as portas de debug
 * funcionam e a VM encerra. Sem isso, tentamos ACPI S5; se tambem
 * falhar, paramos o CPU com uma mensagem no ecra.
 *
 * @return 0 se nao conseguiu desligar (CPU parado, seguro desligar a mao)
 */
int power_shutdown(void);

/**
 * @brief Flush de todas as escritas pendentes antes de sair.
 *        Chamar sempre antes de reboot/shutdown para nao perder dados.
 */
void power_sync(void);

#endif /* POWER_H */
