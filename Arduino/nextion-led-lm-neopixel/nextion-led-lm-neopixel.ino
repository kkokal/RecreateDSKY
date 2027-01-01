/**
 * @file Nextion_LED_Pro_Micro.ino
 * @brief DSKY Display and Annunciator Controller
 *
 * Receives fixed-size display frames over USB serial from kjkDSKY.py on the Pi, and uses them
 * to drive 12 NeoPixel annunciators and a Nextion serial display. All display modes (AGC and
 * custom) use the same frame, so this sketch has no knowledge of modes.
 * Memory allocation is strictly static.
 */
#include <Arduino.h>
#include <Adafruit_NeoPixel.h>

// --- Hardware Configuration ---
#define NEXTION_SERIAL Serial1 // Hardware Serial 1 (D0=RX, D1=TX)

// LED indicator panel
#define LED_PIN 9 // what pin is the Neopixel strip connected?
#define NUM_LEDS 12 // Number of LEDs. 12 for LM DSKY

// Declare our NeoPixel strip object:
Adafruit_NeoPixel led_strip(NUM_LEDS, LED_PIN, NEO_GRB + NEO_KHZ800);

// LED indices from the AGC, and their order in the led_strip, for reference
// All the code relies on AGC index
// They're different because of the way the neopixels are wired on the perf board. They don't start at "first" AGC indicator, and they don't go in order.
// VEL      = 11; // led_strip index 0
// ALT      = 10; // led_strip index 1
// TRACKER  = 9;  // ...and so on...
// RESTART  = 8;
// PROG     = 7;
// GIMBAL   = 6;
// TEMP     = 5; 
// UPLINK   = 0;
// ATT      = 1; 
// STBY     = 2;
// KEY      = 3; 
// ERR      = 4; 
uint32_t LED_MAP[] = {7, 8, 9, 10, 11, 6, 5, 4, 3, 2, 1, 0}; // index is the AGC index; specified number is the led_strip index.

uint32_t WHITE = led_strip.Color(255,255,255);
// uint32_t ORANGE = led_strip.Color(255, 102, 0);
float hue_angle = 24/360.0;
uint32_t ORANGE = led_strip.ColorHSV(65536*hue_angle, 255, 255); // "Aviation Yellow"
uint32_t LED_OFF = led_strip.Color(0, 0, 0);

uint32_t LED_COLORS[] = {
    WHITE, WHITE, WHITE, WHITE, WHITE,   
    ORANGE, ORANGE, ORANGE, ORANGE, ORANGE, ORANGE, ORANGE
};

// --- Communication Constants ---
constexpr size_t AGC_PAYLOAD_SIZE = 38;
constexpr unsigned long RX_TIMEOUT_MS = 100; // a partial frame older than this is discarded

// --- Global State ---
char rx_buffer[AGC_PAYLOAD_SIZE];     // frame being received
size_t rx_len = 0;
bool rx_in_command = false;           // discarding the rest of a command such as "WHOAMI\n"
unsigned long last_rx_ms = 0;
char agc_rx_buffer[AGC_PAYLOAD_SIZE]; // last complete frame
bool agc_payload_ready = false;
bool have_frame = false;
bool redraw_all = true;               // ignore the cached display state on the next update

// --- Function Prototypes ---
void initialize_hardware();
void process_serial_input();
void handle_command(char command);
void execute_self_test();
void update_led_states();
void update_display_states();
void send_nextion_cmd(const char* cmd);
void set_nextion_text(const char* component, char value);
char sanitize_display_char(char input);

void setup() {
    initialize_hardware();
}

void loop() {
    process_serial_input();

    if (agc_payload_ready) {
        update_led_states();
        update_display_states();
        agc_payload_ready = false;
    }
}

void set_indicator(int index, bool on){
    if (on){
        led_strip.setPixelColor(LED_MAP[index], LED_COLORS[index]);
    } else {
        led_strip.setPixelColor(LED_MAP[index], LED_OFF);
    }
    led_strip.show();
}

/**
 * @brief Configures serial buses and verifies LED array continuity.
 */
