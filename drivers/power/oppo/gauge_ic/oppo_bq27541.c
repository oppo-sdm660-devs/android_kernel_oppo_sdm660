/************************************************************************************
** File:  \\192.168.144.3\Linux_Share\12015\ics2\development\mediatek\custom\oppo77_12015\kernel\battery\battery
** VENDOR_EDIT
** Copyright (C), 2008-2012, OPPO Mobile Comm Corp., Ltd
**
** Description:
**          for dc-dc sn111008 charg
**
** Version: 1.0
** Date created: 21:03:46, 05/04/2012
** Author: Fanhong.Kong@ProDrv.CHG
**
** --------------------------- Revision History: ------------------------------------------------------------
* <version>           <date>                <author>                             <desc>
* Revision 1.0        2015-06-22        Fanhong.Kong@ProDrv.CHG           Created for new architecture
************************************************************************************************************/
#include <linux/i2c.h>
#include <linux/debugfs.h>
#include <linux/gpio.h>
#include <linux/errno.h>
#include <linux/delay.h>
#include <linux/module.h>
#include <linux/interrupt.h>
#include <linux/slab.h>
#include <linux/power_supply.h>
#include <linux/of.h>
#include <linux/of_gpio.h>
#include <linux/bitops.h>
#include <linux/mutex.h>
#include <linux/regulator/driver.h>
#include <linux/regulator/of_regulator.h>
#include <linux/regulator/machine.h>
#include <soc/oppo/device_info.h>

#include "../oppo_charger.h"
#include "../oppo_gauge.h"
#include "../oppo_vooc.h"
#include "oppo_bq27541.h"

static struct i2c_client *new_client = NULL;
static struct bms_bq27541 *bq27541_di = NULL;
static DEFINE_MUTEX(bq27541_i2c_access);
static bool gauge_i2c_error;

bool oppo_gauge_i2c_error(void)
{
	return READ_ONCE(gauge_i2c_error);
}

void oppo_gauge_clear_i2c_error(void)
{
	WRITE_ONCE(gauge_i2c_error, false);
}

/**********************************************************
  *
  *   [I2C Function For Read/Write bq27541]
  *
  *********************************************************/
static int bq27541_read_i2c(int cmd, int *value)
{
	int ret;

	if (!new_client)
		return -ENODEV;
	if (cmd == BQ27541_BQ27411_CMD_INVALID)
		return -EOPNOTSUPP;

	mutex_lock(&bq27541_i2c_access);
	ret = i2c_smbus_read_word_data(new_client, cmd);
	mutex_unlock(&bq27541_i2c_access);
	if (ret < 0) {
		WRITE_ONCE(gauge_i2c_error, true);
		return ret;
	}
	*value = ret;
	return 0;
}

static int bq27541_i2c_txsubcmd(int cmd, int value)
{
	int ret;

	if (!new_client)
		return -ENODEV;
	if (cmd == BQ27541_BQ27411_CMD_INVALID)
		return -EOPNOTSUPP;

	mutex_lock(&bq27541_i2c_access);
	ret = i2c_smbus_write_word_data(new_client, cmd, value);
	mutex_unlock(&bq27541_i2c_access);
	return ret;
}

static int bq27541_read_i2c_onebyte(u8 cmd, u8 *value)
{
	int ret;

	mutex_lock(&bq27541_i2c_access);
	ret = i2c_smbus_read_byte_data(new_client, cmd);
	mutex_unlock(&bq27541_i2c_access);
	if (ret < 0)
		return ret;
	*value = ret;
	return 0;
}

static int bq27541_i2c_txsubcmd_onebyte(u8 cmd, u8 value)
{
	int ret;

	mutex_lock(&bq27541_i2c_access);
	ret = i2c_smbus_write_byte_data(new_client, cmd, value);
	mutex_unlock(&bq27541_i2c_access);
	return ret;
}

/* OPPO 2013-08-24 wangjc Add begin for add adc interface. */
static int bq27541_get_battery_cc(void)    /*  sjc20150105  */
{
	int ret = 0;
        int cc = 0;

        if (!bq27541_di) {
                return 0;
        }
        if (atomic_read(&bq27541_di->suspended) == 1) {
                return bq27541_di->cc_pre;
        }
        if (oppo_vooc_get_allow_reading() == true) {
                ret = bq27541_read_i2c(bq27541_di->cmd_addr.reg_cc, &cc);
                if (ret) {
                        dev_err_ratelimited(bq27541_di->dev, "error reading cc.\n");
                        return ret;
                }
        } else {
                if (bq27541_di->cc_pre) {
                        return bq27541_di->cc_pre;
                } else {
                        return 0;
                }
        }

        bq27541_di->cc_pre = cc;
        return cc;
}

