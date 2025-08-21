/****************************************************************************//**
 * @file     main.c
 * @version  V0.10
 * @brief
 *           Demonstrate how to implement a composite device.(VCOM and HID Transfer)
 *           It supports one virtual COM port and transfers data between USB device and PC through USB HID interface.
 *           A windows tool is also included in this sample code to connect with a USB device.
 *
 *           Windows tool: User need to input the specific PID for the USB HID device connected to PC.
 *                         PID format with hexadecimal.
 *
 *           -> PID is 0xDC00 in this sample.
 *
 * SPDX-License-Identifier: Apache-2.0
 * @copyright (C) 2019 Nuvoton Technology Corp. All rights reserved.
 ******************************************************************************/
#include <stdio.h>
#include "NuMicro.h"
#include "VCOM_and_HID_Transfer.h"
#include "string.h"
#define CRYSTAL_LESS    1 /* CRYSTAL_LESS must be 1 if USB clock source is HIRC */
#define TRIM_INIT           (SYS_BASE+0x118)

/*--------------------------------------------------------------------------*/
STR_VCOM_LINE_CODING g_sLineCoding = {115200, 0, 0, 8};   /* Baud rate : 115200    */
/* Stop bit     */
/* parity       */
/* data bits    */
uint16_t g_u16CtrlSignal = 0;     /* BIT0: DTR(Data Terminal Ready) , BIT1: RTS(Request To Send) */

/*--------------------------------------------------------------------------*/
#define RXBUFSIZE           256 /* RX buffer size */
#define TXBUFSIZE           256 /* RX buffer size */

#define TX_FIFO_SIZE        16  /* TX Hardware FIFO size */
#define CONFIG_STORAGE_ADDRESS  0x7800 //30*1024
#define dbgprintf printf
//#define dbgprintf (...)
/*---------------------------------------------------------------------------------------------------------*/
/* Global variables                                                                                        */
/*---------------------------------------------------------------------------------------------------------*/
/* UART0 */
volatile uint8_t  g_au8ComRbuf[RXBUFSIZE];
volatile uint16_t g_u16ComRbytes = 0;
volatile uint16_t g_u16ComRhead = 0;
volatile uint16_t g_u16ComRtail = 0;

volatile uint8_t g_au8ComTbuf[TXBUFSIZE];
volatile uint16_t g_u16ComTbytes = 0;
volatile uint16_t g_u16ComThead = 0;
volatile uint16_t g_u16ComTtail = 0;

uint8_t g_au8RxBuf[64] = {0};
volatile uint8_t *g_pu8RxBuf = 0;
volatile uint32_t g_u32RxSize = 0;
volatile uint32_t g_u32TxSize = 0;

volatile int8_t g_i8BulkOutReady = 0;


/*--------------------------------------------------------------------------*/


void SYS_Init(void)
{

    /*---------------------------------------------------------------------------------------------------------*/
    /* Init System Clock                                                                                       */
    /*---------------------------------------------------------------------------------------------------------*/

    /* Enable Internal HIRC 48 MHz clock */
    CLK_EnableXtalRC(CLK_PWRCTL_HIRCEN_Msk);

    /* Waiting for Internal HIRC clock ready */
    CLK_WaitClockReady(CLK_STATUS_HIRCSTB_Msk);

#if (CRYSTAL_LESS)
    /* Switch HCLK clock source to Internal HIRC and HCLK source divide 1 */
    CLK_SetHCLK(CLK_CLKSEL0_HCLKSEL_HIRC, CLK_CLKDIV0_HCLK(1));

    /* Select module clock source */
    CLK_SetModuleClock(USBD_MODULE, CLK_CLKSEL0_USBDSEL_HIRC, CLK_CLKDIV0_USB(1));
#else
    /* Enable External XTAL (4~24 MHz) */
    CLK_EnableXtalRC(CLK_PWRCTL_HXTEN_Msk);

    /* Waiting for External XTAL clock ready */
    CLK_WaitClockReady(CLK_STATUS_HXTSTB_Msk);

    /* Set core clock as PLL_CLOCK from PLL */
    CLK_SetCoreClock(FREQ_48MHZ);

    /* Select module clock source */
    CLK_SetModuleClock(USBD_MODULE, CLK_CLKSEL0_USBDSEL_PLL, CLK_CLKDIV0_USB(2));

    /* Disable digital input path of analog pin XT1_OUT to prevent leakage */
    GPIO_DISABLE_DIGITAL_PATH(PF, BIT2 | BIT3);
#endif


    /* Enable module clock */
    CLK_EnableModuleClock(UART0_MODULE);
    CLK_EnableModuleClock(USBD_MODULE);
/* Enable I2C0 clock */
    CLK_EnableModuleClock(I2C0_MODULE);

    /* Select module clock source */
    CLK_SetModuleClock(UART0_MODULE, CLK_CLKSEL1_UART0SEL_HIRC, CLK_CLKDIV0_UART0(1));


    /*---------------------------------------------------------------------------------------------------------*/
    /* Init I/O Multi-function                                                                                 */
    /*---------------------------------------------------------------------------------------------------------*/
    Uart0DefaultMPF();

    SYS->GPC_MFPL = (SYS->GPC_MFPL & ~(SYS_GPC_MFPL_PC0MFP_Msk | SYS_GPC_MFPL_PC1MFP_Msk)) |
                    (SYS_GPC_MFPL_PC0MFP_I2C0_SDA | SYS_GPC_MFPL_PC1MFP_I2C0_SCL);

    /* I2C pins enable schmitt trigger */
    PB->SMTEN |= GPIO_SMTEN_SMTEN4_Msk | GPIO_SMTEN_SMTEN5_Msk;
}

