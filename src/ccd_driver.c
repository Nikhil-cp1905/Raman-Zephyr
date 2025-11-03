#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/adc.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/drivers/dma.h>
#include <zephyr/logging/log.h>
#include "ccd_driver.h"

LOG_MODULE_REGISTER(ccd_driver, LOG_LEVEL_DBG);

/* Static buffer for pixel data */
static uint16_t pixel_buffer[CCD_BUFFER_SIZE] __aligned(4);

/* CCD configuration instance */
static ccd_config_t ccd_cfg = {
    .pixel_buffer = pixel_buffer,
    .state = CCD_STATE_IDLE,
};

/* ADC channel configuration */
static struct adc_channel_cfg adc_ch_cfg = {
    .gain = ADC_GAIN_1,
    .reference = ADC_REF_INTERNAL,
    .acquisition_time = ADC_ACQ_TIME_DEFAULT,
    .channel_id = CCD_ADC_CHANNEL,
    .differential = 0,
};

/* ADC sequence configuration */
static struct adc_sequence adc_seq = {
    .channels = BIT(CCD_ADC_CHANNEL),
    .buffer = pixel_buffer,
    .buffer_size = sizeof(pixel_buffer),
    .resolution = CCD_ADC_RESOLUTION,
    .oversampling = 0,
    .calibrate = false,
};

/* DMA configuration */
static struct dma_config dma_cfg = {
    .channel_direction = MEMORY_TO_MEMORY,
    .source_data_size = 2,  /* 16-bit halfword */
    .dest_data_size = 2,
    .source_burst_length = 1,
    .dest_burst_length = 1,
    .dma_callback = NULL,
    .user_data = &ccd_cfg,
    .dma_slot = 0,  /* DMA2 Stream 0 */
};

/**
 * @brief Initialize CCD driver
 */
int ccd_init(void)
{
    int ret;
    
    LOG_INF("Initializing CCD TCD1304G driver");
    
    /* Initialize synchronization primitives */
    k_sem_init(&ccd_cfg.data_ready_sem, 0, 1);
    k_mutex_init(&ccd_cfg.state_mutex);
    
    /* Get device bindings */
    ccd_cfg.adc_dev = DEVICE_DT_GET(DT_NODELABEL(adc1));
    if (!device_is_ready(ccd_cfg.adc_dev)) {
        LOG_ERR("ADC device not ready");
        return -ENODEV;
    }
    
    ccd_cfg.pwm_icg = DEVICE_DT_GET(DT_NODELABEL(pwm2));
    if (!device_is_ready(ccd_cfg.pwm_icg)) {
        LOG_ERR("PWM ICG device not ready");
        return -ENODEV;
    }
    
    ccd_cfg.pwm_sh = DEVICE_DT_GET(DT_NODELABEL(pwm5));
    if (!device_is_ready(ccd_cfg.pwm_sh)) {
        LOG_ERR("PWM SH device not ready");
        return -ENODEV;
    }
    
    ccd_cfg.pwm_fm = DEVICE_DT_GET(DT_NODELABEL(pwm3));
    if (!device_is_ready(ccd_cfg.pwm_fm)) {
        LOG_ERR("PWM FM device not ready");
        return -ENODEV;
    }
    
    ccd_cfg.dma_dev = DEVICE_DT_GET(DT_NODELABEL(dma2));
    if (!device_is_ready(ccd_cfg.dma_dev)) {
        LOG_ERR("DMA device not ready");
        return -ENODEV;
    }
    
    /* Set PWM channels */
    ccd_cfg.icg_channel = 1;  /* TIM2 CH1 */
    ccd_cfg.sh_channel = 3;   /* TIM5 CH3 */
    ccd_cfg.fm_channel = 1;   /* TIM3 CH1 */
    
    /* Configure ADC */
    ret = adc_channel_setup(ccd_cfg.adc_dev, &adc_ch_cfg);
    if (ret != 0) {
        LOG_ERR("Failed to setup ADC channel: %d", ret);
        return ret;
    }
    
    /* Configure PWM timers */
    ret = ccd_configure_pwm();
    if (ret != 0) {
        LOG_ERR("Failed to configure PWM: %d", ret);
        return ret;
    }
    
    /* Configure ADC with DMA */
    ret = ccd_configure_adc_dma();
    if (ret != 0) {
        LOG_ERR("Failed to configure ADC DMA: %d", ret);
        return ret;
    }
    
    /* Update state */
    k_mutex_lock(&ccd_cfg.state_mutex, K_FOREVER);
    ccd_cfg.state = CCD_STATE_READY;
    k_mutex_unlock(&ccd_cfg.state_mutex);
    
    LOG_INF("CCD driver initialized successfully");
    return 0;
}

/**
 * @brief Configure PWM timers for CCD control signals
 */
