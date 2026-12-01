#include <tinyml_inferencing.h>
#include <FluxGarage_RoboEyes.h>
#include <Wire.h>
#include <Arduino.h>
#include <driver/i2s.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// --- Hardware Pins Configuration (XIAO ESP32-S3 Sense) ---
#define OLED_SDA     D4  // GPIO 5
#define OLED_SCL     D5  // GPIO 6
#define I2S_WS       42  // Onboard Mic CLK pin
#define I2S_SD       41  // Onboard Mic DATA pin
#define LED_PIN      21  // Onboard Amber LED
#define BUFFER_SIZE  512

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET    -1 
#define SCREEN_ADDRESS 0x3C 

const bool debug_mode = false; 

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
RoboEyes<Adafruit_SSD1306> eyes(display);

// System State Configurations
enum UIState { STATE_NORMAL, STATE_JARVIS, STATE_HI, STATE_LIGHTON, STATE_LIGHTOFF };
UIState currentState = STATE_NORMAL;

unsigned long UIStateChangeTime = 0;
const unsigned long TEXT_HOLD_DURATION = 3500; // How long to display speech matches before returning to idle

String activeText = ""; 

// Audio Ring Buffer Structure
typedef struct {
    int16_t *buffer;
    uint32_t buffersize;
    uint32_t head;
    uint32_t tail;
} inference_t;

static inference_t inference;
static bool record_status = false;

// Helper function to draw centered, flicker-free text
void drawCenterText(String text) {
    display.setTextSize(1); 
    display.setTextColor(SSD1306_WHITE);
    
    int16_t x1, y1;
    uint16_t w, h;
    display.getTextBounds(text, 0, 55, &x1, &y1, &w, &h);
    
    display.setCursor((SCREEN_WIDTH - w) / 2, 55);
    display.print(text);
}

// Initialize I2S in PDM Input Mode
void init_I2S_Inference() {
    i2s_config_t i2s_config = {
        .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX | I2S_MODE_PDM),
        .sample_rate = EI_CLASSIFIER_FREQUENCY, 
        .bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT,
        .channel_format = I2S_CHANNEL_FMT_ONLY_RIGHT,
        .communication_format = I2S_COMM_FORMAT_STAND_I2S,
        .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
        .dma_buf_count = 4,
        .dma_buf_len = BUFFER_SIZE,
        .use_apll = false
    };

    i2s_pin_config_t pin_config = {
        .bck_io_num = I2S_PIN_NO_CHANGE,
        .ws_io_num = I2S_WS,
        .data_out_num = I2S_PIN_NO_CHANGE,
        .data_in_num = I2S_SD
    };

    i2s_driver_install(I2S_NUM_0, &i2s_config, 0, NULL);
    i2s_set_pin(I2S_NUM_0, &pin_config);
}

// Converts the rolling ring buffer data sequentially for Edge Impulse
static int get_signal_data(size_t offset, size_t length, float *out_ptr) {
    int16_t *temp_buf = (int16_t *)malloc(length * sizeof(int16_t));
    if(temp_buf == NULL) return -1;

    for (size_t i = 0; i < length; i++) {
        uint32_t index = (inference.tail + offset + i) % inference.buffersize;
        temp_buf[i] = inference.buffer[index];
    }
    
    numpy::int16_to_float(temp_buf, out_ptr, length);
    free(temp_buf);
    return 0;
}

// Core 0 Thread to process raw PDM microphone incoming bytes
void pdm_microphone_task(void *pvParameters) {
    size_t bytes_read;
    int16_t i2s_raw_buffer[BUFFER_SIZE];

    while (record_status) {
        i2s_read(I2S_NUM_0, &i2s_raw_buffer, sizeof(i2s_raw_buffer), &bytes_read, portMAX_DELAY);
        int samples_contained = bytes_read / 2;

        for (int i = 0; i < samples_contained; i++) {
            int32_t amplified_sample = i2s_raw_buffer[i] * 4; 
            
            if (amplified_sample > 32767) amplified_sample = 32767;
            if (amplified_sample < -32768) amplified_sample = -32768;

            inference.buffer[inference.head] = (int16_t)amplified_sample;
            inference.head = (inference.head + 1) % inference.buffersize;
        }
    }
    vTaskDelete(NULL);
}