static int bq27541_get_battery_fcc(void)        /*  sjc20150105  */
{
        int ret = 0;
        int fcc = 0;

        if (!bq27541_di) {
                return 0;
        }
        if (atomic_read(&bq27541_di->suspended) == 1) {
                return bq27541_di->fcc_pre;
        }
        if (oppo_vooc_get_allow_reading() == true) {
                ret = bq27541_read_i2c(bq27541_di->cmd_addr.reg_fcc, &fcc);
                if (ret) {
                        dev_err_ratelimited(bq27541_di->dev, "error reading fcc.\n");
                        return ret;
                }
        } else {
                if (bq27541_di->fcc_pre) {
                        return bq27541_di->fcc_pre;
                } else {
                        return 0;
                }
        }

        bq27541_di->fcc_pre = fcc;
        return fcc;
}

static int bq27541_get_battery_soh(void)        /*  sjc20150105  */
{
        int ret = 0;
        int soh = 0;

        if (!bq27541_di) {
                return 0;
        }
        if (atomic_read(&bq27541_di->suspended) == 1) {
                return bq27541_di->soh_pre;
        }
        if (oppo_vooc_get_allow_reading() == true) {
                ret = bq27541_read_i2c(bq27541_di->cmd_addr.reg_soh, &soh);
                if (ret) {
                        dev_err_ratelimited(bq27541_di->dev, "error reading fcc.\n");
                        return ret;
                }
        } else {
                if (bq27541_di->soh_pre) {
                        return bq27541_di->soh_pre;
                } else {
                        return 0;
                }
        }

        bq27541_di->soh_pre = soh;
        return soh;
}

static int bq27541_soc_calibrate(int soc)
{
        unsigned int soc_calib;
        /*int counter_temp = 0; */
/*
        if (!bq27541_di->batt_psy){
                bq27541_di->batt_psy = power_supply_get_by_name("battery");
                bq27541_di->soc_pre = soc;
        }
*/
        if (!bq27541_di) {
                return 0;
        }
        soc_calib = soc;

        if (soc >= 100) {
                soc_calib = 100;
        } else if (soc < 0) {
                soc_calib = 0;
        }
        bq27541_di->soc_pre = soc_calib;
        /*pr_info("soc:%d, soc_calib:%d\n", soc, soc_calib); */
        return soc_calib;
}

/*
 * Return the battery Voltage in milivolts
 * Or < 0 if something fails.
 */

static int bq27541_cntl_cmd(int subcmd)
{
        return bq27541_i2c_txsubcmd(BQ27541_BQ27411_REG_CNTL, subcmd);
}

static int bq27541_get_battery_mvolts(void)
{
        int ret = 0;
        int volt = 0;

        if (!bq27541_di) {
                return 0;
        }
        if (atomic_read(&bq27541_di->suspended) == 1) {
                return bq27541_di->batt_vol_pre;
        }

        if (oppo_vooc_get_allow_reading() == true) {
                ret = bq27541_read_i2c(bq27541_di->cmd_addr.reg_volt, &volt);
                if (ret) {
                        dev_err_ratelimited(bq27541_di->dev, "error reading voltage, ret:%d\n", ret);
                        return bq27541_di->batt_vol_pre;
                }
        } else {
                return bq27541_di->batt_vol_pre;
        }

        bq27541_di->batt_vol_pre = volt * 1000;
        return volt * 1000;
}

static int bq27541_get_battery_temperature(void)
{
        int ret = 0;
        int temp = 0;
        static int count = 0;

        if (!bq27541_di) {
                return 0;
        }
        if (atomic_read(&bq27541_di->suspended) == 1) {
                return bq27541_di->temp_pre + ZERO_DEGREE_CELSIUS_IN_TENTH_KELVIN;
        }

        if (oppo_vooc_get_allow_reading() == true) {
                ret = bq27541_read_i2c(bq27541_di->cmd_addr.reg_temp, &temp);
                if (ret) {
                        count++;
                        dev_err_ratelimited(bq27541_di->dev, "error reading temperature\n");
                        if (count > 1) {
                                count = 0;

                                bq27541_di->temp_pre = -400 - ZERO_DEGREE_CELSIUS_IN_TENTH_KELVIN;
                                return -400;
                        } else {
                                return bq27541_di->temp_pre + ZERO_DEGREE_CELSIUS_IN_TENTH_KELVIN;
                        }
                }
                count = 0;
        } else {
                return bq27541_di->temp_pre + ZERO_DEGREE_CELSIUS_IN_TENTH_KELVIN;
        }
        bq27541_di->temp_pre = temp;
        return temp + ZERO_DEGREE_CELSIUS_IN_TENTH_KELVIN;
}

static int bq27541_get_batt_remaining_capacity(void)
{
        int ret;
        int cap = 0;

        if (!bq27541_di) {
                return 0;
        }
        if (atomic_read(&bq27541_di->suspended) == 1) {
                return bq27541_di->rm_pre;
        }
        if (oppo_vooc_get_allow_reading() == true) {
                ret = bq27541_read_i2c(bq27541_di->cmd_addr.reg_rm, &cap);
                if (ret) {
                        dev_err_ratelimited(bq27541_di->dev, "error reading capacity.\n");
                        return ret;
                }
                bq27541_di->rm_pre = cap;
                return bq27541_di->rm_pre;
        } else {
                return bq27541_di->rm_pre;
        }
}

