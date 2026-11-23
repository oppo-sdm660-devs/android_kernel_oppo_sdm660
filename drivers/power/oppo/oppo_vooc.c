/**********************************************************************************
* Copyright (c)  2008-2015  Guangdong OPPO Mobile Comm Corp., Ltd
* VENDOR_EDIT
* Description: Charger IC management module for charger system framework.
*              Manage all charger IC and define abstarct function flow.
* Version    : 1.0
* Date       : 2015-06-22
* Author     : fanhui@PhoneSW.BSP
*            : Fanhong.Kong@ProDrv.CHG
* ------------------------------ Revision History: --------------------------------
* <version>           <date>                <author>                       <desc>
* Revision 1.0       2015-06-22        fanhui@PhoneSW.BSP            Created for new architecture
* Revision 1.0       2015-06-22        Fanhong.Kong@ProDrv.CHG       Created for new architecture
***********************************************************************************/
#include <linux/delay.h>

#include "oppo_charger.h"
#include "oppo_vooc.h"
#include "oppo_gauge.h"

#define VOOC_NOTIFY_FAST_PRESENT                     0x52
#define VOOC_NOTIFY_FAST_ABSENT                      0x54
#define VOOC_NOTIFY_ALLOW_READING_IIC                0x58
#define VOOC_NOTIFY_NORMAL_TEMP_FULL                 0x5a
#define VOOC_NOTIFY_LOW_TEMP_FULL                    0x53
#define VOOC_NOTIFY_FIRMWARE_UPDATE                  0x56
#define VOOC_NOTIFY_BAD_CONNECTED                    0x59
#define VOOC_NOTIFY_TEMP_OVER                        0x5c
#define VOOC_NOTIFY_ADAPTER_FW_UPDATE                0x5b
#define VOOC_NOTIFY_BTB_TEMP_OVER                    0x5d

static struct oppo_vooc_chip *g_vooc_chip = NULL;
static struct oppo_adapter_chip *g_adapter_chip = NULL;
void oppo_vooc_battery_update(struct oppo_vooc_chip *chip)
{
        if (!chip->batt_psy) {
                chip->batt_psy = power_supply_get_by_name("battery");
        }
        if (chip->batt_psy) {
                power_supply_changed(chip->batt_psy);
        }
}

void oppo_vooc_switch_mode(int mode)
{
        struct oppo_vooc_chip *chip = smp_load_acquire(&g_vooc_chip);

        if (!chip) {
                chg_err("  chip is NULL\n");
        } else {
                chip->vops->set_switch_mode(chip, mode);
        }
}

static void oppo_vooc_set_awake(struct oppo_vooc_chip *chip, bool awake)
{
	static bool pm_flag = false;

	if (!chip || !chip->vooc_ws) {
		return;
	}

	if (awake && !pm_flag) {
		pm_flag = true;
		__pm_stay_awake(chip->vooc_ws);
	} else if (!awake && pm_flag) {
		__pm_relax(chip->vooc_ws);
		pm_flag = false;
	}
}

static void oppo_vooc_watchdog_work(struct work_struct *work)
{
        struct oppo_vooc_chip *chip = container_of(to_delayed_work(work), struct oppo_vooc_chip, watchdog_work);

        chg_err("watchdog bark: cannot receive mcu data\n");
        chip->allow_reading = true;
        chip->fastchg_started = false;
        chip->fastchg_ing = false;
        chip->fastchg_to_normal = false;
        chip->fastchg_to_warm = false;
        chip->fastchg_low_temp_full = false;
        chip->fastchg_dummy_started = false;
        chip->fastchg_allow = false;
        chip->btb_temp_over = false;

        oppo_chg_set_chargerid_switch_val(0);
        oppo_chg_clear_chargerid_info();
        chip->vops->set_switch_mode(chip, NORMAL_CHARGER_MODE);
        oppo_chg_set_charger_type_unknown();
        oppo_chg_wake_update_work();
        oppo_vooc_battery_update(chip);
        oppo_vooc_set_awake(chip, false);
}

