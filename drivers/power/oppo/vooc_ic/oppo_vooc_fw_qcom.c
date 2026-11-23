/* Copyright (C), 2008-2012, OPPO Mobile Comm Corp., Ltd */

#include <linux/i2c.h>
#include <linux/debugfs.h>
#include <linux/gpio.h>
#include <linux/errno.h>
#include <linux/delay.h>
#include <linux/module.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/pinctrl/consumer.h>
#include <linux/slab.h>
#include <linux/power_supply.h>
#include <linux/of.h>
#include <linux/of_gpio.h>
#include <linux/bitops.h>
#include <linux/mutex.h>
#include <linux/regulator/driver.h>
#include <linux/regulator/of_regulator.h>
#include <linux/regulator/machine.h>
#include <soc/oppo/boot_mode.h>

#include "../oppo_charger.h"
#include "../oppo_gauge.h"
#include "../oppo_vooc.h"
#include "oppo_vooc_fw.h"

static irqreturn_t irq_rx_handler(int irq, void *data)
{
	struct oppo_vooc_chip *chip = data;

	schedule_delayed_work(&chip->fastchg_work, 0);
	return IRQ_HANDLED;
}

static int oppo_vooc_get_gpio(struct device *dev, const char *name, int *gpio)
{
	*gpio = of_get_named_gpio(dev->of_node, name, 0);
	if (*gpio < 0)
		return *gpio;

	return devm_gpio_request(dev, *gpio, name);
}

/* wenbin.liu@BSP.CHG.Vooc, 2016/10/20 **
**      Add for vooc batt 4.40         */
void oppo_vooc_fw_type_dt(struct oppo_vooc_chip *chip)
{
	struct device_node *node = chip->dev->of_node;
	int rc;

	chip->batt_type_4400mv =
		of_property_read_bool(node, "qcom,oppo_batt_4400mv");
	rc = of_property_read_u32(node, "qcom,vooc-fw-type",
				  &chip->vooc_fw_type);
	if (rc) {
		chip->vooc_fw_type = VOOC_FW_TYPE_INVALID;
	} else {
		chg_debug(" check OK, batt_type_4400 is %d\n",
			  chip->batt_type_4400mv);
	}

	rc = of_property_read_u32(node, "qcom,vooc-low-temp",
				  &chip->vooc_low_temp);
	if (rc) {
		chip->vooc_low_temp = 165;
	} else {
		chg_debug("qcom,vooc-low-temp is %d\n", chip->vooc_low_temp);
	}
}

int oppo_vooc_gpio_dt_init(struct oppo_vooc_chip *chip)
{
	struct vooc_gpio_control *gpio = &chip->vooc_gpio;
	int rc;

	rc = oppo_vooc_get_gpio(chip->dev, "qcom,charging_switch1-gpio",
				&gpio->switch1_gpio);
	if (rc)
		return rc;
	rc = oppo_vooc_get_gpio(chip->dev, "qcom,charging_reset-gpio",
				&gpio->reset_gpio);
	if (rc)
		return rc;
	rc = oppo_vooc_get_gpio(chip->dev, "qcom,charging_clock-gpio",
				&gpio->clock_gpio);
	if (rc)
		return rc;
	rc = oppo_vooc_get_gpio(chip->dev, "qcom,charging_data-gpio",
				&gpio->data_gpio);
	if (rc)
		return rc;

	gpio->pinctrl = devm_pinctrl_get(chip->dev);
	if (IS_ERR(gpio->pinctrl))
		return PTR_ERR(gpio->pinctrl);
	gpio->gpio_switch1_act_switch2_act =
		pinctrl_lookup_state(gpio->pinctrl, "switch1_act_switch3_act");
	if (IS_ERR(gpio->gpio_switch1_act_switch2_act))
		return PTR_ERR(gpio->gpio_switch1_act_switch2_act);
	gpio->gpio_switch1_sleep_switch2_sleep = pinctrl_lookup_state(
		gpio->pinctrl, "switch1_sleep_switch3_sleep");
	if (IS_ERR(gpio->gpio_switch1_sleep_switch2_sleep))
		return PTR_ERR(gpio->gpio_switch1_sleep_switch2_sleep);
	gpio->gpio_reset_active =
		pinctrl_lookup_state(gpio->pinctrl, "reset_active");
	if (IS_ERR(gpio->gpio_reset_active))
		return PTR_ERR(gpio->gpio_reset_active);
	gpio->gpio_clock_active =
		pinctrl_lookup_state(gpio->pinctrl, "clock_active");
	if (IS_ERR(gpio->gpio_clock_active))
		return PTR_ERR(gpio->gpio_clock_active);
	gpio->gpio_clock_sleep =
		pinctrl_lookup_state(gpio->pinctrl, "clock_sleep");
	if (IS_ERR(gpio->gpio_clock_sleep))
		return PTR_ERR(gpio->gpio_clock_sleep);
	gpio->gpio_data_active =
		pinctrl_lookup_state(gpio->pinctrl, "data_active");
	if (IS_ERR(gpio->gpio_data_active))
		return PTR_ERR(gpio->gpio_data_active);
	gpio->gpio_data_sleep =
		pinctrl_lookup_state(gpio->pinctrl, "data_sleep");
	if (IS_ERR(gpio->gpio_data_sleep))
		return PTR_ERR(gpio->gpio_data_sleep);

	rc = pinctrl_select_state(gpio->pinctrl,
				  gpio->gpio_switch1_sleep_switch2_sleep);
	if (rc)
		return rc;
	rc = gpio_direction_output(gpio->switch1_gpio, 0);
	if (rc)
		return rc;
	gpio->data_irq = gpio_to_irq(gpio->data_gpio);
	if (gpio->data_irq < 0)
		return gpio->data_irq;

	/* The core enables RX after initializing its work and timer. */
	irq_set_status_flags(gpio->data_irq, IRQ_NOAUTOEN);
	rc = devm_request_irq(chip->dev, gpio->data_irq, irq_rx_handler,
			      IRQF_TRIGGER_RISING, "vooc-data", chip);
	irq_clear_status_flags(gpio->data_irq, IRQ_NOAUTOEN);
	return rc;
}

