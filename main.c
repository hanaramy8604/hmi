#include "micro_config.h"
#include "std_types.h"
#include "lcd.h"
#include "keypad.h"
#include "uart.h"
#include "timer.h"
#include <string.h>

/*******************************************************************************
 *                              Definitions                                    *
 *******************************************************************************/

/* UART Commands to Control ECU */
#define CMD_START_MONITORING       0x05
#define CMD_SEND_VALUES           0x06
#define CMD_SEND_FAULTS           0x03
#define CMD_STOP_MONITORING       0x04

/* Acknowledgment bytes */
#define ACK                       0xAA
#define READY                     0x55

/* Timer1 Configuration for 10-second intervals */
#define TIMER_COMPARE_VALUE       62500   /* For 100ms with prescaler 8 at 8MHz */
#define TICKS_PER_SECOND          10      /* 10 ticks = 1 second */
#define TOTAL_TICKS_10_SEC        100     /* 100 ticks = 10 seconds */

/*******************************************************************************
 *                           Global Variables                                  *
 *******************************************************************************/

volatile uint16 g_tick_count = 0;
volatile uint8 g_timer_finished = 0;

/*******************************************************************************
 *                        Functions Prototypes                                 *
 *******************************************************************************/

void System_Init(void);
void ShowMainMenu(void);
void HandleStartOperation(void);
void HandleDisplayValues(void);
void HandleRetrieveFaults(void);
void HandleStopMonitoring(void);
void StartTimer10Seconds(void);
void StopTimer(void);
void Timer1_Callback(void);

/*******************************************************************************
 *                            Main Function                                    *
 *******************************************************************************/

int main(void)
{
    uint8 key;

    /* Initialize system */
    System_Init();

    /* Enable global interrupts */
    sei();

    /* Display welcome message */
    LCD_clearScreen();
    LCD_displayStringRowColumn(0, 0, "VFDLS System");
    _delay_ms(2000);

    /* Show main menu */
    ShowMainMenu();

    while(1)
    {
        /* Get key from keypad  */
        key = KeyPad_getPressedKey();

        /* Handle key press */
        switch(key)
        {
            case 1:
                HandleStartOperation();
                ShowMainMenu();
                break;

            case 2:
                HandleDisplayValues();
                ShowMainMenu();
                break;

            case 3:
                HandleRetrieveFaults();
                ShowMainMenu();
                break;

            case 4:
                HandleStopMonitoring();
                ShowMainMenu();
                break;

            default:
                /* Invalid key - show error briefly */
                LCD_clearScreen();
                LCD_displayStringRowColumn(0, 0, "Invalid Key!");
                LCD_displayStringRowColumn(1, 0, "Press 1-4");
                _delay_ms(1000);
                ShowMainMenu();
                break;
        }

        _delay_ms(300);  /* Debounce delay */
    }

    return 0;
}

/*******************************************************************************
 *                        Functions Definitions                                *
 *******************************************************************************/

void System_Init(void)
{
    /* Initialize LCD */
    LCD_init();

    /* Initialize UART: 9600 baud, 8-bit data, no parity, 1 stop bit */
    UART_ConfigType uart_config = {
        .bit_data = UART_8_BIT,
        .parity = UART_NO_PARITY,
        .stop_bit = UART_1_STOP_BIT,
        .baud_rate = 9600
    };
    UART_init(&uart_config);
}

void ShowMainMenu(void)
{
    LCD_clearScreen();
    LCD_displayStringRowColumn(0, 0, "1.StartOperation");
    LCD_displayStringRowColumn(1, 0, "2.Display Values");
    LCD_displayStringRowColumn(2, 0, "3.Get Faults");
    LCD_displayStringRowColumn(3, 0, "4.Stop Monitor");
}

