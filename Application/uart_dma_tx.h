#ifndef UART_DMA_TX_H
#define UART_DMA_TX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct
{
  uint32_t bytes;
  uint32_t errors;
  uint32_t records_at_risk;
} UartDmaTxStats;

/* One task owns the transport. The transmit buffer stays valid until idle. */
bool uart_dma_tx_init(void);
bool uart_dma_tx_idle(void);
void uart_dma_tx_start(const void *buffer, size_t length, unsigned records);
UartDmaTxStats uart_dma_tx_stats(void);

#endif
