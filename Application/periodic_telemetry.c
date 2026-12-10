#include "periodic_telemetry.h"

#include "metrics.h"
#include "periodic_release.h"
#include "timebase.h"
#include "usart.h"
#include "uart_dma_tx.h"
#include "FreeRTOS.h"
#include "task.h"

enum
{
  TELEMETRY_COMPLETION = 0x10,
  TELEMETRY_DEADLINE = 0x11,
  TELEMETRY_STATS = 0x12,
  TELEMETRY_BACKGROUND_JOB = 0x13,
  TELEMETRY_MISS_BIT = 0x80,
  WORDS_PER_STATS = 10,
  MAX_PACKET_BYTES = 2 + WORDS_PER_STATS * 4 + 2 + 2, /* header, data, CRC, COBS and delimiter */
  MAX_PACKETS_PER_TRANSFER = 8,
  STATS_PERIOD_US = 1000000
};

static uint8_t tx_buffer[1 + MAX_PACKETS_PER_TRANSFER * MAX_PACKET_BYTES];
static uint32_t next_stats;
static uint32_t reported_dma_errors;

static uint16_t crc16(const uint8_t *bytes, size_t size)
{
  uint16_t crc = 0xffffU;
  for (size_t i = 0; i < size; ++i)
  {
    crc ^= (uint16_t)bytes[i] << 8;
    for (unsigned bit = 0; bit < 8U; ++bit)
    {
      const uint16_t polynomial = (crc & 0x8000U) != 0U ? 0x1021U : 0U;
      crc = (uint16_t)(crc << 1) ^ polynomial;
    }
  }
  return crc;
}

static size_t append_packet(size_t end, uint8_t kind, uint8_t task,
                            const uint32_t words[], size_t count)
{
  uint8_t raw[MAX_PACKET_BYTES - 2];
  size_t size = 0;
  raw[size++] = kind;
  raw[size++] = task;
  for (size_t i = 0; i < count; ++i)
  {
    for (unsigned shift = 0; shift < 32U; shift += 8U)
    {
      raw[size++] = (uint8_t)(words[i] >> shift);
    }
  }
  const uint16_t crc = crc16(raw, size);
  raw[size++] = (uint8_t)crc;
  raw[size++] = (uint8_t)(crc >> 8);

  /* Packets are shorter than 254 bytes, so only zeros end a COBS block. */
  size_t code_index = end++;
  uint8_t code = 1;
  for (size_t i = 0; i < size; ++i)
  {
    if (raw[i] == 0U)
    {
      tx_buffer[code_index] = code;
      code_index = end++;
      code = 1;
    }
    else
    {
      tx_buffer[end++] = raw[i];
      ++code;
    }
  }
  tx_buffer[code_index] = code;
  tx_buffer[end++] = 0U;
  return end;
}

static size_t append_job(size_t end, const JobMetrics *job)
{
  const bool background = job->task_id == TASK_APERIODIC;
  const uint32_t words[] = {
    job->job_id, job->scheduled_release_us, job->release_us,
    background ? job->queue_occupancy_at_arrival : job->deadline_us,
    job->first_start_us, job->completion_us, job->scheduled_cycles,
    job->switch_ins, job->preemptions
  };
  uint8_t kind = job->event == JOB_DEADLINE_PASSED ? TELEMETRY_DEADLINE : TELEMETRY_COMPLETION;
  if (background)
  {
    kind = TELEMETRY_BACKGROUND_JOB;
  }
  if (job->deadline_missed)
  {
    kind |= TELEMETRY_MISS_BIT;
  }
  return append_packet(end, kind, (uint8_t)(job->task_id + 1U), words,
                       sizeof words / sizeof words[0]);
}

static size_t append_stats(size_t end, uint32_t now)
{
  const PeriodicReleaseStats releases = periodic_release_stats();
  const MetricsBufferStats buffer = metrics_buffer_stats();
  const UartDmaTxStats tx = uart_dma_tx_stats();
  const uint32_t words[WORDS_PER_STATS] = {
    now, releases.stale_drops, releases.active_overruns, releases.unavailable_drops,
    releases.deadline_misses, buffer.dropped, buffer.peak_queued, tx.bytes,
    tx.errors, tx.records_at_risk
  };
  return append_packet(end, TELEMETRY_STATS, 0U, words, WORDS_PER_STATS);
}

bool periodic_telemetry_init(void)
{
  static const uint8_t marker[] = "RMS telemetry v1\r\n";
  next_stats = time_now_us();
  return uart_dma_tx_init() &&
         HAL_UART_Transmit(&huart2, marker, sizeof marker, 25U) == HAL_OK;
}

bool periodic_telemetry_poll(bool include_status)
{
  if (!uart_dma_tx_idle())
  {
    return false;
  }

  const uint32_t errors = uart_dma_tx_stats().errors;
  size_t end = errors != reported_dma_errors ? 1U : 0U;
  tx_buffer[0] = 0U;
  unsigned packets = 0;
  const uint32_t now = time_now_us();
  if (include_status && time_reached_us(now, next_stats))
  {
    end = append_stats(end, now);
    next_stats = now + STATS_PERIOD_US;
    ++packets;
  }
  unsigned events = 0;
  JobMetrics job;
  while (packets < MAX_PACKETS_PER_TRANSFER && metrics_pop(&job))
  {
    end = append_job(end, &job);
    ++packets;
    ++events;
  }
  if (packets == 0U)
  {
    return true;
  }
  uart_dma_tx_start(tx_buffer, end, events);
  reported_dma_errors = errors;
  return false;
}

void periodic_telemetry_run(void)
{
  for (;;)
  {
    (void)periodic_telemetry_poll(true);
    vTaskDelay(pdMS_TO_TICKS(1U));
  }
}
