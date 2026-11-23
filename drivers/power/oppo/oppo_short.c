/**********************************************************************************
* Copyright (c)  2017-2019  Guangdong OPPO Mobile Comm Corp., Ltd
* VENDOR_EDIT
* Description: For short circuit battery check
* Version   : 1.0
* Date      : 2017-10-01
* Author    : SJC@PhoneSW.BSP
* ------------------------------ Revision History: --------------------------------
* <version>       <date>        	<author>              		<desc>
* Revision 1.0    2017-10-01  	SJC@PhoneSW.BSP    		Created for new architecture
***********************************************************************************/
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/sort.h>
#include <linux/ktime.h>
#include <soc/oppo/boot_mode.h>

#include "oppo_charger.h"
#include "oppo_short.h"

#define OPPO_CHG_UPDATE_INTERVAL_SEC	5

#ifdef CONFIG_OPPO_SHORT_C_BATT_CHECK
static int short_c_battery_status = SHORT_C_BATT_STATUS__NORMAL;
static int short_c_switch_status = SHORT_C_BATT_SW_STATUS__OFF;
static int short_c_feature_sw_status = SHORT_C_BATT_FEATURE_SW_STATUS__ON;
static int short_c_feature_hw_status = SHORT_C_BATT_FEATURE_HW_STATUS__OFF;
static int __init oppo_short_c_battery_status_init(char *str)
{
	if (kstrtoint(str, 10, &short_c_battery_status))
		pr_warn("invalid short_c_battery_status\n");
	return 1;
}
__setup("short_c_battery_status=", oppo_short_c_battery_status_init);

static int __init oppo_short_c_switch_status_init(char *str)
{
	if (kstrtoint(str, 10, &short_c_switch_status))
		pr_warn("invalid short_c_switch_status\n");
	return 1;
}
__setup("short_c_switch_status=", oppo_short_c_switch_status_init);

static int __init oppo_short_c_feature_sw_status_init(char *str)
{
	if (kstrtoint(str, 10, &short_c_feature_sw_status))
		pr_warn("invalid short_c_feature_sw_status\n");
	return 1;
}
__setup("short_c_feature_sw_status=", oppo_short_c_feature_sw_status_init);

static int __init oppo_short_c_feature_hw_status_init(char *str)
{
	if (kstrtoint(str, 10, &short_c_feature_hw_status))
		pr_warn("invalid short_c_feature_hw_status\n");
	return 1;
}
__setup("short_c_feature_hw_status=", oppo_short_c_feature_hw_status_init);

int oppo_short_c_batt_err_code_init(void)
{
	return short_c_battery_status;
}

int oppo_short_c_batt_chg_switch_init(void)
{
	return short_c_switch_status;
}

int oppo_short_c_batt_feature_sw_status_init(void)
{
	return short_c_feature_sw_status;
}

int oppo_short_c_batt_feature_hw_status_init(void)
{
	return short_c_feature_hw_status;
}

/* R11 and R11s ship the same sys_bad_battery_config thresholds. */
void oppo_short_c_batt_init(struct oppo_chg_chip *chip)
{
	struct short_c_batt_data *state = &chip->short_c_batt;

	state->batt_chging_cycle_threshold = 500;
	state->cv_timer1 = 5400 / OPPO_CHG_UPDATE_INTERVAL_SEC;
	state->full_timer2 = 1500 / OPPO_CHG_UPDATE_INTERVAL_SEC;
	state->full_timer3 = 1200 / OPPO_CHG_UPDATE_INTERVAL_SEC;
	state->full_timer4 = 2400 / OPPO_CHG_UPDATE_INTERVAL_SEC;
	state->full_timer5 = 300 / OPPO_CHG_UPDATE_INTERVAL_SEC;
	state->cool_temp_rbatt = 600;
	state->little_cool_temp_rbatt = 450;
	state->normal_temp_rbatt = 300;
	state->full_delta_vbatt1_mv = 8;
	state->full_delta_vbatt2_mv = 14;
	state->ex2_lower_ibatt_ma = 10;
	state->ex2_low_ibatt_ma = 20;
	state->ex2_high_ibatt_ma = 50;
	state->ex2_lower_ibatt_count = 10;
	state->ex2_low_ibatt_count = 20;
	state->ex2_high_ibatt_count = 3;
}

