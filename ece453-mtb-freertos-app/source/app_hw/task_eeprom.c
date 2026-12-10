/**
 * @file task_eeprom.c
 * @brief Hardware management task and CLI handlers for the AT24C256C EEPROM.
 */
#include "task_eeprom.h"
#include "eeprom.h"
#include "task_console.h"
#include "FreeRTOS_CLI.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define EEPROM_TASK_STACK_SIZE (512u)
#define EEPROM_TASK_PRIORITY   (configMAX_PRIORITIES - 6)
#define EEPROM_REQ_QUEUE_LEN   (4u)
#define EEPROM_RESP_TIMEOUT_MS (500u)

QueueHandle_t q_eeprom_req;
QueueHandle_t q_eeprom_rsp;

/* Forward declarations for the CLI definitions below */
static BaseType_t cli_handler_eeprom_read(
    char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t cli_handler_eeprom_write(
    char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);

static BaseType_t cli_handler_eeprom_rc(
    char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);

static const CLI_Command_Definition_t xEepromRc =
{
    "eeprom_rc",
    "\r\neeprom_rc\r\n"
    "  Show the card count stored in the EEPROM and the address it came from.\r\n",
    cli_handler_eeprom_rc,
    0
};

static const CLI_Command_Definition_t xEepromRead =
{
    "eeprom_read",
    "\r\neeprom_read <4-digit hex addr>\r\n"
    "  Read one byte from the I2C EEPROM.\r\n",
    cli_handler_eeprom_read,
    1
};

static const CLI_Command_Definition_t xEepromWrite =
{
    "eeprom_write",
    "\r\neeprom_write <4-digit hex addr> <2-digit hex value>\r\n"
    "  Write one byte to the I2C EEPROM.\r\n",
    cli_handler_eeprom_write,
    2
};

/**
 * @brief Parse CLI parameter number param_idx as exactly num_digits hex
 *        digits.
 * @return true and *out set on success; false if missing/wrong length/not hex.
 */
static bool parse_hex_param(const char *pcCommandString, UBaseType_t param_idx,
                            size_t num_digits, uint32_t *out)
{
    BaseType_t len = 0;
    char buf[9];
    char *end;

    const char *p = FreeRTOS_CLIGetParameter(pcCommandString, param_idx, &len);
    if (p == NULL || (size_t)len != num_digits || num_digits >= sizeof(buf))
    {
        return false;
    }

    memcpy(buf, p, num_digits);
    buf[num_digits] = '\0';

    /* strtoul accepts "+", "-", and "0x"; require plain hex digits only */
    for (size_t i = 0; i < num_digits; i++)
    {
        char c = buf[i];
        bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
                  (c >= 'A' && c <= 'F');
        if (!ok)
        {
            return false;
        }
    }

    *out = (uint32_t)strtoul(buf, &end, 16);
    return (*end == '\0');
}

/**
 * @brief Send a request to task_eeprom and wait for its response.
 * @return true if a response arrived before the timeout (check packet->success
 *         for the I2C result).
 */
static bool eeprom_transact(eeprom_packet_t *packet)
{
    /* Discard any stale response from a previously timed-out request */
    xQueueReset(q_eeprom_rsp);

    if (xQueueSendToBack(q_eeprom_req, packet, pdMS_TO_TICKS(100)) != pdTRUE)
    {
        return false;
    }

    return (xQueueReceive(q_eeprom_rsp, packet,
                          pdMS_TO_TICKS(EEPROM_RESP_TIMEOUT_MS)) == pdTRUE);
}

static BaseType_t cli_handler_eeprom_read(
    char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    uint32_t addr;

    configASSERT(pcWriteBuffer);
    memset(pcWriteBuffer, 0, xWriteBufferLen);

    if (!parse_hex_param(pcCommandString, 1, 4, &addr) ||
        addr >= EEPROM_SIZE_BYTES)
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 "\r\n\tInvalid address (use 4 hex digits, 0000-7FFF)\r\n");
        return pdFALSE;
    }

    eeprom_packet_t packet = {
        .operation = EEPROM_OP_READ,
        .address   = (uint16_t)addr,
    };

    if (!eeprom_transact(&packet) || !packet.success)
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 "\r\n\tEEPROM read failed\r\n");
        return pdFALSE;
    }

    snprintf(pcWriteBuffer, xWriteBufferLen,
             "\r\n\t[0x%04lX] = 0x%02X\r\n", (unsigned long)addr, packet.value);
    return pdFALSE;
}

