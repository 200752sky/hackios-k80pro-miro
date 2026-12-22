/** @file
  GENI (QUP) UART SerialPortLib for Qualcomm SM8750.

  Offsets taken from Linux:
    include/linux/soc/qcom/geni-se.h
    drivers/tty/serial/qcom_geni_serial.c

  Clocking: the SE clock is NOT programmed here. ABL uses this same UART for
  its console and normally leaves the clock running, so a plain protocol
  re-init plus FIFO writes is enough. If nothing appears on the wire, the SE
  clock or the TLMM pin mux still needs enabling.
**/

#include <Base.h>
#include <Library/IoLib.h>
#include <Library/PcdLib.h>
#include <Library/BaseLib.h>
#include <Library/SerialPortLib.h>

/* ---- GENI SE registers (geni-se.h) ---- */
#define GENI_FORCE_DEFAULT_REG        0x020
#define GENI_OUTPUT_CTRL              0x024
#define SE_GENI_STATUS                0x040
#define GENI_SER_M_CLK_CFG            0x048
#define GENI_SER_S_CLK_CFG            0x04C
#define SE_GENI_DMA_MODE_EN           0x258
#define SE_GENI_M_CMD0                0x600
#define SE_GENI_M_IRQ_EN              0x614
#define SE_GENI_M_IRQ_CLEAR           0x618
#define SE_GENI_TX_FIFO               0x700
#define SE_GENI_RX_FIFO               0x780
#define SE_GENI_TX_FIFO_STATUS        0x800
#define SE_GENI_TX_WATERMARK_REG      0x80C

/* ---- UART-specific (qcom_geni_serial.c) ---- */
#define SE_UART_LOOPBACK_CFG          0x22C
#define SE_UART_TX_TRANS_CFG          0x25C
#define SE_UART_TX_WORD_LEN           0x268
#define SE_UART_TX_STOP_BIT_LEN       0x26C
#define SE_UART_TX_TRANS_LEN          0x270
#define SE_UART_RX_TRANS_CFG          0x280
#define SE_UART_MANUAL_RFR            0x2AC

#define UART_START_TX                 0x1
#define UART_PARAM_RFR_OPEN           BIT7

#define TX_FIFO_FULL                  BIT27
#define TX_FIFO_WC_SHIFT              16
#define TX_FIFO_WC_MASK               (0xFFFu << TX_FIFO_WC_SHIFT)

STATIC UINTN  mBase;

STATIC
UINT32
RegRead (
  IN UINTN  Offset
  )
{
  return MmioRead32 (mBase + Offset);
}

STATIC
VOID
RegWrite (
  IN UINTN   Offset,
  IN UINT32  Value
  )
{
  MmioWrite32 (mBase + Offset, Value);
}

STATIC
VOID
TxByte (
  IN UINT8  Byte
  )
{
  UINTN  Spin;

  /* Wait for room in the TX FIFO. */
  for (Spin = 0; Spin < 1000000; Spin++) {
    if ((RegRead (SE_GENI_TX_FIFO_STATUS) & TX_FIFO_FULL) == 0) {
      break;
    }
  }

  RegWrite (SE_GENI_TX_FIFO, Byte);

  /* Arm a one-byte transfer so the SE drains the FIFO. */
  RegWrite (SE_UART_TX_TRANS_LEN, 1);
  RegWrite (SE_GENI_M_CMD0, UART_START_TX);
}

/**
  Initialize the serial device hardware.
**/
UINTN
EFIAPI
SerialPortInitialize (
  VOID
  )
{
  mBase = (UINTN)FixedPcdGet64 (PcdSerialRegisterBase);
  if (mBase == 0) {
    return RETURN_DEVICE_ERROR;
  }

  /* Reset the GENI block. */
  RegWrite (GENI_FORCE_DEFAULT_REG, 0x1);
  {
    volatile UINTN  D;
    for (D = 0; D < 100000; D++) {
      __asm__ __volatile__ ("nop");
    }
  }
  RegWrite (GENI_FORCE_DEFAULT_REG, 0x0);

  /* Byte-oriented (not DMA) transfers. */
  RegWrite (SE_GENI_DMA_MODE_EN, 0x0);
  RegWrite (SE_GENI_M_IRQ_EN, 0x0);
  RegWrite (SE_GENI_M_IRQ_CLEAR, 0xFFFFFFFF);

  /* 8N1, no flow control, no loopback. */
  RegWrite (SE_UART_LOOPBACK_CFG, 0x0);
  RegWrite (SE_UART_TX_TRANS_CFG, 0x0);
  RegWrite (SE_UART_TX_WORD_LEN, 8);
  RegWrite (SE_UART_TX_STOP_BIT_LEN, 1);
  RegWrite (SE_UART_RX_TRANS_CFG, 0x0);

  /* RFR (ready-for-receive) always open. */
  RegWrite (SE_UART_MANUAL_RFR, UART_PARAM_RFR_OPEN);

  /* No watermark interrupts; polled mode. */
  RegWrite (SE_GENI_TX_WATERMARK_REG, 0x0);
  RegWrite (GENI_OUTPUT_CTRL, 0x0);

  return RETURN_SUCCESS;
}

/**
  Write data to the serial device.
**/
UINTN
EFIAPI
SerialPortWrite (
  IN UINT8  *Buffer,
  IN UINTN  NumberOfBytes
  )
{
  UINTN  Index;

  if (mBase == 0 || Buffer == NULL) {
    return 0;
  }
  for (Index = 0; Index < NumberOfBytes; Index++) {
    TxByte (Buffer[Index]);
  }
  return NumberOfBytes;
}

/**
  Read data from the serial device.
**/
UINTN
EFIAPI
SerialPortRead (
  OUT UINT8  *Buffer,
  IN  UINTN  NumberOfBytes
  )
{
  UINTN  Index;

  if (mBase == 0 || Buffer == NULL) {
    return 0;
  }
  for (Index = 0; Index < NumberOfBytes; Index++) {
    Buffer[Index] = (UINT8)RegRead (SE_GENI_RX_FIFO);
  }
  return NumberOfBytes;
}

/**
  Poll the serial device for input.
**/
BOOLEAN
EFIAPI
SerialPortPoll (
  VOID
  )
{
  if (mBase == 0) {
    return FALSE;
  }
  return (RegRead (SE_GENI_STATUS) & BIT0) != 0;
}

UINTN
EFIAPI
SerialPortSetControl (
  IN UINT32  Control
  )
{
  return RETURN_UNSUPPORTED;
}

UINTN
EFIAPI
SerialPortGetControl (
  OUT UINT32  *Control
  )
{
  if (Control != NULL) {
    *Control = 0;
  }
  return RETURN_SUCCESS;
}

UINTN
EFIAPI
SerialPortSetAttributes (
  IN OUT UINT64              *BaudRate,
  IN OUT UINT32              *ReceiveFifoDepth,
  IN OUT UINT32              *Timeout,
  IN OUT EFI_PARITY_TYPE     *Parity,
  IN OUT UINT8               *DataBits,
  IN OUT EFI_STOP_BITS_TYPE  *StopBits
  )
{
  return RETURN_UNSUPPORTED;
}
