/*
 * Стартовый код GD32E103 (Cortex-M4F) для GCC.
 * Векторная таблица + копирование .data, обнуление .bss, вызов SystemInit/main.
 */
    .syntax unified
    .cpu cortex-m4
    .fpu fpv4-sp-d16
    .thumb

    .global g_pfnVectors
    .global Reset_Handler

    .section .isr_vector, "a", %progbits
    .type g_pfnVectors, %object
g_pfnVectors:
    .word _estack
    .word Reset_Handler
    .word NMI_Handler
    .word HardFault_Handler
    .word MemManage_Handler
    .word BusFault_Handler
    .word UsageFault_Handler
    .word 0
    .word 0
    .word 0
    .word 0
    .word SVC_Handler
    .word DebugMon_Handler
    .word 0
    .word PendSV_Handler
    .word SysTick_Handler

    /* Внешние прерывания 0..67 */
    .word WWDGT_IRQHandler                 /* 0 */
    .word LVD_IRQHandler                   /* 1 */
    .word TAMPER_IRQHandler                /* 2 */
    .word RTC_IRQHandler                   /* 3 */
    .word FMC_IRQHandler                   /* 4 */
    .word RCU_CTC_IRQHandler               /* 5 */
    .word EXTI0_IRQHandler                 /* 6 */
    .word EXTI1_IRQHandler                 /* 7 */
    .word EXTI2_IRQHandler                 /* 8 */
    .word EXTI3_IRQHandler                 /* 9 */
    .word EXTI4_IRQHandler                 /* 10 */
    .word DMA0_Channel0_IRQHandler         /* 11 */
    .word DMA0_Channel1_IRQHandler         /* 12 */
    .word DMA0_Channel2_IRQHandler         /* 13 */
    .word DMA0_Channel3_IRQHandler         /* 14 */
    .word DMA0_Channel4_IRQHandler         /* 15 */
    .word DMA0_Channel5_IRQHandler         /* 16 */
    .word DMA0_Channel6_IRQHandler         /* 17 */
    .word ADC0_1_IRQHandler                /* 18 */
    .word 0                                /* 19 */
    .word 0                                /* 20 */
    .word 0                                /* 21 */
    .word 0                                /* 22 */
    .word EXTI5_9_IRQHandler               /* 23 */
    .word TIMER0_BRK_TIMER8_IRQHandler     /* 24 */
    .word TIMER0_UP_TIMER9_IRQHandler      /* 25 */
    .word TIMER0_TRG_CMT_TIMER10_IRQHandler/* 26 */
    .word TIMER0_Channel_IRQHandler        /* 27 */
    .word TIMER1_IRQHandler                /* 28 */
    .word TIMER2_IRQHandler                /* 29 */
    .word TIMER3_IRQHandler                /* 30 */
    .word I2C0_EV_IRQHandler               /* 31 */
    .word I2C0_ER_IRQHandler               /* 32 */
    .word I2C1_EV_IRQHandler               /* 33 */
    .word I2C1_ER_IRQHandler               /* 34 */
    .word SPI0_IRQHandler                  /* 35 */
    .word SPI1_IRQHandler                  /* 36 */
    .word USART0_IRQHandler                /* 37 */
    .word USART1_IRQHandler                /* 38 */
    .word USART2_IRQHandler                /* 39 */
    .word EXTI10_15_IRQHandler             /* 40 */
    .word RTC_ALARM_IRQHandler             /* 41 */
    .word USBFS_WKUP_IRQHandler            /* 42 */
    .word TIMER7_BRK_TIMER11_IRQHandler    /* 43 */
    .word TIMER7_UP_TIMER12_IRQHandler     /* 44 */
    .word TIMER7_TRG_CMT_TIMER13_IRQHandler/* 45 */
    .word TIMER7_Channel_IRQHandler        /* 46 */
    .word 0                                /* 47 */
    .word EXMC_IRQHandler                  /* 48 */
    .word 0                                /* 49 */
    .word TIMER4_IRQHandler                /* 50 */
    .word SPI2_IRQHandler                  /* 51 */
    .word UART3_IRQHandler                 /* 52 */
    .word UART4_IRQHandler                 /* 53 */
    .word TIMER5_IRQHandler                /* 54 */
    .word TIMER6_IRQHandler                /* 55 */
    .word DMA1_Channel0_IRQHandler         /* 56 */
    .word DMA1_Channel1_IRQHandler         /* 57 */
    .word DMA1_Channel2_IRQHandler         /* 58 */
    .word DMA1_Channel3_IRQHandler         /* 59 */
    .word DMA1_Channel4_IRQHandler         /* 60 */
    .word 0                                /* 61 */
    .word 0                                /* 62 */
    .word 0                                /* 63 */
    .word 0                                /* 64 */
    .word 0                                /* 65 */
    .word 0                                /* 66 */
    .word USBFS_IRQHandler                 /* 67 */
    .size g_pfnVectors, .-g_pfnVectors

    .text
    .type Reset_Handler, %function
    .thumb_func
