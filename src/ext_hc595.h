//74HC595 (8ビット シフトレジスタ) — HC595.SETUP/OUT/PIN/CLEAR コマンド
//GPIOのビットバングでSER/SRCLK/RCLKを駆動する。SPI専用ピンは不要。
//
//接続 (既定ピン、HC595.SETUPで変更可):
//  RP2040-Zero GP9  (OUT2) → SER   (74HC595 pin14 DS、データ)
//  RP2040-Zero GP12 (OUT5) → SRCLK (74HC595 pin11 SH_CP、シフトクロック)
//  RP2040-Zero GP13 (OUT6) → RCLK  (74HC595 pin12 ST_CP、ラッチクロック)
//  74HC595 OE (pin13) → GND (常時出力有効)
//  74HC595 SRCLR (pin10) → VCC (クリアしない)
//
//仕様:
//  HC595.SETUP <data>,<clock>,<latch>{,<bits>}
//      接続ピンとビット数を設定する。bits は 8 または 16 (2段接続)。
//      省略時は bits 現状維持 (初期値8)。
//  HC595.OUT <value>
//      全出力を一括更新する。bit0=QA ... bit7=QH (16bit時 bit8-15=2段目)。
//      MSBファーストで送信するため、value の bit0 が QA に対応する。
//      負の数は下位16bitのパターンとして扱う。
//  HC595.PIN <n>,<value>
//      出力 n (0..bits-1) だけを 0/1 に更新する (他のビットは保持)。
//  HC595.CLEAR
//      全出力を0にする。
//
//SETUPなしで HC595.OUT を使用可能 (既定ピン・8bit)。
//CLV/起動時には既定ピン・8bit・全消灯へ戻る。
//
//タイミング: 各エッジ1µs待ちのビットバング。8bit送信+ラッチは数十µsで完了し、
//NTSC映像のDMA割込みを妨げない。
#ifndef __EXT_HC595_H__
#define __EXT_HC595_H__
#include "all_includes.h"

static int hc_data = 9;        // SER (既定GP9=OUT2)
static int hc_clock = 12;      // SRCLK (既定GP12=OUT5)
static int hc_latch = 13;      // RCLK (既定GP13=OUT6)
static int hc_bits = 8;        // 出力ビット数 (8/16)
static uint16_t hc_shadow = 0; // 現在の出力状態 (bit0=QA)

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

// v の下位 hc_bits ビットを MSBファーストで送信し、RCLKパルスでラッチ
static void hc595_write(int v) {
    for (int i = hc_bits - 1; i >= 0; i--) {
        gpio_put(hc_data, (v >> i) & 1);
        sleep_us(1);
        gpio_put(hc_clock, 1);
        sleep_us(1);
        gpio_put(hc_clock, 0);
    }
    gpio_put(hc_latch, 1);
    sleep_us(1);
    gpio_put(hc_latch, 0);
    sleep_us(1);
}

// CLV/起動時: 既定ピン・8bit・全消灯へ戻す (basic_clearVarsから呼ばれる)
void hc595_reset(void) {
    hc_data = 9;
    hc_clock = 12;
    hc_latch = 13;
    hc_bits = 8;
    hc_shadow = 0;
    hc595_init_pins();
    hc595_write(0);
}

//HC595.SETUP <data>,<clock>,<latch>{,<bits>} — 接続ピンとビット数 (8/16) を設定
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
    int bits = token_option1(hc_bits); // 省略時は現状維持 (token_endも実行)
    IJB_ERR_CHK();
    if (d < 0 || d > 29 || c < 0 || c > 29 || l < 0 || l > 29 || (bits != 8 && bits != 16)) {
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

//HC595.OUT <value> — 全出力を一括更新 (bit0=QA ... bit7=QH、16bit時 bit8-15=2段目)
S_INLINE void command_hc595_out() {
    int v = token_expression();
    IJB_ERR_CHK();
    token_end();
    IJB_ERR_CHK();
    hc_shadow = (uint16_t)v; // 負の数は下位16bitのパターン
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
        hc_shadow |= (uint16_t)(1 << n);
    } else {
        hc_shadow &= (uint16_t)~(1 << n);
    }
    hc595_write(hc_shadow);
}

//HC595.CLEAR — 全出力を0にする
S_INLINE void command_hc595_clear() {
    token_end();
    IJB_ERR_CHK();
    hc_shadow = 0;
    hc595_write(0);
}

#endif // __EXT_HC595_H__