static void adapter_update_work_func(struct work_struct *work)
{
        struct delayed_work *dwork = to_delayed_work(work);
        struct oppo_vooc_chip *chip = container_of(dwork, struct oppo_vooc_chip, adapter_update_work);
        bool update_result = false;
        int i = 0;

        if (!g_adapter_chip) {
                chg_err("g_vooc_chip NULL\n");
                return;
        }

        pr_debug(" begin\n");
        chip->vops->set_data_active(chip);
        chip->vops->set_clock_sleep(chip);
        for (i = 0;i < 2;i++) {
                update_result = g_adapter_chip->vops->adapter_update(g_adapter_chip,
                        chip->vooc_gpio.clock_gpio, chip->vooc_gpio.data_gpio);
                if (update_result == true) {
                        break;
                }
                if (i < 1) {
                        msleep(1650);
                }
        }

        if (update_result) {
                chip->adapter_update_real = ADAPTER_FW_UPDATE_SUCCESS;
        } else {
                chip->adapter_update_real = ADAPTER_FW_UPDATE_FAIL;
                chip->adapter_update_report = chip->adapter_update_real;
        }
        msleep(20);
        chip->vops->eint_regist(chip);
        oppo_chg_set_chargerid_switch_val(0);
        chip->vops->set_switch_mode(chip, NORMAL_CHARGER_MODE);
        chip->vops->reset_mcu(chip);
        if (update_result) {
                msleep(2000);
                chip->adapter_update_report = ADAPTER_FW_UPDATE_SUCCESS;
        }
        oppo_vooc_battery_update(chip);
        pr_debug("  end update_result:%d\n", update_result);
        oppo_vooc_set_awake(chip, false);
}

#define ADAPTER_UPDATE_DELAY                          1400
static void oppo_vooc_adapter_update(struct oppo_vooc_chip *chip)
{
        pr_debug(" call \n");
        /*schedule_delayed_work_on(7, &chip->adapter_update_work, */
        /*                        round_jiffies_relative(msecs_to_jiffies(ADAPTER_UPDATE_DELAY)));*/
        schedule_delayed_work(&chip->adapter_update_work,
                                round_jiffies_relative(msecs_to_jiffies(ADAPTER_UPDATE_DELAY)));
}

static void check_adapter_out_work_func(struct work_struct *work)
{
        struct delayed_work *dwork = to_delayed_work(work);
        struct oppo_vooc_chip *chip = container_of(dwork, struct oppo_vooc_chip, check_adapter_out_work);
        int chg_vol = 0;

        chg_vol = oppo_chg_get_charger_voltage();
        if (chg_vol >= 0 && chg_vol < 2000) {
                chip->vops->reset_fastchg_after_usbout(chip);
                oppo_chg_clear_chargerid_info();
                oppo_vooc_battery_update(chip);
                pr_debug("adapter out, chg_vol:%d\n", chg_vol);
        }
}

static void oppo_vooc_check_adapter_out(struct oppo_vooc_chip *chip)
{
        pr_debug("  call\n");
        schedule_delayed_work(&chip->check_adapter_out_work,
                                round_jiffies_relative(msecs_to_jiffies(3000)));
}