void opchg_set_clock_active(struct oppo_vooc_chip *chip)
{
	if (chip->mcu_boot_by_gpio) {
		chg_debug(" mcu_boot_by_gpio, return\n");
		return;
	}
	gpio_direction_output(chip->vooc_gpio.clock_gpio, 0); /* out 0*/
	pinctrl_select_state(chip->vooc_gpio.pinctrl,
			     chip->vooc_gpio.gpio_clock_sleep); /* PULL_down*/
}

void opchg_set_clock_sleep(struct oppo_vooc_chip *chip)
{
	if (chip->mcu_boot_by_gpio) {
		chg_debug(" mcu_boot_by_gpio, return\n");
		return;
	}
	gpio_direction_output(chip->vooc_gpio.clock_gpio, 1); /* out 1*/
	pinctrl_select_state(chip->vooc_gpio.pinctrl,
			     chip->vooc_gpio.gpio_clock_active); /* PULL_up*/
}

void opchg_set_data_active(struct oppo_vooc_chip *chip)
{
	gpio_direction_input(chip->vooc_gpio.data_gpio); /* in*/
	pinctrl_select_state(chip->vooc_gpio.pinctrl,
			     chip->vooc_gpio.gpio_data_active); /* no_PULL*/
}

void opchg_set_data_sleep(struct oppo_vooc_chip *chip)
{
	pinctrl_select_state(chip->vooc_gpio.pinctrl,
			     chip->vooc_gpio.gpio_data_sleep); /* PULL_down*/
	gpio_direction_output(chip->vooc_gpio.data_gpio, 0); /* out 1*/
}

void opchg_set_reset_active(struct oppo_vooc_chip *chip)
{
	if (chip->adapter_update_real == ADAPTER_FW_NEED_UPDATE ||
	    chip->btb_temp_over || chip->mcu_update_ing) {
		chg_debug(
			" adapter_fw_need_update:%d, btb_temp_over:%d, mcu_update_ing:%d, return\n",
			chip->adapter_update_real, chip->btb_temp_over,
			chip->mcu_update_ing);
		return;
	}
	gpio_direction_output(chip->vooc_gpio.reset_gpio, 0); /* out 1*/
	pinctrl_select_state(chip->vooc_gpio.pinctrl,
			     chip->vooc_gpio.gpio_reset_active); /* PULL_up*/
	gpio_set_value(chip->vooc_gpio.reset_gpio, 0);
	usleep_range(5000, 5000);
	gpio_set_value(chip->vooc_gpio.reset_gpio, 1);
	usleep_range(10000, 10000);
	gpio_set_value(chip->vooc_gpio.reset_gpio, 0);
	usleep_range(5000, 5000);
}

