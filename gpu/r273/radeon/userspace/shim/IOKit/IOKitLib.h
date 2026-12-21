/* Minimal IOKit user-space declarations for phxctl and mesboot, written from the public API. No SDK needed. */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <CoreFoundation/CoreFoundation.h>
typedef unsigned int mach_port_t, io_object_t, io_service_t, io_connect_t, io_registry_entry_t, IOOptionBits, task_port_t;
typedef int kern_return_t;
typedef char io_name_t[128];
#define KERN_SUCCESS 0
#define kIOReturnBadArgument ((kern_return_t)0xe00002c2)
#define kIOReturnBusy ((kern_return_t)0xe00002d5)
#define kIOMainPortDefault ((mach_port_t)0)
#define kIOServicePlane "IOService"
enum { kIORegistryIterateRecursively = 1, kIORegistryIterateParents = 2 };
extern mach_port_t mach_task_self_;
#define mach_task_self() mach_task_self_
CFMutableDictionaryRef IOServiceMatching(const char *name);
io_service_t IOServiceGetMatchingService(mach_port_t mainPort, CFDictionaryRef matching);
kern_return_t IOServiceOpen(io_service_t service, task_port_t owningTask, uint32_t type, io_connect_t *connect);
kern_return_t IOServiceClose(io_connect_t connect);
kern_return_t IOObjectRelease(io_object_t object);
kern_return_t IOConnectCallScalarMethod(io_connect_t c, uint32_t sel, const uint64_t *in, uint32_t inCnt, uint64_t *out, uint32_t *outCnt);
kern_return_t IOConnectCallMethod(io_connect_t c, uint32_t sel, const uint64_t *in, uint32_t inCnt, const void *inStruct, size_t inStructCnt,
                                  uint64_t *out, uint32_t *outCnt, void *outStruct, size_t *outStructCnt);
CFTypeRef IORegistryEntryCreateCFProperty(io_registry_entry_t entry, CFStringRef key, CFAllocatorRef allocator, IOOptionBits options);
CFTypeRef IORegistryEntrySearchCFProperty(io_registry_entry_t entry, const io_name_t plane, CFStringRef key, CFAllocatorRef allocator, IOOptionBits options);
