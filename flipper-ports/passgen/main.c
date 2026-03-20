#include "m1app.h"
#include <string.h>
#include <stdio.h>

/**
 * Monstatek M1 Password Generator
 * Ported from Flipper Zero PassGen
 * 
 * Architecture:
 * - Uses u8g2 for display (128x64 monochrome)
 * - Uses M1 SDK game_* and m1app_* APIs
 * - No heap allocation after initialization (stack-focused)
 */

/* --- App Manifest --- */
/* Name: "PassGen", Stack: 1024 words (4KB) for safe string operations */
M1_APP_MANIFEST("PassGen", 1024);

/* --- Constants --- */
#define PASSGEN_MAX_LENGTH 16

#define PASSGEN_DIGITS      "0123456789"
#define PASSGEN_LETTERS_LOW  "abcdefghijklmnopqrstuvwxyz"
#define PASSGEN_LETTERS_UP   "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
#define PASSGEN_SPECIAL      "!#$%^&*.-_"

typedef enum {
    Digits = 1,
    Lowercase = 2,
    Uppercase = 4,
    Special = 8,
    DigitsLower = 1 | 2,
    DigitsAllLetters = 1 | 2 | 4,
    Mixed = 1 | 2 | 4 | 8
} PassGen_Alphabet_Mode;

/* Map bitmask modes (0-15) to character sets */
const char * const PassGen_Alphabets [16] = {
    "0", // 0: invalid
    PASSGEN_DIGITS, // 1: Digits
    PASSGEN_LETTERS_LOW, // 2: Lowercase
    PASSGEN_LETTERS_LOW PASSGEN_DIGITS, // 3: DigitsLower
    PASSGEN_LETTERS_UP, // 4: Uppercase
    PASSGEN_LETTERS_UP PASSGEN_DIGITS, // 5
    PASSGEN_LETTERS_UP PASSGEN_LETTERS_LOW, // 6
    PASSGEN_LETTERS_UP PASSGEN_LETTERS_LOW PASSGEN_DIGITS, // 7: DigitsAllLetters
    PASSGEN_SPECIAL, // 8: Special
    PASSGEN_SPECIAL PASSGEN_DIGITS, // 9
    PASSGEN_SPECIAL PASSGEN_LETTERS_LOW, // 10
    PASSGEN_SPECIAL PASSGEN_LETTERS_LOW PASSGEN_DIGITS, // 11
    PASSGEN_SPECIAL PASSGEN_LETTERS_UP, // 12
    PASSGEN_SPECIAL PASSGEN_LETTERS_UP PASSGEN_DIGITS, // 13
    PASSGEN_SPECIAL PASSGEN_LETTERS_UP PASSGEN_LETTERS_LOW, // 14
    PASSGEN_SPECIAL PASSGEN_LETTERS_UP PASSGEN_LETTERS_LOW PASSGEN_DIGITS // 15: Mixed
};

const int AlphabetLevels[] = { Digits, Lowercase, DigitsLower, DigitsAllLetters, Mixed };
const char* AlphabetLevelNames[] = { "1234", "abcd", "ab12", "Ab12", "Ab1#" };
#define ALPHABET_LEVELS_COUNT 5

/* --- App State --- */
typedef struct {
    const char* alphabet;
    char password[PASSGEN_MAX_LENGTH + 1];
    int length;
    int level;
    uint8_t dirty;
} PassGen_t;

/* --- Logic --- */

/**
 * Builds the alphabet based on the selected complexity level.
 */
static void build_alphabet(PassGen_t* app) {
    int mode = AlphabetLevels[app->level];
    app->alphabet = PassGen_Alphabets[mode & 0xF];
}

/**
 * Generates a new random password using the M1 hardware-seeded RNG.
 */
static void generate(PassGen_t* app) {
    memset(app->password, 0, PASSGEN_MAX_LENGTH + 1);
    int char_option_count = strlen(app->alphabet);
    if (char_option_count <= 0) return;

    for (int i = 0; i < app->length; i++) {
        // game_rand_range uses the STM32's RNG/tick seed
        int idx = game_rand_range(0, char_option_count - 1);
        app->password[i] = app->alphabet[idx];
    }
    app->dirty = 1;
}

/**
 * Triggers haptic/audio feedback using M1 SDK functions.
 */
