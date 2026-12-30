/**
 * @file Nextion_LED_Pro_Micro.ino
 * @brief DSKY Display and Annunciator Controller
 *
 * Receives telemetry payloads from the host system to drive 10 hardware LEDs
 * and a Nextion serial display. Memory allocation is strictly static.
 */
#include <Arduino.h>
#include <Adafruit_NeoPixel.h>
#include <SoftwareSerial.h>
#include <TimeLib.h> 

// --- Hardware Configuration ---
#define NEXTION_SERIAL Serial1 // Hardware Serial 1 (D0=RX, D1=TX)

#define WX_RX_PIN 10 // Serial for custom weather data feed from pi
#define WX_TX_PIN 8 // don't actually connect this to pi - the 5v from arduino will fry the 3.3v Pi
#define WX_BAUD 9600

// #define TOGGLE_PIN 13 // switch for toggling between AGC mode and custom mode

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
constexpr size_t AGC_BUFFER_SIZE = 40;
constexpr size_t WX_BUFFER_SIZE = 32;


// --- Global State ---
char agc_rx_buffer[AGC_BUFFER_SIZE];
SoftwareSerial weatherSerial(WX_RX_PIN, WX_TX_PIN);
char wx_rx_buffer[WX_BUFFER_SIZE];
size_t wx_line_len = 0;
float temp_f = 70.0f;
float temp_c = -21.1f;
bool agc_payload_ready = false;
bool agc_mode = true;

// --- Function Prototypes ---
void initialize_hardware();
void process_agc_input();
void handle_handshake_and_test();
void execute_self_test();
void update_led_states();
void update_display_states();
void send_nextion_cmd(const char* cmd);
void set_nextion_text(const char* component, char value);
char sanitize_display_char(char input);

void setup() {
    initialize_hardware();
    setTime(1789921250); // This is 9/20/2026, 16:20. This will get re-set to the correct time when we get the first message from the pi.
    randomSeed(analogRead(A0));
}

