#include "uart_dma_tx.h"

#include "timebase.h"
#include "usart.h"

enum { TRANSFER_TIMEOUT_US = 50000 };
static const uint32_t error_flags = DMA_HISR_TEIF6 | DMA_HISR_DMEIF6 | DMA_HISR_FEIF6;
static const uint32_t clear_flags = DMA_HIFCR_CTCIF6 | DMA_HIFCR_CHTIF6 |
                                    DMA_HIFCR_CTEIF6 | DMA_HIFCR_CDMEIF6 | DMA_HIFCR_CFEIF6;
static UartDmaTxStats stats;
static size_t tx_length;
static uint32_t deadline_us;
static unsigned in_flight_records;

bool uart_dma_tx_init(void)
{
  /* RM0390 table 28: USART2_TX uses DMA1 Stream 6, Channel 4. */
  __HAL_RCC_DMA1_CLK_ENABLE();
  if ((DMA1_Stream6->CR & DMA_SxCR_EN) != 0U)
  {
    return false;
  }
  DMA1->HIFCR = clear_flags;
  DMA1_Stream6->CR = (4U << DMA_SxCR_CHSEL_Pos) | DMA_SxCR_MINC | DMA_SxCR_DIR_0;
  DMA1_Stream6->FCR = 0U;
  DMA1_Stream6->PAR = (uint32_t)(uintptr_t)&USART2->DR;
  return true;
}

bool uart_dma_tx_idle(void)
{
  if (tx_length != 0U)
  {
    const uint32_t status = DMA1->HISR;
    if ((status & error_flags) == 0U && (status & DMA_HISR_TCIF6) != 0U &&
        (USART2->SR & USART_SR_TC) != 0U)
    {
      stats.bytes += (uint32_t)tx_length;
    }
    else if ((status & error_flags) != 0U || time_reached_us(time_now_us(), deadline_us))
    {
      ++stats.errors;
      stats.records_at_risk += in_flight_records;
      DMA1_Stream6->CR &= ~DMA_SxCR_EN;
    }
    else
    {
      return false;
    }
    USART2->CR3 &= ~USART_CR3_DMAT;
    tx_length = 0U;
  }
  return (DMA1_Stream6->CR & DMA_SxCR_EN) == 0U;
}

void uart_dma_tx_start(const void *buffer, size_t length, unsigned records)
{
  tx_length = length;
  in_flight_records = records;
  deadline_us = time_now_us() + TRANSFER_TIMEOUT_US;
  DMA1->HIFCR = clear_flags;
  DMA1_Stream6->M0AR = (uint32_t)(uintptr_t)buffer;
  DMA1_Stream6->NDTR = (uint32_t)length;
  __HAL_UART_CLEAR_FLAG(&huart2, UART_FLAG_TC);
  __DMB();
  DMA1_Stream6->CR |= DMA_SxCR_EN;
  USART2->CR3 |= USART_CR3_DMAT;
}

UartDmaTxStats uart_dma_tx_stats(void)
{
  return stats;
}
