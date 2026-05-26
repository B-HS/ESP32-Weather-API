#include "ui_keyboard.hpp"
#include "ui_touch.hpp"
#include <Arduino.h>
#include <TFT_eSPI.h>
#include <U8g2_for_TFT_eSPI.h>
#include <cstring>

extern TFT_eSPI          tft;
extern U8g2_for_TFT_eSPI u8f;

// ============================================================================
// Layout constants — 320×240, 5 rows × 10 cols, keyboard y=120..240
// ============================================================================
namespace {
  constexpr int KB_COLS  = 10;
  constexpr int KB_ROWS  = 5;
  constexpr int COL_W    = 32;
  constexpr int ROW_H    = 24;
  constexpr int KB_TOP   = 120;

  constexpr int TITLE_Y  = 12;    // 5x8 baseline
  constexpr int BUF_Y    = 52;    // unifont baseline

  constexpr size_t MAX_BUF = 96;

  constexpr uint16_t C_KEY_FILL     = 0x18E3;
  constexpr uint16_t C_KEY_FILL_ACT = 0x6B4D;     // shift-locked / lang-active highlight
  constexpr uint16_t C_KEY_OK       = 0x0400;
  constexpr uint16_t C_KEY_CANCEL   = 0x6000;
  constexpr uint16_t C_KEY_BORDER   = 0x4208;
  constexpr uint16_t C_KEY_TEXT     = TFT_WHITE;
  constexpr uint16_t C_FLASH        = TFT_WHITE;

  // ==========================================================================
  // Key model
  // ==========================================================================
  enum Action : uint8_t {
    A_CHAR,      // ASCII char (ch)
    A_JAMO,      // Korean jamo (cho / jung / jong indices; only one direction may apply)
    A_BACK,
    A_SHIFT,
    A_LANG,
    A_OK,
    A_CANCEL,
    A_SPACE,     // ' '
    A_NONE,      // merged-cell continuation (don't draw, don't hit)
  };

  struct Key {
    Action      a;
    int8_t      cho;    // for A_JAMO; -1 if N/A
    int8_t      jung;   // for A_JAMO
    int8_t      jong;   // for A_JAMO
    char        ch;     // for A_CHAR / A_SPACE
    const char* label;
  };

  // Helpers to stay concise
  #define KC(c, s)       { A_CHAR,  -1,-1,-1, (c), (s) }
  #define KJ(cho_,ju_,jo_,s) { A_JAMO, (int8_t)(cho_), (int8_t)(ju_), (int8_t)(jo_), 0, (s) }
  #define KBACK          { A_BACK,  -1,-1,-1, 0, "<-" }
  #define KSHF           { A_SHIFT, -1,-1,-1, 0, "SHF" }
  #define KOK            { A_OK,    -1,-1,-1, 0, "OK" }
  #define KX             { A_CANCEL,-1,-1,-1, 0, "X" }
  #define KLANG_HAN      { A_LANG,  -1,-1,-1, 0, "\xED\x95\x9C" }   // "한"
  #define KLANG_EN       { A_LANG,  -1,-1,-1, 0, "EN" }
  #define KSPC           { A_SPACE, -1,-1,-1, ' ', " " }
  #define KNONE          { A_NONE,  -1,-1,-1, 0, "" }

  // ==========================================================================
  // ASCII layouts (lower + upper)
  // ==========================================================================
  const Key A_LOWER[KB_ROWS][KB_COLS] = {
    { KC('1',"1"),KC('2',"2"),KC('3',"3"),KC('4',"4"),KC('5',"5"),
      KC('6',"6"),KC('7',"7"),KC('8',"8"),KC('9',"9"),KC('0',"0") },
    { KC('q',"q"),KC('w',"w"),KC('e',"e"),KC('r',"r"),KC('t',"t"),
      KC('y',"y"),KC('u',"u"),KC('i',"i"),KC('o',"o"),KC('p',"p") },
    { KC('a',"a"),KC('s',"s"),KC('d',"d"),KC('f',"f"),KC('g',"g"),
      KC('h',"h"),KC('j',"j"),KC('k',"k"),KC('l',"l"),KBACK },
    { KSHF,       KC('z',"z"),KC('x',"x"),KC('c',"c"),KC('v',"v"),
      KC('b',"b"),KC('n',"n"),KC('m',"m"),KOK,       KX },
    { KLANG_HAN,  KSPC,       KNONE,      KNONE,      KNONE,
      KNONE,      KNONE,      KNONE,      KC(',',","), KC('.',".") },
  };

  const Key A_UPPER[KB_ROWS][KB_COLS] = {
    { KC('!',"!"),KC('@',"@"),KC('#',"#"),KC('$',"$"),KC('%',"%"),
      KC('^',"^"),KC('&',"&"),KC('*',"*"),KC('(',"("),KC(')',")") },
    { KC('Q',"Q"),KC('W',"W"),KC('E',"E"),KC('R',"R"),KC('T',"T"),
      KC('Y',"Y"),KC('U',"U"),KC('I',"I"),KC('O',"O"),KC('P',"P") },
    { KC('A',"A"),KC('S',"S"),KC('D',"D"),KC('F',"F"),KC('G',"G"),
      KC('H',"H"),KC('J',"J"),KC('K',"K"),KC('L',"L"),KBACK },
    { KSHF,       KC('Z',"Z"),KC('X',"X"),KC('C',"C"),KC('V',"V"),
      KC('B',"B"),KC('N',"N"),KC('M',"M"),KOK,       KX },
    { KLANG_HAN,  KSPC,       KNONE,      KNONE,      KNONE,
      KNONE,      KNONE,      KNONE,      KC(';',";"), KC(':',":") },
  };

