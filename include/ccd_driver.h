#ifndef CCD_DRIVER_H
#define CCD_DRIVER_H

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/adc.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/drivers/dma.h>

/* CCD Configuration */
#define CCD_BUFFER_SIZE         6000
#define CCD_ADC_RESOLUTION      12
#define CCD_ADC_CHANNEL         3

/* Timing Parameters (in microseconds) */
#define CCD_ICG_PERIOD_US       630000  /* 630ms */
#define CCD_ICG_PULSE_US        840     /* 840ns converted */
#define CCD_SH_PERIOD_US        1680    /* 1.68us */
#define CCD_SH_PULSE_US         336     /* 336ns */
#define CCD_FM_PERIOD_US        42      /* 42ns */
#define CCD_FM_PULSE_US         21      /* 21ns */
#define CCD_ADC_PERIOD_US       168     /* 168ns */
#define CCD_ADC_PULSE_US        42      /* 42ns */

/* Timer Counter Delay */
#define CCD_ICG_COUNTER_DELAY   66      /* 600ns delay */

/* CCD State */
typedef enum {
    CCD_STATE_IDLE,
    CCD_STATE_INITIALIZING,
    CCD_STATE_READY,
    CCD_STATE_ACQUIRING,
    CCD_STATE_COMPLETE,
    CCD_STATE_ERROR
} ccd_state_t;

/* CCD Configuration Structure */
typedef struct {
    const struct device *adc_dev;
    const struct device *pwm_icg;
    const struct device *pwm_sh;
    const struct device *pwm_fm;
    const struct device *dma_dev;
    
    uint32_t icg_channel;
    uint32_t sh_channel;
    uint32_t fm_channel;
    
    volatile uint16_t *pixel_buffer;
    volatile ccd_state_t state;
    
    struct k_sem data_ready_sem;
    struct k_mutex state_mutex;
} ccd_config_t;

/* Function Prototypes */

/**
 * @brief Initialize CCD driver
 * @return 0 on success, negative errno on failure
 */
int ccd_init(void);

/**
 * @brief Start CCD acquisition
 * @return 0 on success, negative errno on failure
 */
int ccd_start_acquisition(void);

/**
 * @brief Stop CCD acquisition
 * @return 0 on success, negative errno on failure
 */
int ccd_stop_acquisition(void);

/**
 * @brief Get CCD state
 * @return Current CCD state
 */
ccd_state_t ccd_get_state(void);

/**
 * @brief Get pointer to pixel buffer
 * @return Pointer to pixel buffer
 */
const uint16_t* ccd_get_buffer(void);

/**
 * @brief Get buffer size
 * @return Buffer size in elements
 */
uint32_t ccd_get_buffer_size(void);

/**
 * @brief Wait for acquisition complete
 * @param timeout_ms Timeout in milliseconds
 * @return 0 on success, -ETIMEDOUT on timeout
 */
int ccd_wait_for_data(uint32_t timeout_ms);

/**
 * @brief Configure PWM timers
 * @return 0 on success, negative errno on failure
 */
int ccd_configure_pwm(void);

/**
 * @brief Configure ADC with DMA
 * @return 0 on success, negative errno on failure
 */
int ccd_configure_adc_dma(void);

/**
 * @brief ADC conversion complete callback
 */
void ccd_adc_callback(const struct device *dev, void *user_data);

#endif /* CCD_DRIVER_H */
