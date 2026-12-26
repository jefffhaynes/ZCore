// The computer at the other end of the cable. In C, as Zephyr's headers for a USB host aren't valid C++.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <zephyr/kernel.h>
#include <zephyr/usb/usb_ch9.h>

#ifdef __cplusplus
extern "C" {
#endif

// Before the device starts. These return 0 or one of Zephyr's errors.
int UsbComputerStart(void);
bool UsbComputerHasDevice(void);

bool UsbComputerIsHighSpeed(void);
const struct usb_device_descriptor* UsbComputerGetDevice(void);

// The configuration's descriptor, and all of those that go with it.
const uint8_t* UsbComputerGetConfiguration(size_t* length);

// `length` is the room in `text`, and then how much of it was filled, in UTF-16 after the descriptor's own two bytes.
int UsbComputerReadText(uint8_t number, uint8_t* text, size_t* length);

// What a program that opens the serial port, or closes it, has the computer's driver do.
int UsbComputerSetLines(uint8_t interface, uint16_t lines);

// `length` is the room in `data`, and then what has arrived.
int UsbComputerRead(uint8_t endpoint, uint8_t* data, size_t* length, k_timeout_t timeout);

int UsbComputerSleep(void);
int UsbComputerWake(void);

// A cable that the device doesn't notice, but for the silence, and one that it does.
int UsbComputerUnplug(void);
int UsbComputerPlugIn(void);
void UsbComputerLetDeviceDetectPower(bool canDetect);
int UsbComputerCutPower(void);
int UsbComputerRestorePower(void);

#ifdef __cplusplus
}
#endif
