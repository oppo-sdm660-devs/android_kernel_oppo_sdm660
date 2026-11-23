/* Copyright (C), 2008-2012, OPPO Mobile Comm Corp., Ltd */

#include <linux/gpio.h>
#include <linux/delay.h>
#include <linux/module.h>
#include <asm/unaligned.h>

#include "oppo_adapter.h"
#include "../oppo_charger.h"

static void vooc_uart_gpio_set_value(unsigned long pin, bool value)
{
	gpio_set_value(pin, value);
}

static int vooc_uart_gpio_get_value(unsigned long pin)
{
	return gpio_get_value(pin);
}

static void vooc_uart_tx_bit(struct oppo_adapter_chip *chip,
			     unsigned char tx_data)
{
	static unsigned char tx_bit = BIT_START;

	switch (tx_bit) {
	case BIT_START:
		chip->tx_byte_over = false;
		vooc_uart_gpio_set_value(chip->uart_tx_gpio, 0);
		tx_bit = BIT_0;
		break;
	case BIT_0:
	case BIT_1:
	case BIT_2:
	case BIT_3:
	case BIT_4:
	case BIT_5:
	case BIT_6:
	case BIT_7:
		if (tx_data & (1 << tx_bit)) {
			vooc_uart_gpio_set_value(chip->uart_tx_gpio, 1);
		} else {
			vooc_uart_gpio_set_value(chip->uart_tx_gpio, 0);
		}
		tx_bit++;
		break;
	case BIT_STOP:
	case BIT_IDLE:
		vooc_uart_gpio_set_value(chip->uart_tx_gpio, 1);
		tx_bit = BIT_START;
		chip->tx_byte_over = true;
		break;
	default:
		break;
	}
}

static int vooc_uart_rx_bit(struct oppo_adapter_chip *chip)
{
	static unsigned char rx_bit = BIT_IDLE, rx_val = 0;

	switch (rx_bit) {
	case BIT_IDLE:
		chip->rx_byte_over = false;
		if (!vooc_uart_gpio_get_value(chip->uart_rx_gpio)) {
			rx_bit = BIT_0;
			chip->timer_delay = 75; /*1.5 cycle*/
		} else {
			chip->timer_delay = 2; /*0.02 cycle*/
		}
		break;
	case BIT_0:
	case BIT_1:
	case BIT_2:
	case BIT_3:
	case BIT_4:
	case BIT_5:
	case BIT_6:
	case BIT_7:
		chip->timer_delay = 50; /* 1 cycle*/
		if (vooc_uart_gpio_get_value(chip->uart_rx_gpio)) {
			rx_val |= (1 << rx_bit);
		} else {
			rx_val &= ~(1 << rx_bit);
		}
		rx_bit++;
		break;
	case BIT_STOP:
		rx_bit = BIT_IDLE;
		chip->rx_byte_over = true;
		break;
	default:
		break;
	}
	return rx_val;
}

static void vooc_uart_tx_byte(struct oppo_adapter_chip *chip,
			      unsigned char tx_data)
{
	chip->timer_delay = 51;
	while (1) {
		vooc_uart_tx_bit(chip, tx_data);
		udelay(chip->timer_delay);
		if (chip->tx_byte_over) {
			chip->timer_delay = 25;
			break;
		}
	}
}

static unsigned char vooc_uart_rx_byte(struct oppo_adapter_chip *chip,
				       unsigned int cmd)
{
	unsigned char rx_val = 0;
	unsigned int count = 0;
	unsigned int max_count = 0;

	if (cmd == Read_Addr_Line_Cmd) {
		max_count = Read_Addr_Line_Cmd_Count;
	} else if (cmd == Write_Addr_Line_Cmd) {
		max_count = Write_Addr_Line_Cmd_Count;
	} else if (cmd == Erase_Addr_Line_Cmd) {
		max_count = Erase_Addr_Line_Cmd_Count;
	} else if (cmd == Read_All_Cmd) {
		max_count = Read_All_Cmd_Count;
	} else if (cmd == Erase_All_Cmd) {
		max_count = Erase_All_Cmd_Count;
	} else if (cmd == Boot_Over_Cmd) {
		max_count = Boot_Over_Cmd_Count;
	} else {
		max_count = Other_Cmd_count;
	}
	chip->rx_timeout = false;
	chip->timer_delay = 25;
	while (1) {
		rx_val = vooc_uart_rx_bit(chip);
		udelay(chip->timer_delay);
		if (chip->rx_byte_over) {
			return rx_val;
		}
		if (count > max_count) {
			chip->rx_timeout = true;
			return 0x00;
		}
		count++;
	}
}