static int oppo_cmpint(const void *a, const void *b)
{
	int x = *(const int *)a, y = *(const int *)b;

	return (x > y) - (x < y);
}

bool oppo_short_c_batt_is_prohibit_chg(struct oppo_chg_chip *chip)
{
	if (!chip)
		return false;

	if (chip->short_c_batt.limit_chg) {
		pr_debug("limit chg!\n");
		return true;
	}

	if (chip->short_c_batt.is_feature_sw_on == SHORT_C_BATT_FEATURE_SW_STATUS__OFF)
		return false;

	if (chip->short_c_batt.is_switch_on) {
		if (chip->short_c_batt.err_code == SHORT_C_BATT_STATUS__CV_ERR_CODE1
				|| chip->short_c_batt.err_code == SHORT_C_BATT_STATUS__FULL_ERR_CODE2
				|| chip->short_c_batt.err_code == SHORT_C_BATT_STATUS__FULL_ERR_CODE3
				|| chip->short_c_batt.err_code == SHORT_C_BATT_STATUS__DYNAMIC_ERR_CODE4
				|| chip->short_c_batt.err_code == SHORT_C_BATT_STATUS__DYNAMIC_ERR_CODE5)
			return true;
	}

	return false;
}

bool oppo_short_c_batt_is_disable_rechg(struct oppo_chg_chip *chip)
{
	if (!chip)
		return false;

	if (chip->short_c_batt.limit_rechg) {
		pr_debug("limit rechg!\n");
		return true;
	}

	if (chip->short_c_batt.is_feature_sw_on == SHORT_C_BATT_FEATURE_SW_STATUS__OFF)
		return false;

	return chip->short_c_batt.disable_rechg;
}

static void oppo_short_c_batt_set_disable_rechg(struct oppo_chg_chip *chip, bool disable)
{
	chip->short_c_batt.disable_rechg = disable;
}

bool oppo_short_c_batt_get_cv_status(struct oppo_chg_chip *chip)
{
	return chip && chip->short_c_batt.cv_satus;
}

static void oppo_short_log_fault(struct oppo_chg_chip *chip, int code,
				 int temp1, int temp2, int mv1, int mv2, int seconds)
{
	dev_warn_ratelimited(chip->dev,
		"battery short check %d: temp=%d/%d voltage=%d/%d mV elapsed=%d s\n",
		code, temp1, temp2, mv1, mv2, seconds);
}

#define INVALID_CODE								INVALID_DATA
#define EXIT_CODE__OVER_DELTA_TEMP_IN_TIMER3		1
#define EXIT_CODE__TIMER4_OVERFLOW				2
#define EXIT_CODE__OVER_DELTA_TEMP_IN_TIMER4		3
#define EXIT_CODE__EX2_OVER_LOW_IBATT			5
#define EXIT_CODE__EX2_OVER_HIGH_IBATT			6
#define EXIT_CODE__EX2_OVER_LOWER_IBATT			7
#define EXIT_CODE__EX5_OUT_OF_TEMP_0_45			11
#define EXIT_CODE__OVER_RBATT						12
#define EXIT_CODE__NOT_OVER_RBATT					100
#define EXIT_CODE__TIMER3_OVERFLOW_INFO			101

static void oppo_short_log_exit(int code, int temp1, int temp2, int vbatt1, int vbatt2)
{
	pr_debug("battery short check exit %d: temp=%d/%d readings=%d/%d\n",
		 code, temp1, temp2, vbatt1, vbatt2);
}

/* Use the highest voltage in a window of 30 low-current samples. */
static int oppo_short_c_batt_get_average_vbatt_mv(struct oppo_chg_chip *chip, bool reset)
{
	static int valid_vbatt_count = 0;
	static int buf[30] = {0};
	static int avg_vbatt_mv = 0;
	int i;

	if (reset == true) {
		valid_vbatt_count = 0;
		avg_vbatt_mv = 0;
		return 0;
	}

	if (abs(chip->icharging) < 10) {
		if (valid_vbatt_count == 0) {
			for (i = 0; i < ARRAY_SIZE(buf); i++)
				buf[i] = chip->batt_volt;
		}
		if (valid_vbatt_count < ARRAY_SIZE(buf))
			buf[valid_vbatt_count] = chip->batt_volt;
		valid_vbatt_count++;
	}
	/* 2017-12-18 use the max value instead of avg value */
	if (valid_vbatt_count == ARRAY_SIZE(buf)) {
		avg_vbatt_mv = 0;
		sort(buf, ARRAY_SIZE(buf), sizeof(buf[0]), oppo_cmpint, NULL);
		avg_vbatt_mv = buf[ARRAY_SIZE(buf) - 1];
		valid_vbatt_count = 0;
	}

	return avg_vbatt_mv;
}