Reset_Handler:
    ldr     r0, =_sdata
    ldr     r1, =_edata
    ldr     r2, =_sidata
1:
    cmp     r0, r1
    bcs     2f
    ldr     r3, [r2], #4
    str     r3, [r0], #4
    b       1b
2:
    ldr     r0, =_sbss
    ldr     r1, =_ebss
    movs    r3, #0
3:
    cmp     r0, r1
    bcs     4f
    str     r3, [r0], #4
    b       3b
4:
    bl      SystemInit
    bl      main
5:
    b       5b
    .size Reset_Handler, .-Reset_Handler

    .section .text.Default_Handler, "ax", %progbits
    .type Default_Handler, %function
    .thumb_func
Default_Handler:
    b       Default_Handler
    .size Default_Handler, .-Default_Handler

    .weak NMI_Handler
    .thumb_set NMI_Handler, Default_Handler
    .weak HardFault_Handler
    .thumb_set HardFault_Handler, Default_Handler
    .weak MemManage_Handler
    .thumb_set MemManage_Handler, Default_Handler
    .weak BusFault_Handler
    .thumb_set BusFault_Handler, Default_Handler
    .weak UsageFault_Handler
    .thumb_set UsageFault_Handler, Default_Handler
    .weak SVC_Handler
    .thumb_set SVC_Handler, Default_Handler
    .weak DebugMon_Handler
    .thumb_set DebugMon_Handler, Default_Handler
    .weak PendSV_Handler
    .thumb_set PendSV_Handler, Default_Handler
    .weak SysTick_Handler
    .thumb_set SysTick_Handler, Default_Handler

    .weak WWDGT_IRQHandler
    .thumb_set WWDGT_IRQHandler, Default_Handler
    .weak LVD_IRQHandler
    .thumb_set LVD_IRQHandler, Default_Handler
    .weak TAMPER_IRQHandler
    .thumb_set TAMPER_IRQHandler, Default_Handler
    .weak RTC_IRQHandler
    .thumb_set RTC_IRQHandler, Default_Handler
    .weak FMC_IRQHandler
    .thumb_set FMC_IRQHandler, Default_Handler
    .weak RCU_CTC_IRQHandler
    .thumb_set RCU_CTC_IRQHandler, Default_Handler
    .weak EXTI0_IRQHandler
    .thumb_set EXTI0_IRQHandler, Default_Handler
    .weak EXTI1_IRQHandler
    .thumb_set EXTI1_IRQHandler, Default_Handler
    .weak EXTI2_IRQHandler
    .thumb_set EXTI2_IRQHandler, Default_Handler
    .weak EXTI3_IRQHandler
    .thumb_set EXTI3_IRQHandler, Default_Handler
    .weak EXTI4_IRQHandler
    .thumb_set EXTI4_IRQHandler, Default_Handler
    .weak DMA0_Channel0_IRQHandler
    .thumb_set DMA0_Channel0_IRQHandler, Default_Handler
    .weak DMA0_Channel1_IRQHandler
    .thumb_set DMA0_Channel1_IRQHandler, Default_Handler
    .weak DMA0_Channel2_IRQHandler
    .thumb_set DMA0_Channel2_IRQHandler, Default_Handler
    .weak DMA0_Channel3_IRQHandler
    .thumb_set DMA0_Channel3_IRQHandler, Default_Handler
    .weak DMA0_Channel4_IRQHandler
    .thumb_set DMA0_Channel4_IRQHandler, Default_Handler
    .weak DMA0_Channel5_IRQHandler
    .thumb_set DMA0_Channel5_IRQHandler, Default_Handler
    .weak DMA0_Channel6_IRQHandler
    .thumb_set DMA0_Channel6_IRQHandler, Default_Handler
    .weak ADC0_1_IRQHandler
    .thumb_set ADC0_1_IRQHandler, Default_Handler
    .weak EXTI5_9_IRQHandler
    .thumb_set EXTI5_9_IRQHandler, Default_Handler
    .weak TIMER0_BRK_TIMER8_IRQHandler
    .thumb_set TIMER0_BRK_TIMER8_IRQHandler, Default_Handler
    .weak TIMER0_UP_TIMER9_IRQHandler
    .thumb_set TIMER0_UP_TIMER9_IRQHandler, Default_Handler
    .weak TIMER0_TRG_CMT_TIMER10_IRQHandler
    .thumb_set TIMER0_TRG_CMT_TIMER10_IRQHandler, Default_Handler
    .weak TIMER0_Channel_IRQHandler
    .thumb_set TIMER0_Channel_IRQHandler, Default_Handler
    .weak TIMER1_IRQHandler
    .thumb_set TIMER1_IRQHandler, Default_Handler
    .weak TIMER2_IRQHandler
    .thumb_set TIMER2_IRQHandler, Default_Handler
    .weak TIMER3_IRQHandler
    .thumb_set TIMER3_IRQHandler, Default_Handler
    .weak I2C0_EV_IRQHandler
    .thumb_set I2C0_EV_IRQHandler, Default_Handler
    .weak I2C0_ER_IRQHandler
    .thumb_set I2C0_ER_IRQHandler, Default_Handler
    .weak I2C1_EV_IRQHandler
    .thumb_set I2C1_EV_IRQHandler, Default_Handler
    .weak I2C1_ER_IRQHandler
    .thumb_set I2C1_ER_IRQHandler, Default_Handler
    .weak SPI0_IRQHandler
    .thumb_set SPI0_IRQHandler, Default_Handler
    .weak SPI1_IRQHandler
    .thumb_set SPI1_IRQHandler, Default_Handler
    .weak USART0_IRQHandler
    .thumb_set USART0_IRQHandler, Default_Handler
    .weak USART1_IRQHandler
    .thumb_set USART1_IRQHandler, Default_Handler
    .weak USART2_IRQHandler
    .thumb_set USART2_IRQHandler, Default_Handler
    .weak EXTI10_15_IRQHandler
    .thumb_set EXTI10_15_IRQHandler, Default_Handler
    .weak RTC_ALARM_IRQHandler
    .thumb_set RTC_ALARM_IRQHandler, Default_Handler
    .weak USBFS_WKUP_IRQHandler
    .thumb_set USBFS_WKUP_IRQHandler, Default_Handler
    .weak TIMER7_BRK_TIMER11_IRQHandler
    .thumb_set TIMER7_BRK_TIMER11_IRQHandler, Default_Handler
    .weak TIMER7_UP_TIMER12_IRQHandler
    .thumb_set TIMER7_UP_TIMER12_IRQHandler, Default_Handler
    .weak TIMER7_TRG_CMT_TIMER13_IRQHandler
    .thumb_set TIMER7_TRG_CMT_TIMER13_IRQHandler, Default_Handler
    .weak TIMER7_Channel_IRQHandler
    .thumb_set TIMER7_Channel_IRQHandler, Default_Handler
    .weak EXMC_IRQHandler
    .thumb_set EXMC_IRQHandler, Default_Handler
    .weak TIMER4_IRQHandler
    .thumb_set TIMER4_IRQHandler, Default_Handler
    .weak SPI2_IRQHandler
    .thumb_set SPI2_IRQHandler, Default_Handler
    .weak UART3_IRQHandler
    .thumb_set UART3_IRQHandler, Default_Handler
    .weak UART4_IRQHandler
    .thumb_set UART4_IRQHandler, Default_Handler
    .weak TIMER5_IRQHandler
    .thumb_set TIMER5_IRQHandler, Default_Handler
    .weak TIMER6_IRQHandler
    .thumb_set TIMER6_IRQHandler, Default_Handler
    .weak DMA1_Channel0_IRQHandler
    .thumb_set DMA1_Channel0_IRQHandler, Default_Handler
    .weak DMA1_Channel1_IRQHandler
    .thumb_set DMA1_Channel1_IRQHandler, Default_Handler
    .weak DMA1_Channel2_IRQHandler
    .thumb_set DMA1_Channel2_IRQHandler, Default_Handler
    .weak DMA1_Channel3_IRQHandler
    .thumb_set DMA1_Channel3_IRQHandler, Default_Handler
    .weak DMA1_Channel4_IRQHandler
    .thumb_set DMA1_Channel4_IRQHandler, Default_Handler
    .weak USBFS_IRQHandler
    .thumb_set USBFS_IRQHandler, Default_Handler