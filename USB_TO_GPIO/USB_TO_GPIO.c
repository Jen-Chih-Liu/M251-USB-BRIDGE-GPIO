// USB_TO_GPIO.cpp : This file contains the 'main' function. Program execution begins and ends there.
//
#define  _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hidapi.h"
#include "stdint.h"
// ======================= 通訊協議與設備定義 =======================
// *** 重要 ***: 這兩個值必須和您在 MCU 韌體中設定的一樣
#define YOUR_DEVICE_VID 0x0416 // Nuvoton 的公用 VID
#define YOUR_DEVICE_PID 0xdc00 // 您的自訂 PID
#define debug_printf(fmt, ...)	(printf(fmt, ## __VA_ARGS__))
// --- PC -> MCU 指令封包結構 (必須與 MCU 端完全一致) ---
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


// --- MCU -> PC 回應封包結構 (必須與 MCU 端完全一致) ---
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
#if 0
#define PA0 0
#define PA1 1
#define PA2 2
#define PA3 3
#define PB12 4
#define PB13 5
#define PB14 6
#define PF2 7
#define PF3 8
#define PF0 9
#define PF1 10
#endif 


#define PA0 0
#define PA1 1
#define PA2 2
#define PA3 3
#define PB14 6


#define GPIO_MODE_INPUT              0x0UL                  /*!< Input Mode */
#define GPIO_MODE_OUTPUT             0x1UL                  /*!< Output Mode */
#define GPIO_MODE_OPEN_DRAIN         0x2UL                  /*!< Open-Drain Mode */
#define GPIO_MODE_QUASI              0x3UL                  /*!< Quasi-bidirectional Mode */
#define USB_DEFAULT_VID		0x0416	/**< Default VID */
#define USB_DEFAULT_PID		0xDC00	/**< Default PID */

typedef struct device_list_t device_list_t;
struct device_list_t {
    device_list_t* next;	// Next device in list
    char* devPath;			// Device path (this is unique to each physical device)
    wchar_t* serial;		// Serial number
    int id;					// ID
};

// Linked list of devices
static device_list_t* devList;

// Clear linked list of all devices
static void clearUsbDevList(void)
{
    device_list_t* dev = devList;
    while (dev)
    {
        free(dev->devPath);
        free(dev->serial);

        device_list_t* temp = dev;
        dev = dev->next;
        free(temp);
    }
    devList = NULL;
}

// Add a device to linked list
static void addUsbDevList(int id, struct hid_device_info* dev2)
{
    device_list_t* dev = devList;
    if (dev != NULL) // Root is defined
    {
        // Find last item
        for (; dev->next; dev = dev->next);

        // Make next item
        dev->next = malloc(sizeof(device_list_t));
        dev = dev->next;
    }
    else // No root, need to make it
    {
        // Make root item
        devList = malloc(sizeof(device_list_t));
        dev = devList;
    }

    // Assign data
    dev->next = NULL;

    // TODO use wcsdup and stuff here instead of malloc?

    // Path
    dev->devPath = malloc(strlen(dev2->path) + 1);
    strcpy(dev->devPath, dev2->path);

    // Serial
    if (!dev2->serial_number)
        dev->serial = NULL;
    else
    {
        int len = wcslen(dev2->serial_number);
        dev->serial = malloc((len * sizeof(wchar_t)) + sizeof(wchar_t));
        wcsncpy(dev->serial, dev2->serial_number, len);
        dev->serial[len] = L'\0';
    }

    dev->id = id;
}

typedef struct {
    void* handle;	/**< Device handle */
    char* path;		/**< Device path, used to identify the physical device */
}usb_dev;


int nuvoton_usb_find(int vid, int pid, wchar_t* manufacturer, wchar_t* product, wchar_t* serial)
{
    int count = 0;

    clearUsbDevList();

    struct hid_device_info* allDevices = hid_enumerate(vid, pid);
    struct hid_device_info* currentDevice;
    currentDevice = allDevices;

    while (currentDevice)
    {
        debug_printf("Device Found\n  type: %04hx %04hx\n  path: %s\n  serial_number: %ls", currentDevice->vendor_id, currentDevice->product_id, currentDevice->path, currentDevice->serial_number ? currentDevice->serial_number : L"(NONE)");
        debug_printf("\n");
        debug_printf("  Manufacturer: %ls\n", currentDevice->manufacturer_string);
        debug_printf("  Product:      %ls\n", currentDevice->product_string);
        debug_printf("  Release:      %hx\n", currentDevice->release_number);
        debug_printf("  Interface:    %d\n", currentDevice->interface_number);
        debug_printf("\n");


            addUsbDevList(count, currentDevice);
            count++;
        
        currentDevice = currentDevice->next;
    }

    hid_free_enumeration(allDevices);

    return count;
}