#define INPUT_LIMIT_MA_THRESHOLD	900
#define CV_IBATT_MA_THRESHOLD		300
#define CV_PRE_CHECK_COUNT		5
#define CV_DELTA_IBATT_COUNT		10
#define CV_DELTA_IBATT_MA_THRESHOLD	50

#define CV_ITERM_COUNT				3
#define CV_VBATT_COUNT				10

#define LITTLE_COLD_TEMP_THRESHOLD	20
#define COOL_TEMP_THRESHOLD		120
#define NORMAL_TEMP_THRESHOLD	250
#define WARM_TEMP_THRESHOLD		430
#define DELTA_TEMP_THRESHOLD		50

#define INVALID_TEMP				INVALID_DATA

/*
 * OppoPowerMonitor maintained four rolling five-sample averages for the
 * two post-charge timers and the two temperature bands. Keep observations
 * for this battery in RAM and discard stale bands after 30 days.
 */
static void oppo_short_check_voltage_drop(struct oppo_chg_chip *chip,
					  bool second_timer, int temp1,
					  int initial_mv, int final_mv)
{
	struct short_c_batt_data *state = &chip->short_c_batt;
	bool warm = chip->temperature > COOL_TEMP_THRESHOLD;
	struct short_c_voltage_history *hist = &state->history[warm][second_timer];
	int limit = second_timer ? state->full_delta_vbatt2_mv : state->full_delta_vbatt1_mv;
	int margin = second_timer ? 8 : 4;
	int drop = initial_mv - final_mv;
	time64_t now = ktime_get_boottime_seconds();
	unsigned int i;
	int sum = 0;

	if (now - state->history_updated[warm] > 30LL * 24 * 60 * 60)
		memset(state->history[warm], 0, sizeof(state->history[warm]));

	for (i = 0; i < hist->count; i++)
		sum += hist->samples[i];

	if (hist->count && drop > limit && drop - sum / (int)hist->count > margin) {
		state->err_code = second_timer ? SHORT_C_BATT_STATUS__DYNAMIC_ERR_CODE5 :
						SHORT_C_BATT_STATUS__DYNAMIC_ERR_CODE4;
		oppo_short_log_fault(chip, state->err_code, temp1, chip->temperature,
				     initial_mv, final_mv, INVALID_CODE);
		return;
	}

	if (drop < 0 || state->err_code != SHORT_C_BATT_STATUS__NORMAL)
		return;

	hist->samples[hist->next] = drop;
	hist->next = (hist->next + 1) % ARRAY_SIZE(hist->samples);
	if (hist->count < ARRAY_SIZE(hist->samples))
		hist->count++;
	state->history_updated[warm] = now;
}