void UART0_Init(void)
{
    /*---------------------------------------------------------------------------------------------------------*/
    /* Init UART                                                                                               */
    /*---------------------------------------------------------------------------------------------------------*/
    /* Reset IP */
    SYS_ResetModule(UART0_RST);

    /* Configure UART0 and set UART0 Baudrate */
    UART_Open(UART0, 115200);

    /* Enable UART0 RX Time-Out Interrupt and RX Data Available Interrupt */
    UART_EnableInt(UART0, UART_INTEN_RXTOIEN_Msk | UART_INTEN_THREIEN_Msk | UART_INTEN_RDAIEN_Msk);
}


/*---------------------------------------------------------------------------------------------------------*/
/* UART Callback function                                                                                  */
/*---------------------------------------------------------------------------------------------------------*/
void UART0_IRQHandler(void)
{
    uint32_t u32IntStatus;
    uint8_t bInChar;

    u32IntStatus = UART0->INTSTS;

    if ((u32IntStatus & UART_INTSTS_RDAIF_Msk) || (u32IntStatus & UART_INTSTS_RXTOIF_Msk))
    {
        /* Receiver FIFO threshold level is reached or Rx time out */

        /* Get all the input characters */
        while ((UART0->FIFOSTS & UART_FIFOSTS_RXEMPTY_Msk) == 0)
        {
            /* Get the character from UART Buffer */
            bInChar = UART0->DAT;

            /* Check if buffer full */
            if (g_u16ComRbytes < RXBUFSIZE)
            {
                /* Enqueue the character */
                g_au8ComRbuf[g_u16ComRtail++] = bInChar;

                if (g_u16ComRtail >= RXBUFSIZE)
                    g_u16ComRtail = 0;

                g_u16ComRbytes++;
            }
            else
            {
                /* FIFO over run */
            }
        }
    }

    if (u32IntStatus & UART_INTSTS_THREIF_Msk)
    {
        if (g_u16ComTbytes && (UART0->INTEN & UART_INTEN_THREIEN_Msk))
        {
            int32_t size;

            /* Fill the Tx FIFO */
            size = g_u16ComTbytes;

            if (size >= TX_FIFO_SIZE)
            {
                size = TX_FIFO_SIZE;
            }

            while (size)
            {
                if (g_u16ComThead >= TXBUFSIZE)
                    g_u16ComThead = 0;

                bInChar = g_au8ComTbuf[g_u16ComThead++];
                UART0->DAT = bInChar;

                g_u16ComTbytes--;
                size--;
            }
        }
        else
        {
            /* No more data, just stop Tx (Stop work) */
            UART0->INTEN &= (~UART_INTEN_THREIEN_Msk);
        }
    }

}