int oppo_vooc_get_reset_gpio_val(struct oppo_vooc_chip *chip)
{
	return gpio_get_value(chip->vooc_gpio.reset_gpio);
}

bool oppo_is_power_off_charging(struct oppo_vooc_chip *chip)
{
	return qpnp_is_power_off_charging();
}
bool oppo_is_charger_reboot(struct oppo_vooc_chip *chip)
{
	return qpnp_is_charger_reboot();
}

static void delay_reset_mcu_work_func(struct work_struct *work)
{
	struct delayed_work *dwork = to_delayed_work(work);
	struct oppo_vooc_chip *chip = container_of(dwork, struct oppo_vooc_chip,
						   delay_reset_mcu_work);

	opchg_set_clock_sleep(chip);
	opchg_set_reset_active(chip);
}

void oppo_vooc_delay_reset_mcu_init(struct oppo_vooc_chip *chip)
{
	INIT_DELAYED_WORK(&chip->delay_reset_mcu_work,
			  delay_reset_mcu_work_func);
}

static void oppo_vooc_delay_reset_mcu(struct oppo_vooc_chip *chip)
{
	schedule_delayed_work(&chip->delay_reset_mcu_work,
			      round_jiffies_relative(msecs_to_jiffies(1500)));
}
static bool is_allow_fast_chg_real(struct oppo_vooc_chip *chip)
{
	/*bool auth = false;*/
	int temp = 0;
	int cap = 0;
	int chg_type = 0;
	/*bool low_temp_full = 0;*/

	temp = oppo_chg_get_chg_temperature();
	cap = oppo_chg_get_ui_soc();
	chg_type = oppo_chg_get_chg_type();
	/*low_temp_full = oppo_vooc_get_fastchg_low_temp_full();*/
	/*printk("temp:%d, cap:%d, chg_type:%d\n", temp, cap, chg_type);*/

	if (chg_type != POWER_SUPPLY_TYPE_USB_DCP) {
		return false;
	}
	if (temp < chip->vooc_low_temp) {
		return false;
	}
	if (temp > 430) {
		return false;
	}
	if (cap < 1) {
		return false;
	}
	if (cap > 85) {
		return false;
	}

	if (oppo_vooc_get_fastchg_to_normal() == true) {
		chg_debug(" oppo_vooc_get_fastchg_to_normal is true\n");
		return false;
	}
	return true;
}

static bool is_allow_fast_chg_dummy(struct oppo_vooc_chip *chip)
{
	int chg_type = 0;
	bool allow_real = false;

	chg_type = oppo_chg_get_chg_type();
	/*printk("%s chg_type:%d\n", __func__, chg_type);*/
	if (chg_type != POWER_SUPPLY_TYPE_USB_DCP) {
		return false;
	}
	if (oppo_vooc_get_fastchg_to_normal() == true) {
		chg_debug(" fast_switch_to_noraml is true\n");
		return false;
	}
	allow_real = is_allow_fast_chg_real(chip);
	if (oppo_vooc_get_fastchg_dummy_started() == true && (!allow_real)) {
		chg_debug(" dummy_started true, allow_real false\n");
		return false;
	}
	oppo_vooc_set_fastchg_allow(allow_real);
	return true;
}

void switch_fast_chg(struct oppo_vooc_chip *chip)
{
	if (!READ_ONCE(chip->vooc_fw_check))
		return;

	if (READ_ONCE(chip->dpdm_switch_mode) == VOOC_CHARGER_MODE &&
	    gpio_get_value(chip->vooc_gpio.switch1_gpio)) {
		if (!oppo_vooc_get_fastchg_started())
			oppo_vooc_set_fastchg_allow(
				is_allow_fast_chg_real(chip));
		return;
	}

	if (!is_allow_fast_chg_dummy(chip))
		return;
	if (!oppo_vooc_get_fastchg_allow() && oppo_vooc_get_fastchg_to_warm())
		return;
	if (opchg_set_switch_mode(chip, VOOC_CHARGER_MODE)) {
		oppo_vooc_set_fastchg_allow(false);
		return;
	}
	if (oppo_vooc_get_adapter_update_status() == ADAPTER_FW_UPDATE_FAIL) {
		oppo_vooc_delay_reset_mcu(chip);
	} else {
		opchg_set_clock_sleep(chip);
		opchg_set_reset_active(chip);
	}
}