void loop() {
    handle_handshake_and_test();
    process_agc_input();
    process_custom_input();

    // agc_mode = (digitalRead(TOGGLE_PIN) == HIGH);

    if (agc_payload_ready && agc_mode) {
        update_led_states();
        update_display_states();
        agc_payload_ready = false;
    }

    if (!agc_mode) {
        uint32_t cur_time = now();
        update_custom_display(temp_f, temp_c, cur_time);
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

    // Check toggle switch for AGC mode or custom mode
    // pinMode(TOGGLE_PIN, INPUT_PULLUP);
    // agc_mode = digitalRead(TOGGLE_PIN);

    // Initialize Serial Interfaces
    Serial.begin(115200);       // USB Data Bus
    NEXTION_SERIAL.begin(9600); // Nextion TX/RX Bus

    send_nextion_cmd("comp_acty.pic=2");
    Serial.println("DSKY Display Controller Ready. Type 't' for self-test.");

    pinMode(WX_RX_PIN, INPUT);
    pinMode(WX_TX_PIN, OUTPUT); // again, not used
    weatherSerial.begin(WX_BAUD);
}

/**
 * @brief Polls incoming serial commands for diagnostic triggers or handshaking.
 */
void handle_handshake_and_test() {
    if (Serial.available() > 0) {
        char peek_char = Serial.peek();

        // Hardware Self-Test
        if (peek_char == 't' || peek_char == 'T') {
            while (Serial.available() > 0) {
                Serial.read(); // Flush buffer
            }
            execute_self_test();
        }
        // WHOAMI Handshake Routine
        else if (peek_char == 'W' || peek_char == 'w') {
            while (Serial.available() > 0) {
                Serial.read(); // Flush buffer
            }
            Serial.println("DSKY_DISPLAY");
        }
        // Custom Mode
        else if (peek_char == 'x' || peek_char == 'X') {
            while (Serial.available() > 0) {
                Serial.read(); // Flush buffer
            }
            agc_mode = !agc_mode;
            Serial.print("Switched mode to ");
            Serial.println( agc_mode ? "AGC" : "Custom" );
            if ( agc_mode ){
                clear_display();
            }
        }
    }
}

/**
 * @brief Extracts fixed-size data payload from the serial buffer.
 */
void process_agc_input() {
    if (Serial.available() >= AGC_PAYLOAD_SIZE) {
        Serial.readBytes(agc_rx_buffer, AGC_PAYLOAD_SIZE);
        agc_payload_ready = true;

        // Flush trailing data to prevent frame desynchronization
        while (Serial.available() > 0) {
            Serial.read();
        }
    } 
}

/**
 * @brief Buffers incoming bytes line-by-line and hands complete lines off for parsing.
 */
void process_custom_input() {

    // bool has_reading = false;

    while (weatherSerial.available() > 0) {
        char c = weatherSerial.read();

        if (c == '\n') {
            wx_rx_buffer[wx_line_len] = '\0';
            float f_val, c_val;
            uint32_t epoch_time = 0;
            if (parse_weather_line(wx_rx_buffer, f_val, c_val, epoch_time)) {
                temp_f = f_val;
                temp_c = c_val;
                setTime(epoch_time);
                // has_reading = true;
            }
            wx_line_len = 0;
        } else if (c != '\r') {
            if (wx_line_len < WX_BUFFER_SIZE - 1) {
                wx_rx_buffer[wx_line_len++] = c;
            } else {
                // Line too long for the buffer; drop it and resync on the next newline.
                wx_line_len = 0;
            }
        }
    }
}

/**
 * @brief Parses a "<fahrenheit>,<celsius>,<epochtime>" CSV line into its three fields.
 *
 * Uses atof() rather than sscanf("%f", ...): avr-libc's default sscanf build has no
 * floating-point support, so %f silently fails to match anything on AVR boards.
 */
bool parse_weather_line(const char* line, float &f_out, float &c_out, uint32_t &epoch_out) {
    const char* comma1 = strchr(line, ',');
    if (!comma1) {
        return false;
    }
    const char* second = comma1 + 1;
    const char* comma2 = strchr(second, ',');
    if (!comma2) {
        return false;
    }
    const char* third = comma2 + 1;
    bool first_numeric = isdigit(line[0]) || (line[0] == '-' && isdigit(line[1]));
    bool second_numeric = isdigit(second[0]) || (second[0] == '-' && isdigit(second[1]));
    bool third_numeric = isdigit(third[0]); // epoch is never negative
    if (!first_numeric || !second_numeric || !third_numeric) {
        return false;
    }
    f_out = atof(line);
    c_out = atof(second);
    epoch_out = strtoul(third, nullptr, 10);
    return true;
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

void clear_display() {
    Serial.println("Clearing display...");

    // 1. Annunciator Sequence
    for (uint8_t i = 0; i < NUM_LEDS; i++) {
        set_indicator(i, false);
    }

    // 2. Populate Static Nextion Fields
    set_nextion_text("PROG1", ' ');
    set_nextion_text("PROG2", ' ');
    set_nextion_text("VERB1", ' ');
    set_nextion_text("VERB2", ' ');
    set_nextion_text("NOUN1", ' ');
    set_nextion_text("NOUN2", ' ');
    set_nextion_text("R1_1", ' ');
    set_nextion_text("R2_1", ' ');
    set_nextion_text("R3_1", ' ');

    // 3. Populate Numeric Register Positions
    char buffer[10];
    for (uint8_t i = 2; i <= 6; i++) {
        snprintf(buffer, sizeof(buffer), "R1_%d", i);
        set_nextion_text(buffer, ' ');

        snprintf(buffer, sizeof(buffer), "R2_%d", i);
        set_nextion_text(buffer, ' ');

        snprintf(buffer, sizeof(buffer), "R3_%d", i);
        set_nextion_text(buffer, ' ');
    }

    // 4. COMP ACTY State
    send_nextion_cmd("comp_acty.pic=2");
}

/**
 * @brief Executes full hardware diagnostic routine for LEDs and Display segments.
 */
void execute_self_test() {
    Serial.println("Executing hardware self-test...");

    Serial.print("DSKY Mode: ");
    Serial.println(agc_mode ? "AGC" : "Custom"); 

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

    Serial.println("Self-test complete.");
}

// Formats value as a fixed-point integer string (no decimal point), zero-padded.
// width includes the sign (if negative). out must be at least width+1 bytes.
void formatPaddedString(float value, char* out, uint8_t width, uint8_t decimals) {
    long scale = 1;
    for (uint8_t i = 0; i < decimals; i++) scale *= 10;

    bool negative = (value < 0);
    long scaled = lround(fabs(value) * scale);  // e.g. 70.3 -> 703

    char digits[12];
    ltoa(scaled, digits, 10);

    uint8_t digitsLen = strlen(digits);
    uint8_t padWidth = width - (negative ? 1 : 0);
    uint8_t zeros = (padWidth > digitsLen) ? (padWidth - digitsLen) : 0;

    uint8_t pos = 0;
    if (negative) out[pos++] = '-';
    for (uint8_t i = 0; i < zeros; i++) out[pos++] = '0';
    strcpy(out + pos, digits);
}

void flicker_comp_acty(){
    send_nextion_cmd("comp_acty.pic=3"); // on
    delay(random(50,300));
    send_nextion_cmd("comp_acty.pic=2"); // off
}

void update_custom_display(float temp_f, float temp_c, uint32_t epoch_time){
    // Convert floats to string, left padded-with zeros and decimal point removed
    char temp_f_str[10];
    char temp_c_str[10];
    char month_str[10];
    char day_str[10];
    char hour_str[10];
    char min_str[10];
    String time_str;

    int cur_month = month(epoch_time);
    int cur_day = day(epoch_time);
    int cur_hour = hour(epoch_time);
    int cur_min = minute(epoch_time);
    formatPaddedString(temp_f, temp_f_str, 6, 1);
    formatPaddedString(temp_c, temp_c_str, 6, 1);
    formatPaddedString(cur_month, month_str, 2, 0);
    formatPaddedString(cur_day, day_str, 2, 0);
    formatPaddedString(cur_hour, hour_str, 4, 0); // 4 because we want 00 in the far left 2 places in R3
    formatPaddedString(cur_min, min_str, 2, 0);
    time_str = String(hour_str) + String(min_str);

    set_nextion_text("R1_1", temp_f >= 0.0 ? '+' : '-');
    set_nextion_text("R2_1", temp_c >= 0.0 ? '+' : '-');
    set_nextion_text("R3_1", ' ');
    
    send_nextion_cmd("vn_blink_true.val=0"); // TODO: do we need to remember the previous value?

    set_nextion_text("PROG1", '8');
    set_nextion_text("PROG2", '8');
    set_nextion_text("VERB1", month_str[0]);
    set_nextion_text("VERB2", month_str[1]);
    set_nextion_text("NOUN1", day_str[0]);
    set_nextion_text("NOUN2", day_str[1]);

    char id_buffer[10];
    for (uint8_t i = 1; i < 6; i++) { // start at 1 because we looked at index 0 to determine the sign
        snprintf(id_buffer, sizeof(id_buffer), "R1_%d", i + 1);
        set_nextion_text(id_buffer, temp_f_str[i]);
        snprintf(id_buffer, sizeof(id_buffer), "R2_%d", i + 1);
        set_nextion_text(id_buffer, temp_c_str[i]);
        snprintf(id_buffer, sizeof(id_buffer), "R3_%d", i + 1);
        set_nextion_text(id_buffer, time_str[i]);
    }

    // Flicker the COMP ACTY light occasionally
    if ( random(100) > 95 ) {
        flicker_comp_acty();
    }
}