static BaseType_t cli_handler_eeprom_write(
    char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    uint32_t addr;
    uint32_t value;

    configASSERT(pcWriteBuffer);
    memset(pcWriteBuffer, 0, xWriteBufferLen);

    if (!parse_hex_param(pcCommandString, 1, 4, &addr) ||
        addr >= EEPROM_SIZE_BYTES)
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 "\r\n\tInvalid address (use 4 hex digits, 0000-7FFF)\r\n");
        return pdFALSE;
    }

    if (!parse_hex_param(pcCommandString, 2, 2, &value))
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 "\r\n\tInvalid value (use 2 hex digits)\r\n");
        return pdFALSE;
    }

    eeprom_packet_t packet = {
        .operation = EEPROM_OP_WRITE,
        .address   = (uint16_t)addr,
        .value     = (uint8_t)value,
    };

    if (!eeprom_transact(&packet) || !packet.success)
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 "\r\n\tEEPROM write failed\r\n");
        return pdFALSE;
    }

    snprintf(pcWriteBuffer, xWriteBufferLen,
             "\r\n\t[0x%04lX] <- 0x%02X\r\n", (unsigned long)addr, packet.value);
    return pdFALSE;
}

cy_rslt_t eeprom_store_card_count(int16_t count)
{
    uint8_t b[2] = {(uint8_t)((uint16_t)count & 0xFFu), (uint8_t)((uint16_t)count >> 8)};
    return eeprom_write(EEPROM_ADDR_CARD_COUNT, b, sizeof(b));
}

/* Reads through the driver directly (it takes Semaphore_I2C itself); the
 * one-byte request packets used above can't carry a 2-byte value. */
static BaseType_t cli_handler_eeprom_rc(
    char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    uint8_t b[2];

    (void)pcCommandString;
    configASSERT(pcWriteBuffer);
    memset(pcWriteBuffer, 0, xWriteBufferLen);

    if (eeprom_read(EEPROM_ADDR_CARD_COUNT, b, sizeof(b)) != CY_RSLT_SUCCESS)
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 "\r\n\tEEPROM read failed at address 0x%04X\r\n",
                 (unsigned)EEPROM_ADDR_CARD_COUNT);
        return pdFALSE;
    }

    snprintf(pcWriteBuffer, xWriteBufferLen,
             "\r\n\tcard count = %d (read from EEPROM address 0x%04X)\r\n",
             (int)(int16_t)(uint16_t)(b[0] | (b[1] << 8)), (unsigned)EEPROM_ADDR_CARD_COUNT);
    return pdFALSE;
}

/******************************************************************************/
/* Hardware Management Task                                                   */
/******************************************************************************/

/**
 * @brief Hardware management task: services requests from q_eeprom_req,
 *        talks to the EEPROM via the driver, and replies on q_eeprom_rsp.
 */
static void task_eeprom(void *param)
{
    (void)param;
    eeprom_packet_t packet;

    for (;;)
    {
        xQueueReceive(q_eeprom_req, &packet, portMAX_DELAY);

        if (packet.operation == EEPROM_OP_READ)
        {
            packet.success =
                (eeprom_read(packet.address, &packet.value, 1) == CY_RSLT_SUCCESS);
        }
        else
        {
            packet.success =
                (eeprom_write(packet.address, &packet.value, 1) == CY_RSLT_SUCCESS);
        }

        if (!packet.success)
        {
            task_print_info("[EEPROM] I2C transfer failed at 0x%04X\r\n",
                            packet.address);
        }

        xQueueSend(q_eeprom_rsp, &packet, portMAX_DELAY);
    }
}

/******************************************************************************/
/* Public Function Definitions                                                */
/******************************************************************************/

void task_eeprom_init(void)
{
    q_eeprom_req = xQueueCreate(EEPROM_REQ_QUEUE_LEN, sizeof(eeprom_packet_t));
    q_eeprom_rsp = xQueueCreate(1, sizeof(eeprom_packet_t));
    CY_ASSERT(q_eeprom_req != NULL && q_eeprom_rsp != NULL);

    FreeRTOS_CLIRegisterCommand(&xEepromRead);
    FreeRTOS_CLIRegisterCommand(&xEepromWrite);
    FreeRTOS_CLIRegisterCommand(&xEepromRc);

    xTaskCreate(task_eeprom, "Task_EEPROM", EEPROM_TASK_STACK_SIZE,
                NULL, EEPROM_TASK_PRIORITY, NULL);
}