  // ==========================================================================
  // Hangul dubeolsik (두벌식)
  //   cho idx:  ㄱㄲㄴㄷㄸㄹㅁㅂㅃㅅㅆㅇㅈㅉㅊㅋㅌㅍㅎ (0..18)
  //   jung idx: ㅏㅐㅑㅒㅓㅔㅕㅖㅗㅘㅙㅚㅛㅜㅝㅞㅟㅠㅡㅢㅣ (0..20)
  //   jong idx: -,ㄱㄲㄳㄴㄵㄶㄷㄹㄺㄻㄼㄽㄾㄿㅀㅁㅂㅄㅅㅆㅇㅈㅊㅋㅌㅍㅎ (0..27)
  // ==========================================================================
  const Key H_LOWER[KB_ROWS][KB_COLS] = {
    // Row 0 digits — same as ASCII
    { KC('1',"1"),KC('2',"2"),KC('3',"3"),KC('4',"4"),KC('5',"5"),
      KC('6',"6"),KC('7',"7"),KC('8',"8"),KC('9',"9"),KC('0',"0") },
    // Row 1: ㅂㅈㄷㄱㅅ ㅛㅕㅑㅐㅔ
    { KJ( 7,-1,17, "\xE3\x85\x82"), KJ(12,-1,22, "\xE3\x85\x88"), KJ( 3,-1, 7, "\xE3\x84\xB7"),
      KJ( 0,-1, 1, "\xE3\x84\xB1"), KJ( 9,-1,19, "\xE3\x85\x85"),
      KJ(-1,12,-1, "\xE3\x85\x9B"), KJ(-1, 6,-1, "\xE3\x85\x95"), KJ(-1, 2,-1, "\xE3\x85\x91"),
      KJ(-1, 1,-1, "\xE3\x85\x90"), KJ(-1, 5,-1, "\xE3\x85\x94") },
    // Row 2: ㅁㄴㅇㄹㅎ ㅗㅓㅏㅣ <-
    { KJ( 6,-1,16, "\xE3\x85\x81"), KJ( 2,-1, 4, "\xE3\x84\xB4"), KJ(11,-1,21, "\xE3\x85\x87"),
      KJ( 5,-1, 8, "\xE3\x84\xB9"), KJ(18,-1,27, "\xE3\x85\x8E"),
      KJ(-1, 8,-1, "\xE3\x85\x97"), KJ(-1, 4,-1, "\xE3\x85\x93"), KJ(-1, 0,-1, "\xE3\x85\x8F"),
      KJ(-1,20,-1, "\xE3\x85\xA3"), KBACK },
    // Row 3: SHF ㅋㅌㅊㅍ ㅠㅜㅡ OK X
    { KSHF,
      KJ(15,-1,24, "\xE3\x85\x8B"), KJ(16,-1,25, "\xE3\x85\x8C"), KJ(14,-1,23, "\xE3\x85\x8A"),
      KJ(17,-1,26, "\xE3\x85\x8D"),
      KJ(-1,17,-1, "\xE3\x85\xA0"), KJ(-1,13,-1, "\xE3\x85\x9C"), KJ(-1,18,-1, "\xE3\x85\xA1"),
      KOK, KX },
    // Row 4: EN SPACE×7 , .
    { KLANG_EN, KSPC, KNONE, KNONE, KNONE, KNONE, KNONE, KNONE,
      KC(',',","), KC('.',".") },
  };

  const Key H_UPPER[KB_ROWS][KB_COLS] = {
    // Row 0 digits — unchanged
    { KC('1',"1"),KC('2',"2"),KC('3',"3"),KC('4',"4"),KC('5',"5"),
      KC('6',"6"),KC('7',"7"),KC('8',"8"),KC('9',"9"),KC('0',"0") },
    // Row 1 shifted doubles: ㅃㅉㄸㄲㅆ ㅛㅕㅑㅒㅖ
    { KJ( 8,-1,-1, "\xE3\x85\x83"), KJ(13,-1,-1, "\xE3\x85\x89"), KJ( 4,-1,-1, "\xE3\x84\xB8"),
      KJ( 1,-1, 2, "\xE3\x84\xB2"), KJ(10,-1,20, "\xE3\x85\x86"),
      KJ(-1,12,-1, "\xE3\x85\x9B"), KJ(-1, 6,-1, "\xE3\x85\x95"), KJ(-1, 2,-1, "\xE3\x85\x91"),
      KJ(-1, 3,-1, "\xE3\x85\x92"), KJ(-1, 7,-1, "\xE3\x85\x96") },
    // Row 2/3/4 same as H_LOWER
    { KJ( 6,-1,16, "\xE3\x85\x81"), KJ( 2,-1, 4, "\xE3\x84\xB4"), KJ(11,-1,21, "\xE3\x85\x87"),
      KJ( 5,-1, 8, "\xE3\x84\xB9"), KJ(18,-1,27, "\xE3\x85\x8E"),
      KJ(-1, 8,-1, "\xE3\x85\x97"), KJ(-1, 4,-1, "\xE3\x85\x93"), KJ(-1, 0,-1, "\xE3\x85\x8F"),
      KJ(-1,20,-1, "\xE3\x85\xA3"), KBACK },
    { KSHF,
      KJ(15,-1,24, "\xE3\x85\x8B"), KJ(16,-1,25, "\xE3\x85\x8C"), KJ(14,-1,23, "\xE3\x85\x8A"),
      KJ(17,-1,26, "\xE3\x85\x8D"),
      KJ(-1,17,-1, "\xE3\x85\xA0"), KJ(-1,13,-1, "\xE3\x85\x9C"), KJ(-1,18,-1, "\xE3\x85\xA1"),
      KOK, KX },
    { KLANG_EN, KSPC, KNONE, KNONE, KNONE, KNONE, KNONE, KNONE,
      KC(',',","), KC('.',".") },
  };

