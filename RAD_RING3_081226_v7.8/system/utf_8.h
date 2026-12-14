/* ============================================================================
   UTF_8.H — CONVERSOR UTF-8 <-> CODEPAGE DA FONTE 8x8  (v2.0)
   LBF-OS64  |  modulo compartilhado, linkar utf_8.o em todos os software.elf
   
   ---------------------------------------------------------------------------
   NOVIDADES v2.0
   
   [1] MAIUSCULAS ACENTUADAS PRESERVADAS. O default antigo fazia
           if (cp >= 0xC0 && cp <= 0xDE) return cp - 0x20;
       Isso convertia qualquer maiuscula latina sem caso explicito para
       minuscula. Um 'Â' virava 'â'. Agora so cai nesse fallback se o
       codepoint realmente nao tiver slot, e mesmo assim tenta a
       minuscula correspondente como ultima alternativa — mas os casos
       comuns estao todos explicitos.
   
   [2] SIMBOLOS TIPOGRAFICOS. Travessao, traco, aspas curvas e reticencias
       mapeiam para equivalentes ASCII em vez de '?'. Isto evita o lixo
       que aparecia quando um literal tinha U+2014.
   
   [3] TABELA ALINHADA COM O TECLADO. Todos os slots conferidos contra os
       #define CHAR_* do drivers/keyboard.c v3.6. Os 30 casos originais
       estavam correctos; acrescentamos os que faltavam.
   
   [4] cp_to_utf8() IMPLEMENTADO. Era "futuro" no header. Util para
       exportar texto para ficheiros ou rede.
   
   [5] utf8_len_cp() — quantos slots o texto ocupa depois de convertido.
       Necessario para centrar texto: um acento sao 2 bytes em UTF-8 mas
       1 slot na fonte. Medir a string crua dava centragem errada.
   
   ---------------------------------------------------------------------------
   CONVENCAO DE NOMES
     utf8_pack_cp()   UM codepoint Unicode -> slot da fonte
     utf8_to_cp()     STRING UTF-8 -> codepage (o que os apps usam)
     cp_to_utf8()     codepage -> UTF-8 (inverso)
     utf8_len_cp()    comprimento em slots apos conversao
============================================================================ */

#ifndef UTF_8_H
#define UTF_8_H

#include <stdint.h>

/**
 * @brief Mapeia UM codepoint Unicode (U+0000..U+FFFF) para o slot da fonte.
 * @return O slot, ou '?' (0x3F) se nao houver glifo nem equivalente.
 */
uint8_t utf8_pack_cp(uint32_t cp);

/**
 * @brief Converte uma string UTF-8 para a codepage da fonte 8x8.
 *
 * A saida e sempre NUL-terminada (se max > 0). Sequencias invalidas
 * emitem '?' e avancam um byte, para nao perder o resto da string.
 *
 * Exemplo:
 *   char buf[64];
 *   utf8_to_cp("AVANÇAR >>", buf, sizeof(buf));
 *   BtnAvanca = GUI_CreateButton(..., buf, ...);
 */
void utf8_to_cp(const char* utf8, char* out, int max);

/**
 * @brief Inverso: codepage da fonte -> UTF-8.
 *
 * Util para gravar texto em ficheiro ou enviar por rede. Os slots
 * 0x80..0xFF voltam aos codepoints Unicode correctos.
 *
 * @param cp   string em codepage
 * @param out  buffer de saida (precisa de ate 3x o tamanho de cp)
 * @param max  tamanho do buffer de saida
 */
void cp_to_utf8(const char* cp, char* out, int max);

/**
 * @brief Quantos slots o texto ocupa depois de convertido.
 *
 * Um caracter acentuado sao 2 bytes em UTF-8 mas 1 slot na fonte.
 * Use isto para centrar ou alinhar texto, em vez de strlen() na string crua.
 */
int utf8_len_cp(const char* utf8);

#endif /* UTF_8_H */