static void notify_action(int success) {
    if (success) {
        m1_buzzer_notification();
        lp5814_led_on_Blue(128); // 50% Blue LED
        m1app_delay(50);
        lp5814_all_off_RGB();
    } else {
        m1_buzzer_notification2(); // Error tone
        lp5814_led_on_Red(128);   // 50% Red LED
        m1app_delay(50);
        lp5814_all_off_RGB();
    }
}

/* --- UI Rendering --- */

/**
 * Draws the interface using the u8g2 monochrome graphics library.
 */
static void draw_ui(PassGen_t* app) {
    u8g2_t *u8g2 = m1app_get_u8g2();
    char buf[32];

    m1app_display_begin();
    do {
        // --- Header ---
        u8g2_SetDrawColor(u8g2, 1);
        u8g2_DrawBox(u8g2, 0, 0, 128, 14);
        u8g2_SetDrawColor(u8g2, 0); // Inverted text
        u8g2_SetFont(u8g2, u8g2_font_helvB08_tf);
        u8g2_DrawStr(u8g2, 2, 11, "Password Generator");

        // --- Password Display ---
        u8g2_SetDrawColor(u8g2, 1);
        u8g2_SetFont(u8g2, u8g2_font_resoledmedium_tr);
        int w = u8g2_GetStrWidth(u8g2, app->password);
        u8g2_DrawStr(u8g2, (128 - w) / 2, 38, app->password);

        // --- Bottom Status Bar ---
        u8g2_SetDrawColor(u8g2, 1);
        u8g2_DrawHLine(u8g2, 0, 52, 128); // Visual separator
        u8g2_SetFont(u8g2, u8g2_font_5x8_tr);
        
        // 1. Length (Left-aligned)
        snprintf(buf, sizeof(buf), "Len: %d", app->length);
        u8g2_DrawStr(u8g2, 2, 62, buf);

        // 2. Complexity Level (Center-aligned)
        // We use a fixed X to prevent overlap with "Len"
        snprintf(buf, sizeof(buf), "Type: %s", AlphabetLevelNames[app->level]);
        w = u8g2_GetStrWidth(u8g2, buf);
        u8g2_DrawStr(u8g2, (128 - w) / 2, 62, buf);

        // 3. Exit hint (Right-aligned)
        u8g2_DrawStr(u8g2, 102, 62, "Back");

    } while (m1app_display_flush());
}

/* --- Entry Point --- */

int32_t app_main(void *context) {
    (void)context;
    
    // 1. Initialize Seed
    game_rand_seed();

    // 2. Allocate State
    PassGen_t* app = m1app_malloc(sizeof(PassGen_t));
    if (!app) return -1;

    // 3. Setup Defaults
    app->length = 8;
    app->level = 3; // "Ab12" complexity
    app->dirty = 1;
    build_alphabet(app);
    generate(app);

    // 4. Main Event Loop
    while (1) {
        if (app->dirty) {
            draw_ui(app);
            app->dirty = 0;
        }

        // Poll for button events (non-blocking with 100ms timeout)
        m1app_button_t btn = game_poll_button(100);
        
        if (btn == M1APP_BTN_BACK) {
            break; // Exit app
        }

        switch (btn) {
            case M1APP_BTN_OK:
                generate(app);
                notify_action(1);
                break;
                
            case M1APP_BTN_UP:
                if (app->level < ALPHABET_LEVELS_COUNT - 1) {
                    app->level++;
                    build_alphabet(app);
                    generate(app);
                } else {
                    notify_action(0);
                }
                break;
                
            case M1APP_BTN_DOWN:
                if (app->level > 0) {
                    app->level--;
                    build_alphabet(app);
                    generate(app);
                } else {
                    notify_action(0);
                }
                break;
                
            case M1APP_BTN_LEFT:
                if (app->length > 1) {
                    app->length--;
                    generate(app);
                } else {
                    notify_action(0);
                }
                break;
                
            case M1APP_BTN_RIGHT:
                if (app->length < PASSGEN_MAX_LENGTH) {
                    app->length++;
                    generate(app);
                } else {
                    notify_action(0);
                }
                break;
                
            default:
                break;
        }
    }

    // 5. Cleanup
    m1app_free(app);
    return 0;
}
