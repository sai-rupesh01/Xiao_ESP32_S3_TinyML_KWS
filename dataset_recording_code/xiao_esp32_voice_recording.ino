#include <Arduino.h>
#include <driver/i2s.h>
#include "FS.h"
#include "SD.h"
#include "SPI.h"

// Hardware Pins for Seeed Sense Expansion Board (Native GPIO Mappings)
#define SD_CHIP_SELECT  21  
#define I2S_WS          42  // Acts as the PDM Clock (CLK) pin
#define I2S_SD          41  // Acts as the PDM Data (DATA) pin
#define I2S_SCK         -1  // Not used in PDM Mode

// Audio Configurations
#define SAMPLE_RATE     16000
#define RECORD_TIME     10    // 10-second blocks for your training dataset
#define BUFFER_SIZE     512

struct WAVHeader {
    char chunkID[4] = {'R', 'I', 'F', 'F'};
    uint32_t chunkSize;
    char format[4] = {'W', 'A', 'V', 'E'};
    char subchunk1ID[4] = {'f', 'm', 't', ' '};
    uint32_t subchunk1Size = 16;
    uint16_t audioFormat = 1; // PCM Linear Format
    uint16_t numChannels = 1; // Mono Audio
    uint32_t sampleRate = SAMPLE_RATE;
    uint32_t byteRate = SAMPLE_RATE * 1 * (16 / 8);
    uint16_t blockAlign = 1 * (16 / 8);
    uint16_t bitsPerSample = 16;
    char subchunk2ID[4] = {'d', 'a', 't', 'a'};
    uint32_t subchunk2Size;
};

int file_index = 0;

void init_SD() {
    if (!SD.begin(SD_CHIP_SELECT)) {
        Serial.println("[-] Error: MicroSD Card Mount Failed!");
        while (1);
    }
    Serial.println("[+] MicroSD Card initialized successfully.");
}

void init_I2S() {
    i2s_config_t i2s_config = {
        // FIX: Enforce PDM (Pulse Density Modulation) rx mode for the onboard mic
        .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX | I2S_MODE_PDM),
        .sample_rate = SAMPLE_RATE,
        .bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT, // PDM downsamples natively to 16-bit
        .channel_format = I2S_CHANNEL_FMT_ONLY_RIGHT, // Left/Right depends on mic hardware pull
        .communication_format = I2S_COMM_FORMAT_STAND_I2S,
        .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
        .dma_buf_count = 4,
        .dma_buf_len = BUFFER_SIZE,
        .use_apll = false
    };

    i2s_pin_config_t pin_config = {
        .bck_io_num = I2S_PIN_NO_CHANGE, // Not used in PDM configuration
        .ws_io_num = I2S_WS,            // Maps to MIC CLK
        .data_out_num = I2S_PIN_NO_CHANGE,
        .data_in_num = I2S_SD           // Maps to MIC DATA
    };

    i2s_driver_install(I2S_NUM_0, &i2s_config, 0, NULL);
    i2s_set_pin(I2S_NUM_0, &pin_config);
}

void execute_recording(String className) {
    int waveDataSize = RECORD_TIME * SAMPLE_RATE * 2; 
    
    int16_t* psram_buffer = (int16_t*) ps_malloc(waveDataSize);
    if (psram_buffer == NULL) {
        Serial.println("[-] Error: PSRAM Memory Allocation failed!");
        return;
    }

    Serial.println("\n>>> [RECORDING STARTED] <<<");
    Serial.println("Speak clearly into the microphone array...");

    size_t bytes_read;
    int16_t i2s_raw_buffer[BUFFER_SIZE]; 
    int sample_index = 0;

    while (sample_index < (SAMPLE_RATE * RECORD_TIME)) {
        i2s_read(I2S_NUM_0, &i2s_raw_buffer, sizeof(i2s_raw_buffer), &bytes_read, portMAX_DELAY);
        int samples_contained = bytes_read / 2; // 16-bit = 2 bytes per sample
        
        for (int i = 0; i < samples_contained; i++) {
            if (sample_index < (SAMPLE_RATE * RECORD_TIME)) {
                // Digital gain amplification: Multiply sample data to clear up playback low volume
                int32_t amplified_sample = i2s_raw_buffer[i] * 4; 
                
                // Keep values within safe bounds of 16-bit space to avoid audio clipping distortion
                if (amplified_sample > 32767) amplified_sample = 32767;
                if (amplified_sample < -32768) amplified_sample = -32768;
                
                psram_buffer[sample_index++] = (int16_t)amplified_sample;
            }
        }
    }
    Serial.println(">>> [RECORDING FINISHED] <<<");
    Serial.println("[+] Processing structures and writing to SD Card...");

    WAVHeader header;
    header.subchunk2Size = waveDataSize;
    header.chunkSize = waveDataSize + 36;

    String fullPath = "/" + className + "." + String(file_index) + ".wav";
    File file = SD.open(fullPath.c_str(), FILE_WRITE);
    
    if (!file) {
        Serial.println("[-] Error: Failed to open targeted file path for writing.");
        free(psram_buffer);
        return;
    }

    file.write((uint8_t*)&header, sizeof(WAVHeader));
    file.write((uint8_t*)psram_buffer, waveDataSize);
    file.close();

    Serial.printf("[+] Success! Saved file: %s\n", fullPath.c_str());
    free(psram_buffer); 
    file_index++;
}

void setup() {
    Serial.begin(115200);
    while(!Serial);
    
    if(ESP.getPsramSize() == 0) {
        Serial.println("[-] CRITICAL ERROR: PSRAM is not active!");
        while(1);
    }

    init_SD();
    init_I2S();

    Serial.println("\n=======================================================");
    Serial.println("XIAO ESP32-S3 PDM Voice Recorder Engine Active");
    Serial.println("=======================================================");
}

void loop() {
    if (Serial.available() > 0) {
        String inputString = Serial.readStringUntil('\n');
        inputString.trim();
        if (inputString.length() > 0) {
            execute_recording(inputString);
        }
    }
}