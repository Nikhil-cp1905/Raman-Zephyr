#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/logging/log.h>
#include "ccd_driver.h"
#include "usb_cdc.h"

LOG_MODULE_REGISTER(main, LOG_LEVEL_INF);

/* Application configuration */
#define ACQUISITION_TIMEOUT_MS  5000
#define USB_CONNECT_TIMEOUT_MS  10000

/* Thread stack sizes */
#define ACQUISITION_STACK_SIZE  2048
#define USB_TX_STACK_SIZE       2048

/* Thread priorities */
#define ACQUISITION_PRIORITY    5
#define USB_TX_PRIORITY         6

/* Thread stacks */
K_THREAD_STACK_DEFINE(acquisition_stack, ACQUISITION_STACK_SIZE);
K_THREAD_STACK_DEFINE(usb_tx_stack, USB_TX_STACK_SIZE);

/* Thread control blocks */
static struct k_thread acquisition_thread_data;
static struct k_thread usb_tx_thread_data;

/* Thread IDs */
static k_tid_t acquisition_tid;
static k_tid_t usb_tx_tid;

/* Message queue for data transfer between threads */
K_MSGQ_DEFINE(data_msgq, sizeof(uint16_t *), 10, 4);

/* Application state */
static bool app_running = true;

/**
 * @brief Data acquisition thread
 * Continuously captures CCD data and sends to USB transmission thread
 */
static void acquisition_thread(void *p1, void *p2, void *p3)
{
    ARG_UNUSED(p1);
    ARG_UNUSED(p2);
    ARG_UNUSED(p3);
    
    int ret;
    const uint16_t *buffer;
    
    LOG_INF("Acquisition thread started");
    
    while (app_running) {
        /* Start CCD acquisition */
        ret = ccd_start_acquisition();
        if (ret != 0) {
            LOG_ERR("Failed to start acquisition: %d", ret);
            k_sleep(K_MSEC(1000));
            continue;
        }
        
        /* Wait for data ready */
        ret = ccd_wait_for_data(ACQUISITION_TIMEOUT_MS);
        if (ret != 0) {
            LOG_ERR("Acquisition timeout");
            ccd_stop_acquisition();
            k_sleep(K_MSEC(1000));
            continue;
        }
        
        /* Get buffer pointer */
        buffer = ccd_get_buffer();
        
        /* Send buffer pointer to USB thread */
        ret = k_msgq_put(&data_msgq, &buffer, K_NO_WAIT);
        if (ret != 0) {
            LOG_WRN("Message queue full, dropping frame");
        }
        
        LOG_DBG("Acquisition complete, frame queued");
        
        /* Small delay before next acquisition */
        k_sleep(K_MSEC(10));
    }
    
    LOG_INF("Acquisition thread stopped");
}

/**
 * @brief USB transmission thread
 * Receives data from acquisition thread and transmits via USB
 */
static void usb_tx_thread(void *p1, void *p2, void *p3)
{
    ARG_UNUSED(p1);
    ARG_UNUSED(p2);
    ARG_UNUSED(p3);
    
    int ret;
    const uint16_t *buffer;
    uint32_t buffer_size;
    
    LOG_INF("USB TX thread started");
    
    while (app_running) {
        /* Wait for data from acquisition thread */
        ret = k_msgq_get(&data_msgq, &buffer, K_FOREVER);
        if (ret != 0) {
            continue;
        }
        
        /* Check USB connection */
        if (!usb_cdc_is_connected()) {
            LOG_WRN("USB not connected, dropping frame");
            continue;
        }
        
        /* Get buffer size */
        buffer_size = ccd_get_buffer_size();
        
        /* Transmit data via USB */
        ret = usb_cdc_transmit((const uint8_t *)buffer, 
                               buffer_size * sizeof(uint16_t));
        
        if (ret < 0) {
            LOG_ERR("USB transmission failed: %d", ret);
        } else {
            LOG_DBG("Transmitted %d bytes via USB", ret);
        }
    }
    
    LOG_INF("USB TX thread stopped");
}

/**
 * @brief Print system information
 */
static void print_system_info(void)
{
    LOG_INF("===========================================");
    LOG_INF("  Raman Spectroscopy CCD System");
    LOG_INF("  Device: TCD1304G");
    LOG_INF("  Platform: STM32F401CCU6 (BlackPill)");
    LOG_INF("  RTOS: Zephyr %s", KERNEL_VERSION_STRING);
    LOG_INF("  Buffer Size: %d pixels", CCD_BUFFER_SIZE);
    LOG_INF("  ADC Resolution: %d bits", CCD_ADC_RESOLUTION);
    LOG_INF("===========================================");
}

/**
 * @brief Application initialization
 */
static int app_init(void)
{
    int ret;
    
    print_system_info();
    
    /* Initialize CCD driver */
    ret = ccd_init();
    if (ret != 0) {
        LOG_ERR("Failed to initialize CCD driver: %d", ret);
        return ret;
    }
    
    /* Initialize USB CDC */
    ret = usb_cdc_init();
    if (ret != 0) {
        LOG_ERR("Failed to initialize USB CDC: %d", ret);
        return ret;
    }
    
    /* Wait for USB connection */
    LOG_INF("Waiting for USB connection...");
    ret = usb_cdc_wait_for_connection(USB_CONNECT_TIMEOUT_MS);
    if (ret != 0) {
        LOG_WRN("USB connection timeout, continuing anyway");
    }
    
    LOG_INF("System initialized successfully");
    return 0;
}

/**
 * @brief Main application entry point
 */
int main(void)
{
    int ret;
    
    LOG_INF("Starting Raman Spectroscopy application");
    
    /* Initialize application */
    ret = app_init();
    if (ret != 0) {
        LOG_ERR("Application initialization failed: %d", ret);
        return ret;
    }
    
    /* Create acquisition thread */
    acquisition_tid = k_thread_create(&acquisition_thread_data,
                                     acquisition_stack,
                                     ACQUISITION_STACK_SIZE,
                                     acquisition_thread,
                                     NULL, NULL, NULL,
                                     ACQUISITION_PRIORITY,
                                     0, K_NO_WAIT);
    
    k_thread_name_set(acquisition_tid, "acquisition");
    
    /* Create USB transmission thread */
    usb_tx_tid = k_thread_create(&usb_tx_thread_data,
                                usb_tx_stack,
                                USB_TX_STACK_SIZE,
                                usb_tx_thread,
                                NULL, NULL, NULL,
                                USB_TX_PRIORITY,
                                0, K_NO_WAIT);
    
    k_thread_name_set(usb_tx_tid, "usb_tx");
    
    LOG_INF("Application threads started");
    
    /* Main loop - monitor system status */
    while (app_running) {
        ccd_state_t ccd_state = ccd_get_state();
        usb_state_t usb_state = usb_cdc_get_state();
        
        LOG_INF("Status - CCD: %d, USB: %d", ccd_state, usb_state);
        
        /* Check for errors */
        if (ccd_state == CCD_STATE_ERROR) {
            LOG_ERR("CCD error detected, attempting recovery");
            k_sleep(K_MSEC(1000));
            ccd_init();  /* Reinitialize */
        }
        
        if (usb_state == USB_STATE_ERROR) {
            LOG_ERR("USB error detected, attempting recovery");
            k_sleep(K_MSEC(1000));
            usb_cdc_init();  /* Reinitialize */
        }
        
        /* Status update interval */
        k_sleep(K_SECONDS(5));
    }
    
    LOG_INF("Application shutting down");
    
    return 0;
}