void initialize_hardware() {
    // Initialize LED array
    led_strip.begin();
    led_strip.show();
    led_strip.setBrightness(220);

    // Turn the LEDs all on
    for (uint8_t i = 0; i < NUM_LEDS; i++) {
        set_indicator(i, true);
    }

    delay(1500); 

    // Turn them all off
    led_strip.clear();
    led_strip.show();

    // Initialize Serial Interfaces
    Serial.begin(115200);       // USB Data Bus
    NEXTION_SERIAL.begin(9600); // Nextion TX/RX Bus

    send_nextion_cmd("vn_blink_true.val=0"); // the Pi does the VERB/NOUN flashing, not the Nextion
    send_nextion_cmd("comp_acty.pic=2");
    Serial.println("DSKY Display Controller Ready. Type 't' for self-test.");
}

/**
 * @brief Runs a single-character command: self-test or WHOAMI handshake.
 */
void handle_command(char command) {
    if (command == 't' || command == 'T') {
        execute_self_test();
    } else if (command == 'w' || command == 'W') {
        Serial.println("DSKY_DISPLAY");
    }
}

/**
 * @brief Collects display frames and commands from USB serial.
 *
 * Every frame starts with a lamp state ('0' or '1'); anything else there is a command. If
 * several frames arrive while the display is being updated, only the newest one is kept.
 */
void process_serial_input() {
    while (Serial.available() > 0) {
        char c = Serial.read();
        last_rx_ms = millis();

        if (rx_len == 0 && c != '0' && c != '1') {
            // Act on the first character of a command and ignore the rest of it
            if (!rx_in_command) {
                rx_in_command = true;
                handle_command(c);
            }
            if (c == '\n') {
                rx_in_command = false;
            }
            continue;
        }

        rx_in_command = false;
        rx_buffer[rx_len++] = c;
        if (rx_len == AGC_PAYLOAD_SIZE) {
            memcpy(agc_rx_buffer, rx_buffer, AGC_PAYLOAD_SIZE);
            rx_len = 0;
            agc_payload_ready = true;
            have_frame = true;
        }
    }

    // Resynchronize after an incomplete frame or an unterminated command
    if (millis() - last_rx_ms > RX_TIMEOUT_MS) {
        rx_len = 0;
        rx_in_command = false;
    }
}

/**
 * @brief Maps active buffer indices directly to physical LED pin states.
 */
void update_led_states() {
    for (uint8_t i = 0; i < NUM_LEDS; i++) {
        bool state = agc_rx_buffer[i] - '0';
        set_indicator(i, state);
    }
}

/**
 * @brief Converts specialized AGC numerical characters to displayable ASCII.
 * @param input Raw character byte from the AGC payload.
 * @return Sanitized ASCII character.
 */
char sanitize_display_char(char input) {
    if (input == 32) return ' ';
    if (input == 43) return '+';
    if (input == 45) return '-';
    return input;
}

/**
 * @brief Parses payload and issues updates to Nextion UI components if values have changed.
 */
