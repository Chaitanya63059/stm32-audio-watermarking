#include <stdint.h>

/*
 * Minimal SystemInit for this bare STM32F407 project.
 * The startup file calls SystemInit before main(). Enabling CP10/CP11 lets
 * the hard-float build execute the watermark embedder's floating-point code.
 */
void SystemInit(void) {
    volatile uint32_t *cpacr = (volatile uint32_t *)0xE000ED88UL;
    *cpacr |= (0xFUL << 20);

#if defined(__GNUC__) && (defined(__arm__) || defined(__thumb__))
    __asm volatile ("dsb" ::: "memory");
    __asm volatile ("isb" ::: "memory");
#endif
}