static int vooc_uart_write_some_addr(struct oppo_adapter_chip *chip,
				     const u8 *fw_buf, size_t length)
{
	unsigned long flags;
	unsigned int write_addr = 0, i = 0, fw_count = 0;
	unsigned char rx_val = 0;

	while (1) {
		/*cmd(2 bytes) + count(1 byte) + addr(2 bytes) + data(16 bytes)*/
		/*tx: 0xF5*/
		local_irq_save(flags);
		vooc_uart_tx_byte(chip, (Write_Addr_Line_Cmd >> 8) & 0xff);
		local_irq_restore(flags);

		/*tx: 0x02*/
		local_irq_save(flags);
		vooc_uart_tx_byte(chip, Write_Addr_Line_Cmd & 0xff);
		local_irq_restore(flags);

		/*count:16 bytes*/
		local_irq_save(flags);
		vooc_uart_tx_byte(chip, 16);
		local_irq_restore(flags);

		/*addr: 2 byte*/
		if (write_addr == 0) {
			write_addr =
				(fw_buf[fw_count + 1] << 8) | fw_buf[fw_count];
		}
		local_irq_save(flags);
		vooc_uart_tx_byte(chip, (write_addr >> 8) & 0xff);
		local_irq_restore(flags);

		local_irq_save(flags);
		vooc_uart_tx_byte(chip, write_addr & 0xff);
		local_irq_restore(flags);

		if (!(write_addr % 0x20)) {
			fw_count += 2;
		}
		/*data: 16 bytes*/
		for (i = 0; i < 16; i++) {
			local_irq_save(flags);
			vooc_uart_tx_byte(chip, fw_buf[fw_count]);
			fw_count++;
			if (i == 15) {
				rx_val = vooc_uart_rx_byte(chip,
							   Write_Addr_Line_Cmd);
			}
			local_irq_restore(flags);
		}
		write_addr += 16;
		if (rx_val != UART_ACK || chip->rx_timeout) {
			chg_err(" err, write_addr:0x%x, chip->rx_timeout:%d\n",
				write_addr, chip->rx_timeout);
			return -1;
		}
		if (fw_count >= length) {
			return 0;
		}
	}
}

#define STM8S_ADAPTER_FIRST_ADDR 0x8C00
#define STM8S_ADAPTER_LAST_ADDR 0x9FEF
#define HALF_ONE_LINE 16

