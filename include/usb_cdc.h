#ifndef USB_CDC_H
#define USB_CDC_H

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/usb/usb_device.h>
#include <zephyr/usb/class/usb_cdc.h>

/* USB Configuration */
#define USB_TX_BUFFER_SIZE      12000   /* 6000 samples * 2 bytes */
#define USB_RX_BUFFER_SIZE      1024

/* USB State */
typedef enum {
    USB_STATE_DISCONNECTED,
    USB_STATE_CONNECTED,
    USB_STATE_READY,
    USB_STATE_TRANSMITTING,
    USB_STATE_ERROR
} usb_state_t;

/* USB Configuration Structure */
typedef struct {
    const struct device *cdc_dev;
    volatile usb_state_t state;
    
    uint8_t tx_buffer[USB_TX_BUFFER_SIZE];
    uint8_t rx_buffer[USB_RX_BUFFER_SIZE];
    
    struct k_sem tx_complete_sem;
    struct k_mutex tx_mutex;
    
    uint32_t bytes_sent;
    uint32_t bytes_received;
} usb_config_t;

/* Function Prototypes */

/**
 * @brief Initialize USB CDC interface
 * @return 0 on success, negative errno on failure
 */
int usb_cdc_init(void);

/**
 * @brief Transmit data over USB CDC
 * @param data Pointer to data buffer
 * @param len Length of data in bytes
 * @return Number of bytes sent, or negative errno on failure
 */
int usb_cdc_transmit(const uint8_t *data, uint32_t len);

/**
 * @brief Receive data from USB CDC
 * @param data Pointer to receive buffer
 * @param max_len Maximum length to receive
 * @return Number of bytes received, or negative errno on failure
 */
int usb_cdc_receive(uint8_t *data, uint32_t max_len);

/**
 * @brief Get USB state
 * @return Current USB state
 */
usb_state_t usb_cdc_get_state(void);

/**
 * @brief Check if USB is connected
 * @return true if connected, false otherwise
 */
bool usb_cdc_is_connected(void);

/**
 * @brief Wait for USB connection
 * @param timeout_ms Timeout in milliseconds
 * @return 0 on success, -ETIMEDOUT on timeout
 */
int usb_cdc_wait_for_connection(uint32_t timeout_ms);

/**
 * @brief USB interrupt callback
 */
void usb_cdc_interrupt_handler(const struct device *dev, void *user_data);

#endif /* USB_CDC_H */