void HandleStartOperation(void)
{
    /* Send start command to Control ECU */
    UART_sendByte(CMD_START_MONITORING);

    /* Wait for acknowledgment */
    if(UART_recieveByte() == ACK)
    {
        /* Display operation started message */
        LCD_clearScreen();
        LCD_displayStringRowColumn(0, 0, "Operation");
        LCD_displayStringRowColumn(1, 0, "Started!");
        LCD_displayStringRowColumn(2, 0, "Monitoring");
        LCD_displayStringRowColumn(3, 0, "Active...");

        /* Start 10-second timer */
        StartTimer10Seconds();

        /* Wait for timer to finish */
        while(!g_timer_finished)
        {
            /* Display live data if available */
            if(BIT_IS_SET(UCSRA, RXC))
            {
                /* Data available - could display real-time updates */
            }
        }

        /* Stop timer */
        StopTimer();
    }
}

void HandleDisplayValues(void)
{
    uint8 temp, distance_h, distance_l, win1, win2;
    uint16 distance;
    uint8 repeat = 1;

    while (repeat)
    {
        /* Draw the fixed labels once */
        LCD_clearScreen();
        LCD_displayStringRowColumn(0, 0, "Temp:");
        LCD_displayStringRowColumn(1, 0, "Dist:");
        LCD_displayStringRowColumn(2, 0, "W1:");
        LCD_displayStringRowColumn(3, 0, "W2:");


        /* Show live values for 10 seconds */
        for (uint8 i = 0; i < 10; i++)
        {
            /* Ask Control ECU for new data */
            UART_sendByte(CMD_SEND_VALUES);

            if (UART_recieveByte() == READY)
            {
                /* Receive all sensor/window bytes */
                temp = UART_recieveByte();
                distance_h = UART_recieveByte();
                distance_l = UART_recieveByte();
                distance = ((uint16)distance_h << 8) | distance_l;
                win1 = UART_recieveByte();
                win2 = UART_recieveByte();

                /* === Update only the numbers === */
                LCD_goToRowColumn(0, 6);
                LCD_intgerToString(temp);
                LCD_displayString(" C   ");  /* spaces clear old digits */

                LCD_goToRowColumn(1, 6);
                LCD_intgerToString(distance);
                LCD_displayString(" cm  ");

                LCD_goToRowColumn(2, 3);
                LCD_displayString(win1 ? "Open " : "Close");

                LCD_goToRowColumn(3, 3);
                LCD_displayString(win2 ? "Open " : "Close");
            }

            _delay_ms(1000);  /* Refresh every 1 s */
        }

        /* ===== After 10 s, ask user if they want to repeat ===== */
        LCD_clearScreen();
        LCD_displayStringRowColumn(0, 0, "Display again?");
        LCD_displayStringRowColumn(1, 0, "Press 2 = YES");
        LCD_displayStringRowColumn(2, 0, "Other = MENU");

        _delay_ms(3000); /* give user time */

        uint8 key = KeyPad_getPressedKey();
        if (key != 2)
        {
            repeat = 0;  /* return to main menu */
        }
    }
}