void VCOM_TransferData(void)
{
    int32_t i;

    /* Check whether USB is ready for next packet or not */
    if (g_u32TxSize == 0)
    {
        int32_t i32Len;

        /* Check whether we have new COM Rx data to send to USB or not */
        if (g_u16ComRbytes)
        {
            i32Len = g_u16ComRbytes;

            if (i32Len > EP2_MAX_PKT_SIZE)
                i32Len = EP2_MAX_PKT_SIZE;

            for (i = 0; i < i32Len; i++)
            {
                if (g_u16ComRhead >= RXBUFSIZE)
                    g_u16ComRhead = 0;

                g_au8RxBuf[i] = g_au8ComRbuf[g_u16ComRhead++];
            }

            __set_PRIMASK(1);
            g_u16ComRbytes -= i32Len;
            __set_PRIMASK(0);

            g_u32TxSize = i32Len;
            USBD_MemCopy((uint8_t *)(USBD_BUF_BASE + USBD_GET_EP_BUF_ADDR(EP2)), (uint8_t *)g_au8RxBuf, i32Len);
            USBD_SET_PAYLOAD_LEN(EP2, i32Len);
        }
        else
        {
            /* Prepare a zero packet if previous packet size is EP2_MAX_PKT_SIZE and
               no more data to send at this moment to note Host the transfer has been done */
            i32Len = USBD_GET_PAYLOAD_LEN(EP2);

            if (i32Len == EP2_MAX_PKT_SIZE)
                USBD_SET_PAYLOAD_LEN(EP2, 0);
        }
    }

    /* Process the Bulk out data when bulk out data is ready. */
    if (g_i8BulkOutReady && (g_u32RxSize <= TXBUFSIZE - g_u16ComTbytes))
    {
        for (i = 0; i < g_u32RxSize; i++)
        {
            g_au8ComTbuf[g_u16ComTtail++] = g_pu8RxBuf[i];

            if (g_u16ComTtail >= TXBUFSIZE)
                g_u16ComTtail = 0;
        }

        __set_PRIMASK(1);
        g_u16ComTbytes += g_u32RxSize;
        __set_PRIMASK(0);

        g_u32RxSize = 0;
        g_i8BulkOutReady = 0; /* Clear bulk out ready flag */

        /* Ready to get next BULK out */
        USBD_SET_PAYLOAD_LEN(EP3, EP3_MAX_PKT_SIZE);
    }

    /* Process the software Tx FIFO */
    if (g_u16ComTbytes)
    {
        /* Check if Tx is working */
        if ((UART0->INTEN & UART_INTEN_THREIEN_Msk) == 0)
        {
            if (g_u16ComThead >= TXBUFSIZE)
            {
                g_u16ComThead = 0;
            }

            /* Send one bytes out */
            UART0->DAT = g_au8ComTbuf[g_u16ComThead++];

            g_u16ComTbytes--;

            /* Enable Tx Empty Interrupt. (Trigger first one) */
            UART0->INTEN |= UART_INTEN_THREIEN_Msk;
        }
    }
}

void PowerDown()
{
    /* Unlock protected registers */
    SYS_UnlockReg();

    /* Wakeup Enable */
    USBD_ENABLE_INT(USBD_INTEN_WKEN_Msk);

    CLK_PowerDown();

    /* Clear PWR_DOWN_EN if it is not clear by itself */
    if (CLK->PWRCTL & CLK_PWRCTL_PDEN_Msk)
        CLK->PWRCTL ^= CLK_PWRCTL_PDEN_Msk;

    /* Lock protected registers */
    SYS_LockReg();
}
extern uint8_t bUsbDataReady;
//extern uint8_t response_buff[64] __attribute__((aligned(4)));
extern uint8_t usb_rcvbuf[64] __attribute__((aligned(4)));


typedef struct
{
    GPIO_T *port;
    uint32_t pin_mask;
    uint32_t mode;

    volatile uint32_t *mfp_register;
    uint32_t mfp_mask;
    uint32_t mfp_value;
} GpioConfig_t;

