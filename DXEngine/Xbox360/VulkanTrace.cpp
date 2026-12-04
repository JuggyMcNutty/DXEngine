#include "Precomp.h"
#include "RenderDevice/Vulkan/VulkanTrace.h"
#include <xsdk/kernel.h>
#include <xsdk/log.h>
#include <xsdk/thread.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

int VulkanTraceLevel = 0;

// The lines the trace has logged, which the heartbeat carries
static std::atomic<unsigned> TraceLines{0};

static int TraceFrame = 0;

void VulkanTraceSettle()
{
	if (VulkanTraceLevel > 0)
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
}

void VulkanTraceLine(const char* format, ...)
{
	char line[512];
	va_list args;
	va_start(args, format);
	vsnprintf(line, sizeof(line), format, args);
	va_end(args);
	xsdk_log_write("%s", line);
	TraceLines++;
	if (VulkanTraceLevel >= 2)
		VulkanTraceSettle();
}

// A section's memory in MB, as the collector's log reads the title's
// (EngineGC.cpp): MmQueryStatistics counts 4 KB pages
static unsigned SectionMegabytes(const MM_QUERY_STATISTICS_SECTION& section)
{
	size_t pages = (size_t)section.physical_pages + section.pool_pages + section.stack_pages + section.image_pages +
		section.heap_pages + section.virtual_pages + section.page_table_pages + section.cache_pages;
	return (unsigned)(pages * 4096 / (1024 * 1024));
}

// Every 100 ms from the last hardware thread, the engine's being the first,
// over a socket of its own to the port after the log's (net_log.txt), so
// that nothing the log's writers hold stops it: the engine's line count it
// carries standing still while the beats go on is the engine stuck, the
// beats stopping too the whole console; with the title's and the system's
// free pages
static void StartHeartbeat()
{
	// One, however many devices are made (a device that fails is made again)
	static bool started = false;
	if (started)
		return;
	started = true;
	FILE* file = fopen("net_log.txt", "r");
	if (!file)
		return;
	char address[16] = {};
	unsigned port = 0;
	bool read = fscanf(file, "%15s %u", address, &port) == 2;
	fclose(file);
	sockaddr_in to = {};
	to.sin_family = AF_INET;
	to.sin_port = htons((uint16_t)(port + 1));
	if (!read || inet_pton(AF_INET, address, &to.sin_addr) != 1)
		return;
	int fd = socket(AF_INET, SOCK_DGRAM, 0);
	if (fd < 0)
		return;
	std::thread([fd, to]()
	{
		xsdk_thread_move(XSDK_HARDWARE_THREADS - 1);
		for (uint32_t beat = 1;; beat++)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
			MM_QUERY_STATISTICS_RESULT memory = {};
			memory.size = sizeof(memory);
			MmQueryStatistics(&memory);
			char datagram[160];
			uint32_t sequence = htonl(beat);
			memcpy(datagram, &sequence, 4);
			int length = snprintf(datagram + 4, sizeof(datagram) - 4, "beat %u: engine lines %u, title %u pages free, system %u, title %u MB\n",
				(unsigned)beat, TraceLines.load(), (unsigned)memory.title.available_pages, (unsigned)memory.system.available_pages, SectionMegabytes(memory.title));
			length = std::clamp(length, 0, (int)sizeof(datagram) - 5);
			sendto(fd, datagram, 4 + length, 0, (const sockaddr*)&to, sizeof(to));
		}
	}).detach();
}

void VulkanTraceStart()
{
	if (const char* trace = std::getenv("DXE_VK_TRACE"))
		VulkanTraceLevel = std::atoi(trace);
	if (VulkanTraceLevel >= 1)
		StartHeartbeat();
}

// The frame's number, then for the first three the whole console's memory:
// the title's, the system's, the kernel's, and the pages of all of it
void VulkanTraceFrame()
{
	if (VulkanTraceLevel < 1)
		return;
	MM_QUERY_STATISTICS_RESULT memory = {};
	memory.size = sizeof(memory);
	if (!NT_SUCCESS(MmQueryStatistics(&memory)))
		return;
	const MM_QUERY_STATISTICS_SECTION& t = memory.title;
	VulkanTraceLine("VkTrace: frame %d begins, the title at %u MB", ++TraceFrame, SectionMegabytes(t));
	if (TraceFrame <= 3)
	{
		VulkanTraceLine("VkTrace: memory: title %u MB (physical %u, pool %u, heap %u, virtual %u, image %u, stack %u, cache %u pages; %u free), system %u MB (%u free), kernel %u pages, total %u pages",
			SectionMegabytes(t), (unsigned)t.physical_pages, (unsigned)t.pool_pages, (unsigned)t.heap_pages, (unsigned)t.virtual_pages,
			(unsigned)t.image_pages, (unsigned)t.stack_pages, (unsigned)t.cache_pages, (unsigned)t.available_pages, SectionMegabytes(memory.system),
			(unsigned)memory.system.available_pages, (unsigned)memory.kernel_pages, (unsigned)memory.total_physical_pages);
	}
}

int VulkanTraceFrameNumber()
{
	return TraceFrame;
}