  #undef KC
  #undef KJ
  #undef KBACK
  #undef KSHF
  #undef KOK
  #undef KX
  #undef KLANG_HAN
  #undef KLANG_EN
  #undef KSPC
  #undef KNONE

  // ==========================================================================
  // Hangul compose state + helpers
  // ==========================================================================
  int8_t combineJung(int8_t a, int8_t b) {
    if (a == 8) {  // ㅗ
      if (b == 0)  return 9;   // + ㅏ = ㅘ
      if (b == 1)  return 10;  // + ㅐ = ㅙ
      if (b == 20) return 11;  // + ㅣ = ㅚ
    }
    if (a == 13) { // ㅜ
      if (b == 4)  return 14;  // + ㅓ = ㅝ
      if (b == 5)  return 15;  // + ㅔ = ㅞ
      if (b == 20) return 16;  // + ㅣ = ㅟ
    }
    if (a == 18 && b == 20) return 19;  // ㅡ + ㅣ = ㅢ
    return -1;
  }

  int8_t combineJong(int8_t a, int8_t b) {
    if (a == 1  && b == 19) return 3;   // ㄱ+ㅅ=ㄳ
    if (a == 4  && b == 22) return 5;   // ㄴ+ㅈ=ㄵ
    if (a == 4  && b == 27) return 6;   // ㄴ+ㅎ=ㄶ
    if (a == 8  && b == 1)  return 9;   // ㄹ+ㄱ=ㄺ
    if (a == 8  && b == 16) return 10;  // ㄹ+ㅁ=ㄻ
    if (a == 8  && b == 17) return 11;  // ㄹ+ㅂ=ㄼ
    if (a == 8  && b == 19) return 12;  // ㄹ+ㅅ=ㄽ
    if (a == 8  && b == 25) return 13;  // ㄹ+ㅌ=ㄾ
    if (a == 8  && b == 26) return 14;  // ㄹ+ㅍ=ㄿ
    if (a == 8  && b == 27) return 15;  // ㄹ+ㅎ=ㅀ
    if (a == 17 && b == 19) return 18;  // ㅂ+ㅅ=ㅄ
    return -1;
  }

  // Compound → (simple_kept, trailing_piece). trailing_piece is the jong_idx of
  // the second component which is what will become the cho of a new syllable.
  bool splitJong(int8_t comp, int8_t* keep, int8_t* tail) {
    switch (comp) {
      case 3:  *keep = 1;  *tail = 19; return true;
      case 5:  *keep = 4;  *tail = 22; return true;
      case 6:  *keep = 4;  *tail = 27; return true;
      case 9:  *keep = 8;  *tail = 1;  return true;
      case 10: *keep = 8;  *tail = 16; return true;
      case 11: *keep = 8;  *tail = 17; return true;
      case 12: *keep = 8;  *tail = 19; return true;
      case 13: *keep = 8;  *tail = 25; return true;
      case 14: *keep = 8;  *tail = 26; return true;
      case 15: *keep = 8;  *tail = 27; return true;
      case 18: *keep = 17; *tail = 19; return true;
    }
    return false;
  }

  bool splitJung(int8_t comp, int8_t* keep, int8_t* /*tail*/) {
    switch (comp) {
      case 9:  case 10: case 11: *keep = 8;  return true;
      case 14: case 15: case 16: *keep = 13; return true;
      case 19:                  *keep = 18; return true;
    }
    return false;
  }

  // simple jong_idx → cho_idx (for syllable-splitting when vowel follows)
  int8_t jongToCho(int8_t jong) {
    switch (jong) {
      case 1:  return 0;   case 2:  return 1;   case 4:  return 2;
      case 7:  return 3;   case 8:  return 5;   case 16: return 6;
      case 17: return 7;   case 19: return 9;   case 20: return 10;
      case 21: return 11;  case 22: return 12;  case 23: return 14;
      case 24: return 15;  case 25: return 16;  case 26: return 17;
      case 27: return 18;
    }
    return -1;
  }

