// Input for the CYD port: XPT2046 resistive touch (bit-banged), serial
// keyboard fallback, and the BOOT button.
//
// Touch zones (320x240 landscape):
//   +--------------------------------+
//   | MENU          |        | MAP   |   top strip (y < 48)
//   |---------------+--------+-------|
//   |               |                |
//   |   virtual     |   USE (A)      |   y < 144
//   |   d-pad       |----------------|
//   |   (x < 176)   |   FIRE (B)     |
//   +--------------------------------+
// D-pad: dominant axis from pad centre decides up/down/left/right.
// Serial keys: w/a/s/d move+turn, q/e strafe, f=fire, space=use,
//              m/enter=menu, t/tab=map. Keys auto-release after a timeout.
#include <Arduino.h>
#include "doomport.h"

extern "C" {
#include "doomdef.h"
#include "doomtype.h"
#include "d_event.h"
void D_PostEvent(event_t* ev);
}

#define PIN_BTN_UP     13
#define PIN_BTN_DOWN   14
#define PIN_BTN_LEFT   27
#define PIN_BTN_RIGHT  26
#define PIN_BTN_FIRE   25
#define PIN_BTN_USE    33
#define PIN_BOOT_BTN    0

#define SERIAL_KEY_HOLD_MS 180
#define BTN_DEBOUNCE_MS     15

static void postKey(evtype_t type, int key)
{
    event_t ev;
    ev.type = type;
    ev.data1 = key;
    D_PostEvent(&ev);
}

// ------------------------------------------------------------------ buttons ---
#define NUM_HW_BTNS 6

static const uint8_t s_btnPins[NUM_HW_BTNS] = {
    PIN_BTN_UP, PIN_BTN_DOWN, PIN_BTN_LEFT,
    PIN_BTN_RIGHT, PIN_BTN_FIRE, PIN_BTN_USE
};

static const int s_btnKeys[NUM_HW_BTNS] = {
    KEYD_UP, KEYD_DOWN, KEYD_LEFT,
    KEYD_RIGHT, KEYD_A, KEYD_B
};

static bool s_btnHeld[NUM_HW_BTNS] = { false };
static unsigned long s_btnLastMs[NUM_HW_BTNS] = { 0 };

static void buttonsInit(void)
{
    for (int i = 0; i < NUM_HW_BTNS; i++) {
        pinMode(s_btnPins[i], INPUT_PULLUP);
        s_btnHeld[i] = false;
        s_btnLastMs[i] = 0;
    }
}

// Stub kept so any setup-wizard reference compiles cleanly without touch hardware
int InputRawTouch(int* prx, int* pry)
{
    (void)prx;
    (void)pry;
    return 0;
}

int InputBootPressed(void)
{
    return digitalRead(PIN_BOOT_BTN) == LOW;
}

static void buttonsPoll(void)
{
    unsigned long now = millis();
    for (int i = 0; i < NUM_HW_BTNS; i++) {
        bool pressed = (digitalRead(s_btnPins[i]) == LOW);
        if (pressed != s_btnHeld[i] && (now - s_btnLastMs[i]) >= BTN_DEBOUNCE_MS) {
            s_btnLastMs[i] = now;
            s_btnHeld[i] = pressed;
            postKey(pressed ? ev_keydown : ev_keyup, s_btnKeys[i]);
        }
    }
}

// --------------------------------------------------------------- serial ---

#define MAX_SERIAL_KEYS 8
static struct { int key; unsigned long expiry; } serialKeys[MAX_SERIAL_KEYS];

static int serialCharToKey(int c)
{
    switch (c) {
        case 'w': case 'W': return KEYD_UP;
        case 's': case 'S': return KEYD_DOWN;
        case 'a': case 'A': return KEYD_LEFT;
        case 'd': case 'D': return KEYD_RIGHT;
        case 'q': case 'Q': return KEYD_L;
        case 'e': case 'E': return KEYD_R;
        case 'f': case 'F': return KEYD_B;      // fire
        case ' ':           return KEYD_A;      // use / confirm
        case 'm': case 'M': case '\r': case '\n': return KEYD_START;
        case 't': case 'T': case '\t': return KEYD_SELECT;
    }
    return -1;
}

static void serialPoll(void)
{
    unsigned long now = millis();

    while (Serial.available()) {
        int key = serialCharToKey(Serial.read());
        if (key < 0)
            continue;

        int slot = -1;
        for (int i = 0; i < MAX_SERIAL_KEYS; i++) {
            if (serialKeys[i].key == key) { slot = i; break; }
            if (slot < 0 && serialKeys[i].key == -1) slot = i;
        }
        if (slot < 0)
            continue;

        if (serialKeys[slot].key == -1) {
            serialKeys[slot].key = key;
            postKey(ev_keydown, key);
        }
        serialKeys[slot].expiry = now + SERIAL_KEY_HOLD_MS;
    }

    for (int i = 0; i < MAX_SERIAL_KEYS; i++) {
        if (serialKeys[i].key != -1 && (long)(now - serialKeys[i].expiry) >= 0) {
            postKey(ev_keyup, serialKeys[i].key);
            serialKeys[i].key = -1;
        }
    }
}

// ----------------------------------------------------------- boot button ---

static bool bootHeld = false;

static void bootPoll(void)
{
    bool down = digitalRead(PIN_BOOT_BTN) == LOW;
    if (down != bootHeld) {
        postKey(down ? ev_keydown : ev_keyup, KEYD_START);
        bootHeld = down;
    }
}

// ----------------------------------------------------------------- api ---

void InputInit(void)
{
    pinMode(PIN_TOUCH_CLK, OUTPUT);
    pinMode(PIN_TOUCH_DIN, OUTPUT);
    pinMode(PIN_TOUCH_CS, OUTPUT);
    pinMode(PIN_TOUCH_DOUT, INPUT);
    pinMode(PIN_TOUCH_IRQ, INPUT);
    pinMode(PIN_BOOT_BTN, INPUT_PULLUP);
    digitalWrite(PIN_TOUCH_CS, HIGH);
    digitalWrite(PIN_TOUCH_CLK, LOW);

    for (int i = 0; i < MAX_SERIAL_KEYS; i++)
        serialKeys[i].key = -1;
}

void InputPoll(void)
{
    touchPoll();
    serialPoll();
    bootPoll();
}
