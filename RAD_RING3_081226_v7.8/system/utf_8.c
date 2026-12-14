/* ============================================================================
   UTF_8.C — CONVERSOR UTF-8 <-> CODEPAGE DA FONTE 8x8  (v2.0)
   LBF-OS64
   
   ORGANIZACAO
     [1] Tabela Unicode -> slot (utf8_pack_cp)
     [2] Tabela inversa slot -> Unicode
     [3] Conversao UTF-8 -> codepage
     [4] Conversao codepage -> UTF-8
     [5] Medicao de comprimento
   
   ---------------------------------------------------------------------------
   REFERENCIA CRUZADA COM O TECLADO
   
   Os slots abaixo foram conferidos contra drivers/keyboard.c v3.6:
   
     CHAR_C_CEDILLA_L 0x87   CHAR_C_CEDILLA_U 0x80
     CHAR_a_ACUTE     0xA0   CHAR_A_ACUTE     0xC1
     CHAR_e_ACUTE     0x82   CHAR_E_ACUTE     0x90
     CHAR_i_ACUTE     0xA1   CHAR_I_ACUTE     0xCD
     CHAR_o_ACUTE     0xA2   CHAR_O_ACUTE     0xD3
     CHAR_u_ACUTE     0xA3   CHAR_U_ACUTE     0xDA
     CHAR_a_TILDE     0xE3   CHAR_A_TILDE     0xC3
     CHAR_o_TILDE     0xF5   CHAR_O_TILDE     0xD5
     CHAR_n_TILDE     0xA4   CHAR_N_TILDE     0xA5
     CHAR_a_CIRC      0x83   CHAR_e_CIRC      0x88
     CHAR_i_CIRC      0x8C   CHAR_o_CIRC      0x93
     CHAR_u_CIRC      0x96
     CHAR_a_GRAVE     0x85   CHAR_e_GRAVE     0x8A
     CHAR_i_GRAVE     0x8D   CHAR_o_GRAVE     0x95
     CHAR_u_GRAVE     0x97
     CHAR_ACUTE       0xB4
   
   O teclado nao compoe maiusculas circunflexas nem graves (devolve a
   letra ASCII pura). Aqui mapeamos para a minuscula acentuada como
   aproximacao visual, o que e melhor que perder o acento por completo.
   Se um dia acrescentares esses glifos a fonte, basta trocar o valor.
============================================================================ */

#include "utf_8.h"
#include <stddef.h>

/* ============================================================================
   [1] UNICODE -> SLOT DA FONTE
============================================================================ */