static int bq27541_get_battery_soc(void)
{
        int ret;
        int soc = 0;

        if (!bq27541_di) {
                return 50;
        }
        if (atomic_read(&bq27541_di->suspended) == 1) {
                return bq27541_di->soc_pre;
        }

        if (oppo_vooc_get_allow_reading() == true) {
                ret = bq27541_read_i2c(bq27541_di->cmd_addr.reg_soc, &soc);
                if (ret) {
                        dev_err_ratelimited(bq27541_di->dev, "error reading soc.ret:%d\n", ret);
                        goto read_soc_err;
                }
        } else {
                if (bq27541_di->soc_pre) {
                        return bq27541_di->soc_pre;
                } else {
                        return 0;
                }
        }

        soc = bq27541_soc_calibrate(soc);
        return soc;

read_soc_err:
        if (bq27541_di->soc_pre) {
                return bq27541_di->soc_pre;
        } else {
                return 0;
        }
}

static int bq27541_get_average_current(void)
{
        int ret;
        int curr = 0;

        if (!bq27541_di) {
                return 0;
        }
        if (atomic_read(&bq27541_di->suspended) == 1) {
                return -bq27541_di->current_pre;
        }

        if (oppo_vooc_get_allow_reading() == true) {
                ret = bq27541_read_i2c(bq27541_di->cmd_addr.reg_ai, &curr);
                if (ret) {
                        dev_err_ratelimited(bq27541_di->dev, "error reading current.\n");
                        return -bq27541_di->current_pre;
                }
        } else {
                return -bq27541_di->current_pre;
        }
        /* negative current */
        if (curr&0x8000) {
                curr = -((~(curr-1))&0xFFFF);
        }
        bq27541_di->current_pre = curr;
        return -curr;
}

static bool bq27541_get_battery_authenticate(void)
{
        if (!bq27541_di)
                return false;
        if (!bq27541_di->temp_pre) {
                bq27541_get_battery_temperature();
                msleep(10);
                bq27541_get_battery_temperature();
        }

        return bq27541_di->temp_pre &&
               bq27541_di->temp_pre != -400 - ZERO_DEGREE_CELSIUS_IN_TENTH_KELVIN;
}

static int bq27541_get_prev_battery_mvolts(void)
{
	if (!bq27541_di) {
		return 0;
	}

	return bq27541_di->batt_vol_pre;
}

static int bq27541_get_prev_battery_temperature(void)
{
	if (!bq27541_di) {
		return 0;
	}

	return bq27541_di->temp_pre + ZERO_DEGREE_CELSIUS_IN_TENTH_KELVIN;
}

static int bq27541_get_prev_battery_soc(void)
{
	if (!bq27541_di) {
		return 50;
	}

	return bq27541_di->soc_pre;
}

static int bq27541_get_prev_average_current(void)
{
	if (!bq27541_di) {
		return 0;
	}

	return -bq27541_di->current_pre;
}
static void bq27541_set_battery_full(bool full)
{
        /* Do nothing */
}

static struct oppo_gauge_operations bq27541_batt_gauge = {
        .get_battery_mvolts                = bq27541_get_battery_mvolts,
        .get_battery_temperature        = bq27541_get_battery_temperature,
        .get_batt_remaining_capacity = bq27541_get_batt_remaining_capacity,
        .get_battery_soc                        = bq27541_get_battery_soc,
        .get_average_current                = bq27541_get_average_current,
        .get_battery_fcc                        = bq27541_get_battery_fcc,
        .get_battery_cc                        = bq27541_get_battery_cc,
        .get_battery_soh                        = bq27541_get_battery_soh,
        .get_battery_authenticate        = bq27541_get_battery_authenticate,
        .set_battery_full                        = bq27541_set_battery_full,
	    .get_prev_battery_mvolts    = bq27541_get_prev_battery_mvolts,
	    .get_prev_battery_temperature = bq27541_get_prev_battery_temperature,
        .get_prev_battery_soc		= bq27541_get_prev_battery_soc,
	    .get_prev_average_current	= bq27541_get_prev_average_current,
};

