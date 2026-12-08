//74HC595 (8ビット シフトレジスタ) — HC595.SETUP/OUT/PIN/CLEAR コマンド
//GPIOのビットバングでSER/SRCLK/RCLKを駆動する。SPI専用ピンは不要。
//
//接続 (既定ピン、HC595.SETUPで変更可):
//  RP2040-Zero GP9  (OUT2) → SER   (74HC595 pin14 DS、データ)
//  RP2040-Zero GP12 (OUT5) → SRCLK (74HC595 pin11 SH_CP、シフトクロック)
//  RP2040-Zero GP13 (OUT6) → RCLK  (74HC595 pin12 ST_CP、ラッチクロック)
//  74HC595 OE (pin13) → GND (常時出力有効)
//  74HC595 SRCLR (pin10) → VCC (クリアしない)
//多段接続: 1段目 QH' (pin9) → 2段目 SER、SRCLK/RCLKは全段共通。
//
//仕様:
//  HC595.SETUP <data>,<clock>,<latch>{,<bits>}
//      接続ピンとビット数を設定する。bits は 8の倍数で 8-64 (1-8段)。
//      省略時は bits 現状維持 (初期値8)。
//  HC595.OUT <value>
//      全出力を一括更新する。bit0=1段目QA ... bit7=1段目QH、
//      bit8-15=2段目 (16bit値のみ、上位ビットは0)。
//      負の数は下位16bitのパターンとして扱う。
//  HC595.OUT [<n>]{,<m>}
//      配列 [n] から m バイト (m段=8×m出力) を連続送信し、最後にラッチ1回。
//      配列[0]が1段目 (マイコンに近いチップ)、[1]が2段目... に対応する
//      (ハード的には後ろに送ったバイトが1段目に残るため、配列は後ろから送信)。
//      m を増やせば8段を超える多段にも対応する。bits設定には依存しない。
//  HC595.PIN <n>,<value>
//      出力 n (0..bits-1) だけを 0/1 に更新する (他のビットは保持)。
//  HC595.CLEAR
//      設定済みビット数 (bits) 分を0にする。
//
//SETUPなしで HC595.OUT を使用可能 (既定ピン・8bit)。
//CLV/起動時には既定ピン・8bitへ戻り、最大8段 (64bit) 分を消灯する
//(8段を超える多段はプログラム側で HC595.OUT [n],m の0データで消灯)。
//
//タイミング: 各エッジ1µs待ちのビットバング。8bit送信+ラッチは数十µs、
//mバイトの配列送信は約16×mµsで完了し、NTSC映像のDMA割込みを妨げない。
#ifndef __EXT_HC595_H__
#define __EXT_HC595_H__
#include "all_includes.h"

static int hc_data = 9;        // SER (既定GP9=OUT2)
static int hc_clock = 12;      // SRCLK (既定GP12=OUT5)
static int hc_latch = 13;      // RCLK (既定GP13=OUT6)
static int hc_bits = 8;        // 出力ビット数 (8-64、8の倍数)
static uint64_t hc_shadow = 0; // 現在の出力状態 (bit0=1段目QA)

// 接続ピンを出力へ初期化 (全ピンLow)
static void hc595_init_pins(void) {
    gpio_init(hc_data);
    gpio_init(hc_clock);
    gpio_init(hc_latch);
    gpio_set_dir(hc_data, GPIO_OUT);
    gpio_set_dir(hc_clock, GPIO_OUT);
    gpio_set_dir(hc_latch, GPIO_OUT);
    gpio_put(hc_data, 0);
    gpio_put(hc_clock, 0);
    gpio_put(hc_latch, 0);
}

// v の下位 bits ビットを MSBファーストで送信し、RCLKパルスでラッチ
static void hc595_write_bits(uint64_t v, int bits) {
    // 64bit可変シフトはM0+で高コストなため、上位/下位32bitに分けて処理する
    uint32_t hi = (uint32_t)(v >> 32);
    uint32_t lo = (uint32_t)v;
    for (int i = bits - 1; i >= 0; i--) {
        uint32_t w = (i >= 32) ? hi : lo;
        gpio_put(hc_data, (int)((w >> (i & 31)) & 1));
        sleep_us(1);
        gpio_put(hc_clock, 1);
        sleep_us(1);
        gpio_put(hc_clock, 0);
    }
    gpio_put(hc_latch, 1);
    sleep_us(1);
    gpio_put(hc_latch, 0);
}

// 設定済みビット数 (hc_bits) で送信+ラッチ
static void hc595_write(uint64_t v) {
    hc595_write_bits(v, hc_bits);
}