int ccd_configure_pwm(void)
{
    int ret;
    uint32_t period_ns, pulse_ns;
    
    /* Configure ICG (Integration Clear Gate) - TIM2 */
    period_ns = CCD_ICG_PERIOD_US * 1000;
    pulse_ns = CCD_ICG_PULSE_US;
    ret = pwm_set(ccd_cfg.pwm_icg, ccd_cfg.icg_channel, 
                  PWM_NSEC(period_ns), PWM_NSEC(pulse_ns), 0);
    if (ret != 0) {
        LOG_ERR("Failed to configure ICG PWM: %d", ret);
        return ret;
    }
    
    /* Configure SH (Shift Gate) - TIM5 */
    period_ns = CCD_SH_PERIOD_US * 1000;
    pulse_ns = CCD_SH_PULSE_US;
    ret = pwm_set(ccd_cfg.pwm_sh, ccd_cfg.sh_channel,
                  PWM_NSEC(period_ns), PWM_NSEC(pulse_ns), PWM_POLARITY_INVERTED);
    if (ret != 0) {
        LOG_ERR("Failed to configure SH PWM: %d", ret);
        return ret;
    }
    
    /* Configure fM (Master Clock) - TIM3 */
    period_ns = CCD_FM_PERIOD_US * 1000;
    pulse_ns = CCD_FM_PULSE_US;
    ret = pwm_set(ccd_cfg.pwm_fm, ccd_cfg.fm_channel,
                  PWM_NSEC(period_ns), PWM_NSEC(pulse_ns), 0);
    if (ret != 0) {
        LOG_ERR("Failed to configure FM PWM: %d", ret);
        return ret;
    }
    
    LOG_DBG("PWM timers configured successfully");
    return 0;
}

/**
 * @brief Configure ADC with DMA for automatic data capture
 */
int ccd_configure_adc_dma(void)
{
    int ret;
    
    /* Configure DMA channel */
    dma_cfg.head_block = &(struct dma_block_config){
        .source_address = (uint32_t)&pixel_buffer[0],
        .dest_address = (uint32_t)&pixel_buffer[0],
        .block_size = CCD_BUFFER_SIZE * sizeof(uint16_t),
        .next_block = NULL,
    };
    
    ret = dma_config(ccd_cfg.dma_dev, 0, &dma_cfg);
    if (ret != 0) {
        LOG_ERR("Failed to configure DMA: %d", ret);
        return ret;
    }
    
    LOG_DBG("ADC DMA configured successfully");
    return 0;
}

/**
 * @brief Start CCD acquisition
 */
int ccd_start_acquisition(void)
{
    int ret;
    
    k_mutex_lock(&ccd_cfg.state_mutex, K_FOREVER);
    
    if (ccd_cfg.state != CCD_STATE_READY) {
        LOG_WRN("CCD not ready for acquisition");
        k_mutex_unlock(&ccd_cfg.state_mutex);
        return -EBUSY;
    }
    
    ccd_cfg.state = CCD_STATE_ACQUIRING;
    k_mutex_unlock(&ccd_cfg.state_mutex);
    
    /* Start DMA transfer */
    ret = dma_start(ccd_cfg.dma_dev, 0);
    if (ret != 0) {
        LOG_ERR("Failed to start DMA: %d", ret);
        k_mutex_lock(&ccd_cfg.state_mutex, K_FOREVER);
        ccd_cfg.state = CCD_STATE_ERROR;
        k_mutex_unlock(&ccd_cfg.state_mutex);
        return ret;
    }
    
    /* Start ADC conversion */
    ret = adc_read(ccd_cfg.adc_dev, &adc_seq);
    if (ret != 0) {
        LOG_ERR("Failed to start ADC: %d", ret);
        dma_stop(ccd_cfg.dma_dev, 0);
        k_mutex_lock(&ccd_cfg.state_mutex, K_FOREVER);
        ccd_cfg.state = CCD_STATE_ERROR;
        k_mutex_unlock(&ccd_cfg.state_mutex);
        return ret;
    }
    
    LOG_DBG("CCD acquisition started");
    return 0;
}

/**
 * @brief Stop CCD acquisition
 */
int ccd_stop_acquisition(void)
{
    k_mutex_lock(&ccd_cfg.state_mutex, K_FOREVER);
    
    if (ccd_cfg.state != CCD_STATE_ACQUIRING) {
        k_mutex_unlock(&ccd_cfg.state_mutex);
        return 0;
    }
    
    /* Stop DMA */
    dma_stop(ccd_cfg.dma_dev, 0);
    
    ccd_cfg.state = CCD_STATE_READY;
    k_mutex_unlock(&ccd_cfg.state_mutex);
    
    LOG_DBG("CCD acquisition stopped");
    return 0;
}

/**
 * @brief ADC conversion complete callback
 */
void ccd_adc_callback(const struct device *dev, void *user_data)
{
    ARG_UNUSED(dev);
    
    ccd_config_t *cfg = (ccd_config_t *)user_data;
    
    k_mutex_lock(&cfg->state_mutex, K_FOREVER);
    cfg->state = CCD_STATE_COMPLETE;
    k_mutex_unlock(&cfg->state_mutex);
    
    /* Signal data ready */
    k_sem_give(&cfg->data_ready_sem);
    
    LOG_DBG("ADC conversion complete, %d samples captured", CCD_BUFFER_SIZE);
}

/**
 * @brief Get CCD state
 */
ccd_state_t ccd_get_state(void)
{
    ccd_state_t state;
    
    k_mutex_lock(&ccd_cfg.state_mutex, K_FOREVER);
    state = ccd_cfg.state;
    k_mutex_unlock(&ccd_cfg.state_mutex);
    
    return state;
}

/**
 * @brief Get pointer to pixel buffer
 */
const uint16_t* ccd_get_buffer(void)
{
    return (const uint16_t*)ccd_cfg.pixel_buffer;
}

/**
 * @brief Get buffer size
 */
uint32_t ccd_get_buffer_size(void)
{
    return CCD_BUFFER_SIZE;
}

/**
 * @brief Wait for acquisition complete
 */
int ccd_wait_for_data(uint32_t timeout_ms)
{
    int ret;
    k_timeout_t timeout = K_MSEC(timeout_ms);
    
    ret = k_sem_take(&ccd_cfg.data_ready_sem, timeout);
    if (ret != 0) {
        LOG_WRN("Timeout waiting for CCD data");
        return -ETIMEDOUT;
    }
    
    return 0;
}
