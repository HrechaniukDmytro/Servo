#include "project.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>

#define PULSE_MIN 550u    
#define PULSE_MAX 2450u   
#define DT_SEC    0.01f   

volatile uint8_t tick_10ms = 0;

CY_ISR(Timer_ISR_Handler) {
    Timer_ReadStatusRegister(); 
    tick_10ms = 1;
}

uint16_t AngleToPulse(float angle) {
    if (angle < 0.0f) angle = 0.0f;
    if (angle > 180.0f) angle = 180.0f;
    return (uint16_t)(PULSE_MIN + (angle / 180.0f) * (PULSE_MAX - PULSE_MIN));
}

int main(void) {
    CyGlobalIntEnable;

    UART_Start();
    PWM_Start();
    ADC_SAR_Start();
    ADC_SAR_StartConvert();
    
    isr_Timer_StartEx(Timer_ISR_Handler);
    Timer_Start();

    uint8_t smooth_mode = 0;      
    uint8_t manual_angle_mode = 0; 
    float target_angle = 90.0f;
    float current_angle = 90.0f;
    float speed_deg_s = 30.0f;     

    uint8_t btn_prev = 1;
    uint16_t print_div = 0;
    char rx_buf[32];
    uint8_t rx_idx = 0;
    char tx_buf[128];

    UART_PutString("MG90S Controller Ready. Commands: S<speed>, A<angle>, J (joystick), M0/M1\r\n");

    for (;;) {
        while (UART_GetRxBufferSize() > 0) {
            char ch = UART_GetChar();
            if (ch == '\r' || ch == '\n') {
                if (rx_idx > 0) {
                    rx_buf[rx_idx] = '\0';
                    if (rx_buf[0] == 'S' || rx_buf[0] == 's') {
                        float val = atof(&rx_buf[1]);
                        if (val >= 1.0f && val <= 500.0f) speed_deg_s = val;
                    } else if (rx_buf[0] == 'A' || rx_buf[0] == 'a') {
                        float val = atof(&rx_buf[1]);
                        if (val < 0.0f) val = 0.0f;
                        if (val > 180.0f) val = 180.0f;
                        target_angle = val;
                        manual_angle_mode = 1;
                    } else if (rx_buf[0] == 'J' || rx_buf[0] == 'j') {
                        manual_angle_mode = 0;
                    } else if (rx_buf[0] == 'M' || rx_buf[0] == 'm') {
                        if (rx_buf[1] == '1') {
                            smooth_mode = 1;
                        } else {
                            smooth_mode = 0;
                        }
                    }
                    rx_idx = 0;
                }
            } else if (rx_idx < sizeof(rx_buf) - 1) {
                rx_buf[rx_idx++] = ch;
            }
        }

        if (tick_10ms) {
            tick_10ms = 0;

            uint8_t btn_now = Pin_Btn_Read();
            if (btn_prev == 1 && btn_now == 0) {
                smooth_mode = !smooth_mode;
            }
            btn_prev = btn_now;

            if (!manual_angle_mode) {
                int16_t adc = ADC_SAR_GetResult16();
                if (adc < 0) adc = 0;
                if (adc > 4095) adc = 4095;
                
                static int16_t adc_filtered = 2048;
                if (abs(adc - adc_filtered) > 15) {
                    adc_filtered = adc;
                }
                target_angle = (adc_filtered / 4095.0f) * 180.0f;
            }

            if (!smooth_mode) {
                current_angle = target_angle;
            } else {
                float max_step = speed_deg_s * DT_SEC;
                float diff = target_angle - current_angle;
                if (fabsf(diff) <= max_step) {
                    current_angle = target_angle;
                } else {
                    if (diff > 0.0f) {
                        current_angle += max_step;
                    } else {
                        current_angle -= max_step;
                    }
                }
            }

            uint16_t pulse = AngleToPulse(current_angle);
            PWM_WriteCompare(pulse);

            if (++print_div >= 20) {
                print_div = 0;
                int v_int = (int)(speed_deg_s * 10.0f);
                int tgt_int = (int)(target_angle * 10.0f);
                int cur_int = (int)(current_angle * 10.0f);

                const char *mode_str;
                if (smooth_mode) {
                    mode_str = "SMOOTH";
                } else {
                    mode_str = "DIRECT";
                }

                snprintf(tx_buf, sizeof(tx_buf),
                         "Mode:%s | V:%d.%d deg/s | Tgt:%d.%d | Cur:%d.%d | PWM:%u us\r\n",
                         mode_str,
                         v_int / 10, abs(v_int % 10),
                         tgt_int / 10, abs(tgt_int % 10),
                         cur_int / 10, abs(cur_int % 10),
                         pulse);
                UART_PutString(tx_buf);
            }
        }
    }
}