// lockrun.exe <dll> <program> <args...>: the program started with the DLL in it
#include <windows.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char** argv)
{
	char cmd[8192] = "", dll[MAX_PATH];
	if (argc < 3 || !GetFullPathNameA(argv[1], MAX_PATH, dll, 0)) return 2;
	for (int i = 2; i < argc; i++)
	{
		if (i > 2) strcat(cmd, " ");
		int q = strchr(argv[i], ' ') != 0;
		if (q) strcat(cmd, "\"");
		strcat(cmd, argv[i]);
		if (q) strcat(cmd, "\"");
	}
	STARTUPINFOA si = { sizeof si };
	PROCESS_INFORMATION pi;
	if (!CreateProcessA(argv[2], cmd, 0, 0, FALSE, CREATE_SUSPENDED, 0, 0, &si, &pi)) { fprintf(stderr, "no start: %lu\n", GetLastError()); return 3; }
	void* at = VirtualAllocEx(pi.hProcess, 0, MAX_PATH, MEM_COMMIT, PAGE_READWRITE);
	WriteProcessMemory(pi.hProcess, at, dll, strlen(dll) + 1, 0);
	HANDLE t = CreateRemoteThread(pi.hProcess, 0, 0, (LPTHREAD_START_ROUTINE)GetProcAddress(GetModuleHandleA("kernel32.dll"), "LoadLibraryA"), at, 0, 0);
	DWORD rc = 0;
	WaitForSingleObject(t, INFINITE);
	GetExitCodeThread(t, &rc);
	if (!rc) { fprintf(stderr, "lockstep.dll did not load\n"); TerminateProcess(pi.hProcess, 4); return 4; }
	ResumeThread(pi.hThread);
	WaitForSingleObject(pi.hProcess, INFINITE);
	GetExitCodeProcess(pi.hProcess, &rc);
	return rc;
}