static bool vooc_uart_read_addr_line_and_check(struct oppo_adapter_chip *chip,
					       unsigned int addr)
{
	unsigned long flags;
	u8 fw_check_buf[2 + HALF_ONE_LINE];
	unsigned int offset = addr - STM8S_ADAPTER_FIRST_ADDR;
	const u8 *record = adapter_stm8s_firmware_data + offset / 32 * 34;
	bool valid = false;
	int i;

	/*Tx_Read_Addr_Line */
	/*tx:0xF5*/
	local_irq_save(flags);
	vooc_uart_tx_byte(chip, (Read_Addr_Line_Cmd >> 8) & 0xff);
	local_irq_restore(flags);

	/*tx:0x01*/
	local_irq_save(flags);
	vooc_uart_tx_byte(chip, Read_Addr_Line_Cmd & 0xff);
	local_irq_restore(flags);

	/*tx:0x9F*/
	local_irq_save(flags);
	vooc_uart_tx_byte(chip, (addr >> 8) & 0xff);
	local_irq_restore(flags);

	/*tx:0xF0*/
	local_irq_save(flags);
	vooc_uart_tx_byte(chip, addr & 0xff);

	/*addr(2 bytes) + data(16 bytes)*/
	fw_check_buf[0] = vooc_uart_rx_byte(chip, Read_Addr_Line_Cmd);
	if (chip->rx_timeout) {
		goto read_addr_line_err;
	}
	fw_check_buf[1] = vooc_uart_rx_byte(chip, Read_Addr_Line_Cmd);
	if (chip->rx_timeout) {
		goto read_addr_line_err;
	}
	if (addr != ((fw_check_buf[0] << 8) | fw_check_buf[1])) {
		goto read_addr_line_err;
	}
	for (i = 0; i < 16; i++) {
		fw_check_buf[i + 2] =
			vooc_uart_rx_byte(chip, Read_Addr_Line_Cmd);
		if (chip->rx_timeout) {
			goto read_addr_line_err;
		}
	}
	valid = get_unaligned_le16(record) == (addr & ~31U) &&
		!memcmp(fw_check_buf + 2, record + 2 + (offset % 32),
			HALF_ONE_LINE);
read_addr_line_err:
	local_irq_restore(flags);
	if (!valid)
		chg_err("adapter firmware verification failed at %#x (timeout %d)\n",
			addr, chip->rx_timeout);
	return valid;
}

static int vooc_uart_read_front_addr_and_check(struct oppo_adapter_chip *chip)
{
	unsigned int read_addr = STM8S_ADAPTER_FIRST_ADDR;
	bool result = false;

	while (read_addr < STM8S_ADAPTER_LAST_ADDR) {
		result = vooc_uart_read_addr_line_and_check(chip, read_addr);
		read_addr = read_addr + 16;
		if ((!result) || chip->rx_timeout) {
			chg_err(" result:%d, chip->rx_timeout:%d\n", result,
				chip->rx_timeout);
			return -1;
		}
	}
	return 0;
}