void update_display_states() {
    char prog[2] = { sanitize_display_char(agc_rx_buffer[14]), sanitize_display_char(agc_rx_buffer[15]) };
    char verb[2] = { sanitize_display_char(agc_rx_buffer[16]), sanitize_display_char(agc_rx_buffer[17]) };
    char noun[2] = { sanitize_display_char(agc_rx_buffer[18]), sanitize_display_char(agc_rx_buffer[19]) };

    char r1[6], r2[6], r3[6];
    for (uint8_t i = 0; i < 6; i++) {
        r1[i] = sanitize_display_char(agc_rx_buffer[20 + i]);
        r2[i] = sanitize_display_char(agc_rx_buffer[26 + i]);
        r3[i] = sanitize_display_char(agc_rx_buffer[32 + i]);
    }

    // Static memory caching to drastically reduce serial TX volume
    static char old_prog[2] = {0};
    static char old_verb[2] = {0};
    static char old_noun[2] = {0};
    static char old_r1[6]   = {0};
    static char old_r2[6]   = {0};
    static char old_r3[6]   = {0};
    static int  old_comp_acty = -1;

    if (redraw_all) {
        memset(old_prog, 0, sizeof(old_prog));
        memset(old_verb, 0, sizeof(old_verb));
        memset(old_noun, 0, sizeof(old_noun));
        memset(old_r1, 0, sizeof(old_r1));
        memset(old_r2, 0, sizeof(old_r2));
        memset(old_r3, 0, sizeof(old_r3));
        old_comp_acty = -1;
        redraw_all = false;
    }

    // Component Updates
    if (prog[0] != old_prog[0]) { set_nextion_text("PROG1", prog[0]); old_prog[0] = prog[0]; }
    if (prog[1] != old_prog[1]) { set_nextion_text("PROG2", prog[1]); old_prog[1] = prog[1]; }
    if (verb[0] != old_verb[0]) { set_nextion_text("VERB1", verb[0]); old_verb[0] = verb[0]; }
    if (verb[1] != old_verb[1]) { set_nextion_text("VERB2", verb[1]); old_verb[1] = verb[1]; }
    if (noun[0] != old_noun[0]) { set_nextion_text("NOUN1", noun[0]); old_noun[0] = noun[0]; }
    if (noun[1] != old_noun[1]) { set_nextion_text("NOUN2", noun[1]); old_noun[1] = noun[1]; }

    // Register Array Updates
    char id_buffer[10];
    for (uint8_t i = 0; i < 6; i++) {
        if (r1[i] != old_r1[i]) {
            snprintf(id_buffer, sizeof(id_buffer), "R1_%d", i + 1);
            set_nextion_text(id_buffer, r1[i]);
            old_r1[i] = r1[i];
        }
        if (r2[i] != old_r2[i]) {
            snprintf(id_buffer, sizeof(id_buffer), "R2_%d", i + 1);
            set_nextion_text(id_buffer, r2[i]);
            old_r2[i] = r2[i];
        }
        if (r3[i] != old_r3[i]) {
            snprintf(id_buffer, sizeof(id_buffer), "R3_%d", i + 1);
            set_nextion_text(id_buffer, r3[i]);
            old_r3[i] = r3[i];
        }
    }

    // COMP ACTY Status Light
    int comp_acty = agc_rx_buffer[13] - '0';
    if (comp_acty != old_comp_acty) {
        send_nextion_cmd(comp_acty ? "comp_acty.pic=3" : "comp_acty.pic=2");
        old_comp_acty = comp_acty;
    }
}

/**
 * @brief Transmits raw command string to Nextion display with required termination.
 * @param cmd C-string command payload.
 */
void send_nextion_cmd(const char* cmd) {
    NEXTION_SERIAL.print(cmd);
    NEXTION_SERIAL.write(0xFF);
    NEXTION_SERIAL.write(0xFF);
    NEXTION_SERIAL.write(0xFF);
    delay(10); // Enforce pacing required for Nextion instruction execution
}

/**
 * @brief Updates a targeted text element on the Nextion display.
 * @param component The UI component ID (e.g., "R1_1").
 * @param value The character to output.
 */
void set_nextion_text(const char* component, char value) {
    char buffer[32];
    snprintf(buffer, sizeof(buffer), "%s.txt=\"%c\"", component, value);
    send_nextion_cmd(buffer);
}

/**
 * @brief Executes full hardware diagnostic routine for LEDs and Display segments.
 */
void execute_self_test() {
    Serial.println("Executing hardware self-test...");

    // 1. Annunciator Sequence
    for (uint8_t i = 0; i < NUM_LEDS; i++) {
        set_indicator(i, true);
        delay(200);
        set_indicator(i, false);
    }

    // 2. Populate Static Nextion Fields
    set_nextion_text("PROG1", '0');
    set_nextion_text("PROG2", '1');
    set_nextion_text("VERB1", '2');
    set_nextion_text("VERB2", '3');
    set_nextion_text("NOUN1", '4');
    set_nextion_text("NOUN2", '5');
    set_nextion_text("R1_1", '+');
    set_nextion_text("R2_1", '+');
    set_nextion_text("R3_1", '+');

    // 3. Populate Numeric Register Positions
    char buffer[10];
    for (uint8_t i = 2; i <= 6; i++) {
        snprintf(buffer, sizeof(buffer), "R1_%d", i);
        set_nextion_text(buffer, '0' + (i - 1));

        snprintf(buffer, sizeof(buffer), "R2_%d", i);
        set_nextion_text(buffer, '0' + i);

        snprintf(buffer, sizeof(buffer), "R3_%d", i);
        set_nextion_text(buffer, '0' + ((i + 1) % 10));
    }

    // 4. Verify COMP ACTY State
    send_nextion_cmd("comp_acty.pic=3");
    delay(300);
    send_nextion_cmd("comp_acty.pic=2");

    // Put the last frame back, since the test overwrote it
    redraw_all = true;
    agc_payload_ready = have_frame;

    Serial.println("Self-test complete.");
}
