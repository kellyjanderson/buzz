#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/ledc.h"
#include "driver/gpio.h"

#define PWM_PIN         18      // GPIO for PWM output
#define BUTTON_PIN      4       // GPIO for button input
#define MAX_PATTERN_LEN 16      // or higher if you want more room
#define NUM_PATTERNS    6

#define PWM_MIN_RAW    819   // Minimum value that reliably starts your motor (~80%)
#define PWM_MAX_RAW    1023  // Maximum value (100% for 10-bit)

// Macro to convert normalized [0.0, 1.0] to raw PWM value
#define PWM_NORM(val)  ((val) <= 0.0 ? 0 : (uint32_t)(PWM_MIN_RAW + ((PWM_MAX_RAW - PWM_MIN_RAW) * (val))))

typedef struct {
    uint32_t amplitude; // 0-8191 for 13-bit
    uint32_t duration;  // ms
} pattern_step_t;

typedef struct {
    pattern_step_t steps[MAX_PATTERN_LEN];
    uint8_t length;
} pattern_t;

// Example patterns
pattern_t patterns[NUM_PATTERNS] = {
    // Pattern 0: Constant 25%
    { .steps = { {PWM_NORM(0.25), 10000} }, .length = 1 },

    // Pattern 1: Constant 66%
    { .steps = { {PWM_NORM(0.66), 10000} }, .length = 1 },

    // Pattern 2: Constant 100%
    { .steps = { {PWM_NORM(1.0), 10000} }, .length = 1 },

    // Pattern 3: Ramp up to 50% (in 5 steps), pause, then ramp to 100% (in 5 steps), pause
    { .steps = {
        {PWM_NORM(0.1), 1000},   // 10% for 1.0s
        {PWM_NORM(0.2), 1000},   // 20% for 1.0s
        {PWM_NORM(0.3), 1000},   // 30% for 1.0s
        {PWM_NORM(0.4), 1000},   // 40% for 1.0s
        {PWM_NORM(0.5), 1000},   // 50% for 1.0s
        {PWM_NORM(0.0), 1500},   // Off for 1.5s
        {PWM_NORM(0.2), 500},    // 20% for 0.5s
        {PWM_NORM(0.4), 500},    // 40% for 0.5s
        {PWM_NORM(0.6), 500},    // 60% for 0.5s
        {PWM_NORM(0.8), 500},    // 80% for 0.5s
        {PWM_NORM(1.0), 500},    // 100% for 0.5s
        {PWM_NORM(0.0), 1500}    // Off for 1.5s
    }, .length = 12 },

    // Pattern 4: Same as above, but twice as fast
    { .steps = {
        {PWM_NORM(0.1), 500},    // 10% for 0.5s
        {PWM_NORM(0.2), 500},    // 20% for 0.5s
        {PWM_NORM(0.3), 500},    // 30% for 0.5s
        {PWM_NORM(0.4), 500},    // 40% for 0.5s
        {PWM_NORM(0.5), 500},    // 50% for 0.5s
        {PWM_NORM(0.0), 750},    // Off for 0.75s
        {PWM_NORM(0.2), 250},    // 20% for 0.25s
        {PWM_NORM(0.4), 250},    // 40% for 0.25s
        {PWM_NORM(0.6), 250},    // 60% for 0.25s
        {PWM_NORM(0.8), 250},    // 80% for 0.25s
        {PWM_NORM(1.0), 250},    // 100% for 0.25s
        {PWM_NORM(0.0), 750}     // Off for 0.75s
    }, .length = 12 },

    // Pattern 5: 50% on for 500ms, off for 500ms (repeat)
    { .steps = {
        {PWM_NORM(0.5), 500},    // 50% for 0.5s
        {PWM_NORM(0.0), 500}     // Off for 0.5s
    }, .length = 2 }
};

volatile int current_pattern = 0;
volatile bool enabled = false;

void pwm_set(uint32_t amplitude) {
    ledc_set_duty(LEDC_HIGH_SPEED_MODE, LEDC_CHANNEL_0, amplitude);
    ledc_update_duty(LEDC_HIGH_SPEED_MODE, LEDC_CHANNEL_0);
    printf("PWM set to amplitude: %lu\n", (unsigned long)amplitude);
}