static void oppo_vooc_fastchg_func(struct work_struct *work)
{
        struct delayed_work *dwork = to_delayed_work(work);
        struct oppo_vooc_chip *chip = container_of(dwork, struct oppo_vooc_chip, fastchg_work);
        int i = 0, bit = 0, data = 0;
        int ret_info = 0;
        static bool isnot_power_on = true, fw_ver_info = false, adapter_fw_ver_info = false, data_err = false;
        int volt = 0, temp = 0, soc = 0, current_now = 0, chg_vol = 0, remain_cap = 0;
        static bool phone_mcu_updated = false, normalchg_disabled = false;

        if (!g_adapter_chip) {
                chg_err(" g_adapter_chip NULL\n");
                return;
        }

        usleep_range(2000, 2000);
        if (chip->vops->get_gpio_ap_data(chip) != 1) {
                /*pr_debug("  Shield fastchg irq, return\r\n");*/
                return;
        }

        chip->vops->eint_unregist(chip);
        for (i = 0; i < 7; i++) {
                bit = chip->vops->read_ap_data(chip);
                data |= bit << (6-i);
                if ((i == 2) && (data != 0x50) && (!fw_ver_info) && (!adapter_fw_ver_info)) {        /*data recvd not start from "101"*/
                        pr_debug("  data err:0x%x\n", data);
                        if (chip->fastchg_started == true) {
                                chip->allow_reading = true;
                                chip->fastchg_started = false;
                                chip->fastchg_to_normal = false;
                                chip->fastchg_to_warm = false;
                                chip->fastchg_ing = false;
                                adapter_fw_ver_info = false;
                                /*chip->adapter_update_real = ADAPTER_FW_UPDATE_NONE;*/
                                /*chip->adapter_update_report = chip->adapter_update_real;*/
                                chip->btb_temp_over = false;
				                oppo_gauge_clear_i2c_error();
                                oppo_chg_set_chargerid_switch_val(0);
                                chip->vops->set_switch_mode(chip, NORMAL_CHARGER_MODE);
                                data_err = true;
                                if (chip->fastchg_dummy_started) {
                                        chg_vol = oppo_chg_get_charger_voltage();
                                        if (chg_vol >= 0 && chg_vol < 2000) {
                                                chip->fastchg_dummy_started = false;
                                                oppo_chg_clear_chargerid_info();
                                                pr_debug("chg_vol:%d dummy_started:false\n", chg_vol);
                                        }
                                } else {
                                        oppo_chg_clear_chargerid_info();
                                }
                        }
                        goto out;
                }
        }

        pr_debug(" recv data:0x%x, fw_version = 0x%x\n", data, chip->fw_data_version);

        /* Both real and dummy handshakes start on the MCU's D+/D- path. */
        if (data == VOOC_NOTIFY_FAST_PRESENT || data == VOOC_NOTIFY_ALLOW_READING_IIC) {
                if (oppo_chg_get_chg_type() != POWER_SUPPLY_TYPE_USB_DCP ||
                    oppo_gauge_check_chip_is_null() ||
                    READ_ONCE(chip->dpdm_switch_mode) != VOOC_CHARGER_MODE ||
                    chip->vops->get_switch_gpio_val(chip) != 1 ||
                    (data == VOOC_NOTIFY_ALLOW_READING_IIC && !chip->fastchg_started))
                        goto reject_frame;
        }

        if (data == VOOC_NOTIFY_FAST_PRESENT) {
                oppo_vooc_set_awake(chip, true);
		        oppo_gauge_clear_i2c_error();
                chip->need_to_up = 0;
                fw_ver_info = false;
                adapter_fw_ver_info = false;
                data_err = false;
                phone_mcu_updated = false;
                normalchg_disabled = false;
                if (chip->adapter_update_real == ADAPTER_FW_UPDATE_FAIL) {
                        chip->adapter_update_real = ADAPTER_FW_UPDATE_NONE;
                        chip->adapter_update_report = chip->adapter_update_real;
                }
                if (oppo_vooc_get_fastchg_allow() && oppo_gauge_get_batt_authenticate()) {
                        chip->allow_reading = false;
                        chip->fastchg_started = true;
                        chip->fastchg_ing = false;
                        chip->fastchg_dummy_started = false;
                        chip->fastchg_to_warm = false;
                        chip->btb_temp_over = false;
                } else {
                        chip->allow_reading = true;
                        chip->fastchg_dummy_started = true;
                        chip->fastchg_started = false;
                        chip->fastchg_to_normal = false;
                        chip->fastchg_to_warm = false;
                        chip->fastchg_ing = false;
                        chip->btb_temp_over = false;
                        oppo_chg_set_chargerid_switch_val(0);
                        chip->vops->set_switch_mode(chip, NORMAL_CHARGER_MODE);
                }
                mod_delayed_work(system_wq, &chip->watchdog_work, msecs_to_jiffies(25000));
                if (!isnot_power_on) {
                        isnot_power_on = true;
                        ret_info = 0x1;
                } else {
                        ret_info = 0x2;
                }
        } else if (data == VOOC_NOTIFY_FAST_ABSENT) {
                chip->allow_reading = true;
                chip->fastchg_started = false;
                chip->fastchg_to_normal = false;
                chip->fastchg_to_warm = false;
                chip->fastchg_ing = false;
                chip->btb_temp_over = false;
                adapter_fw_ver_info = false;
		        oppo_gauge_clear_i2c_error();
                if (chip->fastchg_dummy_started) {
                        chg_vol = oppo_chg_get_charger_voltage();
                        if (chg_vol >= 0 && chg_vol < 2000) {
                                chip->fastchg_dummy_started = false;
                                oppo_chg_clear_chargerid_info();
                                pr_debug("chg_vol:%d dummy_started:false\n", chg_vol);
                        }
                } else {
                        oppo_chg_clear_chargerid_info();
                }
                pr_debug("fastchg stop unexpectly, switch off fastchg\n");
                oppo_chg_set_chargerid_switch_val(0);
                chip->vops->set_switch_mode(chip, NORMAL_CHARGER_MODE);
                cancel_delayed_work_sync(&chip->watchdog_work);
                ret_info = 0x2;
        } else if (data == VOOC_NOTIFY_ALLOW_READING_IIC) {
		chip->fastchg_ing = true;
		chip->allow_reading = true;
		adapter_fw_ver_info = false;
		soc = oppo_gauge_get_batt_soc();
		if (oppo_gauge_i2c_error() == false) {
			volt = oppo_gauge_get_batt_mvolts();
		}
		if (oppo_gauge_i2c_error() == false) {
			temp = oppo_gauge_get_batt_temperature();
		}
		if (oppo_gauge_i2c_error() == false) {
			current_now = oppo_gauge_get_batt_current();
		}
		if (oppo_gauge_i2c_error() == false) {
			remain_cap = oppo_gauge_get_remaining_capacity();
		}
		if (oppo_gauge_i2c_error()) {
			dev_warn_ratelimited(chip->dev, "lost fuel gauge during VOOC charging\n");
			goto reject_frame;
		}
		oppo_chg_kick_wdt();
		if(!normalchg_disabled) {
			oppo_chg_disable_charge();
			normalchg_disabled = true;
		}
		//don't read
		chip->allow_reading = false;
		pr_debug(" volt:%d,temp:%d,soc:%d,current_now:%d,rm:%d, i2c_err:%d\n",
			volt, temp, soc, current_now, remain_cap, oppo_gauge_i2c_error());
		mod_delayed_work(system_wq, &chip->watchdog_work, msecs_to_jiffies(25000));
		ret_info = 0x2;
        } else if (data == VOOC_NOTIFY_NORMAL_TEMP_FULL) {
                pr_debug("VOOC_NOTIFY_NORMAL_TEMP_FULL\r\n");
                oppo_chg_set_chargerid_switch_val(0);
                chip->vops->set_switch_mode(chip, NORMAL_CHARGER_MODE);
                cancel_delayed_work_sync(&chip->watchdog_work);
                ret_info = 0x2;
        } else if (data == VOOC_NOTIFY_LOW_TEMP_FULL) {
                pr_debug(" fastchg low temp full, switch NORMAL_CHARGER_MODE\n");
                oppo_chg_set_chargerid_switch_val(0);
                chip->vops->set_switch_mode(chip, NORMAL_CHARGER_MODE);
                cancel_delayed_work_sync(&chip->watchdog_work);
                ret_info = 0x2;
        } else if (data == VOOC_NOTIFY_BAD_CONNECTED) {
                pr_debug(" fastchg bad connected, switch NORMAL_CHARGER_MODE\n");
                /*usb bad connected, stop fastchg*/
                chip->btb_temp_over = false;        /*to switch to normal mode*/
                oppo_chg_set_chargerid_switch_val(0);
                chip->vops->set_switch_mode(chip, NORMAL_CHARGER_MODE);

                cancel_delayed_work_sync(&chip->watchdog_work);
                ret_info = 0x2;
                dev_warn_ratelimited(chip->dev, "VOOC connection fault\n");
        } else if (data == VOOC_NOTIFY_TEMP_OVER) {
                /*fastchg temp over 45 or under 20*/
                pr_debug(" fastchg temp > 45 or < 20, switch NORMAL_CHARGER_MODE\n");
                oppo_chg_set_chargerid_switch_val(0);
                chip->vops->set_switch_mode(chip, NORMAL_CHARGER_MODE);
                cancel_delayed_work_sync(&chip->watchdog_work);
                ret_info = 0x2;
        } else if (data == VOOC_NOTIFY_BTB_TEMP_OVER) {
                pr_debug("  btb_temp_over\n");
                chip->fastchg_ing = false;
                chip->btb_temp_over = true;
                chip->fastchg_dummy_started = false;
                chip->fastchg_started = false;
                chip->fastchg_to_normal = false;
                chip->fastchg_to_warm = false;
                adapter_fw_ver_info = false;
                mod_delayed_work(system_wq, &chip->watchdog_work, msecs_to_jiffies(25000));
                ret_info = 0x2;
                dev_warn_ratelimited(chip->dev, "VOOC connector temperature too high\n");
        } else if (data == VOOC_NOTIFY_FIRMWARE_UPDATE) {
                pr_debug(" firmware update, get fw_ver ready!\n");
                /*ready to get fw_ver*/
                fw_ver_info = 1;
                ret_info = 0x2;
        } else if (fw_ver_info && chip->firmware_data != NULL) {
                /*get fw_ver*/
                /*fw in local is large than mcu1503_fw_ver*/
                if ((!chip->have_updated) && (chip->firmware_data[chip->fw_data_count- 4] != data)) {
                        ret_info = 0x2;
                        chip->need_to_up = 1;        /*need to update fw*/
                        isnot_power_on = false;
                } else {
                        ret_info = 0x1;
                        chip->need_to_up = 0;        /*fw is already new, needn't to up*/
                        adapter_fw_ver_info = true;
                }
                pr_debug("local_fw:0x%x, need_to_up_fw:%d\n", chip->firmware_data[chip->fw_data_count- 4], chip->need_to_up);
                fw_ver_info = 0;
        } else if (adapter_fw_ver_info) {
                ret_info = 0x01;
                chip->adapter_update_real = ADAPTER_FW_UPDATE_NONE;
                chip->adapter_update_report = chip->adapter_update_real;
                adapter_fw_ver_info = false;
                mod_delayed_work(system_wq, &chip->watchdog_work, msecs_to_jiffies(25000));
        } else if (data == VOOC_NOTIFY_ADAPTER_FW_UPDATE) {
                oppo_vooc_set_awake(chip, true);
                ret_info = 0x02;
                chip->adapter_update_real = ADAPTER_FW_NEED_UPDATE;
                chip->adapter_update_report = chip->adapter_update_real;
                mod_delayed_work(system_wq, &chip->watchdog_work, msecs_to_jiffies(25000));
        } else {
                oppo_chg_set_chargerid_switch_val(0);
                oppo_chg_clear_chargerid_info();
                chip->vops->set_switch_mode(chip, NORMAL_CHARGER_MODE);
                chip->vops->reset_mcu(chip);
                msleep(100);        /*avoid i2c conflict*/
                chip->allow_reading = true;
                chip->fastchg_started = false;
                chip->fastchg_to_normal = false;
                chip->fastchg_to_warm = false;
                chip->fastchg_ing = false;
                chip->btb_temp_over = false;
                adapter_fw_ver_info = false;
                data_err = true;
                pr_debug(" data err, set 0x101, data=0x%x switch off fastchg\n", data);
                goto out;
        }

        msleep(2);

        chip->vops->set_data_sleep(chip);
        chip->vops->reply_mcu_data(chip, ret_info, oppo_gauge_get_device_type());

out:
        chip->vops->set_data_active(chip);

        chip->vops->set_clock_active(chip);
        usleep_range(10000, 10000);
        chip->vops->set_clock_sleep(chip);
        usleep_range(25000, 25000);

        if (data == VOOC_NOTIFY_NORMAL_TEMP_FULL || data == VOOC_NOTIFY_BAD_CONNECTED) {
                usleep_range(350000, 350000);
                chip->allow_reading = true;
                chip->fastchg_ing = false;
                chip->fastchg_to_normal = true;
                chip->fastchg_started = false;
                chip->fastchg_to_warm = false;
        } else if (data == VOOC_NOTIFY_LOW_TEMP_FULL) {
                usleep_range(350000, 350000);
                chip->allow_reading = true;
                chip->fastchg_ing = false;
                chip->fastchg_low_temp_full = true;
                chip->fastchg_to_normal = false;
                chip->fastchg_started = false;
                chip->fastchg_to_warm = false;
        } else if (data == VOOC_NOTIFY_TEMP_OVER) {
                usleep_range(350000, 350000);
                chip->fastchg_ing = false;
                chip->fastchg_to_warm = true;
                chip->allow_reading = true;
                chip->fastchg_low_temp_full = false;
                chip->fastchg_to_normal = false;
                chip->fastchg_started = false;
        }

        if (chip->need_to_up) {
                msleep(500);
                cancel_delayed_work_sync(&chip->watchdog_work);
                chip->need_to_up = false;
                phone_mcu_updated = !chip->vops->fw_update(chip);
                if (!phone_mcu_updated)
                        goto reject_frame;
		mod_delayed_work(system_wq, &chip->watchdog_work, msecs_to_jiffies(25000));
        }

        if ((data == VOOC_NOTIFY_FAST_ABSENT || (data_err && !phone_mcu_updated) || data == VOOC_NOTIFY_BTB_TEMP_OVER)
                && (chip->fastchg_dummy_started == false)) {
                oppo_chg_set_charger_type_unknown();
                oppo_chg_wake_update_work();
        } else if (data == VOOC_NOTIFY_NORMAL_TEMP_FULL || data == VOOC_NOTIFY_TEMP_OVER || data == VOOC_NOTIFY_BAD_CONNECTED
                || data == VOOC_NOTIFY_LOW_TEMP_FULL) {
                oppo_chg_set_charger_type_unknown();
                oppo_vooc_check_adapter_out(chip);
        } else if (data == VOOC_NOTIFY_BTB_TEMP_OVER) {
                oppo_chg_set_charger_type_unknown();
        }

        if (chip->adapter_update_real != ADAPTER_FW_NEED_UPDATE) {
                chip->vops->eint_regist(chip);
        }

        if (chip->adapter_update_real == ADAPTER_FW_NEED_UPDATE) {
                chip->allow_reading = true;
                chip->fastchg_started = false;
                chip->fastchg_to_normal = false;
                chip->fastchg_low_temp_full = false;
                chip->fastchg_to_warm = false;
                chip->fastchg_ing = false;
                cancel_delayed_work_sync(&chip->watchdog_work);
                oppo_vooc_battery_update(chip);
                oppo_vooc_adapter_update(chip);
        } else if ((data == VOOC_NOTIFY_FAST_PRESENT) || (data == VOOC_NOTIFY_ALLOW_READING_IIC)
                                || (data == VOOC_NOTIFY_BTB_TEMP_OVER)) {
                oppo_vooc_battery_update(chip);
        } else if ((data == VOOC_NOTIFY_LOW_TEMP_FULL) || (data == VOOC_NOTIFY_FAST_ABSENT) || (data == VOOC_NOTIFY_NORMAL_TEMP_FULL)
                                || (data == VOOC_NOTIFY_BAD_CONNECTED) || (data == VOOC_NOTIFY_TEMP_OVER)) {
                oppo_vooc_battery_update(chip);
                oppo_vooc_set_awake(chip, false);
        } else if (data_err) {
                data_err = false;
                oppo_vooc_battery_update(chip);
                oppo_vooc_set_awake(chip, false);
        }
        return;

reject_frame:
        cancel_delayed_work_sync(&chip->watchdog_work);
        chip->allow_reading = true;
        chip->fastchg_started = false;
        chip->fastchg_ing = false;
        chip->fastchg_allow = false;
        chip->fastchg_dummy_started = false;
        fw_ver_info = false;
        adapter_fw_ver_info = false;
        chip->vops->set_switch_mode(chip, NORMAL_CHARGER_MODE);
        oppo_chg_set_chargerid_switch_val(0);
        oppo_vooc_set_awake(chip, false);
        chip->vops->eint_regist(chip);
        oppo_chg_set_charger_type_unknown();
        oppo_chg_wake_update_work();
        oppo_vooc_battery_update(chip);
}