//default in ram
GpioConfig_t g_gpioInitTable[] =
{
    {PA, BIT0, GPIO_MODE_INPUT, &SYS->GPA_MFPL, SYS_GPA_MFPL_PA0MFP_Msk, SYS_GPA_MFPL_PA0MFP_GPIO}, // Pin 16: PA.0 -> LED_1
    {PA, BIT1, GPIO_MODE_INPUT, &SYS->GPA_MFPL, SYS_GPA_MFPL_PA1MFP_Msk, SYS_GPA_MFPL_PA1MFP_GPIO}, // Pin 15: PA.1 -> LED_2
    {PA, BIT2, GPIO_MODE_INPUT, &SYS->GPA_MFPL, SYS_GPA_MFPL_PA2MFP_Msk, SYS_GPA_MFPL_PA2MFP_GPIO}, // Pin 14: PA.2 -> LED_3
    {PA, BIT3, GPIO_MODE_INPUT, &SYS->GPA_MFPL, SYS_GPA_MFPL_PA3MFP_Msk, SYS_GPA_MFPL_PA3MFP_GPIO}, // Pin 13: PA.3 -> LED_4
#if 0
    {PB, BIT12, GPIO_MODE_INPUT, &SYS->GPB_MFPH, SYS_GPB_MFPH_PB12MFP_Msk, SYS_GPB_MFPH_PB12MFP_GPIO}, // Pin 9: PB.12 -> BUTTON_1
    {PB, BIT13, GPIO_MODE_INPUT, &SYS->GPB_MFPH, SYS_GPB_MFPH_PB13MFP_Msk, SYS_GPB_MFPH_PB13MFP_GPIO}, // Pin 8: PB.13 -> BUTTON_2
#endif 
    {PB, BIT14, GPIO_MODE_INPUT, &SYS->GPB_MFPH, SYS_GPB_MFPH_PB14MFP_Msk, SYS_GPB_MFPH_PB14MFP_GPIO}, // Pin 7: PB.14 -> BUTTON_3

#if 0
    {PF, BIT2, GPIO_MODE_OPEN_DRAIN, &SYS->GPF_MFPL, SYS_GPF_MFPL_PF2MFP_Msk, SYS_GPF_MFPL_PF2MFP_I2C0_SDA}, // Pin 12: PF.2 (I2C0_SDA)
    {PF, BIT3, GPIO_MODE_OPEN_DRAIN, &SYS->GPF_MFPL, SYS_GPF_MFPL_PF3MFP_Msk, SYS_GPF_MFPL_PF3MFP_I2C0_SCL}, // Pin 11: PF.3 (I2C0_SCL)
#endif 
		
#if 0 //ice function
    {PF, BIT0, GPIO_MODE_OUTPUT, &SYS->GPF_MFPL, SYS_GPF_MFPL_PF0MFP_Msk, SYS_GPF_MFPL_PF0MFP_UART0_TXD}, // Pin 18: PF.0 (UART0_TXD)
    {PF, BIT1, GPIO_MODE_INPUT,  &SYS->GPF_MFPL, SYS_GPF_MFPL_PF1MFP_Msk, SYS_GPF_MFPL_PF1MFP_UART0_RXD}, // Pin 19: PF.1 (UART0_RXD)
#endif
		{NULL, NULL, NULL,           NULL, 		       NULL, 					 					0x55aa5aa5,},
};
#define GPIO_TABLE_SIZE  (sizeof(g_gpioInitTable) / sizeof(g_gpioInitTable[0]))
void LoadConfigFromFlash(void)
{
   
    const GpioConfig_t* flash_config = (const GpioConfig_t*)CONFIG_STORAGE_ADDRESS;


    const GpioConfig_t* terminator = &flash_config[GPIO_TABLE_SIZE - 1];

    dbgprintf("Flash load check...\n\r");

    if (terminator->port == NULL && terminator->mfp_value == 0x55aa5aa5) 
    {

        dbgprintf("gpio Flash check pass, load it\n\r");
        
        memcpy(g_gpioInitTable, (void*)CONFIG_STORAGE_ADDRESS, sizeof(g_gpioInitTable));
    }
    else
    {

        dbgprintf("use code default io\n\r");

    }
}

void GPIO_InitFromTable(const GpioConfig_t *table, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++)
    {
        const GpioConfig_t *config = &table[i];


        *(config->mfp_register) = (*(config->mfp_register) & ~(config->mfp_mask)) | config->mfp_value;


        GPIO_SetMode(config->port, config->pin_mask, config->mode);

#if 0

        if (config->mode == GPIO_MODE_INPUT)
        {
            GPIO_SetPullCtl(config->port, config->pin_mask, GPIO_PUSEL_PULL_UP);
        }

#endif
    }
}


#pragma pack(push, 1)
typedef struct
{
    uint8_t command_id;
    uint8_t pin_index;
    uint8_t mode;
    uint8_t value;
    uint8_t reserved[5];
} GpioCommandPacket;
#pragma pack(pop)


#pragma pack(push, 1)
typedef struct
{
    uint8_t original_command_id;
    uint8_t status_code;
    uint8_t pin_index;
    uint8_t read_value;
		uint8_t mode;
    uint8_t reserved[4];
} GpioResponsePacket;
#pragma pack(pop)
//GpioResponsePacket response_packet;
unsigned char response_buffer[64];

static uint8_t GetPortIndex(GPIO_T *port)
{
    if (port == PA) return 0;

    if (port == PB) return 1;

    if (port == PC) return 2;

    if (port == PD) return 3;

    if (port == PE) return 4;

    if (port == PF) return 5;

    return 0xFF;
}

static uint8_t GetPinIndex(uint32_t pin_mask)
{
    if (pin_mask == 0) return 0xFF;

    return 31 - __CLZ(pin_mask);
}


void Dynamic_GPIO_Update(uint8_t index, uint8_t mode)
{
    GpioConfig_t *config_to_update = &g_gpioInitTable[index];
    config_to_update->mode = mode;
    GPIO_SetMode(config_to_update->port, config_to_update->pin_mask, mode);
}


void SaveConfigToFlash(void)
{
    uint32_t i;
    uint32_t *source_data = (uint32_t *)g_gpioInitTable;
    uint32_t table_size_in_bytes = sizeof(g_gpioInitTable);

    SYS_UnlockReg();

    FMC_Open();
    FMC_EnableAPUpdate();
    FMC_Erase(CONFIG_STORAGE_ADDRESS);

    for (i = 0; i < table_size_in_bytes / 4; i++)
    {
        FMC_Write(CONFIG_STORAGE_ADDRESS + i * 4, source_data[i]);
    }
 FMC_DisableAPUpdate();
    FMC_Close();

    SYS_LockReg();

}