static void gauge_set_cmd_addr(struct bms_bq27541 *di, int device_type)
{
        if (device_type == DEVICE_BQ27541) {
                di->cmd_addr.reg_cntl = BQ27541_BQ27411_REG_CNTL;
                di->cmd_addr.reg_temp = BQ27541_REG_TEMP;
                di->cmd_addr.reg_volt = BQ27541_REG_VOLT;
                di->cmd_addr.reg_flags = BQ27541_REG_FLAGS;
                di->cmd_addr.reg_nac = BQ27541_REG_NAC;
                di->cmd_addr.reg_fac = BQ27541_REG_FAC;
                di->cmd_addr.reg_rm = BQ27541_REG_RM;
                di->cmd_addr.reg_fcc = BQ27541_REG_FCC;
                di->cmd_addr.reg_ai = BQ27541_REG_AI;
                di->cmd_addr.reg_si = BQ27541_REG_SI;
                di->cmd_addr.reg_mli = BQ27541_REG_MLI;
                di->cmd_addr.reg_ap = BQ27541_REG_AP;
                di->cmd_addr.reg_soc = BQ27541_REG_SOC;
                di->cmd_addr.reg_inttemp = BQ27541_REG_INTTEMP;
                di->cmd_addr.reg_soh = BQ27541_REG_SOH;
                di->cmd_addr.flag_dsc = BQ27541_FLAG_DSC;
                di->cmd_addr.flag_fc = BQ27541_FLAG_FC;
                di->cmd_addr.cs_dlogen = BQ27541_CS_DLOGEN;
                di->cmd_addr.cs_ss = BQ27541_CS_SS;

                di->cmd_addr.reg_ar = BQ27541_REG_AR;
                di->cmd_addr.reg_artte = BQ27541_REG_ARTTE;
                di->cmd_addr.reg_tte = BQ27541_REG_TTE;
                di->cmd_addr.reg_ttf = BQ27541_REG_TTF;
                di->cmd_addr.reg_stte = BQ27541_REG_STTE;
                di->cmd_addr.reg_mltte = BQ27541_REG_MLTTE;
                di->cmd_addr.reg_ae = BQ27541_REG_AE;
                di->cmd_addr.reg_ttecp = BQ27541_REG_TTECP;
                di->cmd_addr.reg_cc = BQ27541_REG_CC;
                di->cmd_addr.reg_nic = BQ27541_REG_NIC;
                di->cmd_addr.reg_icr = BQ27541_REG_ICR;
                di->cmd_addr.reg_logidx = BQ27541_REG_LOGIDX;
                di->cmd_addr.reg_logbuf = BQ27541_REG_LOGBUF;
                di->cmd_addr.reg_dod0 = BQ27541_REG_DOD0;

                di->cmd_addr.subcmd_cntl_status = BQ27541_SUBCMD_CTNL_STATUS;
                di->cmd_addr.subcmd_device_type = BQ27541_SUBCMD_DEVCIE_TYPE;
                di->cmd_addr.subcmd_fw_ver = BQ27541_SUBCMD_FW_VER;
                di->cmd_addr.subcmd_dm_code = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.subcmd_prev_macw = BQ27541_SUBCMD_PREV_MACW;
                di->cmd_addr.subcmd_chem_id = BQ27541_SUBCMD_CHEM_ID;
                di->cmd_addr.subcmd_set_hib = BQ27541_SUBCMD_SET_HIB;
                di->cmd_addr.subcmd_clr_hib = BQ27541_SUBCMD_CLR_HIB;
                di->cmd_addr.subcmd_set_cfg = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.subcmd_sealed = BQ27541_SUBCMD_SEALED;
                di->cmd_addr.subcmd_reset = BQ27541_SUBCMD_RESET;
                di->cmd_addr.subcmd_softreset = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.subcmd_exit_cfg = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.subcmd_enable_dlog = BQ27541_SUBCMD_ENABLE_DLOG;
                di->cmd_addr.subcmd_disable_dlog = BQ27541_SUBCMD_DISABLE_DLOG;
                di->cmd_addr.subcmd_enable_it = BQ27541_SUBCMD_ENABLE_IT;
                di->cmd_addr.subcmd_disable_it = BQ27541_SUBCMD_DISABLE_IT;

                di->cmd_addr.subcmd_hw_ver = BQ27541_SUBCMD_HW_VER;
                di->cmd_addr.subcmd_df_csum = BQ27541_SUBCMD_DF_CSUM;
                di->cmd_addr.subcmd_bd_offset = BQ27541_SUBCMD_BD_OFFSET;
                di->cmd_addr.subcmd_int_offset = BQ27541_SUBCMD_INT_OFFSET;
                di->cmd_addr.subcmd_cc_ver = BQ27541_SUBCMD_CC_VER;
                di->cmd_addr.subcmd_ocv = BQ27541_SUBCMD_OCV;
                di->cmd_addr.subcmd_bat_ins = BQ27541_SUBCMD_BAT_INS;
                di->cmd_addr.subcmd_bat_rem = BQ27541_SUBCMD_BAT_REM;
                di->cmd_addr.subcmd_set_slp = BQ27541_SUBCMD_SET_SLP;
                di->cmd_addr.subcmd_clr_slp = BQ27541_SUBCMD_CLR_SLP;
                di->cmd_addr.subcmd_fct_res = BQ27541_SUBCMD_FCT_RES;
                di->cmd_addr.subcmd_cal_mode = BQ27541_SUBCMD_CAL_MODE;
        } else {                /*device_bq27411*/
                di->cmd_addr.reg_cntl = BQ27411_REG_CNTL;
                di->cmd_addr.reg_temp = BQ27411_REG_TEMP;
                di->cmd_addr.reg_volt = BQ27411_REG_VOLT;
                di->cmd_addr.reg_flags = BQ27411_REG_FLAGS;
                di->cmd_addr.reg_nac = BQ27411_REG_NAC;
                di->cmd_addr.reg_fac = BQ27411_REG_FAC;
                di->cmd_addr.reg_rm = BQ27411_REG_RM;
                di->cmd_addr.reg_fcc = BQ27411_REG_FCC;
                di->cmd_addr.reg_ai = BQ27411_REG_AI;
                di->cmd_addr.reg_si = BQ27411_REG_SI;
                di->cmd_addr.reg_mli = BQ27411_REG_MLI;
                di->cmd_addr.reg_ap = BQ27411_REG_AP;
                di->cmd_addr.reg_soc = BQ27411_REG_SOC;
                di->cmd_addr.reg_inttemp = BQ27411_REG_INTTEMP;
                di->cmd_addr.reg_soh = BQ27411_REG_SOH;
                di->cmd_addr.flag_dsc = BQ27411_FLAG_DSC;
                di->cmd_addr.flag_fc = BQ27411_FLAG_FC;
                di->cmd_addr.cs_dlogen = BQ27411_CS_DLOGEN;
                di->cmd_addr.cs_ss = BQ27411_CS_SS;
                /*bq27541 external standard cmds*/
                di->cmd_addr.reg_ar = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.reg_artte = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.reg_tte = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.reg_ttf = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.reg_stte = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.reg_mltte = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.reg_ae = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.reg_ttecp = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.reg_cc = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.reg_nic = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.reg_icr = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.reg_logidx = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.reg_logbuf = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.reg_dod0 = BQ27541_BQ27411_CMD_INVALID;

                di->cmd_addr.subcmd_cntl_status = BQ27411_SUBCMD_CNTL_STATUS;
                di->cmd_addr.subcmd_device_type = BQ27411_SUBCMD_DEVICE_TYPE;
                di->cmd_addr.subcmd_fw_ver = BQ27411_SUBCMD_FW_VER;
                di->cmd_addr.subcmd_dm_code = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.subcmd_prev_macw = BQ27411_SUBCMD_PREV_MACW;
                di->cmd_addr.subcmd_chem_id = BQ27411_SUBCMD_CHEM_ID;
                di->cmd_addr.subcmd_set_hib = BQ27411_SUBCMD_SET_HIB;
                di->cmd_addr.subcmd_clr_hib = BQ27411_SUBCMD_CLR_HIB;
                di->cmd_addr.subcmd_set_cfg = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.subcmd_sealed = BQ27411_SUBCMD_SEALED;
                di->cmd_addr.subcmd_reset = BQ27411_SUBCMD_RESET;
                di->cmd_addr.subcmd_softreset = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.subcmd_exit_cfg = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.subcmd_enable_dlog = BQ27411_SUBCMD_ENABLE_DLOG;
                di->cmd_addr.subcmd_disable_dlog = BQ27411_SUBCMD_DISABLE_DLOG;
                di->cmd_addr.subcmd_enable_it = BQ27411_SUBCMD_ENABLE_IT;
                di->cmd_addr.subcmd_disable_it = BQ27411_SUBCMD_DISABLE_IT;
                /*bq27541 external sub cmds*/
                di->cmd_addr.subcmd_hw_ver = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.subcmd_df_csum = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.subcmd_bd_offset = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.subcmd_int_offset = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.subcmd_cc_ver = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.subcmd_ocv = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.subcmd_bat_ins = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.subcmd_bat_rem = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.subcmd_set_slp = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.subcmd_clr_slp = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.subcmd_fct_res = BQ27541_BQ27411_CMD_INVALID;
                di->cmd_addr.subcmd_cal_mode = BQ27541_BQ27411_CMD_INVALID;
        }
}