void pattern_task(void *pvParameter) {
    int last_pattern = -1;
    uint32_t prev_amplitude = 0;
    while (1) {
        if (enabled) {
            pattern_t *pat = &patterns[current_pattern];
            last_pattern = current_pattern;
            for (int i = 0; i < pat->length && enabled; ++i) {
                uint32_t amp = pat->steps[i].amplitude;
                printf("  Step %d: amplitude=%lu, duration=%lu ms\n", i,
                    (unsigned long)amp,
                    (unsigned long)pat->steps[i].duration);

                // Kick start if previous amplitude was 0 and new amplitude is not 0
                if (prev_amplitude == 0 && amp > 0) {
                    pwm_set(PWM_MAX_RAW);
                    vTaskDelay(pdMS_TO_TICKS(50)); // 50ms kick
                }

                pwm_set(amp);
                prev_amplitude = amp;

                uint32_t start = xTaskGetTickCount();
                while ((xTaskGetTickCount() - start) * portTICK_PERIOD_MS < pat->steps[i].duration
                       && enabled && current_pattern == last_pattern) {
                    vTaskDelay(pdMS_TO_TICKS(10));
                }
                if (current_pattern != last_pattern || !enabled) {
                    break;
                }
            }
        } else {
            static bool was_enabled = true;
            if (was_enabled) {
                printf("PWM off (disabled)\n");
                was_enabled = false;
            }
            pwm_set(0);
            vTaskDelay(pdMS_TO_TICKS(100));
        }
    }
}

void button_task(void *pvParameter) {
    int last_state = 1;
    int press_time = 0;
    bool long_press_handled = false;
    while (1) {
        int state = gpio_get_level(BUTTON_PIN);
        if (state == 0 && last_state == 1) {
            // Button just pressed
            printf("Button pressed\n");
            press_time = 0;
            long_press_handled = false;
        }
        if (state == 0) {
            press_time += 10;
            if (press_time > 1000 && !long_press_handled) {
                enabled = !enabled;
                printf("Long press: %s\n", enabled ? "ENABLED" : "DISABLED");
                long_press_handled = true;
            }
        }
        if (state == 1 && last_state == 0) {
            // Button just released
            if (!long_press_handled) {
                current_pattern = (current_pattern + 1) % NUM_PATTERNS;
                printf("Short press: Switched to pattern %d\n", current_pattern);
            }
        }
        last_state = state;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void app_main(void) {
    printf("Booting...\n");

    // PWM setup
    ledc_timer_config_t timer_conf = {
        .duty_resolution = LEDC_TIMER_10_BIT, // Use 10 bits (0-1023)
        .freq_hz = 20000, // 20kHz
        .speed_mode = LEDC_HIGH_SPEED_MODE,
        .timer_num = LEDC_TIMER_0
    };
    ledc_timer_config(&timer_conf);

    ledc_channel_config_t channel_conf = {
        .channel    = LEDC_CHANNEL_0,
        .duty       = 0,
        .gpio_num   = PWM_PIN,
        .speed_mode = LEDC_HIGH_SPEED_MODE,
        .timer_sel  = LEDC_TIMER_0
    };
    ledc_channel_config(&channel_conf);

    // Button setup
    gpio_config_t io_conf = {
        .pin_bit_mask = 1ULL << BUTTON_PIN,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    gpio_config(&io_conf);

    // Test: Set PWM to 50% duty for 3 seconds
    ledc_set_duty(LEDC_HIGH_SPEED_MODE, LEDC_CHANNEL_0, 512); // 50% of 1023
    ledc_update_duty(LEDC_HIGH_SPEED_MODE, LEDC_CHANNEL_0);
    printf("Test: Set PWM to 50%% duty cycle\n");
    vTaskDelay(pdMS_TO_TICKS(3000));
    ledc_set_duty(LEDC_HIGH_SPEED_MODE, LEDC_CHANNEL_0, 0);
    ledc_update_duty(LEDC_HIGH_SPEED_MODE, LEDC_CHANNEL_0);
    printf("Test: Set PWM to 0 (off)\n");

    xTaskCreate(pattern_task, "pattern_task", 2048, NULL, 5, NULL);
    xTaskCreate(button_task, "button_task", 2048, NULL, 5, NULL);
}