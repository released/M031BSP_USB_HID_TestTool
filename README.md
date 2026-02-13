# M031BSP_USB_HID_TestTool
M031BSP_USB_HID_TestTool

update @ 2026/02/13

1. init UART0 (PB12 : UART0_RX , PB13 : UART0_TX) for printf

2. init USB device , by using M032 EVB

- USB VID / PID 
```c
/* Define the vendor id and product id */
#define USBD_VID        0x0416
#define USBD_PID        0x5020
```

- USB Vendor String and USB Product String
```c
/*!<USB Vendor String Descriptor */
uint8_t gu8VendorStringDesc[] =
{
    16,
    DESC_STRING,
    'N', 0, 'u', 0, 'v', 0, 'o', 0, 't', 0, 'o', 0, 'n', 0
};

/*!<USB Product String Descriptor */
uint8_t gu8ProductStringDesc[] =
{
    26,             /* bLength          */
    DESC_STRING,    /* bDescriptorType  */
    'H', 0, 'I', 0, 'D', 0, ' ', 0, 'T', 0, 'r', 0, 'a', 0, 'n', 0, 's', 0, 'f', 0, 'e', 0, 'r', 0
};
```


3. under \SampleCode\Template\HidTestTool\HidTestTool.exe , is HID tool for test USB HID communication

![image](https://github.com/released/M031BSP_USB_HID_TestTool/blob/main/main_window.jpg) 

4. target c code : hid_tool_api.c , hid_tool_api.h

- how to porting in BSP code , 

```c

void USBD_IRQHandler(void)
{
	...
	
        if (u32State & USBD_STATE_USBRST)
        {
            /* Bus reset */
            USBD_ENABLE_USB();
            USBD_SwReset();
            g_u8Suspend = 0;
#if 1
            HidTool_ResetState();
#else
            /* legacy: no extra reset actions */
#endif
        }
		
	...
}


void EP2_Handler(void)  /* Interrupt IN handler */
{
#if 1
    /* IN transfer handled in main loop via HidTool_Process() */
#else
    HID_SetInReport();
#endif
}


void EP3_Handler(void)  /* Interrupt OUT handler */
{
#if 1
    HidTool_OnOutReady();
#else
    uint8_t *ptr;
    /* Interrupt OUT */
    ptr = (uint8_t *)(USBD_BUF_BASE + USBD_GET_EP_BUF_ADDR(EP3));
    HID_GetOutReport(ptr, USBD_GET_PAYLOAD_LEN(EP3));
    USBD_SET_PAYLOAD_LEN(EP3, EP3_MAX_PKT_SIZE);
#endif
}

```

5. by using tool (HidTestTool\HidTestTool.exe)

- below is send command once example : 

```c
[HOST TO MCU] 5A 5A 1A FF ...
[MCU TO HOST] 5A 5A 1A [LSB_DATA0] [MSB_DATA0] [LSB_DATA1] [MSB_DATA1] [LSB_DATA1] [MSB_DATA1] ... [counter] A5 A5
```

![image](https://github.com/released/M031BSP_USB_HID_TestTool/blob/main/tool_send_once.jpg) 


![image](https://github.com/released/M031BSP_USB_HID_TestTool/blob/main/log_send_once.jpg) 


- when select multi command and send once 

```c
[HOST TO MCU] 5A 5A 1A FF ...
[MCU TO HOST] 5A 5A 1A [LSB_DATA0] [MSB_DATA0] [LSB_DATA1] [MSB_DATA1] [LSB_DATA1] [MSB_DATA1] ... [counter] A5 A5

[HOST TO MCU] 5A 5A 1B FF ...
[MCU TO HOST] 5A 5A 1B [LSB_FIX0] [MSB_FIX0] ... [counter] A5 A5

[HOST TO MCU] 5A 5A 1C FF ...
[MCU TO HOST] 5A 5A 1C B0 ... [counter] A5 A5
````

![image](https://github.com/released/M031BSP_USB_HID_TestTool/blob/main/tool_send_multi_cmd.jpg) 


![image](https://github.com/released/M031BSP_USB_HID_TestTool/blob/main/log_send_multi_cmd.jpg) 


- when select send command with limit times 

![image](https://github.com/released/M031BSP_USB_HID_TestTool/blob/main/tool_send_limited_times_cmd.jpg) 


![image](https://github.com/released/M031BSP_USB_HID_TestTool/blob/main/log_send_limited_times_cmd.jpg) 



- when select send command with period 

![image](https://github.com/released/M031BSP_USB_HID_TestTool/blob/main/tool_send_cmd_period_send.jpg) 


![image](https://github.com/released/M031BSP_USB_HID_TestTool/blob/main/log_send_cmd_period_send.jpg) 



- when select send command with hand-shaking mode (send 1 column DATA will be the hand-shaking key command)

need to set below define
```c
#define HID_HANDSHAKE_ENABLE_DEFAULT    (1)
```

```c
[HOST TO MCU] 5A 5A 11 22 ...
[MCU TO HOST] DO ECHO (5A 5A 11 22 ...)

[HOST TO MCU] 5A 5A NORMAL COMMAND1 ...
[MCU TO HOST] 5A 5A RETURN NORMAL COMMAND1 RESULT

[HOST TO MCU] 5A 5A 11 22 ...
[MCU TO HOST] DO ECHO (5A 5A 11 22 ...)

[HOST TO MCU] 5A 5A NORMAL COMMAND2 ...
[MCU TO HOST] 5A 5A RETURN NORMAL COMMAND2 RESULT

...

``` 


![image](https://github.com/released/M031BSP_USB_HID_TestTool/blob/main/tool_send_hand_shake_mode.jpg) 


![image](https://github.com/released/M031BSP_USB_HID_TestTool/blob/main/tool_hand_shake_mode_tip.jpg) 


![image](https://github.com/released/M031BSP_USB_HID_TestTool/blob/main/log_send_hand_shake_mode.jpg) 



- when select send command with echo mode (MCU WILL return every HOST command by echo)

need to set below define
```c
#define HID_HANDSHAKE_ENABLE_DEFAULT    (0)
```

```c
[HOST TO MCU] 5A 5A 11 22 ...
[MCU TO HOST] DO ECHO (5A 5A 11 22 ...)

[HOST TO MCU] 5A 5A NORMAL COMMAND1 ...
[MCU TO HOST] DO ECHO (5A 5A NORMAL COMMAND1 ...)

[HOST TO MCU] 5A 5A NORMAL COMMAND2 ...
[MCU TO HOST] DO ECHO (5A 5A NORMAL COMMAND2 ...)

...

``` 


![image](https://github.com/released/M031BSP_USB_HID_TestTool/blob/main/tool_send_echo_mode.jpg) 


![image](https://github.com/released/M031BSP_USB_HID_TestTool/blob/main/tool_echo_mode_tip.jpg) 


![image](https://github.com/released/M031BSP_USB_HID_TestTool/blob/main/log_send_echo_mode.jpg) 