void setup() {
    Serial.begin(115200);
    Wire.begin(OLED_SDA, OLED_SCL);
    
    pinMode(LED_PIN, OUTPUT);
    digitalWrite(LED_PIN, HIGH); // Active low: initialization state is OFF

    if(!display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS)) {
        Serial.println("OLED allocation failed!");
        for(;;);
    }

    // --- RoboEyes Configurations ---
    eyes.begin(SCREEN_WIDTH, 42, 60);      // eyes.begin(SCREEN_WIDTH, SCREEN_HEIGHT, 60); 
    eyes.setWidth(30, 30);    //20,20     
    eyes.setHeight(24, 24);     // 14,14
    eyes.setBorderradius(3, 3);    
    eyes.setSpacebetween(20);   
    eyes.setAutoblinker(true); 
    eyes.setIdleMode(true); // Start looking around smoothly in normal mode

    // --- PSRAM Allocation verification ---
    if(ESP.getPsramSize() == 0) {
        Serial.println("[-] CRITICAL ERROR: PSRAM is not active!");
        while(1);
    }

    inference.buffersize = EI_CLASSIFIER_SLICE_SIZE * 2; 
    inference.buffer = (int16_t *)ps_malloc(inference.buffersize * sizeof(int16_t));
    if (inference.buffer == NULL) {
        while (1);
    }
    memset(inference.buffer, 0, inference.buffersize * sizeof(int16_t));
    
    inference.head = 0;
    inference.tail = 0;

    init_I2S_Inference();
    record_status = true;
    
    xTaskCreatePinnedToCore(pdm_microphone_task, "PDM_Task", 4096, NULL, 1, NULL, 0);
    
    Serial.println("[+] TinyML Core Engine & Visual UI initialized.");
}

void loop() {
    // 1. Return to Normal Mode automatically if the confirmation animation times out
    if (currentState != STATE_NORMAL && (millis() - UIStateChangeTime >= TEXT_HOLD_DURATION)) {
        currentState = STATE_NORMAL;
        activeText = "";
        eyes.setMood(DEFAULT);
        eyes.setPosition(DEFAULT);
        eyes.setIdleMode(true); // Re-enable random looking around
    }

    // 2. Refresh the real-time audio sample windows
    inference.tail = (inference.head + inference.buffersize - EI_CLASSIFIER_SLICE_SIZE) % inference.buffersize;

    signal_t signal;
    signal.total_length = EI_CLASSIFIER_SLICE_SIZE;
    signal.get_data = &get_signal_data;

    ei_impulse_result_t result = { 0 };

    EI_IMPULSE_ERROR r = run_classifier_continuous(&signal, &result, debug_mode);
    if (r != EI_IMPULSE_OK) {
        return;
    }

    // 3. Evaluate runtime classification score indexes
    for (size_t ix = 0; ix < EI_CLASSIFIER_LABEL_COUNT; ix++) {
        if (result.classification[ix].value > 0.88) { // Strict filtering threshold
            String label = String(result.classification[ix].label);
            
            if (label == "jarvis" && currentState != STATE_JARVIS) {
                currentState = STATE_JARVIS;
                UIStateChangeTime = millis();
                activeText = "Its Me";
                
                eyes.setIdleMode(false); 
                eyes.setMood(DEFAULT);
                eyes.setPosition(N); // Look straight up alertly
            } 
            else if ((label == "hi" || label == "hello") && currentState != STATE_HI) {
                currentState = STATE_HI;
                UIStateChangeTime = millis();
                activeText = "hello !";
                
                eyes.setIdleMode(false);
                eyes.setMood(HAPPY);
                eyes.setPosition(DEFAULT);
                eyes.anim_laugh(); // Bounce eyes vertically
            } 
            else if (label == "lighton" && currentState != STATE_LIGHTON) {
                currentState = STATE_LIGHTON;
                UIStateChangeTime = millis();
                activeText = "LED ON!!";
                
                digitalWrite(LED_PIN, LOW); // Turn on built-in LED
                eyes.setIdleMode(false);
                eyes.setMood(DEFAULT);
                eyes.setPosition(DEFAULT);
            } 
            else if (label == "lightoff" && currentState != STATE_LIGHTOFF) {
                currentState = STATE_LIGHTOFF;
                UIStateChangeTime = millis();
                activeText = "LED OFF!!";
                
                digitalWrite(LED_PIN, HIGH); // Turn off built-in LED
                eyes.setIdleMode(false);
                eyes.setMood(DEFAULT);
                eyes.setPosition(DEFAULT);
                eyes.blink(); // Perform a clean physical blink
            }
        }
    }

    // --- Dynamic Rendering Output Core (Flicker-Free Layout Setup) ---
    display.clearDisplay();
    
    // Process layout coordinates step
    eyes.update(); 
    
    // Mask eye clipping zone over text layer space
    display.fillRect(0, 52, SCREEN_WIDTH, 12, SSD1306_BLACK);
    
    // Overwrite solid string output values on top
    if (activeText.length() > 0) {
        drawCenterText(activeText);
    }
    
    display.display();
}