void  nuvoton_usb_close(usb_dev* device)
{
    if (device)
    {
        hid_close(device->handle);
        device->handle = NULL;
        free(device->path); // <-- 新增這一行來釋放路徑字串
        free(device);
        //device = NULL; // needed? this isnt a pointer to a pointer
    }
}
static usb_dev* open(char* devPath)
{
    if (!devPath)
        return NULL;

    // Open device
    hid_device* handle = hid_open_path(devPath);
    if (!handle)
        return NULL;

    // TODO use strdup?

    // Store device info
    usb_dev* device = calloc(1, sizeof(usb_dev));
    device->handle = handle;
    device->path = malloc(strlen(devPath) + 1);
    strcpy(device->path, devPath);

    return device;
}

usb_dev* nuvoton_usb_open(void)
{
    if (devList)
        return open(devList->devPath);
    return NULL;
}
typedef enum
{
    USB_SUCCESS = 0,		/**< All is well */
    USB_ERROR = -1,			/**< General error */
    USB_INVALID_ARG = -2,	/**< Invalid argument supplied, probably a null pointer */
    USB_ERROR_HID = -3		/**< HIDAPI returned an error */
}report_error;
report_error  nuvoton_usb_init(void)
{
    clearUsbDevList();

    int res = hid_init();
    if (res < 0)
    {
        printf("HIDAPI Init failed");
        return USB_ERROR_HID;
    }

    return USB_SUCCESS;
}

void  usb_exit(void)
{
    clearUsbDevList();
    hid_exit();

    // TODO return errors from hid_exit
}
#define REPORT_SIZE	64
#define HID_REPORT_SIZE REPORT_SIZE+1

int ReadGpioPin(usb_dev* pDev, uint8_t pin_index, GpioResponsePacket* response_out)
{
    // --- 1. 參數驗證 ---
    if (pDev == NULL) {
        fprintf(stderr, "錯誤: ReadGpioPin 收到無效的參數。\n");
        return -1;
    }

    // --- 2. 準備指令封包 ---
    GpioCommandPacket cmd_packet;
    memset(&cmd_packet, 0, sizeof(cmd_packet));
    cmd_packet.command_id = 0xA3; // Read Pin 指令
    cmd_packet.pin_index = pin_index;

    // --- 3. 發送指令 ---
    unsigned char send_buffer[HID_REPORT_SIZE];
    send_buffer[0] = 0x00; // Report ID
    memcpy(&send_buffer[1], &cmd_packet, sizeof(cmd_packet));

    if (hid_write(pDev->handle, send_buffer, sizeof(send_buffer)) < 0) {
        fprintf(stderr, "寫入 HID 報告失敗！\n");
        return -2;
    }
    printf("指令 [0x%02X, Pin: %d] 已發送...\n", cmd_packet.command_id, cmd_packet.pin_index);

    // --- 4. 接收回應 ---
    unsigned char receive_buffer[HID_REPORT_SIZE];
    int res = hid_read_timeout(pDev->handle, receive_buffer, sizeof(receive_buffer), 2000); // 2秒超時

    if (res <= 0) {
        if (res == 0) fprintf(stderr, "讀取超時，MCU 沒有回應。\n");
        else fprintf(stderr, "讀取回應失敗！\n");
        return -3;
    }

    // --- 5. 處理並回傳結果 ---
    // 將收到的資料複製到使用者提供的 response_out 結構中
    memcpy(response_out, receive_buffer, sizeof(GpioResponsePacket));

    // 檢查 MCU 回應的狀態碼
    if (response_out->status_code != 0) {
        fprintf(stderr, "MCU 回應了一個錯誤狀態碼: %d\n", response_out->status_code);
        return -4;
    }

    return 0; // 一切成功
}
/**
 * @brief 發送寫入指令到指定的 GPIO 腳位，並接收 MCU 的操作結果回應。
 *
 * @param pDev 指向已開啟的 usb_dev 設備結構。
 * @param pin_index 要寫入的 GPIO 在 MCU 表格中的索引。
 * @param value 要寫入的值 (通常是 0 或 1)。
 *
 * @return int 狀態碼:
 * 0  : 成功發送指令並收到 MCU 的成功回應。
 * -1  : 無效的參數 (如 pDev 為 NULL)。
 * -2  : hid_write() 發送失敗。
 * -3  : hid_read_timeout() 讀取超時或失敗。
 * -4  : MCU 回應了錯誤狀態 (status_code != 0)。
 */
