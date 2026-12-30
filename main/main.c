// Test firmware for an ESP32 and an ESP32-S3: prints "boot" and then "tick <number>" every second, and sends back what it receives.
// "!test <name>" starts one of the tests below: memory, tasks, gpio, spi, wifi, radio, crash, or hang.
// The function "busy" works for a quarter of the time of the second processor, so that a profiler can be checked with it.
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/ledc.h"
#include "driver/pulse_cnt.h"
#include "driver/spi_master.h"
#include "driver/spi_slave.h"
#include "driver/uart.h"
#include "esp_cpu.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_now.h"
#include "esp_rom_gpio.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "soc/gpio_sig_map.h"

#define CONSOLE UART_NUM_0
#define PERIOD_MS 200
#define BUSY_MS 50
#define SIGNAL_PIN GPIO_NUM_4  // 1 kHz after "!test gpio"
#if CONFIG_IDF_TARGET_ESP32S3  // its GPIO 19 and 20 are USB, and it has no GPIO 23
#define SPI_CLOCK GPIO_NUM_12
#define SPI_MISO GPIO_NUM_13
#define SPI_CS GPIO_NUM_10
#define SPI_MOSI GPIO_NUM_11
#define SPI2_OUT(name) FSPI##name##_OUT_IDX  // the same signals have other names in each chip
#define SPI2_IN(name) FSPI##name##_IN_IDX
#define SPI3_OUT(name) SPI3_##name##_OUT_IDX
#define SPI3_IN(name) SPI3_##name##_IN_IDX
#else
#define SPI_CLOCK GPIO_NUM_18
#define SPI_MISO GPIO_NUM_19
#define SPI_CS GPIO_NUM_21
#define SPI_MOSI GPIO_NUM_23
#define SPI2_OUT(name) HSPI##name##_OUT_IDX
#define SPI2_IN(name) HSPI##name##_IN_IDX
#define SPI3_OUT(name) VSPI##name##_OUT_IDX
#define SPI3_IN(name) VSPI##name##_IN_IDX
#endif

volatile uint32_t tick_count;    // read through JTAG
volatile uint32_t jtag_test[4];  // written and read back through JTAG; the firmware never uses it
static SemaphoreHandle_t output;  // a tick must not appear in the middle of an echo

// The breakpoint of the tests is here.
void __attribute__((noinline)) tick(void)
{
    tick_count = tick_count + 1;
    printf("tick %lu\n", (unsigned long)tick_count);
    fflush(stdout);
}

static void show_memory(void)
{
    printf("memory free=%lu lowest=%lu largest=%u stack=%u\n", (unsigned long)esp_get_free_heap_size(),
           (unsigned long)esp_get_minimum_free_heap_size(), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
           (unsigned)uxTaskGetStackHighWaterMark(NULL));
}

// The share of one processor that each task gets in 2 seconds, in thousandths.
static void show_tasks(void)
{
    enum { MOST = 24 };
    static TaskStatus_t before[MOST], after[MOST];
    UBaseType_t old = uxTaskGetSystemState(before, MOST, NULL);
    int64_t begin = esp_timer_get_time();
    vTaskDelay(pdMS_TO_TICKS(2000));
    UBaseType_t count = uxTaskGetSystemState(after, MOST, NULL);
    int64_t passed = esp_timer_get_time() - begin;
    printf("tasks count=%u", (unsigned)count);
    for (UBaseType_t i = 0; i < count; i++) {
        for (UBaseType_t j = 0; j < old; j++) {
            if (after[i].xHandle != before[j].xHandle) continue;
            uint32_t used = after[i].ulRunTimeCounter - before[j].ulRunTimeCounter;
            char name[configMAX_TASK_NAME_LEN];
            strlcpy(name, after[i].pcTaskName, sizeof(name));
            for (char *letter = name; *letter; letter++) {
                if (*letter == ' ') *letter = '_';
            }
            printf(" %s=%lu", name, (unsigned long)(1000LL * used / passed));
        }
    }
    printf("\n");
}

