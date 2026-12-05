#include "stm32f446xx.h"
#include "timestamp.h"

void timestamp_init(void)
{
    RCC->APB1ENR |= RCC_APB1ENR_TIM2EN;
    (void)RCC->APB1ENR;

    TIM2->CR1 = 0U;
    TIM2->PSC = 15U;               /* 16 MHz / 16 = 1 MHz, so 1 tick = 1 us */
    TIM2->ARR = 0xFFFFFFFFU;       /* TIM2 is a 32-bit timer on the F446    */
    TIM2->EGR = TIM_EGR_UG;        /* load the prescaler now                */
    TIM2->CNT = 0U;
    TIM2->CR1 = TIM_CR1_CEN;
}

uint32_t timestamp_us(void)
{
    return TIM2->CNT;
}