static int bq27541_read_control(int command, int *value)
{
	int ret;

	ret = bq27541_cntl_cmd(BQ27541_BQ27411_SUBCMD_CTNL_STATUS);
	if (ret < 0)
		return ret;
	udelay(66);
	ret = bq27541_cntl_cmd(command);
	if (ret < 0)
		return ret;
	udelay(66);
	return bq27541_read_i2c(BQ27541_BQ27411_REG_CNTL, value);
}

static int bq27541_hw_config(struct bms_bq27541 *di)
{
	int ret, device_type, fw_ver;

	ret = bq27541_read_control(BQ27541_BQ27411_SUBCMD_DEVICE_TYPE, &device_type);
	if (ret)
		return ret;
	udelay(66);
	ret = bq27541_read_control(BQ27541_BQ27411_SUBCMD_FW_VER, &fw_ver);
	if (ret)
		return ret;

	switch (device_type) {
	case DEVICE_TYPE_BQ27411:
		di->device_type = DEVICE_BQ27411;
		break;
	case DEVICE_TYPE_BQ27541:
		di->device_type = DEVICE_BQ27541;
		ret = bq27541_cntl_cmd(BQ27541_BQ27411_SUBCMD_CTNL_STATUS);
		if (ret < 0)
			return ret;
		udelay(66);
		ret = bq27541_cntl_cmd(BQ27541_BQ27411_SUBCMD_ENABLE_IT);
		if (ret < 0)
			return ret;
		break;
	default:
		dev_err(di->dev, "unsupported gauge ID %#x\n", device_type);
		return -ENODEV;
	}

	gauge_set_cmd_addr(di, di->device_type);
	dev_info(di->dev, "gauge ID %#x, firmware %#x\n", device_type, fw_ver);
	return 0;
}