static void fw_update_thread(struct work_struct *work)
{
	struct delayed_work *dwork = to_delayed_work(work);
	struct oppo_vooc_chip *chip = container_of(dwork,struct oppo_vooc_chip, fw_update_work);

	/* Keep policy callbacks and the data IRQ away from the bootloader. */
	__pm_stay_awake(chip->vooc_ws);
	chip->vops->fw_check_then_recover(chip);
	__pm_relax(chip->vooc_ws);
	if (!READ_ONCE(chip->vooc_fw_check))
		return;

	smp_store_release(&g_vooc_chip, chip);
	chip->vops->eint_regist(chip);
	oppo_chg_wake_update_work();
}

#define FASTCHG_FW_INTERVAL_INIT           1000        /*  1S     */
void oppo_vooc_fw_update_work_init(struct oppo_vooc_chip *chip)
{
        INIT_DELAYED_WORK(&chip->fw_update_work, fw_update_thread);
        schedule_delayed_work(&chip->fw_update_work, round_jiffies_relative(msecs_to_jiffies(FASTCHG_FW_INTERVAL_INIT)));
}

int oppo_vooc_init(struct oppo_vooc_chip *chip)
{
        chip->allow_reading = true;
        chip->fastchg_started = false;
        chip->fastchg_dummy_started = false;
        chip->fastchg_ing = false;
        chip->fastchg_to_normal = false;
        chip->fastchg_to_warm = false;
        chip->fastchg_allow = false;
        chip->fastchg_low_temp_full = false;

        chip->have_updated = false;
        chip->need_to_up = false;
        chip->btb_temp_over = false;
        chip->adapter_update_real = ADAPTER_FW_UPDATE_NONE;
        chip->adapter_update_report = chip->adapter_update_real;
        chip->mcu_update_ing = false;
        chip->mcu_boot_by_gpio = false;
        chip->dpdm_switch_mode = NORMAL_CHARGER_MODE;
        /*chip->batt_psy = power_supply_get_by_name("battery");*/

        INIT_DELAYED_WORK(&chip->watchdog_work, oppo_vooc_watchdog_work);
        chip->vooc_ws = wakeup_source_register(chip->dev, "vooc_wake_lock");
        if (IS_ENABLED(CONFIG_PM_SLEEP) && !chip->vooc_ws)
                return -ENOMEM;

        INIT_DELAYED_WORK(&chip->fastchg_work, oppo_vooc_fastchg_func);
        INIT_DELAYED_WORK(&chip->adapter_update_work, adapter_update_work_func);
        INIT_DELAYED_WORK(&chip->check_adapter_out_work, check_adapter_out_work_func);
        return 0;
}

