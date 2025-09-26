#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/ledc.h"
#include "driver/gpio.h"

#define PWM_PIN         18      // GPIO for PWM output
#define BUTTON_PIN      4       // GPIO for button input
#define MAX_PATTERN_LEN 40      // or higher if you want more room
#define NUM_PATTERNS    5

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
    { .steps = { {4095, 200}, {0, 200}, {8191, 400} }, .length = 3 },
    { .steps = { {8191, 100}, {0, 100}, {8191, 100}, {0, 100} }, .length = 4 },
    { .steps = { {4095, 500}, {0, 500} }, .length = 2 },
    // New pattern: 5 steps to 50%, pause, 5 steps to 100%, pause
    {
        .steps = {
            // Ramp to 50% in 5 steps, 0.5s each
            {205, 500},   // 20% for 0.5s
            {307, 500},   // 30% for 0.5s
            {410, 500},   // 40% for 0.5s
            {512, 500},   // 50% for 0.5s
            {512, 500},   // Hold at 50% for 0.5s
            {0, 1500},    // Off for 1.5s
            // Ramp to 100% in 5 steps, 0.25s each
            {410, 250},   // 40% for 0.25s
            {614, 250},   // 60% for 0.25s
            {819, 250},   // 80% for 0.25s
            {1023, 250},  // 100% for 0.25s
            {1023, 250},  // Hold at 100% for 0.25s
            {0, 1500}     // Off for 1.5s
        },
        .length = 12
    },
    {
        .steps = {
            {32, 50},   {64, 50},   {96, 50},   {128, 50},
            {160, 50},  {192, 50},  {224, 50},  {256, 50},
            {288, 50},  {320, 50},  {352, 50},  {384, 50},
            {416, 50},  {448, 50},  {480, 50},  {512, 50},
            {544, 50},  {576, 50},  {608, 50},  {640, 50},
            {672, 50},  {704, 50},  {736, 50},  {768, 50},
            {800, 50},  {832, 50},  {864, 50},  {896, 50},
            {928, 50},  {960, 50},  {992, 50},  {1023, 500}, // Hold full speed for 0.5s
            {0, 1500} // Off for 1.5s
        },
        .length = 33
    }
};

volatile int current_pattern = 0;
volatile bool enabled = false;

void pwm_set(uint32_t amplitude) {
    ledc_set_duty(LEDC_HIGH_SPEED_MODE, LEDC_CHANNEL_0, amplitude);
    ledc_update_duty(LEDC_HIGH_SPEED_MODE, LEDC_CHANNEL_0);
    printf("PWM set to amplitude: %lu\n", (unsigned long)amplitude);
}

void pattern_task(void *pvParameter) {
    while (1) {
        if (enabled) {
            printf("Playing pattern %d\n", current_pattern);
            pattern_t *pat = &patterns[current_pattern];
            for (int i = 0; i < pat->length && enabled; ++i) {
                printf("  Step %d: amplitude=%lu, duration=%lu ms\n", i,
                    (unsigned long)pat->steps[i].amplitude,
                    (unsigned long)pat->steps[i].duration);
                pwm_set(pat->steps[i].amplitude);
                vTaskDelay(pdMS_TO_TICKS(pat->steps[i].duration));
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
    int last_state = 1, press_time = 0;
    while (1) {
        int state = gpio_get_level(BUTTON_PIN);
        if (state == 0 && last_state == 1) {
            printf("Button pressed\n");
            press_time = 0;
            while (gpio_get_level(BUTTON_PIN) == 0) {
                vTaskDelay(pdMS_TO_TICKS(10));
                press_time += 10;
            }
            if (press_time > 1000) {
                enabled = !enabled;
                printf("Long press: %s\n", enabled ? "ENABLED" : "DISABLED");
            } else {
                current_pattern = (current_pattern + 1) % NUM_PATTERNS;
                printf("Short press: Switched to pattern %d\n", current_pattern);
            }
        }
        last_state = state;
        vTaskDelay(pdMS_TO_TICKS(50));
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