int WriteGpioPin(usb_dev* pDev, uint8_t pin_index, uint8_t gpio_mode, uint8_t value)
{
    // --- 1. 參數驗證 ---
    if (pDev == NULL || pDev->handle == NULL) {
        fprintf(stderr, "錯誤: WriteGpioPin 收到無效的設備控制代碼。\n");
        return -1;
    }

    // --- 2. 準備指令封包 ---
    GpioCommandPacket cmd_packet;
    memset(&cmd_packet, 0, sizeof(cmd_packet));
    cmd_packet.command_id = 0xA2; // Write Pin 指令
    cmd_packet.pin_index = pin_index;
    cmd_packet.mode = gpio_mode;
    cmd_packet.value = value;

    // --- 3. 發送指令 ---
    unsigned char send_buffer[HID_REPORT_SIZE]; // 64B payload + 1B report ID
    send_buffer[0] = 0x00; // Report ID
    memcpy(&send_buffer[1], &cmd_packet, sizeof(cmd_packet));

    if (hid_write(pDev->handle, send_buffer, sizeof(send_buffer)) < 0) {
        fprintf(stderr, "寫入 HID 報告失敗！\n");
        return -2;
    }
    printf("指令 [0x%02X, Pin: %d, Value: %d] 已發送...\n", cmd_packet.command_id, cmd_packet.pin_index, cmd_packet.value);

    // --- 4. 接收 MCU 的執行結果回應 ---
    unsigned char receive_buffer[HID_REPORT_SIZE];
    int res = hid_read_timeout(pDev->handle, receive_buffer, HID_REPORT_SIZE,2000); // 2秒超時

    if (res <= 0) {
        if (res == 0) fprintf(stderr, "讀取超時，MCU 沒有回應。\n");
        else fprintf(stderr, "讀取回應失敗！\n");
        return -3;
    }

    // --- 5. 處理並回傳結果 ---
    GpioResponsePacket* response = (GpioResponsePacket*)receive_buffer;
    if (response->status_code != 0) {
        fprintf(stderr, "MCU 回應了一個錯誤狀態碼: %d\n", response->status_code);
        return -4;
    }

    // MCU 回應成功
    printf("MCU 確認: 腳位 %d 寫入操作成功。\n", response->pin_index);
    return 0; // 一切成功
}

int SaveGpioTable(usb_dev* pDev, GpioResponsePacket* response_out)
{
    // --- 1. 參數驗證 ---
    if (pDev == NULL) {
        fprintf(stderr, "錯誤: ReadGpioPin 收到無效的參數。\n");
        return -1;
    }

    // --- 2. 準備指令封包 ---
    GpioCommandPacket cmd_packet;
    memset(&cmd_packet, 0, sizeof(cmd_packet));
    cmd_packet.command_id = 0xA4; 
    
    // --- 3. 發送指令 ---
    unsigned char send_buffer[HID_REPORT_SIZE];
    send_buffer[0] = 0x00; // Report ID
    memcpy(&send_buffer[1], &cmd_packet, sizeof(cmd_packet));

    if (hid_write(pDev->handle, send_buffer, sizeof(send_buffer)) < 0) {
        fprintf(stderr, "寫入 HID 報告失敗！\n");
        return -2;
    }
    printf("指令 [0x%02X, Pin: %d] 已發送...\n", cmd_packet.command_id, cmd_packet.pin_index);

    // --- 4. 接收回應 ---
    unsigned char receive_buffer[HID_REPORT_SIZE];
    int res = hid_read_timeout(pDev->handle, receive_buffer, sizeof(receive_buffer), 2000); // 2秒超時

    if (res <= 0) {
        if (res == 0) fprintf(stderr, "讀取超時，MCU 沒有回應。\n");
        else fprintf(stderr, "讀取回應失敗！\n");
        return -3;
    }

    // --- 5. 處理並回傳結果 ---
    // 將收到的資料複製到使用者提供的 response_out 結構中
    memcpy(response_out, receive_buffer, sizeof(GpioResponsePacket));

    // 檢查 MCU 回應的狀態碼
    if (response_out->status_code != 0) {
        fprintf(stderr, "MCU 回應了一個錯誤狀態碼: %d\n", response_out->status_code);
        return -4;
    }

    return 0; // 一切成功
}

