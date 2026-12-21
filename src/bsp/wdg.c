#include "wdg.h"
#include "stm32f1xx_hal.h"

#if WDG_ENABLE
static IWDG_HandleTypeDef s_iwdg;
#endif

void wdg_init(void)
{
#if WDG_ENABLE
    /* LSI 约 40kHz，预分频 64 → 625Hz；重装值 = 2s × 625 = 1250 */
    s_iwdg.Instance = IWDG;
    s_iwdg.Init.Prescaler = IWDG_PRESCALER_64;
    s_iwdg.Init.Reload    = (uint32_t)(WDG_TIMEOUT_MS * 625UL / 1000UL);
    HAL_IWDG_Init(&s_iwdg);
#endif
}

void wdg_feed(void)
{
#if WDG_ENABLE
    HAL_IWDG_Refresh(&s_iwdg);
#endif
}
