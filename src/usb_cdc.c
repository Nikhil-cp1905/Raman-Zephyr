#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/usb/usb_device.h>
#include <zephyr/usb/class/usb_cdc.h>
#include <zephyr/logging/log.h>
#include "usb_cdc.h"

LOG_MODULE_REGISTER(usb_cdc, LOG_LEVEL_DBG);

/* USB configuration instance */
static usb_config_t usb_cfg = {
    .state = USB_STATE_DISCONNECTED,
    .bytes_sent = 0,
    .bytes_received = 0,
};

/* CDC-ACM device */
static const struct device *cdc_acm_dev;

/**
 * @brief USB interrupt handler callback
 */
static void usb_cdc_interrupt_cb(const struct device *dev, void *user_data)
{
    ARG_UNUSED(dev);
    ARG_UNUSED(user_data);
    
    uint32_t bytes_read = 0;
    int ret;
    
    /* Read available data */
    ret = uart_fifo_read(dev, usb_cfg.rx_buffer, USB_RX_BUFFER_SIZE);
    if (ret > 0) {
        bytes_read = ret;
        usb_cfg.bytes_received += bytes_read;
        LOG_DBG("Received %u bytes via USB", bytes_read);
    }
}

/**
 * @brief Initialize USB CDC interface
 */
int usb_cdc_init(void)
{
    int ret;
    
    LOG_INF("Initializing USB CDC interface");
    
    /* Initialize synchronization primitives */
    k_sem_init(&usb_cfg.tx_complete_sem, 0, 1);
    k_mutex_init(&usb_cfg.tx_mutex);
    
    /* Get CDC-ACM device */
    cdc_acm_dev = DEVICE_DT_GET_ONE(zephyr_cdc_acm_uart);
    if (!device_is_ready(cdc_acm_dev)) {
        LOG_ERR("CDC-ACM device not ready");
        return -ENODEV;
    }
    
    usb_cfg.cdc_dev = cdc_acm_dev;
    
    /* Enable USB device */
    ret = usb_enable(NULL);
    if (ret != 0) {
        LOG_ERR("Failed to enable USB: %d", ret);
        return ret;
    }
    
    /* Set interrupt callback */
    uart_irq_callback_user_data_set(cdc_acm_dev, 
                                    usb_cdc_interrupt_cb,
                                    &usb_cfg);
    
    /* Enable RX interrupt */
    uart_irq_rx_enable(cdc_acm_dev);
    
    usb_cfg.state = USB_STATE_CONNECTED;
    
    LOG_INF("USB CDC initialized successfully");
    return 0;
}

/**
 * @brief Transmit data over USB CDC
 */
int usb_cdc_transmit(const uint8_t *data, uint32_t len)
{
    int ret;
    uint32_t bytes_sent = 0;
    uint32_t chunk_size;
    
    if (usb_cfg.state != USB_STATE_CONNECTED && 
        usb_cfg.state != USB_STATE_READY) {
        LOG_WRN("USB not connected");
        return -ENOTCONN;
    }
    
    k_mutex_lock(&usb_cfg.tx_mutex, K_FOREVER);
    
    usb_cfg.state = USB_STATE_TRANSMITTING;
    
    /* Transmit data in chunks */
    while (bytes_sent < len) {
        chunk_size = MIN(len - bytes_sent, 64);  /* USB FS packet size */
        
        ret = uart_fifo_fill(cdc_acm_dev, 
                            &data[bytes_sent], 
                            chunk_size);
        
        if (ret < 0) {
            LOG_ERR("USB transmission error: %d", ret);
            usb_cfg.state = USB_STATE_ERROR;
            k_mutex_unlock(&usb_cfg.tx_mutex);
            return ret;
        }
        
        bytes_sent += ret;
        usb_cfg.bytes_sent += ret;
        
        /* Small delay to avoid overwhelming USB */
        if (bytes_sent < len) {
            k_sleep(K_USEC(100));
        }
    }
    
    usb_cfg.state = USB_STATE_READY;
    k_mutex_unlock(&usb_cfg.tx_mutex);
    
    LOG_DBG("Transmitted %u bytes via USB", bytes_sent);
    return bytes_sent;
}

/**
 * @brief Receive data from USB CDC
 */
int usb_cdc_receive(uint8_t *data, uint32_t max_len)
{
    int ret;
    
    if (usb_cfg.state == USB_STATE_DISCONNECTED) {
        return -ENOTCONN;
    }
    
    ret = uart_fifo_read(cdc_acm_dev, data, max_len);
    
    if (ret > 0) {
        usb_cfg.bytes_received += ret;
        LOG_DBG("Read %d bytes from USB", ret);
    }
    
    return ret;
}

/**
 * @brief Get USB state
 */
usb_state_t usb_cdc_get_state(void)
{
    return usb_cfg.state;
}

/**
 * @brief Check if USB is connected
 */
bool usb_cdc_is_connected(void)
{
    return (usb_cfg.state != USB_STATE_DISCONNECTED);
}

/**
 * @brief Wait for USB connection
 */
int usb_cdc_wait_for_connection(uint32_t timeout_ms)
{
    uint32_t elapsed = 0;
    
    while (usb_cfg.state == USB_STATE_DISCONNECTED && 
           elapsed < timeout_ms) {
        k_sleep(K_MSEC(100));
        elapsed += 100;
    }
    
    if (usb_cfg.state == USB_STATE_DISCONNECTED) {
        LOG_WRN("USB connection timeout");
        return -ETIMEDOUT;
    }
    
    LOG_INF("USB connected");
    return 0;
}