// Switches a pin 1000 times a second, a quarter of the time high, and measures the same pin again: its edges during
// a second, and its level in thousandths. The signal stays until the next restart, so that an instrument can measure it too.
static void switch_pin(void)
{
    ledc_timer_config_t clock = {.speed_mode = LEDC_LOW_SPEED_MODE, .duty_resolution = LEDC_TIMER_10_BIT, .timer_num = LEDC_TIMER_0, .freq_hz = 1000, .clk_cfg = LEDC_AUTO_CLK};
    ledc_channel_config_t channel = {.gpio_num = SIGNAL_PIN, .speed_mode = LEDC_LOW_SPEED_MODE, .channel = LEDC_CHANNEL_0, .timer_sel = LEDC_TIMER_0, .duty = 256};
    pcnt_unit_config_t limits = {.low_limit = -1, .high_limit = 32000};
    pcnt_chan_config_t input = {.edge_gpio_num = SIGNAL_PIN, .level_gpio_num = -1};
    pcnt_unit_handle_t counter = NULL;
    pcnt_channel_handle_t edges = NULL;
    int count = 0;
    int64_t passed = 1;
    uint32_t high = 0, samples = 0;
    esp_err_t error = pcnt_new_unit(&limits, &counter);
    if (!error) error = pcnt_new_channel(counter, &input, &edges);
    if (!error) error = pcnt_channel_set_edge_action(edges, PCNT_CHANNEL_EDGE_ACTION_INCREASE, PCNT_CHANNEL_EDGE_ACTION_HOLD);
    if (!error) error = ledc_timer_config(&clock);
    if (!error) error = ledc_channel_config(&channel);
    if (!error) error = gpio_input_enable(SIGNAL_PIN);  // the output stays connected
    if (!error) error = pcnt_unit_enable(counter);
    if (!error) error = pcnt_unit_clear_count(counter);
    if (!error) error = pcnt_unit_start(counter);
    if (!error) {
        pcnt_unit_clear_count(counter);
        int64_t begin = esp_timer_get_time();
        while (esp_timer_get_time() - begin < 20000) {  // 20 periods
            high += gpio_get_level(SIGNAL_PIN);
            samples++;
        }
        while (esp_timer_get_time() - begin < 1000000) vTaskDelay(1);
        error = pcnt_unit_get_count(counter, &count);
        passed = esp_timer_get_time() - begin;  // a delay ends only at a tick of FreeRTOS, so it is longer than a second
    }
    if (counter) {
        pcnt_unit_stop(counter);
        pcnt_unit_disable(counter);
        if (edges) pcnt_del_channel(edges);
        pcnt_del_unit(counter);
    }
    printf("gpio error=%d frequency=%d high=%lu\n", error, (int)((count * 1000000LL + passed / 2) / passed), samples ? (unsigned long)(1000 * high / samples) : 0UL);
}

