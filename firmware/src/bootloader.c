#include "board.h"
#include "bootloader.h"

/* AT32F402/405 RM, boot memory 0x1fffa400..0x1ffff3ff.
 * Reset-first entry follows Artery AN0008 method 2. */
#define ROM_BASE 0x1fffa400u
#define ROM_END  0x1ffff400u
#define BOOT_MAGIC 0x49524947u

static volatile uint32_t boot_cookie[2] __attribute__((section(".noinit")));
volatile bool bootloader_requested;
void __real_SystemInit(void);

/* Do not use the application's stack after loading the ROM stack pointer. */
__attribute__((naked, noreturn))
static void enter_rom(uint32_t stack __attribute__((unused)),
                      uint32_t entry __attribute__((unused)))
{
    __asm volatile (
        "msr msp, r0\n"
        "movs r2, #0\n"
        "msr control, r2\n"
        "msr basepri, r2\n"
        "msr faultmask, r2\n"
        "dsb\n"
        "isb\n"
        "cpsie i\n"
        "bx r1\n"
    );
}

/* Linker wraps the official startup's SystemInit call. The marker is outside
 * .bss, so the official startup's zero-initialization preserves it. */
void __wrap_SystemInit(void)
{
    bool requested = boot_cookie[0] == BOOT_MAGIC &&
                     boot_cookie[1] == ~BOOT_MAGIC &&
                     crm_flag_get(CRM_SW_RESET_FLAG) == SET;
    boot_cookie[0] = 0;
    boot_cookie[1] = 0;
    __DSB();
    if (requested) {
        uint32_t stack = *(volatile uint32_t *)ROM_BASE;
        uint32_t entry = *(volatile uint32_t *)(ROM_BASE + 4);
        if (stack > SRAM_BASE && stack <= SRAM_BASE + 102u * 1024u &&
            (stack & 3u) == 0 && (entry & 1u) != 0 &&
            entry >= ROM_BASE && entry < ROM_END) {
            __disable_irq();
            SysTick->CTRL = 0;
            SysTick->LOAD = 0;
            SysTick->VAL = 0;
            for (unsigned i = 0; i < 8; i++) {
                NVIC->ICER[i] = 0xffffffffu;
                NVIC->ICPR[i] = 0xffffffffu;
            }
            SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk | SCB_ICSR_PENDSVCLR_Msk;
            SCB->VTOR = ROM_BASE;
            __DSB();
            __ISB();
            enter_rom(stack, entry);
        }
    }
    __real_SystemInit();
}

void bootloader_reboot(void)
{
    crm_flag_clear(CRM_ALL_RESET_FLAG);
    boot_cookie[0] = BOOT_MAGIC;
    boot_cookie[1] = ~BOOT_MAGIC;
    __DSB();
    NVIC_SystemReset();
    while (1) {}
}