  // Compatibility jamo codepoint for each index (used when emitting a standalone
  // jamo that couldn't become a syllable).
  constexpr uint16_t CHO_COMPAT[19] = {
    0x3131,0x3132,0x3134,0x3137,0x3138,0x3139,0x3141,0x3142,
    0x3143,0x3145,0x3146,0x3147,0x3148,0x3149,0x314A,0x314B,
    0x314C,0x314D,0x314E
  };
  constexpr uint16_t JUNG_COMPAT[21] = {
    0x314F,0x3150,0x3151,0x3152,0x3153,0x3154,0x3155,0x3156,
    0x3157,0x3158,0x3159,0x315A,0x315B,0x315C,0x315D,0x315E,
    0x315F,0x3160,0x3161,0x3162,0x3163
  };

  int encodeUtf8(uint32_t cp, char* out) {
    if (cp < 0x80) { out[0] = (char)cp; return 1; }
    if (cp < 0x800) {
      out[0] = (char)(0xC0 | (cp >> 6));
      out[1] = (char)(0x80 | (cp & 0x3F));
      return 2;
    }
    if (cp < 0x10000) {
      out[0] = (char)(0xE0 | (cp >> 12));
      out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
      out[2] = (char)(0x80 | (cp & 0x3F));
      return 3;
    }
    return 0;
  }

  // ==========================================================================
  // Runtime state
  // ==========================================================================
  char     s_prompt[48]   = "";
  size_t   s_maxLen       = MAX_BUF - 1;
  char     s_committed[MAX_BUF] = "";
  size_t   s_commLen      = 0;
  int8_t   s_cho          = -1;
  int8_t   s_jung         = -1;
  int8_t   s_jong         = -1;
  bool     s_shift        = false;
  bool     s_hangul       = false;    // false=ASCII, true=Hangul
  bool     s_open         = false;
  bool     s_prevDown     = false;
  KbResult s_result       = KbResult::NONE;

  const Key& keyAt(int r, int c) {
    if (s_hangul) return (s_shift ? H_UPPER : H_LOWER)[r][c];
    else          return (s_shift ? A_UPPER : A_LOWER)[r][c];
  }

  // --------------------------------------------------------------------------
  // Committed buffer editing (UTF-8 aware)
  // --------------------------------------------------------------------------
  size_t currentTotalLen();   // fwd

  void commitAppendCp(uint32_t cp) {
    char bytes[4];
    int n = encodeUtf8(cp, bytes);
    if (n <= 0) return;
    if (s_commLen + n >= MAX_BUF) return;
    memcpy(s_committed + s_commLen, bytes, n);
    s_commLen += n;
    s_committed[s_commLen] = '\0';
  }

  void commitSyllable() {
    if (s_cho >= 0 && s_jung >= 0) {
      uint32_t cp = 0xAC00u + ((uint32_t)s_cho * 21 + (uint32_t)s_jung) * 28
                  + (s_jong >= 0 ? (uint32_t)s_jong : 0);
      commitAppendCp(cp);
    } else if (s_cho >= 0) {
      commitAppendCp(CHO_COMPAT[s_cho]);
    } else if (s_jung >= 0) {
      commitAppendCp(JUNG_COMPAT[s_jung]);
    }
    s_cho = s_jung = s_jong = -1;
  }

  void popLastCommittedCp() {
    if (s_commLen == 0) return;
    size_t i = s_commLen;
    do { i--; } while (i > 0 && (s_committed[i] & 0xC0) == 0x80);
    s_committed[i] = '\0';
    s_commLen = i;
  }

  // --------------------------------------------------------------------------
  // Jamo input handlers
  // --------------------------------------------------------------------------
  void inputVowel(int8_t jung_in) {
    if (s_cho < 0 && s_jung < 0) {
      // Standalone vowel — no cho to start a syllable.
      commitAppendCp(JUNG_COMPAT[jung_in]);
      return;
    }
    if (s_cho >= 0 && s_jung < 0) {
      s_jung = jung_in;
      return;
    }
    if (s_cho >= 0 && s_jung >= 0 && s_jong < 0) {
      int8_t comp = combineJung(s_jung, jung_in);
      if (comp >= 0) { s_jung = comp; return; }
      // Can't compound — commit current syllable and start new standalone vowel.
      commitSyllable();
      commitAppendCp(JUNG_COMPAT[jung_in]);
      return;
    }
    // cho + jung + jong exists → the jong "slides off" to become the new syllable's cho.
    // If jong was compound, only the trailing half slides; first half stays.
    int8_t newCho = -1;
    int8_t kept   = 0;
    int8_t tail   = 0;
    if (splitJong(s_jong, &kept, &tail)) {
      s_jong = kept;
      newCho = jongToCho(tail);
    } else {
      newCho = jongToCho(s_jong);
      s_jong = -1;    // simple jong moved entirely → current syllable has none
    }
    commitSyllable();
    s_cho  = newCho;
    s_jung = jung_in;
    s_jong = -1;
  }