uint8_t utf8_pack_cp(uint32_t cp) {

    /* --- ASCII directo --- */
    if (cp < 0x80) return (uint8_t)cp;

    switch (cp) {

    /* ---------------- cedilha ---------------- */
    case 0x00E7: return 0x87;   /* ç */
    case 0x00C7: return 0x80;   /* Ç */

    /* ---------------- agudos minusculos ---------------- */
    case 0x00E1: return 0xA0;   /* á */
    case 0x00E9: return 0x82;   /* é */
    case 0x00ED: return 0xA1;   /* í */
    case 0x00F3: return 0xA2;   /* ó */
    case 0x00FA: return 0xA3;   /* ú */

    /* ---------------- agudos maiusculos ---------------- */
    case 0x00C1: return 0xC1;   /* Á */
    case 0x00C9: return 0x90;   /* É */
    case 0x00CD: return 0xCD;   /* Í */
    case 0x00D3: return 0xD3;   /* Ó */
    case 0x00DA: return 0xDA;   /* Ú */

    /* ---------------- circunflexos minusculos ---------------- */
    case 0x00E2: return 0x83;   /* â */
    case 0x00EA: return 0x88;   /* ê */
    case 0x00EE: return 0x8C;   /* î */
    case 0x00F4: return 0x93;   /* ô */
    case 0x00FB: return 0x96;   /* û */

    /* ---------------- circunflexos maiusculos ----------------
       Sem slot proprio na fonte. Usamos a minuscula acentuada:
       visualmente melhor que perder o acento. Trocar aqui se a
       fonte ganhar esses glifos. */
    case 0x00C2: return 0x83;   /* Â -> â */
    case 0x00CA: return 0x88;   /* Ê -> ê */
    case 0x00CE: return 0x8C;   /* Î -> î */
    case 0x00D4: return 0x93;   /* Ô -> ô */
    case 0x00DB: return 0x96;   /* Û -> û */

    /* ---------------- crase minusculos ---------------- */
    case 0x00E0: return 0x85;   /* à */
    case 0x00E8: return 0x8A;   /* è */
    case 0x00EC: return 0x8D;   /* ì */
    case 0x00F2: return 0x95;   /* ò */
    case 0x00F9: return 0x97;   /* ù */

    /* ---------------- crase maiusculos ---------------- */
    case 0x00C0: return 0x85;   /* À -> à */
    case 0x00C8: return 0x8A;   /* È -> è */
    case 0x00CC: return 0x8D;   /* Ì -> ì */
    case 0x00D2: return 0x95;   /* Ò -> ò */
    case 0x00D9: return 0x97;   /* Ù -> ù */

    /* ---------------- til ---------------- */
    case 0x00E3: return 0xE3;   /* ã */
    case 0x00F5: return 0xF5;   /* õ */
    case 0x00C3: return 0xC3;   /* Ã */
    case 0x00D5: return 0xD5;   /* Õ */
    case 0x00F1: return 0xA4;   /* ñ */
    case 0x00D1: return 0xA5;   /* Ñ */

    /* ---------------- trema ---------------- */
    case 0x00FC: return 0x81;   /* ü */
    case 0x00DC: return 0x9A;   /* Ü */
    case 0x00E4: return 0x84;   /* ä */
    case 0x00C4: return 0x8E;   /* Ä */
    case 0x00EB: return 0x89;   /* ë */
    case 0x00EF: return 0x8B;   /* ï */
    case 0x00F6: return 0x94;   /* ö */
    case 0x00D6: return 0x99;   /* Ö */
    case 0x00FF: return 0x98;   /* ÿ */

    /* ---------------- anel e ligaduras ---------------- */
    case 0x00E5: return 0x86;   /* å */
    case 0x00C5: return 0x8F;   /* Å */
    case 0x00E6: return 0x91;   /* æ */
    case 0x00C6: return 0x92;   /* Æ */
    case 0x00F8: return 0x9B;   /* ø */
    case 0x00D8: return 0x9C;   /* Ø */

    /* ---------------- eszett e thorn ---------------- */
    case 0x00DF: return 0xE1;   /* ß */
    case 0x00FE: return 0xA7;   /* þ — aproximação */
    case 0x00F0: return 0x64;   /* ð -> d */
    case 0x00D0: return 0x44;   /* Ð -> D */

    /* ---------------- acentos isolados ---------------- */
    case 0x00B4: return 0xB4;   /* ´ agudo */
    case 0x0060: return '`';    /* ` grave */
    case 0x005E: return '^';    /* ^ circunflexo */
    case 0x007E: return '~';    /* ~ til */
    case 0x00A8: return 0xA8;   /* ¨ trema */
    case 0x00AF: return 0xAF;   /* ¯ macron */
    case 0x00B8: return 0xB8;   /* ¸ cedilha isolada */

    /* ---------------- pontuacao latina ---------------- */
    case 0x00A1: return 0xA6;   /* ¡ */
    case 0x00BF: return 0xBF;   /* ¿ */
    case 0x00AB: return 0xAB;   /* « */
    case 0x00BB: return 0xBB;   /* » */
    case 0x00A7: return 0xA7;   /* § */
    case 0x00B6: return 0xB6;   /* ¶ */
    case 0x00A9: return 0xA9;   /* © */
    case 0x00AE: return 0xAE;   /* ® */
    case 0x00AA: return 0xAA;   /* ª */
    case 0x00BA: return 0xBA;   /* º */
    case 0x00AC: return 0xAC;   /* ¬ */
    case 0x00A0: return ' ';    /* espaco nao separavel */
    case 0x00AD: return '-';    /* hifen suave */

    /* ---------------- simbolos e moeda ---------------- */
    case 0x00B0: return 0xB0;   /* ° */
    case 0x00B1: return 0xB1;   /* ± */
    case 0x00B2: return 0xB2;   /* ² */
    case 0x00B3: return 0xB3;   /* ³ */
    case 0x00B5: return 0xB5;   /* µ */
    case 0x00B7: return 0xB7;   /* · */
    case 0x00BC: return 0xBC;   /* ¼ */
    case 0x00BD: return 0xBD;   /* ½ */
    case 0x00BE: return 0xBE;   /* ¾ */
    case 0x00D7: return 0x78;   /* × -> x */
    case 0x00F7: return 0xF7;   /* ÷ */
    case 0x00A2: return 0x63;   /* ¢ -> c */
    case 0x00A3: return 0x9C;   /* £ */
    case 0x00A5: return 0x59;   /* ¥ -> Y */
    case 0x00A4: return 0x24;   /* ¤ -> $ */

    /* ----------------.tipograficos: equivalentes ASCII ----------------
       [FIX v2.0] Antes caíam no default e viravam '?'. Era o lixo que
       aparecia quando um literal tinha travessao (U+2014). */
    case 0x2014: return '-';    /* — travessao */
    case 0x2013: return '-';    /* – traco */
    case 0x2012: return '-';    /* ‒ traco figurativo */
    case 0x2015: return '-';    /* ― barra horizontal */
    case 0x2010: return '-';    /* ‐ hifen */
    case 0x2011: return '-';    /* ‑ hifen nao separavel */
    case 0x2018: return '\'';   /* ' aspa simples esquerda */
    case 0x2019: return '\'';   /* ' aspa simples direita */
    case 0x201A: return ',';    /* ‚ aspa baixa */
    case 0x201C: return '"';    /* " aspa dupla esquerda */
    case 0x201D: return '"';    /* " aspa dupla direita */
    case 0x201E: return '"';    /* „ aspa dupla baixa */
    case 0x2026: return '.';    /* … reticencias (um ponto) */
    case 0x2022: return 0xB7;   /* • bullet -> ponto medio */
    case 0x2023: return '>';    /* ‣ */
    case 0x2039: return '<';    /* ‹ */
    case 0x203A: return '>';    /* › */
    case 0x2030: return '%';    /* ‰ por mil */
    case 0x20AC: return 0x45;   /* € -> E */
    case 0x2122: return 'T';    /* ™ */
    case 0x2190: return '<';    /* ← */
    case 0x2191: return '^';    /* ↑ */
    case 0x2192: return '>';    /* → */
    case 0x2193: return 'v';    /* ↓ */
    case 0x2194: return '-';    /* ↔ */
    case 0x2212: return '-';    /* − menos matematico */
    case 0x2219: return 0xB7;   /* ∙ */
    case 0x221A: return 'v';    /* √ raiz */
    case 0x221E: return '8';    /* ∞ infinito */
    case 0x2248: return '~';    /* ≈ quase igual */
    case 0x2260: return '!';    /* ≠ diferente */
    case 0x2264: return '<';    /* ≤ */
    case 0x2265: return '>';    /* ≥ */
    case 0x2500: return '-';    /* ─ box drawing */
    case 0x2502: return '|';    /* │ */
    case 0x2588: return 0xDB;   /* █ bloco cheio */
    case 0x2591: return 0xB0;   /* ░ sombra leve */
    case 0x2592: return 0xB1;   /* ▒ sombra media */
    case 0x2593: return 0xB2;   /* ▓ sombra densa */

    /* ---------------- espacos varios ---------------- */
    case 0x2000: case 0x2001: case 0x2002: case 0x2003:
    case 0x2004: case 0x2005: case 0x2006: case 0x2007:
    case 0x2008: case 0x2009: case 0x200A: case 0x202F:
    case 0x205F: case 0x3000:
        return ' ';

    /* ---------------- zero-width: descartar ---------------- */
    case 0x200B: case 0x200C: case 0x200D: case 0xFEFF:
        return 0;               /* 0 = nao emitir nada */

    default:
        break;
    }

    /* ------------------------------------------------------------------
       FALLBACK
       
       [FIX v2.0] O codigo antigo fazia cp-0x20 para toda a faixa
       0xC0..0xDE, o que transformava maiusculas em minusculas mesmo
       quando havia slot correcto. Agora todos os casos comuns estao
       explicitos acima, e este fallback so apanha o que sobrou.
       
       Para latinos desconhecidos, tentamos a minuscula correspondente
       (melhor que '?'), mas apenas se ela propria tiver mapeamento.
    ------------------------------------------------------------------ */
    if (cp >= 0x00C0 && cp <= 0x00DE && cp != 0x00D7) {
        uint32_t min = cp + 0x20;
        /* recursao limitada: a minuscula esta nos casos explicitos */
        uint8_t r = utf8_pack_cp(min);
        if (r != '?') return r;
    }
    if (cp >= 0x0100 && cp <= 0x017F) {
        /* Latinos estendidos A: sem glifo, tenta a base ASCII */
        return '?';
    }

    return '?';
}