void oppo_adapter_init(struct oppo_adapter_chip *chip)
{
        g_adapter_chip = chip;
}

bool oppo_vooc_get_allow_reading(void)
{
        struct oppo_vooc_chip *chip = smp_load_acquire(&g_vooc_chip);

        if (!chip) {
                return true;
        } else {
                return chip->allow_reading;
        }
}

bool oppo_vooc_get_fastchg_started(void)
{
        struct oppo_vooc_chip *chip = smp_load_acquire(&g_vooc_chip);

        if (!chip) {
                return false;
        } else {
                return chip->fastchg_started;
        }
}

bool oppo_vooc_get_fastchg_ing(void)
{
        struct oppo_vooc_chip *chip = smp_load_acquire(&g_vooc_chip);

        if (!chip) {
                return false;
        } else {
                return chip->fastchg_ing;
        }
}

bool oppo_vooc_get_fastchg_allow(void)
{
        struct oppo_vooc_chip *chip = smp_load_acquire(&g_vooc_chip);

        if (!chip) {
                return false;
        } else {
                return chip->fastchg_allow;
        }
}

void oppo_vooc_set_fastchg_allow(int enable)
{
        struct oppo_vooc_chip *chip = smp_load_acquire(&g_vooc_chip);

        if (!chip) {
                return;
        } else {
                chip->fastchg_allow = enable;
        }
}