  void inputConsonant(int8_t cho_in, int8_t jong_in) {
    // Empty state → start new syllable with cho (if cho-capable).
    if (s_cho < 0 && s_jung < 0) {
      if (cho_in >= 0) { s_cho = cho_in; return; }
      // purely-jong consonant (extremely rare input) — just emit standalone
      if (jong_in >= 0) commitAppendCp(0x3131 + jong_in);   // approximation
      return;
    }
    // cho without jung yet → overwrite cho (commit the old one as standalone)
    if (s_cho >= 0 && s_jung < 0) {
      commitAppendCp(CHO_COMPAT[s_cho]);
      s_cho = (cho_in >= 0) ? cho_in : -1;
      return;
    }
    // cho+jung (no jong) → try as jong
    if (s_cho >= 0 && s_jung >= 0 && s_jong < 0) {
      if (jong_in >= 0) { s_jong = jong_in; return; }
      // can't be jong (e.g. ㄸ ㅃ ㅉ) → commit + start new
      commitSyllable();
      if (cho_in >= 0) s_cho = cho_in;
      return;
    }
    // cho+jung+jong → try combining jong into compound
    if (s_cho >= 0 && s_jung >= 0 && s_jong >= 0) {
      if (jong_in >= 0) {
        int8_t comp = combineJong(s_jong, jong_in);
        if (comp >= 0) { s_jong = comp; return; }
      }
      // can't combine → commit + start new
      commitSyllable();
      if (cho_in >= 0) s_cho = cho_in;
    }
  }

  // --------------------------------------------------------------------------
  // Generic input helpers
  // --------------------------------------------------------------------------
  void insertAscii(char ch) {
    // Flush any in-progress Hangul syllable first so mixed text reads correctly.
    if (s_cho >= 0 || s_jung >= 0 || s_jong >= 0) commitSyllable();
    if (s_commLen < s_maxLen) {
      s_committed[s_commLen++] = ch;
      s_committed[s_commLen]   = '\0';
    }
  }

  void doBackspace() {
    if (s_jong >= 0) {
      int8_t keep, tail;
      if (splitJong(s_jong, &keep, &tail)) s_jong = keep;
      else                                 s_jong = -1;
      return;
    }
    if (s_jung >= 0) {
      int8_t keep, tail;
      if (splitJung(s_jung, &keep, &tail)) s_jung = keep;
      else                                 s_jung = -1;
      return;
    }
    if (s_cho >= 0) { s_cho = -1; return; }
    popLastCommittedCp();
  }

  // ==========================================================================
  // Jamo glyph drawing — u8g2's Korean fonts cover only Hangul syllables
  // (U+AC00..D7A3), not Compatibility Jamo (U+3131..U+318E). We draw those
  // ourselves on a 16×16 cell using TFT primitives.
  // ==========================================================================
  uint16_t decodeUtf8Cp(const char* s) {
    uint8_t c0 = (uint8_t)s[0];
    if (c0 < 0x80) return c0;
    if ((c0 & 0xE0) == 0xC0) return ((c0 & 0x1F) << 6) | ((uint8_t)s[1] & 0x3F);
    if ((c0 & 0xF0) == 0xE0)
      return ((c0 & 0x0F) << 12) | (((uint8_t)s[1] & 0x3F) << 6) | ((uint8_t)s[2] & 0x3F);
    return 0;
  }

  inline void HL(int x, int y, int w, uint16_t c) { tft.drawFastHLine(x, y, w, c); }
  inline void VL(int x, int y, int h, uint16_t c) { tft.drawFastVLine(x, y, h, c); }
  inline void LN(int x0, int y0, int x1, int y1, uint16_t c) { tft.drawLine(x0, y0, x1, y1, c); }