static void bq27541_parse_dt(struct bms_bq27541 *di)
{
        struct device_node *node = di->dev->of_node;

        di->modify_soc_smooth = of_property_read_bool(node, "qcom,modify-soc-smooth");
}

static int sealed(void)
{
        /*    return control_cmd_read(di, CONTROL_STATUS) & (1 << 13);*/
        int value = 0;

        if (bq27541_cntl_cmd(CONTROL_STATUS) < 0)
                return -EIO;
        /*    bq27541_cntl_cmd(di, CONTROL_STATUS);*/
        usleep_range(10000, 10000);
        if (bq27541_read_i2c(CONTROL_STATUS, &value) < 0)
                return -EIO;
        /*    chg_debug(" REG_CNTL: 0x%x\n", value); */

        if (bq27541_di->device_type == DEVICE_BQ27541) {
                return value & BIT(14);
        } else if (bq27541_di->device_type == DEVICE_BQ27411) {
                return value & BIT(13);
        } else {
                return 1;
        }
}

static int seal(void)
{
        int i = 0;

        if (sealed() > 0) {
                pr_debug("bq27541/27411 sealed\n");
                return 1;
        }
        bq27541_cntl_cmd(SEAL_SUBCMD);
        usleep_range(10000, 10000);
        for (i = 0;i < SEAL_POLLING_RETRY_LIMIT;i++) {
                if (sealed() > 0) {
                        return 1;
                }
                usleep_range(10000, 10000);
        }
        return 0;
}

static int unseal(u32 key)
{
        int i = 0;

        if (!sealed()) {
                goto out;
        }
        if (bq27541_di->device_type == DEVICE_BQ27541) {
                /*    bq27541_write(CONTROL_CMD, key & 0xFFFF, false, di);*/
                bq27541_cntl_cmd(0x1115);
                usleep_range(10000, 10000);
                /*    bq27541_write(CONTROL_CMD, (key & 0xFFFF0000) >> 16, false, di);*/
                bq27541_cntl_cmd(0x1986);
                usleep_range(10000, 10000);
        }
        else if (bq27541_di->device_type == DEVICE_BQ27411) {
                /*    bq27541_write(CONTROL_CMD, key & 0xFFFF, false, di);*/
                bq27541_cntl_cmd(0x8000);
                usleep_range(10000, 10000);
                /*    bq27541_write(CONTROL_CMD, (key & 0xFFFF0000) >> 16, false, di);*/
                bq27541_cntl_cmd(0x8000);
                usleep_range(10000, 10000);
        }
        bq27541_cntl_cmd(0xffff);
        usleep_range(10000, 10000);
        bq27541_cntl_cmd(0xffff);
        usleep_range(10000, 10000);

        while (i < SEAL_POLLING_RETRY_LIMIT) {
                i++;
                if (!sealed()) {
                        break;
                }
                usleep_range(10000, 10000);
        }

out:
        chg_debug("bq27541 : i=%d\n", i);

        if (i == SEAL_POLLING_RETRY_LIMIT) {
                pr_err("bq27541 failed\n");
                return 0;
        } else {
                return 1;
        }
}

static int bq27411_write_block_data_cmd(struct bms_bq27541 *di,
                                int block_id, u8 reg_addr, u8 new_value)
{
        int rc = 0;
        u8 old_value = 0, old_csum = 0, new_csum = 0;
        /*u8 new_csum_test = 0, csum_temp = 0;*/

        usleep_range(1000, 1000);
        rc = bq27541_i2c_txsubcmd(BQ27411_DATA_CLASS_ACCESS, block_id);
        if (rc)
                return rc;
        usleep_range(10000, 10000);
        rc = bq27541_read_i2c_onebyte(reg_addr, &old_value);
        if (rc) {
                pr_err("%s read reg_addr = 0x%x fail\n", __func__, reg_addr);
                return 1;
        }
        if (old_value == new_value) {
                return 0;
        }
        usleep_range(1000, 1000);
        rc = bq27541_read_i2c_onebyte(BQ27411_CHECKSUM_ADDR, &old_csum);
        if (rc) {
                pr_err("%s read checksum fail\n", __func__);
                return 1;
        }
        usleep_range(1000, 1000);
        rc = bq27541_i2c_txsubcmd_onebyte(reg_addr, new_value);
        if (rc)
                return rc;
        usleep_range(1000, 1000);
        new_csum = (old_value + old_csum - new_value) & 0xff;
/*
        csum_temp = (255 - old_csum - old_value) % 256;
        new_csum_test = 255 - ((csum_temp + new_value) % 256);
*/
        usleep_range(1000, 1000);
        return bq27541_i2c_txsubcmd_onebyte(BQ27411_CHECKSUM_ADDR, new_csum);
}