/* ============================================================================
   [2] SLOT -> UNICODE  (tabela inversa)
   
   So os slots que realmente diferem de ASCII. Os restantes sao identidade.
============================================================================ */

static uint32_t slot_para_unicode(uint8_t s) {
    switch (s) {
        case 0x80: return 0x00C7;   /* Ç */
        case 0x81: return 0x00FC;   /* ü */
        case 0x82: return 0x00E9;   /* é */
        case 0x83: return 0x00E2;   /* â */
        case 0x84: return 0x00E4;   /* ä */
        case 0x85: return 0x00E0;   /* à */
        case 0x86: return 0x00E5;   /* å */
        case 0x87: return 0x00E7;   /* ç */
        case 0x88: return 0x00EA;   /* ê */
        case 0x89: return 0x00EB;   /* ë */
        case 0x8A: return 0x00E8;   /* è */
        case 0x8B: return 0x00EF;   /* ï */
        case 0x8C: return 0x00EE;   /* î */
        case 0x8D: return 0x00EC;   /* ì */
        case 0x8E: return 0x00C4;   /* Ä */
        case 0x8F: return 0x00C5;   /* Å */
        case 0x90: return 0x00C9;   /* É */
        case 0x91: return 0x00E6;   /* æ */
        case 0x92: return 0x00C6;   /* Æ */
        case 0x93: return 0x00F4;   /* ô */
        case 0x94: return 0x00F6;   /* ö */
        case 0x95: return 0x00F2;   /* ò */
        case 0x96: return 0x00FB;   /* û */
        case 0x97: return 0x00F9;   /* ù */
        case 0x98: return 0x00FF;   /* ÿ */
        case 0x99: return 0x00D6;   /* Ö */
        case 0x9A: return 0x00DC;   /* Ü */
        case 0x9B: return 0x00F8;   /* ø */
        case 0x9C: return 0x00A3;   /* £ */
        case 0xA0: return 0x00E1;   /* á */
        case 0xA1: return 0x00ED;   /* í */
        case 0xA2: return 0x00F3;   /* ó */
        case 0xA3: return 0x00FA;   /* ú */
        case 0xA4: return 0x00F1;   /* ñ */
        case 0xA5: return 0x00D1;   /* Ñ */
        case 0xA6: return 0x00A1;   /* ¡ */
        case 0xA7: return 0x00A7;   /* § */
        case 0xA8: return 0x00A8;   /* ¨ */
        case 0xA9: return 0x00A9;   /* © */
        case 0xAA: return 0x00AA;   /* ª */
        case 0xAB: return 0x00AB;   /* « */
        case 0xAC: return 0x00AC;   /* ¬ */
        case 0xAE: return 0x00AE;   /* ® */
        case 0xAF: return 0x00AF;   /* ¯ */
        case 0xB0: return 0x00B0;   /* ° */
        case 0xB1: return 0x00B1;   /* ± */
        case 0xB2: return 0x00B2;   /* ² */
        case 0xB3: return 0x00B3;   /* ³ */
        case 0xB4: return 0x00B4;   /* ´ */
        case 0xB5: return 0x00B5;   /* µ */
        case 0xB6: return 0x00B6;   /* ¶ */
        case 0xB7: return 0x00B7;   /* · */
        case 0xB8: return 0x00B8;   /* ¸ */
        case 0xBA: return 0x00BA;   /* º */
        case 0xBB: return 0x00BB;   /* » */
        case 0xBC: return 0x00BC;   /* ¼ */
        case 0xBD: return 0x00BD;   /* ½ */
        case 0xBE: return 0x00BE;   /* ¾ */
        case 0xBF: return 0x00BF;   /* ¿ */
        case 0xC1: return 0x00C1;   /* Á */
        case 0xC3: return 0x00C3;   /* Ã */
        case 0xCD: return 0x00CD;   /* Í */
        case 0xD3: return 0x00D3;   /* Ó */
        case 0xD5: return 0x00D5;   /* Õ */
        case 0xDA: return 0x00DA;   /* Ú */
        case 0xE1: return 0x00DF;   /* ß */
        case 0xE3: return 0x00E3;   /* ã */
        case 0xF5: return 0x00F5;   /* õ */
        case 0xF7: return 0x00F7;   /* ÷ */
        default:   return (uint32_t)s;
    }
}