int main(int argc, char* argv[])
{
    GpioCommandPacket cmd_packet;
    memset(&cmd_packet, 0, sizeof(cmd_packet));
        
        nuvoton_usb_init();

        int count = nuvoton_usb_find(USB_DEFAULT_VID, USB_DEFAULT_PID, NULL, NULL, NULL);
        printf("found %d devices\n", count);
        usb_dev* myDev = nuvoton_usb_open();
        if (!myDev)
        {
            usb_exit();
            printf("No USB CHIP found\n\r");
            return 0;
        }
        puts("done");

        int status_write = WriteGpioPin(myDev, PA0, GPIO_MODE_OUTPUT,1); // 將 PA0 (索引 0) 設為 1

        if (status_write == 0)
        {
            printf("寫入 PA0 操作成功！\n");
        }
        else
        {
            printf("寫入 PA0 失敗，錯誤碼: %d\n", status_write);
        }
        GpioResponsePacket response;

        // 讀取索引為 5 的腳位
        int status = ReadGpioPin(myDev, PA2, &response);

        // 根據回傳的狀態碼來判斷結果
        if (status == 0)
        {
            // 只有在完全成功時，才解析並印出結果
            printf("------------------------------------\n");
            printf("成功讀取腳位 %d 的狀態:\n", response.pin_index);
            printf("  - 當前模式: %d\n", response.mode);
            printf("  - 讀取到的值: %d\n", response.read_value);
            printf("------------------------------------\n");
        }
        else
        {
            printf("讀取腳位 5 失敗，錯誤碼: %d\n", status);
        }

        //SaveGpioTable(myDev, &response);

        ConfigI2C_MasterSpeed(myDev, 400000);

        unsigned char temp[2] = {0xaa, 0xbb };
        WriteI2CDevice(myDev, 0x50, 0x0000, 2, temp, 2);
        ReadStatus(myDev);
        ReadI2CDevice_command(myDev, 0x50, 0x0000, 2,2);
        ReadStatus(myDev);
        unsigned char temp1[3] = { 0xcc, 0xdd, 0xda };
        WriteI2CDevice(myDev, 0x50, 0x0003, 2, temp1, 3);
        ReadStatus(myDev);
        ReadI2CDevice_command(myDev, 0x50, 0x0003, 2, 3);
        ReadStatus(myDev);

        nuvoton_usb_close(myDev);
        return 0;
}
typedef struct {
    uint8_t i2c_cmd;
    uint8_t slave_addr;
    uint8_t reg_addr_len;
    uint8_t data_len;
    uint8_t data_buf_i2c[60];
} i2c_manager_t;
typedef struct
{
    uint8_t original_command_id;
    uint8_t status_code;
    uint32_t i2c_speed;
} i2cResponsePacket_t;

typedef struct {
    uint8_t i2c_cmd;
    uint32_t i2c_speed;
} i2c_config_t;