typedef struct {         
	  uint8_t i2c_cmd;
    uint8_t slave_addr;       
    uint8_t reg_addr_len;           
    uint8_t data_len;          
	  uint8_t data_buf_i2c[60];         
} i2c_manager_t;
i2c_manager_t i2c_manager;
//uint8_t data_index=0;

typedef struct {         
	  uint8_t i2c_status;
	  uint8_t data_reciver[63];         
} i2c_ack_t;

i2c_ack_t i2c_ack;
uint8_t i2c_data_index=0;

typedef struct {         
	  uint8_t i2c_cmd;
    uint32_t i2c_speed;        
} i2c_config_t;

typedef struct
{
    uint8_t original_command_id;
    uint8_t status_code;
    uint32_t i2c_speed;
} i2cResponsePacket_t;

void I2C_MasterRx(uint32_t u32Status)
{

	  i2c_ack.i2c_status=u32Status;
    if (u32Status == 0x08)                      /* START has been transmitted and prepare SLA+W */
    {
        I2C_SET_DATA(I2C0, (i2c_manager.slave_addr << 1)); /* Write SLA+W to Register I2CDAT */
        I2C_SET_CONTROL_REG(I2C0, I2C_CTL_SI);
			  i2c_data_index=0;
    }
    else if (u32Status == 0x18)                 /* SLA+W has been transmitted and ACK has been received */
    {
        I2C_SET_DATA(I2C0, i2c_manager.data_buf_i2c[i2c_data_index++]);
        I2C_SET_CONTROL_REG(I2C0, I2C_CTL_SI);
    }
    else if (u32Status == 0x20)                 /* SLA+W has been transmitted and NACK has been received */
    {
        I2C_SET_CONTROL_REG(I2C0, I2C_CTL_STO | I2C_CTL_SI);
    }
    else if (u32Status == 0x28)                 /* DATA has been transmitted and ACK has been received */
    {
        if (i2c_data_index < i2c_manager.reg_addr_len)
        {
            I2C_SET_DATA(I2C0, i2c_manager.data_buf_i2c[i2c_data_index++]);
            I2C_SET_CONTROL_REG(I2C0, I2C_CTL_SI);
        }
        else
        {
            I2C_SET_CONTROL_REG(I2C0, I2C_CTL_STA | I2C_CTL_SI);
        }
    }
    else if (u32Status == 0x10)                 /* Repeat START has been transmitted and prepare SLA+R */
    {
        I2C_SET_DATA(I2C0, (i2c_manager.slave_addr << 1) | 0x01);  /* Write SLA+R to Register I2CDAT */
        I2C_SET_CONTROL_REG(I2C0, I2C_CTL_SI);
			  i2c_data_index=0;
    }
    else if (u32Status == 0x40)                 /* SLA+R has been transmitted and ACK has been received */
    {
			  i2c_data_index=0;
			  if(i2c_manager.data_len==1)
				{
         I2C_SET_CONTROL_REG(I2C0, I2C_CTL_SI);
				}else{
				 I2C_SET_CONTROL_REG(I2C0, I2C_CTL_SI_AA);
				}
				
    }
    else if (u32Status == 0x58)                 /* DATA has been received and NACK has been returned */
    {
			 
        i2c_ack.data_reciver[i2c_data_index++] = I2C_GET_DATA(I2C0);
        I2C_SET_CONTROL_REG(I2C0, I2C_CTL_STO | I2C_CTL_SI);
        
    }
		 else if (u32Status == 0x50)                 /* DATA has been received and ACK has been returned */
    {
			
			  if(i2c_data_index<(i2c_manager.data_len-2))
				{
        i2c_ack.data_reciver[i2c_data_index++] = I2C_GET_DATA(I2C0);   
        I2C_SET_CONTROL_REG(I2C0, I2C_CTL_SI_AA);
        }
				else
				{
				i2c_ack.data_reciver[i2c_data_index++] = I2C_GET_DATA(I2C0);
        I2C_SET_CONTROL_REG(I2C0, I2C_CTL_SI);
				}
    }
    else
    {
			  
        /* TO DO */
        dbgprintf("Status 0x%x is NOT processed\n", u32Status);
    }
		uint32_t u32TimeOutCount = SystemCoreClock;
    while ((I2C0)->CTL0 & I2C_CTL0_STO_Msk)
    {
			
			  i2c_ack.i2c_status=I2C_GET_STATUS(I2C0); //bus free 0xf8
        u32TimeOutCount--;
        if(u32TimeOutCount == 0)
        {
            break;
        }
    }
}