/* ============================================================================
   [3] UTF-8 -> CODEPAGE
============================================================================ */

void utf8_to_cp(const char* utf8, char* out, int max) {
    if (!out || max <= 0) return;
    int o = 0;
    if (!utf8) { out[0] = '\0'; return; }

    while (*utf8 && o < max - 1) {
        unsigned char ub = (unsigned char)*utf8;
        uint32_t cp;
        int avanco;

        if (ub < 0x80) {
            /* ASCII: 1 byte */
            cp = ub;
            avanco = 1;
        }
        else if (ub >= 0xC2 && ub <= 0xDF &&
                 ((unsigned char)utf8[1] & 0xC0) == 0x80) {
            /* 2 bytes: U+0080..U+07FF */
            cp = ((uint32_t)(ub & 0x1F) << 6) |
                 ((unsigned char)utf8[1] & 0x3F);
            avanco = 2;
        }
        else if (ub >= 0xE0 && ub <= 0xEF &&
                 ((unsigned char)utf8[1] & 0xC0) == 0x80 &&
                 ((unsigned char)utf8[2] & 0xC0) == 0x80) {
            /* 3 bytes: U+0800..U+FFFF */
            cp = ((uint32_t)(ub & 0x0F) << 12) |
                 ((uint32_t)((unsigned char)utf8[1] & 0x3F) << 6) |
                 ((unsigned char)utf8[2] & 0x3F);
            avanco = 3;

            /* rejeita surrogates e overlong */
            if (cp >= 0xD800 && cp <= 0xDFFF) { cp = '?'; }
            if (ub == 0xE0 && cp < 0x0800)    { cp = '?'; }
        }
        else if (ub >= 0xF0 && ub <= 0xF4 &&
                 ((unsigned char)utf8[1] & 0xC0) == 0x80 &&
                 ((unsigned char)utf8[2] & 0xC0) == 0x80 &&
                 ((unsigned char)utf8[3] & 0xC0) == 0x80) {
            /* 4 bytes: fora do BMP, a fonte nao tem glifos */
            cp = '?';
            avanco = 4;
        }
        else {
            /* byte invalido ou sequencia truncada */
            cp = '?';
            avanco = 1;
        }

        uint8_t slot = utf8_pack_cp(cp);
        /* slot 0 = zero-width, nao emite nada */
        if (slot != 0) out[o++] = (char)slot;
        utf8 += avanco;
    }
    out[o] = '\0';
}