bool oppo_vooc_get_fastchg_to_normal(void)
{
        struct oppo_vooc_chip *chip = smp_load_acquire(&g_vooc_chip);

        if (!chip) {
                return false;
        } else {
                return chip->fastchg_to_normal;
        }
}

void oppo_vooc_set_fastchg_to_normal_false(void)
{
        struct oppo_vooc_chip *chip = smp_load_acquire(&g_vooc_chip);

        if (!chip) {
                return;
        } else {
                chip->fastchg_to_normal = false;
        }
}

bool oppo_vooc_get_fastchg_to_warm(void)
{
        struct oppo_vooc_chip *chip = smp_load_acquire(&g_vooc_chip);

        if (!chip) {
                return false;
        } else {
                return chip->fastchg_to_warm;
        }
}

void oppo_vooc_set_fastchg_to_warm_false(void)
{
        struct oppo_vooc_chip *chip = smp_load_acquire(&g_vooc_chip);

        if (!chip) {
                return;
        } else {
                chip->fastchg_to_warm = false;
        }
}

bool oppo_vooc_get_fastchg_low_temp_full(void)
{
        struct oppo_vooc_chip *chip = smp_load_acquire(&g_vooc_chip);

        if (!chip) {
                return false;
        } else {
                return chip->fastchg_low_temp_full;
        }
}