int ConfigI2C_MasterSpeed(usb_dev* pDev,uint32_t i2c_clock)
{
    // --- 1. 參數驗證 ---
    if (pDev == NULL || pDev->handle == NULL) {
        fprintf(stderr, "錯誤: WriteGpioPin 收到無效的設備控制代碼。\n");
        return -1;
    }

  
    // --- 2. 準備指令封包 ---
    i2c_config_t i2c_config;
    memset(&i2c_config, 0, sizeof(i2c_config));
    i2c_config.i2c_cmd = 0xb1;
    i2c_config.i2c_speed = 400000;

    
    // --- 3. 發送指令 ---
    unsigned char send_buffer[HID_REPORT_SIZE]; // 64B payload + 1B report ID
    send_buffer[0] = 0x00; // Report ID
    memcpy(&send_buffer[1], &i2c_config, sizeof(i2c_config));

    if (hid_write(pDev->handle, send_buffer, sizeof(send_buffer)) < 0) {
        fprintf(stderr, "寫入 HID 報告失敗！\n");
        return -2;
    }
    printf("指令 [0x%02X,=] 已發送...\n", i2c_config.i2c_cmd);

    // --- 4. 接收 MCU 的執行結果回應 ---
    unsigned char receive_buffer[HID_REPORT_SIZE];
    int res = hid_read_timeout(pDev->handle, receive_buffer, HID_REPORT_SIZE, 2000); // 2秒超時

    if (res <= 0) {
        if (res == 0) fprintf(stderr, "讀取超時，MCU 沒有回應。\n");
        else fprintf(stderr, "讀取回應失敗！\n");
        return -3;
    }

    // --- 5. 處理並回傳結果 ---
    i2cResponsePacket_t* response = (i2cResponsePacket_t*)receive_buffer;
    if (response->status_code != 0) {
        fprintf(stderr, "MCU 回應了一個錯誤狀態碼: %d\n", response->status_code);
        return -4;
    }


    return 0; // 一切成功
}


int WriteI2CDevice(usb_dev* pDev, uint8_t dev_addr, uint32_t reg_addr, uint8_t reg_length,
    uint8_t* databuf, uint8_t data_length)
{
    // --- 1. 參數驗證 ---
    if (pDev == NULL || pDev->handle == NULL) {
        fprintf(stderr, "錯誤: WriteGpioPin 收到無效的設備控制代碼。\n");
        return -1;
    }

    if (dev_addr > 127) {
        fprintf(stderr, "address over\n");
        return -1;
    }
    if (reg_length+ data_length>60)
    {
        fprintf(stderr, "data is over size \n");
        return -1;
    }
    // --- 2. 準備指令封包 ---
    i2c_manager_t i2c_manager;
    memset(&i2c_manager, 0, sizeof(i2c_manager));
    i2c_manager.i2c_cmd = 0xb2; 
    i2c_manager.slave_addr = dev_addr;
    i2c_manager.reg_addr_len = reg_length;
    i2c_manager.data_len = data_length;
    for (int i = 0; i < reg_length; i++)
    {
        i2c_manager.data_buf_i2c[i] = (reg_addr >> (((reg_length-1)-i) * 8)) & 0xff;
    }
    for (int i = 0; i < (data_length); i++)
    {
        i2c_manager.data_buf_i2c[i+ reg_length] = databuf[i];
    }
    // --- 3. 發送指令 ---
    unsigned char send_buffer[HID_REPORT_SIZE]; // 64B payload + 1B report ID
    send_buffer[0] = 0x00; // Report ID
    memcpy(&send_buffer[1], &i2c_manager, sizeof(i2c_manager));

    if (hid_write(pDev->handle, send_buffer, sizeof(send_buffer)) < 0) {
        fprintf(stderr, "寫入 HID 報告失敗！\n");
        return -2;
    }
    printf("指令 [0x%02X,=] 已發送...\n", i2c_manager.i2c_cmd);

    // --- 4. 接收 MCU 的執行結果回應 ---
    unsigned char receive_buffer[HID_REPORT_SIZE];
    int res = hid_read_timeout(pDev->handle, receive_buffer, HID_REPORT_SIZE, 2000); // 2秒超時

    if (res <= 0) {
        if (res == 0) fprintf(stderr, "讀取超時，MCU 沒有回應。\n");
        else fprintf(stderr, "讀取回應失敗！\n");
        return -3;
    }

    // --- 5. 處理並回傳結果 ---
    i2cResponsePacket_t* response = (i2cResponsePacket_t*)receive_buffer;
    if (response->status_code != 0) {
        fprintf(stderr, "MCU 回應了一個錯誤狀態碼: %d\n", response->status_code);
        return -4;
    }


    return 0; // 一切成功
}