/* ============================================================================
   [4] CODEPAGE -> UTF-8
============================================================================ */

void cp_to_utf8(const char* cp, char* out, int max) {
    if (!out || max <= 0) return;
    int o = 0;
    if (!cp) { out[0] = '\0'; return; }

    while (*cp && o < max - 1) {
        uint32_t u = slot_para_unicode((unsigned char)*cp);
        cp++;

        if (u < 0x80) {
            out[o++] = (char)u;
        }
        else if (u < 0x800) {
            if (o + 2 > max - 1) break;
            out[o++] = (char)(0xC0 | (u >> 6));
            out[o++] = (char)(0x80 | (u & 0x3F));
        }
        else {
            if (o + 3 > max - 1) break;
            out[o++] = (char)(0xE0 | (u >> 12));
            out[o++] = (char)(0x80 | ((u >> 6) & 0x3F));
            out[o++] = (char)(0x80 | (u & 0x3F));
        }
    }
    out[o] = '\0';
}

/* ============================================================================
   [5] MEDICAO DE COMPRIMENTO
   
   Um acento sao 2 bytes em UTF-8 mas 1 slot na fonte. Para centrar texto
   e preciso saber quantos slots vai ocupar, nao quantos bytes tem.
============================================================================ */

int utf8_len_cp(const char* utf8) {
    if (!utf8) return 0;
    int n = 0;

    while (*utf8) {
        unsigned char ub = (unsigned char)*utf8;
        uint32_t cp;
        int avanco;

        if (ub < 0x80) {
            cp = ub; avanco = 1;
        }
        else if (ub >= 0xC2 && ub <= 0xDF &&
                 ((unsigned char)utf8[1] & 0xC0) == 0x80) {
            cp = ((uint32_t)(ub & 0x1F) << 6) |
                 ((unsigned char)utf8[1] & 0x3F);
            avanco = 2;
        }
        else if (ub >= 0xE0 && ub <= 0xEF &&
                 ((unsigned char)utf8[1] & 0xC0) == 0x80 &&
                 ((unsigned char)utf8[2] & 0xC0) == 0x80) {
            cp = ((uint32_t)(ub & 0x0F) << 12) |
                 ((uint32_t)((unsigned char)utf8[1] & 0x3F) << 6) |
                 ((unsigned char)utf8[2] & 0x3F);
            avanco = 3;
        }
        else if (ub >= 0xF0 && ub <= 0xF4 &&
                 ((unsigned char)utf8[1] & 0xC0) == 0x80 &&
                 ((unsigned char)utf8[2] & 0xC0) == 0x80 &&
                 ((unsigned char)utf8[3] & 0xC0) == 0x80) {
            cp = '?'; avanco = 4;
        }
        else {
            cp = '?'; avanco = 1;
        }

        if (utf8_pack_cp(cp) != 0) n++;
        utf8 += avanco;
    }
    return n;
}