  // Draw a single compatibility jamo into the 16×16 cell whose top-left is
  // (bx, by). Unknown codepoints just render a small diamond so issues are
  // visible rather than silently invisible.
  void drawJamoGlyph(int bx, int by, uint16_t cp, uint16_t c) {
    // Standard reference coordinates inside a 16×16 box.
    const int L = bx + 2,  R = bx + 13;
    const int T = by + 2,  B = by + 13;
    const int CX = bx + 7, CY = by + 7;

    switch (cp) {
      // ---- Consonants ----
      case 0x3131: // ㄱ
        HL(L, T, R - L + 1, c); VL(R, T, B - T + 1, c); break;
      case 0x3132: // ㄲ (two ㄱ)
        HL(bx + 1, T, 5, c); VL(bx + 5, T, B - T + 1, c);
        HL(bx + 9, T, 6, c); VL(bx + 14, T, B - T + 1, c); break;
      case 0x3134: // ㄴ
        VL(L, T, B - T + 1, c); HL(L, B, R - L + 1, c); break;
      case 0x3137: // ㄷ
        HL(L, T, R - L + 1, c); VL(L, T, B - T + 1, c); HL(L, B, R - L + 1, c); break;
      case 0x3138: // ㄸ
        HL(bx + 1, T, 5, c); VL(bx + 1, T, B - T + 1, c); HL(bx + 1, B, 5, c);
        HL(bx + 9, T, 6, c); VL(bx + 9, T, B - T + 1, c); HL(bx + 9, B, 6, c); break;
      case 0x3139: // ㄹ
        HL(L, T, R - L + 1, c); VL(R, T, 6, c);
        HL(L, by + 7, R - L + 1, c);
        VL(L, by + 7, B - by - 6, c); HL(L, B, R - L + 1, c); break;
      case 0x3141: // ㅁ
        tft.drawRect(L, T, R - L + 1, B - T + 1, c); break;
      case 0x3142: // ㅂ
        VL(L, T, B - T + 1, c); VL(R, T, B - T + 1, c);
        HL(L, by + 8, R - L + 1, c); HL(L, B, R - L + 1, c); break;
      case 0x3143: // ㅃ
        VL(bx + 1, T, B - T + 1, c); VL(bx + 5, T, B - T + 1, c);
        HL(bx + 1, by + 8, 5, c); HL(bx + 1, B, 5, c);
        VL(bx + 9, T, B - T + 1, c); VL(bx + 14, T, B - T + 1, c);
        HL(bx + 9, by + 8, 6, c); HL(bx + 9, B, 6, c); break;
      case 0x3145: // ㅅ
        LN(CX, T, L, B, c); LN(CX, T, R, B, c); break;
      case 0x3146: // ㅆ
        LN(bx + 3, T, bx + 0, B, c); LN(bx + 3, T, bx + 6, B, c);
        LN(bx + 11, T, bx + 8, B, c); LN(bx + 11, T, bx + 14, B, c); break;
      case 0x3147: // ㅇ
        tft.drawCircle(CX, CY, 5, c); break;
      case 0x3148: // ㅈ
        HL(L, T, R - L + 1, c);
        LN(CX, by + 4, L, B, c); LN(CX, by + 4, R, B, c); break;
      case 0x3149: // ㅉ
        HL(bx + 1, T, 5, c);
        LN(bx + 3, by + 4, bx + 0, B, c); LN(bx + 3, by + 4, bx + 6, B, c);
        HL(bx + 9, T, 6, c);
        LN(bx + 11, by + 4, bx + 8, B, c); LN(bx + 11, by + 4, bx + 14, B, c); break;
      case 0x314A: // ㅊ
        VL(CX, by, 2, c);
        HL(L, by + 3, R - L + 1, c);
        LN(CX, by + 6, L, B, c); LN(CX, by + 6, R, B, c); break;
      case 0x314B: // ㅋ
        HL(L, T, R - L + 1, c); VL(R, T, B - T + 1, c); HL(L, by + 8, R - L + 1, c); break;
      case 0x314C: // ㅌ
        HL(L, T, R - L + 1, c); VL(L, T, B - T + 1, c);
        HL(L, by + 8, R - L + 1, c); HL(L, B, R - L + 1, c); break;
      case 0x314D: // ㅍ
        HL(L, by + 4, R - L + 1, c);
        VL(bx + 5, by + 4, 7, c); VL(bx + 10, by + 4, 7, c);
        HL(L, by + 11, R - L + 1, c); break;
      case 0x314E: // ㅎ
        VL(CX, by, 2, c);
        HL(L, by + 3, R - L + 1, c);
        tft.drawCircle(CX, by + 10, 3, c); break;

      // ---- Vowels ----
      case 0x314F: // ㅏ
        VL(bx + 7, T, B - T + 1, c); HL(bx + 7, by + 8, R - (bx + 7) + 1, c); break;
      case 0x3150: // ㅐ
        VL(bx + 6, T, B - T + 1, c); HL(bx + 6, by + 8, 5, c);
        VL(bx + 11, T, B - T + 1, c); break;
      case 0x3151: // ㅑ
        VL(bx + 7, T, B - T + 1, c);
        HL(bx + 7, by + 5, R - (bx + 7) + 1, c);
        HL(bx + 7, by + 11, R - (bx + 7) + 1, c); break;
      case 0x3152: // ㅒ
        VL(bx + 5, T, B - T + 1, c);
        HL(bx + 5, by + 5, 6, c); HL(bx + 5, by + 11, 6, c);
        VL(bx + 11, T, B - T + 1, c); break;
      case 0x3153: // ㅓ
        HL(L, by + 8, 7, c); VL(bx + 7, T, B - T + 1, c); break;
      case 0x3154: // ㅔ
        HL(L, by + 8, 5, c); VL(bx + 5, T, B - T + 1, c);
        VL(bx + 11, T, B - T + 1, c); break;
      case 0x3155: // ㅕ
        VL(bx + 7, T, B - T + 1, c);
        HL(L, by + 5, 8, c); HL(L, by + 11, 8, c); break;
      case 0x3156: // ㅖ
        HL(L, by + 5, 6, c); HL(L, by + 11, 6, c);
        VL(bx + 5, T, B - T + 1, c); VL(bx + 11, T, B - T + 1, c); break;
      case 0x3157: // ㅗ
        VL(bx + 7, T, 7, c); HL(L, by + 9, R - L + 1, c); break;
      case 0x315B: // ㅛ
        VL(bx + 5, by + 3, 7, c); VL(bx + 10, by + 3, 7, c);
        HL(L, by + 10, R - L + 1, c); break;
      case 0x315C: // ㅜ
        HL(L, by + 6, R - L + 1, c); VL(bx + 7, by + 6, 8, c); break;
      case 0x3160: // ㅠ
        HL(L, by + 5, R - L + 1, c);
        VL(bx + 5, by + 5, 7, c); VL(bx + 10, by + 5, 7, c); break;
      case 0x3161: // ㅡ
        HL(L, by + 8, R - L + 1, c); break;
      case 0x3163: // ㅣ
        VL(bx + 7, T, B - T + 1, c); break;

      default:
        // Visible fallback marker for unsupported jamo.
        tft.drawRect(bx + 5, by + 5, 6, 6, c); break;
    }
  }