static bool vooc_adapter_update_handle(struct oppo_adapter_chip *chip,
				       unsigned long tx_pin,
				       unsigned long rx_pin)
{
	unsigned char rx_val = 0;
	unsigned long flags;
	int rx_last_line_count = 0;
	unsigned char rx_last_line[18] = { 0x0 };
	int rc = 0;

	chg_debug(" begin\n");
	chip->uart_tx_gpio = tx_pin;
	chip->uart_rx_gpio = rx_pin;
	chip->rx_timeout = false;
	/*step1: Tx_Erase_Addr_Line*/
	/*tx:0xF5*/
	local_irq_save(flags);
	vooc_uart_tx_byte(chip, (Erase_Addr_Line_Cmd >> 8) & 0xff);
	local_irq_restore(flags);

	/*tx:0x03*/
	local_irq_save(flags);
	vooc_uart_tx_byte(chip, Erase_Addr_Line_Cmd & 0xff);
	local_irq_restore(flags);

	/*tx:0x9F*/
	local_irq_save(flags);
	vooc_uart_tx_byte(chip, (Last_Line_Addr >> 8) & 0xff);
	local_irq_restore(flags);

	/*tx:0xF0*/
	local_irq_save(flags);
	vooc_uart_tx_byte(chip, Last_Line_Addr & 0xff);
	rx_val = vooc_uart_rx_byte(chip, Erase_Addr_Line_Cmd);
	local_irq_restore(flags);
	if (rx_val != UART_ACK || chip->rx_timeout) {
		chg_err(" Tx_Erase_Addr_Line err, chip->rx_timeout:%d\n",
			chip->rx_timeout);
		goto update_err;
	}

	/*Step2: Tx_Read_Addr_Line */
	/*tx:0xF5*/
	local_irq_save(flags);
	vooc_uart_tx_byte(chip, (Read_Addr_Line_Cmd >> 8) & 0xff);
	local_irq_restore(flags);

	/*tx:0x01*/
	local_irq_save(flags);
	vooc_uart_tx_byte(chip, Read_Addr_Line_Cmd & 0xff);
	local_irq_restore(flags);

	/*tx:0x9F*/
	local_irq_save(flags);
	vooc_uart_tx_byte(chip, (Last_Line_Addr >> 8) & 0xff);
	local_irq_restore(flags);

	/*tx:0xF0*/
	local_irq_save(flags);
	vooc_uart_tx_byte(chip, Last_Line_Addr & 0xff);
	for (rx_last_line_count = 0; rx_last_line_count < 18;
	     rx_last_line_count++) {
		rx_last_line[rx_last_line_count] =
			vooc_uart_rx_byte(chip, Read_Addr_Line_Cmd);
		if (chip->rx_timeout) {
			break;
		}
	}
	local_irq_restore(flags);
	if ((rx_last_line[FW_EXIST_LOW] == 0x55 &&
	     rx_last_line[FW_EXIST_HIGH] == 0x34) ||
	    chip->rx_timeout) {
		chg_err(" Tx_Read_Addr_Line err, chip->rx_timeout:%d\n",
			chip->rx_timeout);
		goto update_err;
	}

	/*Step3: Tx_Erase_All */
	/*tx:0xF5*/
	local_irq_save(flags);
	vooc_uart_tx_byte(chip, (Erase_All_Cmd >> 8) & 0xff);
	local_irq_restore(flags);

	/*tx:0x05*/
	local_irq_save(flags);
	vooc_uart_tx_byte(chip, Erase_All_Cmd & 0xff);
	rx_val = vooc_uart_rx_byte(chip, Erase_All_Cmd);
	local_irq_restore(flags);
	if (rx_val != UART_ACK || chip->rx_timeout) {
		chg_err(" Tx_Erase_All err, chip->rx_timeout:%d\n",
			chip->rx_timeout);
		goto update_err;
	}

	/* Step4: Tx_Write_Addr_Line */
	rc = vooc_uart_write_some_addr(
		chip, &adapter_stm8s_firmware_data[0],
		(sizeof(adapter_stm8s_firmware_data) - 34));
	if (rc) {
		chg_err(" Tx_Write_Addr_Line err\n");
		goto update_err;
	}

	/* Step5: Tx_Read_All */
	rc = vooc_uart_read_front_addr_and_check(chip);
	if (rc) {
		chg_err(" Tx_Read_All err\n");
		goto update_err;
	}

	/* Step6: write the last line */
	rc = vooc_uart_write_some_addr(
		chip,
		&adapter_stm8s_firmware_data[sizeof(adapter_stm8s_firmware_data) -
					     34],
		34);
	if (rc) {
		chg_err(" write the last line err\n");
		goto update_err;
	}

	/* Step7: Tx_Boot_Over */
	/*tx:0xF5*/
	local_irq_save(flags);
	vooc_uart_tx_byte(chip, (Boot_Over_Cmd >> 8) & 0xff);
	local_irq_restore(flags);

	/*tx:0x06 */
	local_irq_save(flags);
	vooc_uart_tx_byte(chip, Boot_Over_Cmd & 0xff);
	rx_val = vooc_uart_rx_byte(chip, Boot_Over_Cmd);
	local_irq_restore(flags);
	if (rx_val != UART_ACK || chip->rx_timeout) {
		chg_err("  Tx_Boot_Over err, chip->rx_timeout:%d\n",
			chip->rx_timeout);
		goto update_err;
	}
	chip->rx_timeout = false;
	chg_debug(" success\n");
	return true;

update_err:
	chip->rx_timeout = false;
	chg_err(" err\n");
	return false;
}

static const struct oppo_adapter_operations oppo_adapter_ops = {
	.adapter_update = vooc_adapter_update_handle,
};

static struct oppo_adapter_chip adapter_chip = {
	.vops = &oppo_adapter_ops,
};

static int __init vooc_adapter_init(void)
{
	oppo_adapter_init(&adapter_chip);
	return 0;
}
subsys_initcall(vooc_adapter_init);