static int bq27411_enable_config_mode(struct bms_bq27541 *di, bool enable)
{
	int i, rc, mode;

	rc = bq27541_cntl_cmd(enable ? BQ27411_SUBCMD_SET_CFG :
			      BQ27411_SUBCMD_EXIT_CFG);
	if (rc)
		return rc;
	usleep_range(1000, 1500);

	for (i = 0; i < BQ27411_CONFIG_MODE_POLLING_LIMIT; i++) {
		rc = bq27541_read_i2c(BQ27411_SUBCMD_CONFIG_MODE, &mode);
		if (rc)
			return rc;
		if (!!(mode & BIT(4)) == enable)
			return 0;
		msleep(50);
	}
	dev_err(di->dev, "gauge config mode %d timed out\n", enable);
	return -ETIMEDOUT;
}

static int bq27411_write_soc_smooth_parameter(struct bms_bq27541 *di, bool is_powerup)
{
        int rc = 0;
        u8 dead_band_val = 0, op_cfgb_val = 0, dodat_val = 0;

        if (is_powerup) {
                dead_band_val = BQ27411_CC_DEAD_BAND_POWERUP_VALUE;
                op_cfgb_val = BQ27411_OPCONFIGB_POWERUP_VALUE;
                dodat_val = BQ27411_DODATEOC_POWERUP_VALUE;
        } else {        /*shutdown */
                dead_band_val = BQ27411_CC_DEAD_BAND_SHUTDOWN_VALUE;
                op_cfgb_val = BQ27411_OPCONFIGB_SHUTDOWN_VALUE;
                dodat_val = BQ27411_DODATEOC_SHUTDOWN_VALUE;
        }

        /*enter config mode */
        rc = bq27411_enable_config_mode(di, true);
        if (rc) {
                pr_err("%s enable config mode fail\n", __func__);
                return 1;
        }
        /*enable block data control */
        rc = bq27541_i2c_txsubcmd_onebyte(BQ27411_BLOCK_DATA_CONTROL, 0x00);
        if (rc)
                goto exit_config_mode;

        usleep_range(5000, 5000);
        /* step1: update cc-dead-band */
        rc = bq27411_write_block_data_cmd(di, BQ27411_CC_DEAD_BAND_ID,
                        BQ27411_CC_DEAD_BAND_ADDR, dead_band_val);
        if (rc) {
                pr_err("%s cc_dead_band fail\n", __func__);
                goto exit_config_mode;
        }
        /* step2: update opconfigB */
        rc = bq27411_write_block_data_cmd(di, BQ27411_OPCONFIGB_ID,
                        BQ27411_OPCONFIGB_ADDR, op_cfgb_val);
        if (rc) {
                pr_err("%s opconfigB fail\n", __func__);
                goto exit_config_mode;
        }
        /* step3: update dodateoc */
        rc = bq27411_write_block_data_cmd(di, BQ27411_DODATEOC_ID,
                        BQ27411_DODATEOC_ADDR, dodat_val);
        if (rc) {
                pr_err("%s dodateoc fail\n", __func__);
                goto exit_config_mode;
        }
        return bq27411_enable_config_mode(di, false);

exit_config_mode:
        bq27411_enable_config_mode(di, false);
        return 1;
}

static void bq27411_modify_soc_smooth_parameter(struct bms_bq27541 *di, bool is_powerup)
{
        int rc = 0;
        int attempt;

        if (di->modify_soc_smooth == false || di->device_type == DEVICE_BQ27541) {
                return;
        }

        pr_debug("%s begin\n", __func__);
        if (sealed()) {
                if (!unseal(BQ27411_UNSEAL_KEY)) {
                        return;
                } else {
                        msleep(50);
                }
        }
        for (attempt = 0; attempt < 2; attempt++) {
                rc = bq27411_write_soc_smooth_parameter(di, is_powerup);
                if (!rc)
                        break;
        }
        if (rc)
                dev_warn(di->dev, "could not update SOC smoothing parameters: %d\n", rc);

        usleep_range(1000, 1000);
        if (sealed() == 0) {
                usleep_range(1000, 1000);
                seal();
        }
        pr_debug("%s end\n", __func__);
}

static void register_gauge_devinfo(struct bms_bq27541 *di)
{
        int ret = 0;
        char *version;
        char *manufacture;

        switch (di->device_type) {
        case DEVICE_BQ27541:
                version = "bq27541";
                manufacture = "TI";
                break;
        case DEVICE_BQ27411:
                version = "bq27411";
                manufacture = "TI";
                break;
        default:
                version = "unknown";
                manufacture = "UNKNOWN";
                break;
        }
        ret = register_device_proc("gauge", version, manufacture);
        if (ret) {
                pr_err("register_gauge_devinfo fail\n");
        }
}