  // ==========================================================================
  // Rendering
  // ==========================================================================
  // Merge-aware cell inspection. A_NONE cells are "continuation" of the
  // previous real key (used for wide SPACE). Any non-A_NONE cell starts its
  // own span, so keys that happen to share struct fields (e.g. all A_JAMO
  // keys with ch=0) are still distinct.
  bool isSpanStart(int row, int col) {
    if (col == 0) return true;
    return keyAt(row, col).a != A_NONE;
  }
  int spanEnd(int row, int col) {
    int c = col;
    while (c + 1 < KB_COLS && keyAt(row, c + 1).a == A_NONE) c++;
    return c;
  }

  void drawKey(int row, int col, bool flash) {
    if (!isSpanStart(row, col)) return;
    const Key& k = keyAt(row, col);
    if (k.a == A_NONE) return;

    const int x = col * COL_W;
    const int y = KB_TOP + row * ROW_H;
    const int w = (spanEnd(row, col) - col + 1) * COL_W;

    const bool shiftLocked = (k.a == A_SHIFT && s_shift);
    const bool langActive  = (k.a == A_LANG  && s_hangul);

    uint16_t fill = flash             ? C_FLASH
                  : (k.a == A_OK)     ? C_KEY_OK
                  : (k.a == A_CANCEL) ? C_KEY_CANCEL
                  : (shiftLocked || langActive) ? C_KEY_FILL_ACT
                  :                     C_KEY_FILL;
    uint16_t text = flash ? TFT_BLACK : C_KEY_TEXT;

    tft.fillRect(x + 1, y + 1, w - 2, ROW_H - 2, fill);
    tft.drawRect(x, y, w, ROW_H, C_KEY_BORDER);

    // Pick label: LANG key flips between "한" and "EN" based on current mode.
    const char* label = k.label;
    if (k.a == A_LANG) label = s_hangul ? "EN" : "\xED\x95\x9C";

    // Compat jamo labels (ㄱ ㅏ …) aren't in the font — draw them ourselves.
    // ASCII-only labels render crisper with profont15; the "한" mode-switch
    // label and any future non-ASCII labels fall back to unifont.
    uint16_t cp = decodeUtf8Cp(label);
    if (cp >= 0x3131 && cp <= 0x318E) {
      drawJamoGlyph(x + (w - 16) / 2, y + (ROW_H - 16) / 2, cp, text);
    } else {
      const uint8_t* font = (cp > 0 && cp < 0x80)
                            ? u8g2_font_profont15_tr
                            : u8g2_font_unifont_t_korean2;
      u8f.setFont(font);
      u8f.setForegroundColor(text);
      u8f.setBackgroundColor(fill);
      int lw = u8f.getUTF8Width(label);
      int baselineY = (cp < 0x80) ? (y + ROW_H - 7) : (y + 18);
      u8f.setCursor(x + (w - lw) / 2, baselineY);
      u8f.print(label);
    }
  }

  void drawAllKeys() {
    for (int r = 0; r < KB_ROWS; r++)
      for (int c = 0; c < KB_COLS; c++)
        drawKey(r, c, false);
  }

  void drawTitle() {
    tft.fillRect(0, 0, 320, 18, TFT_BLACK);
    u8f.setFont(u8g2_font_5x8_tr);
    u8f.setBackgroundColor(TFT_BLACK);
    u8f.setForegroundColor(TFT_LIGHTGREY);
    u8f.setCursor(6, TITLE_Y);
    u8f.print(s_prompt);

    char cnt[16];
    snprintf(cnt, sizeof(cnt), "%u/%u", (unsigned)currentTotalLen(), (unsigned)s_maxLen);
    u8f.setForegroundColor(TFT_DARKGREY);
    int w = u8f.getUTF8Width(cnt);
    u8f.setCursor(320 - 6 - w, TITLE_Y);
    u8f.print(cnt);
  }

  // Compose the live display string: committed + in-progress syllable.
  void buildDisplay(char* out, size_t outSize) {
    size_t n = (s_commLen < outSize - 1) ? s_commLen : outSize - 1;
    memcpy(out, s_committed, n);
    out[n] = '\0';

    // Append current in-progress syllable (if any).
    char tail[8] = {0};
    int tn = 0;
    if (s_cho >= 0 && s_jung >= 0) {
      uint32_t cp = 0xAC00u + ((uint32_t)s_cho * 21 + (uint32_t)s_jung) * 28
                  + (s_jong >= 0 ? (uint32_t)s_jong : 0);
      tn = encodeUtf8(cp, tail);
    } else if (s_cho >= 0) {
      tn = encodeUtf8(CHO_COMPAT[s_cho], tail);
    } else if (s_jung >= 0) {
      tn = encodeUtf8(JUNG_COMPAT[s_jung], tail);
    }
    if (tn > 0 && n + tn < outSize) {
      memcpy(out + n, tail, tn);
      out[n + tn] = '\0';
    }
  }

  size_t currentTotalLen() {
    size_t n = s_commLen;
    if (s_cho >= 0 && s_jung >= 0) n += 3;
    else if (s_cho >= 0 || s_jung >= 0) n += 3;   // compat jamo is also 3 bytes
    return n;
  }

