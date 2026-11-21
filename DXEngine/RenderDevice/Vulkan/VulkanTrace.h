#pragma once

// The Xbox 360's trace of the Vulkan device, a development aid
// (Xbox360/VulkanTrace.cpp): DXE_VK_TRACE, a console word
// --env=DXE_VK_TRACE=<level>, puts each step of its frames in the title's
// log as it is taken, which xsdk also sends over UDP to a PC that
// net_log.txt beside the title names, so that a hang taking the whole
// console with it leaves on the PC the steps up to it. 1: frames, submits
// and their waits, flushes, clears and uploads, and a heartbeat from another
// hardware thread to the next port, which stops when the console does; 2:
// each draw and each call of the device too, every line given the time to
// leave before the next step. Nothing on other platforms.
#ifdef __XSDK__
extern int VulkanTraceLevel;

void VulkanTraceStart();
void VulkanTraceLine(const char* format, ...) __attribute__((format(printf, 1, 2)));
void VulkanTraceFrame();
int VulkanTraceFrameNumber();

// Time for the line just logged to leave over the network before a step that
// may hang the console
void VulkanTraceSettle();

#define VK_TRACE(level, ...) \
	do { if (VulkanTraceLevel >= (level)) VulkanTraceLine(__VA_ARGS__); } while (0)
#else
#define VK_TRACE(level, ...) do {} while (0)
inline void VulkanTraceStart() {}
inline void VulkanTraceFrame() {}
inline int VulkanTraceFrameNumber() { return 0; }
inline void VulkanTraceSettle() {}
#endif