void oppo_chg_short_c_battery_check(struct oppo_chg_chip *chip)
{
	static int cv_pre_check_count = 0;
	static int cv_timer1_count = 0;
	//static int cv_timer1_count_limit = 0;
	static int cv_delta_ibatt_count = 0;
	static int cv_temp = INVALID_TEMP;

	static int cv_iterm_count = 0;
	static int cv_avg_vbatt = 0;
	static int cv_vbatt_count = 0;

	static int full_over_10ma_count = 0;
	static int full_over_20ma_count = 0;
	static int full_over_50ma_count = 0;
	static int full_timer2_count = 0;
	static int full_timer3_count = 0;
	static int full_timer4_count = 0;
	static int full_timer5_count = 0;
	static int full_vbatt1 = 0;
	static int full_temp1 = INVALID_TEMP;
	int full_vbatt_n;
	int full_vbatt_2;
	int rbatt;

	static int pre_icharging = 0;
	static bool exit_check_status = false;

	if (!chip || !chip->chg_ops)
		return;

	if (chip->short_c_batt.short_c_bat_cv_mv == -EINVAL
			|| chip->limits.short_c_bat_vfloat_mv == -EINVAL
			|| chip->limits.short_c_bat_fastchg_current_ma == -EINVAL)
		return;

	/*If this feature is OFF, clear anything about charging control and goto cv_reset for doing nothing*/
	if (chip->short_c_batt.is_feature_sw_on == SHORT_C_BATT_FEATURE_SW_STATUS__OFF) {
		chip->short_c_batt.err_code = SHORT_C_BATT_STATUS__NORMAL;
		goto cv_reset;
	}

	if (chip->charger_type == POWER_SUPPLY_TYPE_USB_DCP &&
	    !qpnp_is_power_off_charging() && chip->boot_mode != MSM_BOOT_MODE__NORMAL)
		return;

	if (chip->charger_type != POWER_SUPPLY_TYPE_USB_DCP) {
		pr_debug("chip->charger_type != POWER_SUPPLY_TYPE_USB_DCP\n");
		goto exit_check_reset;
	}

	/* complete this check */
	if (exit_check_status == true) {
		goto cv_reset;
	}

	if ((chip->chg_ops->get_dyna_aicl_result)
			&& (chip->chg_ops->get_dyna_aicl_result(chip) < INPUT_LIMIT_MA_THRESHOLD)) {
		pr_debug("get_dyna_aicl_result[%d]\n", chip->chg_ops->get_dyna_aicl_result(chip));
		goto cv_reset;
	}

	if (!chip->batt_exist || !chip->mmi_chg) {
		goto cv_reset;
	}

	/* known the battery status, no need to check */
	if (chip->short_c_batt.err_code == SHORT_C_BATT_STATUS__CV_ERR_CODE1
			|| (chip->short_c_batt.err_code == SHORT_C_BATT_STATUS__FULL_ERR_CODE2
				&& chip->batt_full != true) //set errcode2 at the 1st time, need to check errcode3
			|| chip->short_c_batt.err_code == SHORT_C_BATT_STATUS__FULL_ERR_CODE3
			|| (chip->short_c_batt.err_code == SHORT_C_BATT_STATUS__DYNAMIC_ERR_CODE4
				&& chip->batt_full != true) //set errcode4 at the 1st time, need to check errcode3
			|| chip->short_c_batt.err_code == SHORT_C_BATT_STATUS__DYNAMIC_ERR_CODE5) {
		pr_debug("exit_check, errcode[%d]\n", chip->short_c_batt.err_code);
		exit_check_status = true;
		return;
	}

	if (chip->temperature <= LITTLE_COLD_TEMP_THRESHOLD || chip->temperature > WARM_TEMP_THRESHOLD) {//0~45
		pr_debug("temperature[%d]\n", chip->temperature);
		if (oppo_short_c_batt_get_cv_status(chip) == true) {
			oppo_short_log_exit(EXIT_CODE__EX5_OUT_OF_TEMP_0_45,
					INVALID_CODE, chip->temperature, INVALID_CODE, INVALID_CODE);
			pr_debug("don't exit_check, temperature[%d]\n", chip->temperature);
			pr_debug("don't exit_check, out of temp\n");
			goto cv_reset;
		} else {
			goto cv_reset;
		}
	}

	if (chip->short_c_batt.in_idle == false) {
		pr_debug("don't exit_check, idle false\n");
		goto cv_reset;
	}

	/* delta vbatt check after full */
	if (chip->batt_full == true && chip->chging_on == false
			&& chip->charging_state == CHARGING_STATUS_FULL) {
		chip->short_c_batt.cv_satus = true;
		if (chip->icharging > chip->short_c_batt.ex2_lower_ibatt_ma)
			full_over_10ma_count++;
		else
			full_over_10ma_count = 0;
		if (chip->icharging > chip->short_c_batt.ex2_low_ibatt_ma)
			full_over_20ma_count++;
		if (chip->icharging > chip->short_c_batt.ex2_high_ibatt_ma)
			full_over_50ma_count++;
		else
			full_over_50ma_count = 0;

		if (full_over_10ma_count >= chip->short_c_batt.ex2_lower_ibatt_count) {
			oppo_short_log_exit(EXIT_CODE__EX2_OVER_LOWER_IBATT,
					INVALID_CODE, INVALID_CODE, INVALID_CODE, INVALID_CODE);
			pr_debug("don't exit_check, over [%d]mA [%d]times\n",
					chip->short_c_batt.ex2_lower_ibatt_ma, chip->short_c_batt.ex2_lower_ibatt_count);
			pr_debug("don't exit_check, full_over_10ma_count[%d]\n", full_over_10ma_count);
			goto cv_reset;
		}
		if (full_over_20ma_count >= chip->short_c_batt.ex2_low_ibatt_count) {
			oppo_short_log_exit(EXIT_CODE__EX2_OVER_LOW_IBATT,
					INVALID_CODE, INVALID_CODE, INVALID_CODE, INVALID_CODE);
			pr_debug("don't exit_check, over [%d]mA [%d]times\n",
					chip->short_c_batt.ex2_low_ibatt_ma, chip->short_c_batt.ex2_low_ibatt_count);
			pr_debug("don't exit_check, full_over_20ma_count[%d]\n", full_over_20ma_count);
			goto cv_reset;
		}
		if (full_over_50ma_count >= chip->short_c_batt.ex2_high_ibatt_count) {
			oppo_short_log_exit(EXIT_CODE__EX2_OVER_HIGH_IBATT,
					INVALID_CODE, INVALID_CODE, INVALID_CODE, INVALID_CODE);
			pr_debug("don't exit_check, over [%d]mA [%d]times\n",
					chip->short_c_batt.ex2_high_ibatt_ma, chip->short_c_batt.ex2_high_ibatt_count);
			pr_debug("don't exit_check, full_over_50ma_count[%d]\n", full_over_50ma_count);
			goto cv_reset;
		}

		/* start timer5 */
		full_timer5_count++;
		/* timer5 not overflow */
		if (full_timer5_count <= chip->short_c_batt.full_timer5) {
			pr_debug("full_timer5_count[%d]\n", full_timer5_count);
			oppo_short_c_batt_set_disable_rechg(chip, true);
			oppo_short_c_batt_get_average_vbatt_mv(chip, true);//reset
			return;
		}
		/* timer5 overflow then get VBAT2 */
		if (full_timer5_count > chip->short_c_batt.full_timer5
				&& full_timer5_count < chip->short_c_batt.full_timer5 + 2) {
			full_timer5_count = chip->short_c_batt.full_timer5;
			full_vbatt_2 = oppo_short_c_batt_get_average_vbatt_mv(chip, false);
			pr_debug("full_timer5_count overflow, full_vbatt_2[%d]\n", full_vbatt_2);
			if (full_vbatt_2 > 0 && chip->limits.iterm_ma != 0) {
				full_timer5_count = chip->short_c_batt.full_timer5 + 2;//goto the next step
				if (cv_avg_vbatt > chip->short_c_batt.short_c_bat_cv_mv + 1000
						|| cv_avg_vbatt < chip->short_c_batt.short_c_bat_cv_mv - 1000)
					cv_avg_vbatt = -1 * chip->short_c_batt.short_c_bat_cv_mv;
				if (chip->limits.iterm_ma != 0)
					rbatt = (cv_avg_vbatt - full_vbatt_2) * 1000 / chip->limits.iterm_ma;
				else
					rbatt = -1;
				if (chip->temperature <= COOL_TEMP_THRESHOLD) {//2~12
					if (rbatt > chip->short_c_batt.cool_temp_rbatt)
						exit_check_status = true;
				} else if (chip->temperature <= NORMAL_TEMP_THRESHOLD) {//12~25
					if (rbatt > chip->short_c_batt.little_cool_temp_rbatt)
						exit_check_status = true;
				} else {//25~43
					if (rbatt > chip->short_c_batt.normal_temp_rbatt)
						exit_check_status = true;
				}
				pr_debug("cv_avg_vbatt[%d], full_vbatt_2[%d], rbatt[%d]\n", cv_avg_vbatt, full_vbatt_2, rbatt);
				if (exit_check_status == true) {
					oppo_short_log_exit(EXIT_CODE__OVER_RBATT,
							chip->temperature, chip->temperature, full_vbatt_2, rbatt);
					pr_debug("exit_check, temp [%d] full_vbatt_2[%d] rbatt[%d]\n",
							chip->temperature, full_vbatt_2, rbatt);
					pr_debug("exit_check, rbatt[%d]\n", rbatt);
					return;
				} else {
					oppo_short_log_exit(EXIT_CODE__NOT_OVER_RBATT,
							chip->temperature, chip->temperature, full_vbatt_2, rbatt);
					pr_debug("exit_code: EXIT_CODE__NOT_OVER_RBATT\n");
				}
			}
			return;
		}

		/* start timer2 */
		full_timer2_count++;
		/* timer2 not overflow */
		if (full_timer2_count <= chip->short_c_batt.full_timer2) {
			pr_debug("full_timer2_count[%d]\n", full_timer2_count);
			oppo_short_c_batt_get_average_vbatt_mv(chip, true);//reset
			return;
		}
		/* timer2 overflow then get VBAT1 and T1 */
		if (full_timer2_count > chip->short_c_batt.full_timer2
				&& full_timer2_count < chip->short_c_batt.full_timer2 + 2) {
			full_timer2_count = chip->short_c_batt.full_timer2;
			full_vbatt_n = oppo_short_c_batt_get_average_vbatt_mv(chip, false);
			pr_debug("full_timer2_count overflow, full_vbatt_1[%d]\n", full_vbatt_n);
			if (full_vbatt_n > 0 && full_vbatt1 == 0) {
				full_timer2_count = chip->short_c_batt.full_timer2 + 2;//goto the next step
				full_vbatt1 = full_vbatt_n;
				full_temp1 = chip->temperature;
				pr_debug("full_vbatt1[%d], full_temp1[%d]\n", full_vbatt1, full_temp1);
			}
			return;
		}

		/* start timer3 */
		full_timer3_count++;
		/* timer3 not overflow */
		if (full_timer3_count <= chip->short_c_batt.full_timer3) {
			pr_debug("full_timer3_count[%d]\n", full_timer3_count);
			oppo_short_c_batt_get_average_vbatt_mv(chip, true);//reset
			if (full_temp1 != INVALID_TEMP && abs(full_temp1 - chip->temperature) > DELTA_TEMP_THRESHOLD) {
				oppo_short_log_exit(EXIT_CODE__OVER_DELTA_TEMP_IN_TIMER3,
					full_temp1, chip->temperature, INVALID_CODE, INVALID_CODE);
				pr_debug("don't exit_check, temperature[%d]\n", chip->temperature);
				pr_debug("don't exit_check, T1[%d], T2[%d]\n", full_temp1, chip->temperature);
				goto cv_reset;
			}
			return;
		}
		/* timer3 overflow then check err_code2 and dynamic err_code4 */
		if (full_timer3_count > chip->short_c_batt.full_timer3
				&& full_timer3_count < chip->short_c_batt.full_timer3 + 3) {
			full_vbatt_n = oppo_short_c_batt_get_average_vbatt_mv(chip, false);
			pr_debug("full_timer3_count overflow, full_vbatt_n[%d]\n", full_vbatt_n);
			if (full_vbatt_n > 0 && full_vbatt1 > 0) {
				if (full_timer3_count == chip->short_c_batt.full_timer3 + 1) {
					if ((chip->batt_cc >= 0 && chip->batt_cc < chip->short_c_batt.batt_chging_cycle_threshold)
							&& (full_vbatt1 - full_vbatt_n > chip->short_c_batt.full_delta_vbatt1_mv)) {
						//set err_code2;
						pr_debug("set err_code[%d]\n", SHORT_C_BATT_STATUS__FULL_ERR_CODE2);
						chip->short_c_batt.err_code = SHORT_C_BATT_STATUS__FULL_ERR_CODE2;
						oppo_short_log_fault(chip, chip->short_c_batt.err_code, full_temp1,
								chip->temperature, full_vbatt1, full_vbatt_n, full_timer3_count * 5);
					}
				}
				if (full_timer3_count == chip->short_c_batt.full_timer3 + 2) {
					full_timer3_count++;
					oppo_short_check_voltage_drop(chip, false, full_temp1,
								      full_vbatt1, full_vbatt_n);
					oppo_short_log_exit(EXIT_CODE__TIMER3_OVERFLOW_INFO,
							    full_temp1, chip->temperature,
							    full_vbatt1, full_vbatt_n);
				}
			} else {
				full_timer3_count = chip->short_c_batt.full_timer3;
			}
			return;
		}

		/* start timer4 */
		full_timer4_count++;
		/* timer4 not overflow */
		if (full_timer4_count <= chip->short_c_batt.full_timer4) {
			pr_debug("full_timer4_count[%d]\n", full_timer4_count);
			oppo_short_c_batt_get_average_vbatt_mv(chip, true);//reset
			if (full_temp1 != INVALID_TEMP && abs(full_temp1 - chip->temperature) > DELTA_TEMP_THRESHOLD) {
				oppo_short_log_exit(EXIT_CODE__OVER_DELTA_TEMP_IN_TIMER4,
						full_temp1, chip->temperature, INVALID_CODE, INVALID_CODE);
				pr_debug("don't exit_check, temperature[%d]\n", chip->temperature);
				pr_debug("don't exit_check, T1[%d], T2[%d]\n", full_temp1, chip->temperature);
				goto cv_reset;
			}
			return;
		}
		/* timer4 overflow then check err_code3 and dynamic err_code5 */
		if (full_timer4_count > chip->short_c_batt.full_timer4
				&& full_timer4_count < chip->short_c_batt.full_timer4 + 3) {
			full_vbatt_n = oppo_short_c_batt_get_average_vbatt_mv(chip, false);
			pr_debug("full_timer4_count overflow, full_vbatt_n[%d]\n", full_vbatt_n);
			if (full_vbatt_n > 0 && full_vbatt1 > 0) {
				if (full_timer4_count == chip->short_c_batt.full_timer4 + 1) {
					if ((chip->batt_cc >= 0 && chip->batt_cc < chip->short_c_batt.batt_chging_cycle_threshold)
							&& (full_vbatt1 - full_vbatt_n > chip->short_c_batt.full_delta_vbatt2_mv)) {
						//set err_code3;
						pr_debug("set err_code[%d]\n", SHORT_C_BATT_STATUS__FULL_ERR_CODE3);
						chip->short_c_batt.err_code = SHORT_C_BATT_STATUS__FULL_ERR_CODE3;
						oppo_short_log_fault(chip, chip->short_c_batt.err_code, full_temp1,
								chip->temperature, full_vbatt1, full_vbatt_n, full_timer4_count * 5);
					}
				}
				if (full_timer4_count == chip->short_c_batt.full_timer4 + 2) {
					full_timer4_count++;
					oppo_short_check_voltage_drop(chip, true, full_temp1,
								      full_vbatt1, full_vbatt_n);
					oppo_short_log_exit(EXIT_CODE__TIMER4_OVERFLOW,
							    full_temp1, chip->temperature,
							    full_vbatt1, full_vbatt_n);
				}
			} else {
				full_timer4_count = chip->short_c_batt.full_timer4;
			}
			return;
		}
		return;
	}

	/* pre CV check */
	if (chip->batt_volt > chip->short_c_batt.short_c_bat_cv_mv && chip->icharging < 0
			&& (-1 * chip->icharging) < CV_IBATT_MA_THRESHOLD) {
		cv_pre_check_count++;
		if (chip->short_c_batt.cv_satus == false)
			pr_debug("cv_pre_check_count[%d]\n", cv_pre_check_count);
		if (cv_pre_check_count == CV_PRE_CHECK_COUNT) {
			if (chip->short_c_batt.cv_satus == false) {
				//reset exit code
				chip->short_c_batt.cv_satus = true;
				cv_temp = chip->temperature;
			}
		}
		if (cv_pre_check_count > CV_PRE_CHECK_COUNT)
			cv_pre_check_count = CV_PRE_CHECK_COUNT + 1;
	} else {
		if (chip->short_c_batt.cv_satus == false) {
			pr_debug("short_c_batt.cv_satus == false\n");
			goto cv_reset;
		}
	}

	/* CV check */
	if (chip->short_c_batt.cv_satus == true) {
		cv_timer1_count++;
		pr_debug("cv_timer1_count[%d]\n", cv_timer1_count);
		if (chip->batt_volt <= chip->short_c_batt.short_c_bat_cv_mv
				|| (chip->icharging < 0 && (-1 * chip->icharging) >= CV_IBATT_MA_THRESHOLD)
				|| abs(pre_icharging - chip->icharging) >= CV_DELTA_IBATT_MA_THRESHOLD) {
			cv_delta_ibatt_count++;
			if (cv_delta_ibatt_count == CV_DELTA_IBATT_COUNT) {
				goto cv_reset;
			}
		} else {
			if ((-1 * chip->icharging) < chip->limits.iterm_ma + 50) {
				cv_iterm_count++;
				if (cv_vbatt_count < CV_VBATT_COUNT)
					pr_debug("cv_iterm_count[%d], cv_avg_vbatt[%d]\n", cv_iterm_count, cv_avg_vbatt);
				if (cv_iterm_count > CV_ITERM_COUNT)
					cv_iterm_count = CV_ITERM_COUNT;
			} else if (cv_iterm_count < CV_ITERM_COUNT) {
				cv_iterm_count = 0;
			}

			if (cv_iterm_count == CV_ITERM_COUNT && cv_vbatt_count < CV_VBATT_COUNT) {
				/* 2017-12-18 use the max value instead of avg value */
				cv_avg_vbatt = max(cv_avg_vbatt, chip->batt_volt);
				cv_vbatt_count++;
				pr_debug("cv_vbatt_count[%d], max cv_avg_vbatt[%d]\n", cv_vbatt_count, cv_avg_vbatt);
			}
		}

		if (cv_timer1_count == chip->short_c_batt.cv_timer1) {
			//set err_code1
			pr_debug("set err_code[%d]\n", SHORT_C_BATT_STATUS__CV_ERR_CODE1);
			chip->short_c_batt.err_code = SHORT_C_BATT_STATUS__CV_ERR_CODE1;
			oppo_short_log_fault(chip, SHORT_C_BATT_STATUS__CV_ERR_CODE1,
					cv_temp, chip->temperature, INVALID_CODE, INVALID_CODE, INVALID_CODE);
			//turnoff charging
			if (chip->short_c_batt.is_switch_on && chip->chg_ops->charging_disable)
				chip->chg_ops->charging_disable(chip);
		}
	}

	pre_icharging = chip->icharging;
	return;

exit_check_reset:
	exit_check_status = false;

cv_reset:
	cv_pre_check_count = 0;
	chip->short_c_batt.cv_satus = false;
	cv_temp = INVALID_TEMP;
	cv_timer1_count = 0;
	cv_delta_ibatt_count = 0;
	cv_iterm_count = 0;
	cv_avg_vbatt = 0;
	cv_vbatt_count = 0;

//full_reset:
	full_over_10ma_count = 0;
	full_over_20ma_count = 0;
	full_over_50ma_count = 0;
	full_timer2_count = 0;
	full_timer3_count = 0;
	full_vbatt1 = 0;
	full_temp1 = INVALID_TEMP;
	full_timer4_count = 0;
	full_timer5_count = 0;

	pre_icharging = chip->icharging;

	oppo_short_c_batt_set_disable_rechg(chip, false);
	oppo_short_c_batt_get_average_vbatt_mv(chip, true);

	return;
}
#else /* CONFIG_OPPO_SHORT_C_BATT_CHECK */
void oppo_short_c_batt_init(struct oppo_chg_chip *chip)
{
}

int oppo_short_c_batt_err_code_init(void)
{
	return SHORT_C_BATT_STATUS__NORMAL;
}

int oppo_short_c_batt_chg_switch_init(void)
{
	return SHORT_C_BATT_SW_STATUS__OFF;
}

int oppo_short_c_batt_feature_sw_status_init(void)
{
	return SHORT_C_BATT_FEATURE_SW_STATUS__ON;
}

int oppo_short_c_batt_feature_hw_status_init(void)
{
	return SHORT_C_BATT_FEATURE_HW_STATUS__ON;
}

bool oppo_short_c_batt_is_prohibit_chg(struct oppo_chg_chip *chip)
{
	return false;
}

bool oppo_short_c_batt_is_disable_rechg(struct oppo_chg_chip *chip)
{
	return false;
}

bool oppo_short_c_batt_get_cv_status(struct oppo_chg_chip *chip)
{
	return false;
}

void oppo_chg_short_c_battery_check(struct oppo_chg_chip *chip)
{
	return;
}
#endif /* CONFIG_OPPO_SHORT_C_BATT_CHECK */