void HandleRetrieveFaults(void)
{
    uint8 fault_count, i;
    uint8 fault_code;
    uint8 repeat = 1;
    while(repeat)
       {
    /* Send retrieve faults command */
    UART_sendByte(CMD_SEND_FAULTS);

    /* Wait for READY signal */
    if(UART_recieveByte() == READY)
    {
        /* Receive fault count */
        fault_count = UART_recieveByte();

        if(fault_count == 0)
        {
            /* No faults */
            LCD_clearScreen();
            LCD_displayStringRowColumn(0, 0, "No Faults");
            LCD_displayStringRowColumn(1, 0, "Logged");
            _delay_ms(2000);
            return;
        }

        /* Display fault count */
        LCD_clearScreen();
        LCD_displayStringRowColumn(0, 0, "Total Faults:");
        LCD_intgerToString(fault_count);
        _delay_ms(2000);

        /* Receive and display each fault */
        for(i = 0; i < fault_count; i++)
        {
            fault_code = UART_recieveByte();

            LCD_clearScreen();
            LCD_displayStringRowColumn(0, 0, "Fault ");
            LCD_intgerToString(i + 1);
            LCD_displayString(":");

            /* Display fault description */
            switch(fault_code)
            {
                case 0x01:  /* DTC_DISTANCE_P001 */
                    LCD_displayStringRowColumn(1, 0, "P001:");
                    LCD_displayStringRowColumn(2, 0, "Distance Too");
                    LCD_displayStringRowColumn(3, 0, "Close ");
                    break;

                case 0x02:  /* DTC_TEMPERATURE_P002 */
                    LCD_displayStringRowColumn(1, 0, "P002:");
                    LCD_displayStringRowColumn(2, 0, "Engine High");
                    LCD_displayStringRowColumn(3, 0, "Temp ");
                    break;

                default:
                    LCD_displayStringRowColumn(1, 0, "Unknown Code:");
                    LCD_intgerToString(fault_code);
                    break;
            }

            _delay_ms(3000);  /* Display each fault for 3 seconds */
        }

        /* End of list */
        LCD_clearScreen();
        LCD_displayStringRowColumn(0, 0, "--End of List--");
        _delay_ms(2000);

        /* Start 10-second timer */
        StartTimer10Seconds();

        /* Wait for timer */
       while(!g_timer_finished);

       StopTimer();

      /* Ask user if they want to display again */
      LCD_clearScreen();
      LCD_displayStringRowColumn(0, 0, "Display again?");
      LCD_displayStringRowColumn(1, 0, "Press 3 = YES");
      LCD_displayStringRowColumn(2, 0, "Other = MENU");

      /* Wait for key press (with timeout) */
      _delay_ms(3000);  /* Give user 3 seconds to decide */
      /* Check if user pressed 2 */
      uint8 key = KeyPad_getPressedKey();
      if(key != 3)
      {
       repeat = 0;
      }
    }
  }
}

void HandleStopMonitoring(void)
{
    /* Send stop command */
    UART_sendByte(CMD_STOP_MONITORING);

    /* Wait for acknowledgment */
    if(UART_recieveByte() == ACK)
    {
        /* Display stop message */
        LCD_clearScreen();
        LCD_displayStringRowColumn(0, 0, "System");
        LCD_displayStringRowColumn(1, 0, "Monitoring");
        LCD_displayStringRowColumn(2, 0, "Stopped!");
        LCD_displayStringRowColumn(3, 0, "Returning...");

        /* Start 10-second timer */
        StartTimer10Seconds();

        /* Wait for timer */
        while(!g_timer_finished);

        StopTimer();
    }
}

void StartTimer10Seconds(void)
{
    /* Configure Timer1 in CTC mode */
    Timer_ConfigType timer_config = {
        .clock = F_CPU_8,                    /* Prescaler 8 */
        .mode = CTC_MODE_CHANNEL_A,          /* CTC mode with OCR1A */
        .compare_output = NORMAL,             /* No output on pin */
        .OutputPin = NONE,                    /* No physical output */
        .initial = 0,                         /* Start from 0 */
        .compare_value = TIMER_COMPARE_VALUE  /* Compare value for 100ms */
    };

    /* Reset timer variables */
    g_tick_count = 0;
    g_timer_finished = 0;

    /* Set callback function */
    Timer1_setCallBack(Timer1_Callback);

    /* Initialize and start Timer1 */
    TIMER1_init(&timer_config);
}

void StopTimer(void)
{
    Timer1_Stop();
    g_tick_count = 0;
    g_timer_finished = 0;
}

void Timer1_Callback(void)
{
    g_tick_count++;

    if(g_tick_count >= TOTAL_TICKS_10_SEC)
    {
        g_timer_finished = 1;
        g_tick_count = 0;
    }
}
