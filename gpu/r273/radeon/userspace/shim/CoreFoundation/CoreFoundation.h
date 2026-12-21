/* Minimal CoreFoundation declarations for phxctl and mesboot, written from the public API (names, signatures, constant values).
 * Lets them build without the macOS SDK. Only what those two tools call. */
#pragma once
#include <stdint.h>
#include <stddef.h>
typedef const void *CFTypeRef, *CFAllocatorRef, *CFStringRef, *CFNumberRef, *CFDataRef, *CFDictionaryRef;
typedef void *CFMutableDictionaryRef;
typedef unsigned long CFTypeID;
typedef long CFIndex;
typedef signed char Boolean;
typedef uint8_t UInt8;
typedef int CFNumberType;
enum { kCFNumberSInt32Type = 3, kCFNumberSInt64Type = 4 };
extern const CFAllocatorRef kCFAllocatorDefault;
extern const int __CFConstantStringClassReference[];
void CFRelease(CFTypeRef cf);
CFTypeID CFGetTypeID(CFTypeRef cf);
CFTypeID CFNumberGetTypeID(void);
Boolean CFNumberGetValue(CFNumberRef number, CFNumberType type, void *valuePtr);
CFTypeID CFDataGetTypeID(void);
CFIndex CFDataGetLength(CFDataRef data);
const uint8_t *CFDataGetBytePtr(CFDataRef data);
/* CFSTR("x") is a clang builtin (-fconstant-cfstrings) that references __CFConstantStringClassReference. */
#define CFSTR(s) ((CFStringRef)__builtin___CFStringMakeConstantString("" s ""))