int oppo_vooc_get_ap_clk_gpio_val(struct oppo_vooc_chip *chip)
{
	return gpio_get_value(chip->vooc_gpio.clock_gpio);
}

int opchg_get_gpio_ap_data(struct oppo_vooc_chip *chip)
{
	return gpio_get_value(chip->vooc_gpio.data_gpio);
}

int opchg_read_ap_data(struct oppo_vooc_chip *chip)
{
	int bit = 0;
	opchg_set_clock_active(chip);
	usleep_range(1000, 1000);
	opchg_set_clock_sleep(chip);
	usleep_range(19000, 19000);
	bit = gpio_get_value(chip->vooc_gpio.data_gpio);
	return bit;
}

void opchg_reply_mcu_data(struct oppo_vooc_chip *chip, int ret_info,
			  int device_type)
{
	int i = 0;
	for (i = 0; i < 3; i++) {
		if (i == 0) { /*tell mcu1503 device_type*/
			gpio_set_value(chip->vooc_gpio.data_gpio,
				       ret_info >> 1);
		} else if (i == 1) {
			gpio_set_value(chip->vooc_gpio.data_gpio,
				       ret_info & 0x1);
		} else {
			gpio_set_value(chip->vooc_gpio.data_gpio, device_type);
			chg_debug("device_type = %d\n", device_type);
		}
		opchg_set_clock_active(chip);
		usleep_range(1000, 1000);
		opchg_set_clock_sleep(chip);
		usleep_range(19000, 19000);
	}
}

int opchg_set_switch_mode(struct oppo_vooc_chip *chip, int mode)
{
	struct vooc_gpio_control *gpio = &chip->vooc_gpio;
	bool fast = mode == VOOC_CHARGER_MODE;
	int rc = 0;

	if (!fast && mode != NORMAL_CHARGER_MODE)
		return -EINVAL;

	mutex_lock(&chip->pinctrl_mutex);
	if (fast) {
		if (chip->adapter_update_real == ADAPTER_FW_NEED_UPDATE ||
		    chip->btb_temp_over || chip->mcu_update_ing) {
			rc = -EBUSY;
			goto out;
		}
		rc = oppo_smb2_set_vooc_sink(true);
		if (rc)
			goto out;
	}

	rc = pinctrl_select_state(
		gpio->pinctrl, fast ? gpio->gpio_switch1_act_switch2_act :
				      gpio->gpio_switch1_sleep_switch2_sleep);
	if (!rc)
		rc = gpio_direction_output(gpio->switch1_gpio, fast);
	if (!rc && gpio_get_value(gpio->switch1_gpio) != fast)
		rc = -EIO;
	if (rc) {
		dev_err_ratelimited(chip->dev,
				    "Cannot switch USB mux to mode %d: %d\n",
				    mode, rc);
		/* Keep VBUS sourcing blocked until normal routing is verified. */
		if (gpio_direction_output(gpio->switch1_gpio, 0) ||
		    gpio_get_value(gpio->switch1_gpio))
			goto out;
		mode = NORMAL_CHARGER_MODE;
	}
	WRITE_ONCE(chip->dpdm_switch_mode, mode);
	if (mode == NORMAL_CHARGER_MODE)
		oppo_smb2_set_vooc_sink(false);
out:
	mutex_unlock(&chip->pinctrl_mutex);
	return rc;
}

int oppo_vooc_get_switch_gpio_val(struct oppo_vooc_chip *chip)
{
	return gpio_get_value(chip->vooc_gpio.switch1_gpio);
}

void reset_fastchg_after_usbout(struct oppo_vooc_chip *chip)
{
	if (oppo_vooc_get_fastchg_started() == false) {
		chg_debug(" switch off fastchg\n");
		opchg_set_switch_mode(chip, NORMAL_CHARGER_MODE);
	}
	oppo_vooc_set_fastchg_to_normal_false();
	oppo_vooc_set_fastchg_to_warm_false();
	oppo_vooc_set_fastchg_low_temp_full_false();
	oppo_vooc_set_fastchg_dummy_started_false();
}

void oppo_vooc_eint_register(struct oppo_vooc_chip *chip)
{
	opchg_set_data_active(chip);
	enable_irq(chip->vooc_gpio.data_irq);
}

void oppo_vooc_eint_unregister(struct oppo_vooc_chip *chip)
{
	disable_irq(chip->vooc_gpio.data_irq);
}