// One SPI controller of the chip is the master and another one the chip that answers, on the same four pins.
// So the signals go through the pins without a wire. Both directions are compared, at three speeds.
// What an ESP32 that answers needs. The test has found the last two:
// - mode 1 or 3, because it uses DMA ("SPI Slave Driver" of ESP-IDF)
// - chip select one clock before the first bit, or this bit is wrong at 4 MHz
// - a buffer that is longer than the transfer. Else it reports the end with the last clock, and at 0.1 MHz the last bytes are missing
static void talk_by_spi(void)
{
    enum { SIZE = 64, TIMES = 20, SPARE = 4 };
    static const int speeds[] = {100000, 1000000, 4000000};
    static DMA_ATTR uint8_t question[SIZE], asked[SIZE + SPARE], reply[SIZE + SPARE], answer[SIZE];
    spi_bus_config_t bus = {.mosi_io_num = SPI_MOSI, .miso_io_num = SPI_MISO, .sclk_io_num = SPI_CLOCK, .quadwp_io_num = -1, .quadhd_io_num = -1};
    spi_slave_interface_config_t chip = {.spics_io_num = SPI_CS, .queue_size = 1, .mode = 1};
    static spi_slave_transaction_t wait;  // static: after an error, the driver still has it until spi_slave_free
    int transfers = 0, wrong_out[3] = {0}, wrong_in[3] = {0};
    esp_err_t error = spi_slave_initialize(SPI3_HOST, &bus, &chip, SPI_DMA_CH_AUTO);
    bool has_slave = !error, has_bus = false;
    if (!error) error = spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO);
    has_bus = has_slave && !error;
    for (int index = 0; index < 3 && !error; index++) {
        spi_device_interface_config_t device = {.clock_speed_hz = speeds[index], .mode = 1, .cs_ena_pretrans = 1, .cs_ena_posttrans = 1, .spics_io_num = SPI_CS, .queue_size = 1};
        spi_device_handle_t master = NULL;
        error = spi_bus_add_device(SPI2_HOST, &device, &master);
        // Each driver has set the pins for itself alone. Connect both: one output and one input for each pin.
        static const struct {
            gpio_num_t pin;
            uint8_t out, in;
        } pins[] = {{SPI_CLOCK, SPI2_OUT(CLK), SPI3_IN(CLK)}, {SPI_CS, SPI2_OUT(CS0), SPI3_IN(CS0)},
                    {SPI_MOSI, SPI2_OUT(D), SPI3_IN(D)}, {SPI_MISO, SPI3_OUT(Q), SPI2_IN(Q)}};
        for (int pin = 0; pin < 4 && !error; pin++) {
            error = gpio_set_direction(pins[pin].pin, GPIO_MODE_INPUT_OUTPUT);
            esp_rom_gpio_connect_out_signal(pins[pin].pin, pins[pin].out, false, false);
            esp_rom_gpio_connect_in_signal(pins[pin].pin, pins[pin].in, false);
        }
        for (int time = 0; time < TIMES && !error; time++) {
            for (int byte = 0; byte < SIZE; byte++) {
                question[byte] = byte * 7 + time * 13;  // from the tenth transfer on, the first bit is the other one
                reply[byte] = ~question[byte] ^ (byte << 3);
                asked[byte] = ~question[byte];  // so that old data is never right
                answer[byte] = ~reply[byte];
            }
            wait = (spi_slave_transaction_t){.length = (SIZE + SPARE) * 8, .tx_buffer = reply, .rx_buffer = asked};
            spi_slave_transaction_t *done;
            spi_transaction_t send = {.length = SIZE * 8, .tx_buffer = question, .rx_buffer = answer};
            error = spi_slave_queue_trans(SPI3_HOST, &wait, pdMS_TO_TICKS(100));
            if (!error) error = spi_device_transmit(master, &send);
            if (!error) error = spi_slave_get_trans_result(SPI3_HOST, &done, pdMS_TO_TICKS(100));
            if (error) break;
            transfers++;
            if (memcmp(question, asked, SIZE)) wrong_out[index]++;
            if (memcmp(reply, answer, SIZE)) wrong_in[index]++;
        }
        if (master) spi_bus_remove_device(master);
    }
    if (has_bus) spi_bus_free(SPI2_HOST);
    if (has_slave) spi_slave_free(SPI3_HOST);
    printf("spi error=%d transfers=%d wrong_out_100k=%d wrong_in_100k=%d wrong_out_1m=%d wrong_in_1m=%d wrong_out_4m=%d wrong_in_4m=%d\n", error, transfers,
           wrong_out[0], wrong_in[0], wrong_out[1], wrong_in[1], wrong_out[2], wrong_in[2]);
}

// Listens for access points. Their names are not shown, and the board joins none of them.
static void scan_wifi(void)
{
    wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
    config.nvs_enable = 0;
    wifi_scan_config_t scan = {.scan_type = WIFI_SCAN_TYPE_PASSIVE};
    uint16_t count = 0, one = 1;
    wifi_ap_record_t strongest = {0};
    esp_err_t error = esp_event_loop_create_default();
    if (!error) error = esp_wifi_init(&config);
    if (!error) error = esp_wifi_set_mode(WIFI_MODE_STA);
    if (!error) error = esp_wifi_start();
    if (!error) error = esp_wifi_scan_start(&scan, true);
    if (!error) error = esp_wifi_scan_get_ap_num(&count);
    if (!error && count) error = esp_wifi_scan_get_ap_records(&one, &strongest);  // the first one is the strongest
    esp_wifi_stop();
    esp_wifi_deinit();
    esp_event_loop_delete_default();
    printf("wifi error=%d networks=%u strongest=%d\n", error, count, strongest.rssi);
}