int ReadI2CDevice_command(usb_dev* pDev, uint8_t dev_addr, uint32_t reg_addr, uint8_t reg_length, uint8_t data_length)
{
    // --- 1. 參數驗證 ---
    if (pDev == NULL || pDev->handle == NULL) {
        fprintf(stderr, "錯誤: WriteGpioPin 收到無效的設備控制代碼。\n");
        return -1;
    }

    if (dev_addr > 127) {
        fprintf(stderr, "address over\n");
        return -1;
    }
    if (data_length > 60)
    {
        fprintf(stderr, "data is over size \n");
        return -1;
    }
    // --- 2. 準備指令封包 ---
    i2c_manager_t i2c_manager;
    memset(&i2c_manager, 0, sizeof(i2c_manager));
    i2c_manager.i2c_cmd = 0xb3;
    i2c_manager.slave_addr = dev_addr;
    i2c_manager.reg_addr_len = reg_length;
    i2c_manager.data_len = data_length;
    for (int i = 0; i < reg_length; i++)
    {
        i2c_manager.data_buf_i2c[i] = (reg_addr >> (((reg_length - 1) - i) * 8)) & 0xff;
    }

    // --- 3. 發送指令 ---
    unsigned char send_buffer[HID_REPORT_SIZE]; // 64B payload + 1B report ID
    send_buffer[0] = 0x00; // Report ID
    memcpy(&send_buffer[1], &i2c_manager, sizeof(i2c_manager));

    if (hid_write(pDev->handle, send_buffer, sizeof(send_buffer)) < 0) {
        fprintf(stderr, "寫入 HID 報告失敗！\n");
        return -2;
    }
    printf("指令 [0x%02X,=] 已發送...\n", i2c_manager.i2c_cmd);

    // --- 4. 接收 MCU 的執行結果回應 ---
    unsigned char receive_buffer[HID_REPORT_SIZE];
    int res = hid_read_timeout(pDev->handle, receive_buffer, HID_REPORT_SIZE, 2000); // 2秒超時

    if (res <= 0) {
        if (res == 0) fprintf(stderr, "讀取超時，MCU 沒有回應。\n");
        else fprintf(stderr, "讀取回應失敗！\n");
        return -3;
    }

    // --- 5. 處理並回傳結果 ---
    i2cResponsePacket_t* response = (i2cResponsePacket_t*)receive_buffer;
    if (response->status_code != 0) {
        fprintf(stderr, "MCU 回應了一個錯誤狀態碼: %d\n", response->status_code);
        return -4;
    }


    return 0; // 一切成功
}

typedef struct {
    uint8_t i2c_status;
    uint8_t data_reciver[63];
} i2c_ack_t;

int ReadStatus(usb_dev* pDev)
{
    // --- 1. 參數驗證 ---
    if (pDev == NULL || pDev->handle == NULL) {
        fprintf(stderr, "錯誤: WriteGpioPin 收到無效的設備控制代碼。\n");
        return -1;
    }


    // --- 2. 準備指令封包 ---
    i2c_manager_t i2c_manager;
    memset(&i2c_manager, 0, sizeof(i2c_manager));
    i2c_manager.i2c_cmd = 0xb4;
    

    // --- 3. 發送指令 ---
    unsigned char send_buffer[HID_REPORT_SIZE]; // 64B payload + 1B report ID
    send_buffer[0] = 0x00; // Report ID
    memcpy(&send_buffer[1], &i2c_manager, sizeof(i2c_manager));

    if (hid_write(pDev->handle, send_buffer, sizeof(send_buffer)) < 0) {
        fprintf(stderr, "寫入 HID 報告失敗！\n");
        return -2;
    }
    printf("指令 [0x%02X,=] 已發送...\n", i2c_manager.i2c_cmd);

    // --- 4. 接收 MCU 的執行結果回應 ---
    unsigned char receive_buffer[HID_REPORT_SIZE];
    int res = hid_read_timeout(pDev->handle, receive_buffer, HID_REPORT_SIZE, 2000); // 2秒超時

    if (res <= 0) {
        if (res == 0) fprintf(stderr, "讀取超時，MCU 沒有回應。\n");
        else fprintf(stderr, "讀取回應失敗！\n");
        return -3;
    }

    // --- 5. 處理並回傳結果 ---
    i2c_ack_t* i2c_ack = (i2c_ack_t*)receive_buffer;
    printf("i2c ack: 0x%x\n", i2c_ack->i2c_status);

    if (i2c_ack->i2c_status == 0xf8)
    {
        for (int i = 0; i < 63; i++)
        {
            printf("data buf[%d] : 0x%x ", i, i2c_ack->data_reciver[i]);
        }
    }

    return 0; // 一切成功
}