void oppo_vooc_set_fastchg_low_temp_full_false(void)
{
        struct oppo_vooc_chip *chip = smp_load_acquire(&g_vooc_chip);

        if (!chip) {
                return;
        } else {
                chip->fastchg_low_temp_full = false;
        }
}

bool oppo_vooc_get_fastchg_dummy_started(void)
{
        struct oppo_vooc_chip *chip = smp_load_acquire(&g_vooc_chip);

        if (!chip) {
                return false;
        } else {
                return chip->fastchg_dummy_started;
        }
}

void oppo_vooc_set_fastchg_dummy_started_false(void)
{
        struct oppo_vooc_chip *chip = smp_load_acquire(&g_vooc_chip);

        if (!chip) {
                return;
        } else {
                chip->fastchg_dummy_started = false;
        }
}

int oppo_vooc_get_adapter_update_status(void)
{
        struct oppo_vooc_chip *chip = smp_load_acquire(&g_vooc_chip);

        if (!chip) {
                return ADAPTER_FW_UPDATE_NONE;
        } else {
                return chip->adapter_update_report;
        }
}

int oppo_vooc_get_adapter_update_real_status(void)
{
        struct oppo_vooc_chip *chip = smp_load_acquire(&g_vooc_chip);

        if (!chip) {
                return ADAPTER_FW_UPDATE_NONE;
        } else {
                return chip->adapter_update_real;
        }
}