/*---------------------------------------------------------------------------------------------------------*/
/*  I2C Tx Callback Function                                                                               */
/*---------------------------------------------------------------------------------------------------------*/
void I2C_MasterTx(uint32_t u32Status)
{
		i2c_ack.i2c_status=u32Status;
    if (u32Status == 0x08)                      /* START has been transmitted */
    {
        I2C_SET_DATA(I2C0, i2c_manager.slave_addr << 1);  /* Write SLA+W to Register I2CDAT */
        I2C_SET_CONTROL_REG(I2C0, I2C_CTL_SI);
			i2c_data_index=0;
    }
    else if (u32Status == 0x18)                 /* SLA+W has been transmitted and ACK has been received */
    {
        I2C_SET_DATA(I2C0, i2c_manager.data_buf_i2c[i2c_data_index++]);
        I2C_SET_CONTROL_REG(I2C0, I2C_CTL_SI);
    }
    else if (u32Status == 0x20)                 /* SLA+W has been transmitted and NACK has been received */
    {
        I2C_SET_CONTROL_REG(I2C0, I2C_CTL_STA | I2C_CTL_STO | I2C_CTL_SI);
    }
    else if (u32Status == 0x28)                 /* DATA has been transmitted and ACK has been received */
    {
        if (i2c_data_index != (i2c_manager.reg_addr_len+i2c_manager.data_len))
        {
            I2C_SET_DATA(I2C0, i2c_manager.data_buf_i2c[i2c_data_index++]);
            I2C_SET_CONTROL_REG(I2C0, I2C_CTL_SI);
        }
        else
        {
            I2C_SET_CONTROL_REG(I2C0, I2C_CTL_STO | I2C_CTL_SI);
            
        }
    }
    else
    {
        /* TO DO */
        dbgprintf("Status 0x%x is NOT processed\n", u32Status);
    }
		
		  uint32_t u32TimeOutCount = SystemCoreClock;
    while ((I2C0)->CTL0 & I2C_CTL0_STO_Msk)
    {
			  i2c_ack.i2c_status=I2C_GET_STATUS(I2C0); //bus free 0xf8
        u32TimeOutCount--;
        if(u32TimeOutCount == 0)
        {
            break;
        }
    }
		
}

typedef void (*I2C_FUNC)(uint32_t u32Status);

static I2C_FUNC s_pfnI2C0Handler = NULL;

/*---------------------------------------------------------------------------------------------------------*/
/*  I2C0 IRQ Handler                                                                                       */
/*---------------------------------------------------------------------------------------------------------*/
void I2C0_IRQHandler(void)
{
    uint32_t u32Status;

    u32Status = I2C_GET_STATUS(I2C0);

    if (I2C_GET_TIMEOUT_FLAG(I2C0))
    {
        /* Clear I2C0 Timeout Flag */
        I2C_ClearTimeoutFlag(I2C0);
    }
    else
    {
        if (s_pfnI2C0Handler != NULL)
            s_pfnI2C0Handler(u32Status);
    }
}