static void bq27541_reset(struct i2c_client *client)
{
        int ui_soc = oppo_chg_get_ui_soc();

        if (bq27541_batt_gauge.get_battery_mvolts() <= 3300 * 1000
                        && bq27541_batt_gauge.get_battery_mvolts() > 2500 * 1000
                        && ui_soc == 0
                        && bq27541_batt_gauge.get_battery_temperature() > 150) {
                if (!unseal(BQ27541_UNSEAL_KEY)) {
                        pr_err("bq27541 unseal fail !\n");
                        return;
                }
                chg_debug("bq27541 unseal OK vol = %d, ui_soc = %d, temp = %d!\n", bq27541_batt_gauge.get_battery_mvolts(),
                    ui_soc, bq27541_batt_gauge.get_battery_temperature());

                if (bq27541_di->device_type == DEVICE_BQ27541) {
                        bq27541_cntl_cmd(BQ27541_RESET_SUBCMD);
                } else if (bq27541_di->device_type == DEVICE_BQ27411) {
                        bq27541_cntl_cmd(BQ27411_RESET_SUBCMD);  /*  27411  */
                }
                msleep(50);

                if (bq27541_di->device_type == DEVICE_BQ27411) {
                        if (!seal()) {
                                pr_err("bq27411 seal fail\n");
                        }
                }
                msleep(150);
                chg_debug("bq27541_reset, point = %d\r\n", bq27541_batt_gauge.get_battery_soc());
        } else if (bq27541_di) {
                bq27411_modify_soc_smooth_parameter(bq27541_di, false);
        }
}

static int bq27541_pm_resume(struct device *dev)
{
        if (!bq27541_di) {
                return 0;
        }
        atomic_set(&bq27541_di->suspended, 0);
        bq27541_get_battery_soc();

        return 0;
}

static int bq27541_pm_suspend(struct device *dev)
{
        if (!bq27541_di) {
                return 0;
        }
        atomic_set(&bq27541_di->suspended, 1);

        return 0;
}

static const struct dev_pm_ops bq27541_pm_ops = {
        .resume                = bq27541_pm_resume,
        .suspend                = bq27541_pm_suspend,
};

static int bq27541_driver_probe(struct i2c_client *client, const struct i2c_device_id *id)
{
        struct bms_bq27541 *di;
        struct oppo_gauge_chip *chip;
        int ret;

        if (!i2c_check_functionality(client->adapter, I2C_FUNC_SMBUS_WORD_DATA |
                                     I2C_FUNC_SMBUS_BYTE_DATA))
                return -EOPNOTSUPP;
        di = devm_kzalloc(&client->dev, sizeof(*di), GFP_KERNEL);
        if (!di) {
                dev_err(&client->dev, "failed to allocate device info data\n");
                return -ENOMEM;
        }

        i2c_set_clientdata(client, di);
        di->dev = &client->dev;
        di->client = client;
        atomic_set(&di->suspended, 0);
        new_client = client;
        bq27541_parse_dt(di);
        ret = bq27541_hw_config(di);
        if (ret) {
                dev_err(&client->dev, "gauge identification failed: %d\n", ret);
                new_client = NULL;
                return ret;
        }
        di->soc_pre = 50;
        di->batt_vol_pre = 3800000;
        di->current_pre = 0;
        bq27541_di = di;
        bq27411_modify_soc_smooth_parameter(di, true);

        chip = devm_kzalloc(&client->dev,
                        sizeof(struct oppo_gauge_chip), GFP_KERNEL);
        if (!chip) {
                pr_err("kzalloc() failed.\n");
                new_client = NULL;
                bq27541_di = NULL;
                return -ENOMEM;
        }

        chip->client = client;
        chip->dev = &client->dev;
        chip->gauge_ops = &bq27541_batt_gauge;
        chip->device_type = bq27541_di->device_type;
        oppo_gauge_init(chip);
        register_gauge_devinfo(di);

        chg_debug(" success\n");
        return 0;
}
/**********************************************************
  *
  *   [platform_driver API]
  *
  *********************************************************/

static const struct of_device_id bq27541_match[] = {
        { .compatible = "oppo,bq27541-battery"},
        { },
};

static const struct i2c_device_id bq27541_id[] = {
        { "bq27541-battery", 0},
        {},
};
MODULE_DEVICE_TABLE(i2c, bq27541_id);

static struct i2c_driver bq27541_i2c_driver = {
        .driver                = {
                .name = "bq27541-battery",
                .suppress_bind_attrs = true,
                .owner        = THIS_MODULE,
                .of_match_table = bq27541_match,
                .pm                = &bq27541_pm_ops,
        },
        .probe                = bq27541_driver_probe,
        .shutdown        = bq27541_reset,
        .id_table        = bq27541_id,
};
/*----------------------------------------------------------------------------*/
/*static void  bq27541_exit(void)
{
        i2c_del_driver(&bq27541_i2c_driver);
}*/
/*----------------------------------------------------------------------------*/

module_i2c_driver(bq27541_i2c_driver);
MODULE_DESCRIPTION("Driver for bq27541 charger chip");
MODULE_LICENSE("GPL v2");
