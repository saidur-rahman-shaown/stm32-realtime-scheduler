# Hardware setup

Use a NUCLEO-F446RE with STM32F446RET6 and the onboard USB ST-LINK connector. The probe provides SWD and the virtual COM port. Use the local probe serial and port. USART2 uses 115200 baud, eight data bits, no parity and one stop bit.

The verified clock uses the 8 MHz ST-LINK MCO through HSE bypass and PLL M/N/P 4/180/2, yielding nominal 180 MHz. AHB divides by one, APB1 by four, and APB2 by two. TIM2 uses a nominal 90 MHz timer clock, PSC 89 and ARR 0xffffffff for a free-running 1 MHz count. CC1 operates at priority 5. TIM5 supplies the HAL tick at priority 4. TIM3 and TIM4 stay stopped at boot. FreeRTOS V10.3.1 enables preemption, disables time slicing and uses SysTick/PendSV at priority 15. DWT counts core cycles for calibration and grant accounting.

Connect analyzer ground to board ground and attach the 3.3 V signals.

| Channel | Pin | Trace |
| --- | --- | --- |
| CH1 | PA5 | Task 1 |
| CH2 | PC7 | Arrival |
| CH3 | PA6 | Task 2 |
| CH4 | PA9 | Server |
| CH5 | PA7 | Task 3 |
| CH6 | PA8 | Scheduler |
| CH7 | PB6 | Aperiodic |
| CH8 | PB10 | Deadline |

In server mode CH4 follows server selection and CH7 marks computational chunks. CH7 can go low inside a CH4 segment. In background mode CH7 marks scheduled aperiodic execution. Arm the external analyzer before reset and keep the debugger detached for timing acquisition. The report waveform is illustrative because its source capture was unavailable.