// 配列[start]..[start+count-1] を1バイト=1段として連続送信し、最後にラッチ1回。
// 配列の後ろ (最終段) から送信することで、[start] が1段目 (マイコンに近いチップ)、
// [start+count-1] が最終段に対応する。
static void hc595_write_array(int start, int count) {
    for (int j = count - 1; j >= 0; j--) {
        int v = *basic_getArrayPtr((int16)(start + j)) & 0xFF;
        for (int i = 7; i >= 0; i--) {
            gpio_put(hc_data, (v >> i) & 1);
            sleep_us(1);
            gpio_put(hc_clock, 1);
            sleep_us(1);
            gpio_put(hc_clock, 0);
        }
    }
    gpio_put(hc_latch, 1);
    sleep_us(1);
    gpio_put(hc_latch, 0);
}

// CLV/起動時: 既定ピン・8bitへ戻し、最大8段 (64bit) 分を消灯
// (basic_clearVarsから呼ばれる。8段超の多段はプログラム側で消灯すること)
void hc595_reset(void) {
    hc_data = 9;
    hc_clock = 12;
    hc_latch = 13;
    hc_bits = 8;
    hc_shadow = 0;
    hc595_init_pins();
    hc595_write_bits(0, 64);
}

//HC595.SETUP <data>,<clock>,<latch>{,<bits>} — 接続ピンとビット数を設定
//  bits は 8の倍数で 8-64 (1-8段)。省略時は現状維持 (token_endも実行)。
S_INLINE void command_hc595_setup() {
    int d = token_expression();
    IJB_ERR_CHK();
    if (token_getCode() != TOKEN_COMMA) {
        command_error(ERR_SYNTAX_ERROR);
        return;
    }
    int c = token_expression();
    IJB_ERR_CHK();
    if (token_getCode() != TOKEN_COMMA) {
        command_error(ERR_SYNTAX_ERROR);
        return;
    }
    int l = token_expression();
    IJB_ERR_CHK();
    int bits = token_option1(hc_bits);
    IJB_ERR_CHK();
    if (d < 0 || d > 29 || c < 0 || c > 29 || l < 0 || l > 29 ||
        bits < 8 || bits > 64 || (bits & 7) != 0) {
        command_error(ERR_ILLEGAL_ARGUMENT);
        return;
    }
    hc_data = d;
    hc_clock = c;
    hc_latch = l;
    hc_bits = bits;
    hc595_init_pins();
    hc595_write(hc_shadow); // 現在のシャドウ内容を新しい構成で再送
}

//HC595.OUT <value> — 全出力を一括更新
//  bit0=1段目QA ... bit7=1段目QH、bit8-15=2段目 (16bit値のみ、上位は0)
//HC595.OUT [<n>]{,<m>} — 配列[n]からmバイト (m段) を連続送信 ([n]が1段目)
S_INLINE void command_hc595_out() {
    Token t;
    Token_get(t);
    IJB_ERR_CHK();
    if (t.code == TOKEN_ARRAY) {
        // 配列形式: HC595.OUT [n]{,m}
        int start = token_getArrayIndex();
        IJB_ERR_CHK();
        int count = token_option1(1); // 省略時1バイト (token_endも実行)
        IJB_ERR_CHK();
        if (count < 1 || start + count - 1 > IJB_SIZEOF_ARRAY_MAX - 1) {
            command_error(ERR_ILLEGAL_ARGUMENT);
            return;
        }
        hc595_write_array(start, count);
        return;
    }
    token_back();
    int v = token_expression();
    IJB_ERR_CHK();
    token_end();
    IJB_ERR_CHK();
    hc_shadow = (uint16_t)v; // 負の数は下位16bitのパターン (上位ビットは0)
    hc595_write(hc_shadow);
}

//HC595.PIN <n>,<value> — 出力n (0..bits-1) だけを0/1に更新 (他のビットは保持)
S_INLINE void command_hc595_pin() {
    int n = token_expression();
    IJB_ERR_CHK();
    if (token_getCode() != TOKEN_COMMA) {
        command_error(ERR_SYNTAX_ERROR);
        return;
    }
    int v = token_expression();
    IJB_ERR_CHK();
    token_end();
    IJB_ERR_CHK();
    if (n < 0 || n >= hc_bits || v < 0 || v > 1) {
        command_error(ERR_ILLEGAL_ARGUMENT);
        return;
    }
    if (v) {
        hc_shadow |= (uint64_t)1 << n;
    } else {
        hc_shadow &= ~((uint64_t)1 << n);
    }
    hc595_write(hc_shadow);
}

//HC595.CLEAR — 設定済みビット数 (bits) 分の出力を0にする
S_INLINE void command_hc595_clear() {
    token_end();
    IJB_ERR_CHK();
    hc_shadow = 0;
    hc595_write_bits(0, hc_bits);
}

#endif // __EXT_HC595_H__