int ParseCmd(unsigned char *buffer, uint8_t len)
{
	memset(&response_buffer, 0, sizeof(response_buffer));
	if((buffer[0]&0xf0)==0xb0) // gpio command set
	{
		memcpy(&i2c_manager, buffer, sizeof(i2c_manager));
		i2cResponsePacket_t *i2cResponsePacket;
		i2cResponsePacket = (i2cResponsePacket_t *)response_buffer;
		i2cResponsePacket->original_command_id=i2c_manager.i2c_cmd;
     switch (i2c_manager.i2c_cmd)
    {
			 case 0xb1: //i2c speed config
			 {
				i2c_config_t *i2c_config;
				i2c_config = (i2c_config_t *)buffer;
				i2cResponsePacket->i2c_speed=I2C_Open(I2C0,i2c_config->i2c_speed);
				i2cResponsePacket->status_code=0;
				 
			  break;
			 }
			 case 0xb2: //write
			 {
		    i2c_ack.i2c_status=0x0;
        /* I2C function to write data to slave */
        s_pfnI2C0Handler = (I2C_FUNC)I2C_MasterTx;
        /* I2C as master sends START signal */
        I2C_SET_CONTROL_REG(I2C0, I2C_CTL_STA);
				//while(i2c_ack->i2c_status!=0xf8){} 
				 i2cResponsePacket->status_code=0;
			 break;
			 }
			 case 0xb3: //read
			 {
				i2c_ack.i2c_status=0x0;
       /* I2C function to write data to slave */
        s_pfnI2C0Handler = (I2C_FUNC)I2C_MasterRx;

        /* I2C as master sends START signal */
        I2C_SET_CONTROL_REG(I2C0, I2C_CTL_STA);	
				//while(i2c_ack->i2c_status!=0xf8){} 
				 i2cResponsePacket->status_code=0;
				break;
			 }
			 case 0xb4:
			 {
			 i2c_ack.i2c_status=I2C_GET_STATUS(I2C0);
			 if(i2c_ack.i2c_status==0xf8) 
			 {
				 memcpy(response_buffer, &i2c_ack, sizeof(response_buffer)); 
			 }
			 else
			 {
			 response_buffer[0]=i2c_ack.i2c_status;
			 }
			 break;
			 }		 
		}
		
	}
	else if((buffer[0]&0xf0)==0xa0) // gpio command set
	{
		 GpioCommandPacket *cmd = (GpioCommandPacket *)buffer;
    
		GpioResponsePacket *gpio_response;
		gpio_response = (GpioResponsePacket *)response_buffer;
    gpio_response->original_command_id = cmd->command_id;
    gpio_response->pin_index = cmd->pin_index;
    gpio_response->status_code = 1; //false

    switch (cmd->command_id)
    {
        case 0xA1: //modify table
        {
            if (cmd->pin_index < GPIO_TABLE_SIZE-1)
            {
                Dynamic_GPIO_Update(cmd->pin_index, cmd->mode);
                gpio_response->status_code = 0;
            }
            else
            {
                gpio_response->status_code = 1; //false
            }

            break;

        }

        case 0xA2: // Write Pin
        {
            uint8_t value_to_write = cmd->value;
            GPIO_T *p = g_gpioInitTable[cmd->pin_index].port;
            uint32_t m = g_gpioInitTable[cmd->pin_index].pin_mask;
            g_gpioInitTable[cmd->pin_index].mode=cmd->mode;
					  GPIO_SetMode(g_gpioInitTable[cmd->pin_index].port, g_gpioInitTable[cmd->pin_index].pin_mask, cmd->mode);					
            uint8_t p_idx = GetPortIndex(p);
            uint8_t n_idx = GetPinIndex(m);
            GPIO_PIN_DATA(p_idx, n_idx) = value_to_write;
            gpio_response->read_value =  GPIO_PIN_DATA(p_idx, n_idx);
            if (p_idx == 0xFF || n_idx == 0xFF)
            {
                gpio_response->status_code = 1;
            }
            else
            {
                gpio_response->status_code = 0; // OK
            }

            break;
        }

        case 0xA3: // Read Pin
        {
            GPIO_T *p = g_gpioInitTable[cmd->pin_index].port;
            uint32_t m = g_gpioInitTable[cmd->pin_index].pin_mask;
            uint8_t p_idx = GetPortIndex(p);
            uint8_t n_idx = GetPinIndex(m);           
            gpio_response->read_value = GPIO_PIN_DATA(p_idx, n_idx);
						gpio_response->mode=g_gpioInitTable[cmd->pin_index].mode;
					  gpio_response->read_value =  GPIO_PIN_DATA(p_idx, n_idx);
            if (p_idx == 0xFF || n_idx == 0xFF)
            {
                gpio_response->status_code = 1;
            }
            else
            {
                gpio_response->status_code = 0; // OK
            }

            break;
        }
        case 0xA4: // updated Pin table
        {
           SaveConfigToFlash();         
           gpio_response->status_code = 0; // OK        
            break;
        }
        default:

            break;
    }
	}
	buffer[0]=0x0;
}
void I2C0_Init(void)
{
    /* Open I2C0 and set clock to 100k */
    I2C_Open(I2C0, 100000);

    /* Get I2C0 Bus Clock */
    dbgprintf("I2C clock %d Hz\n", I2C_GetBusClockFreq(I2C0));

    I2C_EnableInt(I2C0);
    NVIC_EnableIRQ(I2C0_IRQn);
}