// Sends 100 frames to everyone and 100 to an address that nobody has, on channel 1, for a Wi-Fi sniffer.
// The own address is made up as well, so a recording does not show the real one.
static void send_by_radio(void)
{
    static const uint8_t own[6] = {2, 0, 0, 0, 0, 1};
    static const uint8_t receivers[2][6] = {{0xff, 0xff, 0xff, 0xff, 0xff, 0xff}, {2, 0, 0, 0, 0, 2}};
    wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
    config.nvs_enable = 0;
    int sent = 0;
    esp_err_t error = esp_event_loop_create_default();
    if (!error) error = esp_wifi_init(&config);
    if (!error) error = esp_wifi_set_mode(WIFI_MODE_STA);
    if (!error) error = esp_wifi_set_mac(WIFI_IF_STA, own);
    if (!error) error = esp_wifi_start();
    if (!error) error = esp_wifi_set_channel(1, WIFI_SECOND_CHAN_NONE);
    if (!error) error = esp_now_init();
    for (int index = 0; index < 2 && !error; index++) {
        esp_now_peer_info_t peer = {.channel = 1, .ifidx = WIFI_IF_STA};
        memcpy(peer.peer_addr, receivers[index], 6);
        error = esp_now_add_peer(&peer);
    }
    for (; sent < 200 && !error; sent++) {
        error = esp_now_send(receivers[sent % 2], (const uint8_t *)"test", 4);
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    esp_now_deinit();
    esp_wifi_stop();
    esp_wifi_deinit();
    esp_event_loop_delete_default();
    printf("radio error=%d sent=%d\n", error, sent);
}

static volatile uint32_t *volatile nowhere;  // the compiler would remove a write to a fixed address 0

void __attribute__((noinline)) crash_here(void)
{
    *nowhere = 1;
}

void __attribute__((noinline)) hang_here(void)
{
    portDISABLE_INTERRUPTS();
    while (true) {
    }
}

static void run_test(const char *name)
{
    if (!strcmp(name, "memory")) show_memory();
    if (!strcmp(name, "tasks")) show_tasks();
    if (!strcmp(name, "gpio")) switch_pin();
    if (!strcmp(name, "spi")) talk_by_spi();
    if (!strcmp(name, "wifi")) scan_wifi();
    if (!strcmp(name, "radio")) send_by_radio();
    if (!strcmp(name, "crash")) crash_here();
    if (!strcmp(name, "hang")) hang_here();
    fflush(stdout);
}

static void echo(void *unused)
{
    static uint8_t data[64];
    static char line[65];  // a command can come in pieces, when the computer is busy
    int length = 0;
    while (true) {
        int count = uart_read_bytes(CONSOLE, data, sizeof(data), pdMS_TO_TICKS(20));
        if (count <= 0) continue;
        xSemaphoreTake(output, portMAX_DELAY);
        uart_write_bytes(CONSOLE, data, count);
        uart_wait_tx_done(CONSOLE, portMAX_DELAY);
        for (int index = 0; index < count; index++) {
            if (data[index] == '!') length = 0;  // a command begins, whatever came before
            if (length < (int)sizeof(line) - 1) line[length++] = data[index];
            if (data[index] != '\n') continue;
            line[length - 1] = 0;
            if (length > 7 && !memcmp(line, "!test ", 6)) run_test(line + 6);
            length = 0;
        }
        xSemaphoreGive(output);
    }
}

// The cycle counter stands still while JTAG stops the processor, so the share stays right.
void __attribute__((noinline)) busy(void)
{
    uint32_t begin = esp_cpu_get_cycle_count();
    while (esp_cpu_get_cycle_count() - begin < BUSY_MS * 1000 * CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ) {
    }
}

static void work(void *unused)
{
    TickType_t last = xTaskGetTickCount();
    while (true) {
        busy();
        vTaskDelayUntil(&last, pdMS_TO_TICKS(PERIOD_MS));
    }
}

void app_main(void)
{
    output = xSemaphoreCreateMutex();
    ESP_ERROR_CHECK(uart_driver_install(CONSOLE, 256, 0, 0, NULL, 0));
    printf("reset reason=%d\nboot\n", esp_reset_reason());
    xTaskCreatePinnedToCore(echo, "echo", 6144, NULL, 5, NULL, 0);
    xTaskCreatePinnedToCore(work, "work", 3072, NULL, 4, NULL, 1);
    TickType_t last = xTaskGetTickCount();
    while (true) {
        xSemaphoreTake(output, portMAX_DELAY);
        tick();
        xSemaphoreGive(output);
        vTaskDelayUntil(&last, pdMS_TO_TICKS(1000));
    }
}