bool oppo_vooc_get_btb_temp_over(void)
{
        struct oppo_vooc_chip *chip = smp_load_acquire(&g_vooc_chip);

        if (!chip) {
                return false;
        } else {
                return chip->btb_temp_over;
        }
}

void oppo_vooc_reset_fastchg_after_usbout(void)
{
        struct oppo_vooc_chip *chip = smp_load_acquire(&g_vooc_chip);

        if (!chip) {
                return;
        } else {
                chip->vops->reset_fastchg_after_usbout(chip);
        }
}

void oppo_vooc_switch_fast_chg(void)
{
        struct oppo_vooc_chip *chip = smp_load_acquire(&g_vooc_chip);

        if (!chip) {
                return;
        } else {
                chip->vops->switch_fast_chg(chip);
        }
}

void oppo_vooc_set_ap_clk_high(void)
{
        struct oppo_vooc_chip *chip = smp_load_acquire(&g_vooc_chip);

        if (!chip) {
                return;
        } else {
                chip->vops->set_clock_sleep(chip);
        }
}

void oppo_vooc_reset_mcu(void)
{
        struct oppo_vooc_chip *chip = smp_load_acquire(&g_vooc_chip);

        if (!chip) {
                return;
        } else {
                chip->vops->reset_mcu(chip);
        }
}

bool oppo_vooc_check_chip_is_null(void)
{
        struct oppo_vooc_chip *chip = smp_load_acquire(&g_vooc_chip);

        if (!chip) {
                return true;
        } else {
                return false;
        }
}

int oppo_vooc_get_vooc_switch_val(void)
{
        struct oppo_vooc_chip *chip = smp_load_acquire(&g_vooc_chip);

        if (!chip) {
                return 0;
        } else {
                return chip->vops->get_switch_gpio_val(chip);
        }
}