/*---------------------------------------------------------------------------------------------------------*/
/*  Main Function                                                                                          */
/*---------------------------------------------------------------------------------------------------------*/
int32_t main(void)
{
#if CRYSTAL_LESS
    uint32_t u32TrimInit;
#endif
    /* Unlock protected registers */
    SYS_UnlockReg();

    SYS_Init();
    UART0_Init();

    USBD_Open(&gsInfo, HID_ClassRequest, NULL);

    /* Endpoint configuration */
    HID_Init();
    USBD_Start();

    NVIC_EnableIRQ(USBD_IRQn);
    NVIC_EnableIRQ(UART0_IRQn);

#if CRYSTAL_LESS
    /* Backup default trim value */
    u32TrimInit = M32(TRIM_INIT);

    /* Clear SOF */
    USBD_CLR_INT_FLAG(USBD_INTSTS_SOFIF_Msk);
#endif

    CLK_EnableModuleClock(GPA_MODULE);
    CLK_EnableModuleClock(GPB_MODULE);
		CLK_EnableModuleClock(GPC_MODULE);
		CLK_EnableModuleClock(GPF_MODULE);
		CLK_EnableModuleClock(GPB_MODULE);
		
		I2C0_Init();
    // power on reload form table
#if 0
		i2c_manager.i2c_cmd=0xb1;
		i2c_manager.slave_addr=0x50;
		i2c_manager.reg_addr_len=2;
    i2c_manager.data_len=1;
    i2c_manager.data_buf_i2c[0]=0x00;
    i2c_manager.data_buf_i2c[1]=0x01;
    i2c_manager.data_buf_i2c[2]=0x02;
		i2c_ack.i2c_status=0x0;
       /* I2C function to write data to slave */
        s_pfnI2C0Handler = (I2C_FUNC)I2C_MasterTx;
        /* I2C as master sends START signal */
        I2C_SET_CONTROL_REG(I2C0, I2C_CTL_STA);
while(i2c_ack.i2c_status!=0xf8){

}
#endif


#if 0			
i2c_ack.i2c_status=0x0;
			i2c_manager.i2c_cmd=0xb1;
		i2c_manager.slave_addr=0x50;
		i2c_manager.reg_addr_len=2;
    i2c_manager.data_len=2;
    i2c_manager.data_buf_i2c[0]=0x00;
    i2c_manager.data_buf_i2c[1]=0x00;
       /* I2C function to write data to slave */
        s_pfnI2C0Handler = (I2C_FUNC)I2C_MasterRx;

        /* I2C as master sends START signal */
        I2C_SET_CONTROL_REG(I2C0, I2C_CTL_STA);	
				while(i2c_ack.i2c_status!=0xf8){

}
#endif

				


		LoadConfigFromFlash();
    GPIO_InitFromTable(g_gpioInitTable, GPIO_TABLE_SIZE-1);

    while (1)
    {

#if CRYSTAL_LESS

        /* Start USB trim function if it is not enabled. */
        if ((SYS->HIRCTRIMCTL & SYS_HIRCTRIMCTL_FREQSEL_Msk) != 0x1)
        {
            /* Start USB trim only when USB signal arrived */
            if (USBD->INTSTS & USBD_INTSTS_SOFIF_Msk)
            {
                /* Clear SOF */
                USBD_CLR_INT_FLAG(USBD_INTSTS_SOFIF_Msk);

                /*
                    USB clock trim function:
                    HIRC Trimming with boundary function enhances robustility
                    and keeps HIRC in right frequency while receiving unstable USB signal
                */
                SYS->HIRCTRIMCTL = (0x1 << SYS_HIRCTRIMCTL_REFCKSEL_Pos)
                                   | (0x1 << SYS_HIRCTRIMCTL_FREQSEL_Pos)
                                   | (0x0 << SYS_HIRCTRIMCTL_LOOPSEL_Pos)
                                   | (0x1 << SYS_HIRCTRIMCTL_BOUNDEN_Pos)
                                   | (10  << SYS_HIRCTRIMCTL_BOUNDARY_Pos);
            }
        }

        /* Disable USB Trim when any error found */
        if (SYS->HIRCTRIMSTS & (SYS_HIRCTRIMSTS_CLKERIF_Msk | SYS_HIRCTRIMSTS_TFAILIF_Msk))
        {
            /* Init TRIM */
            M32(TRIM_INIT) = u32TrimInit;

            /* Disable USB clock trim function */
            SYS->HIRCTRIMCTL = 0;

            /* Clear trim error flags */
            SYS->HIRCTRIMSTS = SYS_HIRCTRIMSTS_CLKERIF_Msk | SYS_HIRCTRIMSTS_TFAILIF_Msk;

            /* Clear SOF */
            USBD_CLR_INT_FLAG(USBD_INTSTS_SOFIF_Msk);
        }

#endif

        /* Enter power down when USB suspend */
        if (g_u8Suspend)
            PowerDown();

        VCOM_TransferData();

        if (bUsbDataReady == TRUE)
        {
            ParseCmd((uint8_t *)usb_rcvbuf, EP3_MAX_PKT_SIZE);

            uint8_t *ptr;
            ptr = (uint8_t *)(USBD_BUF_BASE + USBD_GET_EP_BUF_ADDR(EP5));
            USBD_MemCopy(ptr, (uint8_t *)&response_buffer, EP5_MAX_PKT_SIZE);
            USBD_SET_PAYLOAD_LEN(EP5, EP5_MAX_PKT_SIZE);
            bUsbDataReady = FALSE;
        }

    }
}



/*** (C) COPYRIGHT 2019 Nuvoton Technology Corp. ***/