  void drawBuffer() {
    tft.fillRect(0, 20, 320, 92, TFT_BLACK);

    char display[MAX_BUF + 8];
    buildDisplay(display, sizeof(display));

    u8f.setFont(u8g2_font_unifont_t_korean2);
    u8f.setForegroundColor(TFT_WHITE);
    u8f.setBackgroundColor(TFT_BLACK);

    // Walk codepoint-by-codepoint so compat jamo get our own bitmap renderer
    // and everything else (ASCII + Hangul syllables) goes through u8g2.
    int cursorX = 6;
    const char* p = display;
    while (*p && cursorX < 310) {
      uint8_t c0 = (uint8_t)*p;
      int len;
      uint16_t cp;
      if (c0 < 0x80) { cp = c0; len = 1; }
      else if ((c0 & 0xE0) == 0xC0) { cp = ((c0 & 0x1F) << 6) | ((uint8_t)p[1] & 0x3F); len = 2; }
      else if ((c0 & 0xF0) == 0xE0) { cp = ((c0 & 0x0F) << 12) | (((uint8_t)p[1] & 0x3F) << 6) | ((uint8_t)p[2] & 0x3F); len = 3; }
      else { len = 1; cp = '?'; }

      if (cp >= 0x3131 && cp <= 0x318E) {
        drawJamoGlyph(cursorX, BUF_Y - 16, cp, TFT_WHITE);
        cursorX += 16;
      } else {
        char one[5] = {0};
        memcpy(one, p, len);
        u8f.setCursor(cursorX, BUF_Y);
        u8f.print(one);
        cursorX += u8f.getUTF8Width(one);
      }
      p += len;
    }

    tft.fillRect(cursorX + 2, BUF_Y - 14, 2, 16, TFT_CYAN);
  }

  void redrawAll() {
    tft.fillScreen(TFT_BLACK);
    drawTitle();
    drawBuffer();
    tft.drawFastHLine(0, 62, 320, C_KEY_BORDER);
    tft.drawFastHLine(0, KB_TOP - 1, 320, C_KEY_BORDER);
    drawAllKeys();
  }

  // Touch → (row, col) in kb grid
  bool hit(int tx, int ty, int* row, int* col) {
    if (ty < KB_TOP) return false;
    int r = (ty - KB_TOP) / ROW_H;
    if (r < 0 || r >= KB_ROWS) return false;
    int c = tx / COL_W;
    if (c < 0 || c >= KB_COLS) return false;
    *row = r;
    *col = c;
    return true;
  }

  void dispatch(int row, int col) {
    // Resolve A_NONE continuation cells back to their span start.
    int c = col;
    while (c > 0 && keyAt(row, c).a == A_NONE) c--;
    const Key& k = keyAt(row, c);
    if (k.a == A_NONE) return;

    drawKey(row, c, true);
    delay(45);

    switch (k.a) {
      case A_CHAR:
        insertAscii(k.ch);
        break;

      case A_SPACE:
        insertAscii(' ');
        break;

      case A_JAMO:
        if (!s_hangul) {
          // Safety — shouldn't happen with active layout
          break;
        }
        if (k.jung >= 0) {
          inputVowel(k.jung);
        } else {
          inputConsonant(k.cho, k.jong);
        }
        break;

      case A_BACK:
        doBackspace();
        break;

      case A_SHIFT:
        s_shift = !s_shift;
        drawAllKeys();
        return;

      case A_LANG:
        if (s_cho >= 0 || s_jung >= 0 || s_jong >= 0) commitSyllable();
        s_hangul = !s_hangul;
        s_shift  = false;
        drawAllKeys();
        drawBuffer();
        drawTitle();
        return;

      case A_OK:
        if (s_cho >= 0 || s_jung >= 0 || s_jong >= 0) commitSyllable();
        s_result = KbResult::SUBMITTED;
        s_open   = false;
        drawKey(row, c, false);
        return;

      case A_CANCEL:
        s_result = KbResult::CANCELLED;
        s_open   = false;
        drawKey(row, c, false);
        return;

      case A_NONE:
        return;
    }

    drawKey(row, c, false);
    drawBuffer();
    drawTitle();
  }
}

// ============================================================================
// Public API
// ============================================================================
void keyboardOpen(const char* prompt, size_t maxLen, KbMode mode) {
  touchWaitRelease();
  strncpy(s_prompt, prompt, sizeof(s_prompt) - 1);
  s_prompt[sizeof(s_prompt) - 1] = '\0';
  s_maxLen       = (maxLen > MAX_BUF - 1) ? MAX_BUF - 1 : maxLen;
  s_committed[0] = '\0';
  s_commLen      = 0;
  s_cho = s_jung = s_jong = -1;
  s_shift        = false;
  s_hangul       = (mode == KbMode::HANGUL);
  s_result       = KbResult::NONE;
  s_prevDown     = false;
  s_open         = true;
  redrawAll();
}

KbResult keyboardPoll() {
  if (!s_open && s_result != KbResult::NONE) return s_result;
  if (!s_open) return KbResult::NONE;

  uint16_t tx, ty;
  bool down = touchRead(&tx, &ty);

  if (down && !s_prevDown) {
    int row, col;
    if (hit(tx, ty, &row, &col)) dispatch(row, col);
  }
  s_prevDown = down;
  return s_result;
}

const char* keyboardBuffer() {
  // Make sure any unfinished syllable is flushed on read.
  if (s_cho >= 0 || s_jung >= 0 || s_jong >= 0) {
    // Non-const: finalize state on read so caller sees complete text.
    commitSyllable();
  }
  return s_committed;
}
