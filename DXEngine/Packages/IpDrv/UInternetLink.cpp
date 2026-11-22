
#include "Precomp.h"
#include "UInternetLink.h"
#include "VM/ScriptCall.h"
#include "VM/Frame.h"
#include "Package/PackageManager.h"
#include "Packages/Core/UFunction.h"
#include "UnrealURL.h"
#include "Engine.h"
#include "Network/NetDriver.h"
#include <thread>

#ifdef WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef unsigned long in_addr_t;
#ifdef _MSC_VER
#pragma comment(lib, "ws2_32.lib")
#endif
#else
#include <sys/socket.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <unistd.h>
#include <errno.h>
#endif

#ifdef __XSDK__
#include <xsdk/net.h>

// newlib, the Xbox 360's C library, has no inet_addr: the same rules here,
// inet_aton's -- one to four parts, each decimal, octal (a leading 0) or hex
// (0x), the last filling the bytes the others leave -- and INADDR_NONE for
// anything else.
static in_addr_t inet_addr(const char* text)
{
	uint32_t parts[4];
	int count = 0;
	const char* p = text;
	for (;;)
	{
		if (count == 4 || *p < '0' || *p > '9')
			return INADDR_NONE;
		uint64_t value = 0;
		int base = 10;
		if (*p == '0')
		{
			base = 8;
			p++;
			if (*p == 'x' || *p == 'X')
			{
				base = 16;
				p++;
			}
		}
		for (;; p++)
		{
			int digit;
			if (*p >= '0' && *p <= '9')
				digit = *p - '0';
			else if (base == 16 && *p >= 'a' && *p <= 'f')
				digit = *p - 'a' + 10;
			else if (base == 16 && *p >= 'A' && *p <= 'F')
				digit = *p - 'A' + 10;
			else
				break;
			if (digit >= base)
				return INADDR_NONE;
			value = value * base + digit;
			if (value > 0xffffffff)
				return INADDR_NONE;
		}
		parts[count++] = (uint32_t)value;
		if (*p != '.')
			break;
		p++;
	}
	if (*p != '\0' && *p != ' ' && *p != '\t' && *p != '\n')
		return INADDR_NONE;
	uint32_t addr = 0;
	switch (count)
	{
	case 1:
		addr = parts[0];
		break;
	case 2:
		if (parts[0] > 0xff || parts[1] > 0xffffff)
			return INADDR_NONE;
		addr = (parts[0] << 24) | parts[1];
		break;
	case 3:
		if (parts[0] > 0xff || parts[1] > 0xff || parts[2] > 0xffff)
			return INADDR_NONE;
		addr = (parts[0] << 24) | (parts[1] << 16) | parts[2];
		break;
	default:
		if (parts[0] > 0xff || parts[1] > 0xff || parts[2] > 0xff || parts[3] > 0xff)
			return INADDR_NONE;
		addr = (parts[0] << 24) | (parts[1] << 16) | (parts[2] << 8) | parts[3];
		break;
	}
	return htonl(addr);
}
#endif

UInternetLink::~UInternetLink()
{
}

void UInternetLink::InitNativeDefaults()
{
	// The original's constructor: text, events, no sockets.
	LinkMode() = MODE_Text;
	ReceiveMode() = RMODE_Event;
	DataPending() = 0;
	Port() = 0;
	Socket() = -1;
	RemoteSocket() = -1;
}

void UInternetLink::Tick(float elapsed)
{
	UInternetInfo::Tick(elapsed);

	if (!Resolving)
		return;

	std::unique_lock<std::mutex> lock(Resolving->Mutex);
	int status = Resolving->Status;
	IpAddr addr = Resolving->Addr;
	lock.unlock();

	if (status == 2)
	{
		Resolving.reset();
		UStructProperty prop({}, nullptr, ObjectFlags::NoFlags);
		CallEvent(this, EventName::Resolved, { IpAddrArg("Resolved", addr, prop) });
	}
	else if (status == 3)
	{
		Resolving.reset();
		CallEvent(this, EventName::ResolveFailed);
	}
}

ExpressionValue UInternetLink::IpAddrArg(const NameString& eventName, IpAddr& addr, UStructProperty& prop)
{
	UFunction* func = FindEventFunction(this, eventName);
	if (func && !func->Properties.empty())
		prop.Struct = UObject::Cast<UStructProperty>(func->Properties[0])->Struct;
	return ExpressionValue::Variable(&addr, &prop);
}

int UInternetLink::LastError = 0;

#ifndef WIN32
// A socket error as WinSock numbers it, 10000 on from BSD's numbers.
static int WinSockError(int error)
{
	switch (error)
	{
	case EINTR: return 10004;
	case EBADF: return 10009;
	case EACCES: return 10013;
	case EFAULT: return 10014;
	case EINVAL: return 10022;
	case EMFILE: return 10024;
	case EWOULDBLOCK: return 10035;
	case EINPROGRESS: return 10036;
	case EALREADY: return 10037;
	case ENOTSOCK: return 10038;
	case EDESTADDRREQ: return 10039;
	case EMSGSIZE: return 10040;
	case EPROTOTYPE: return 10041;
	case ENOPROTOOPT: return 10042;
	case EPROTONOSUPPORT: return 10043;
	case EOPNOTSUPP: return 10045;
	case EAFNOSUPPORT: return 10047;
	case EADDRINUSE: return 10048;
	case EADDRNOTAVAIL: return 10049;
	case ENETDOWN: return 10050;
	case ENETUNREACH: return 10051;
	case ENETRESET: return 10052;
	case ECONNABORTED: return 10053;
	case ECONNRESET: return 10054;
	case ENOBUFS: return 10055;
	case EISCONN: return 10056;
	case ENOTCONN: return 10057;
#ifdef ESHUTDOWN
	case ESHUTDOWN: return 10058;    // a Linux error number newlib keeps behind an extension
#endif
	case ETIMEDOUT: return 10060;
	case ECONNREFUSED: return 10061;
	case EHOSTDOWN: return 10064;
	case EHOSTUNREACH: return 10065;
	default: return error;
	}
}
#endif

// WinSock's last error of the thread, any call's, as the original's
// (IpDrv.dll 0x10703490); elsewhere the last a link's socket met, of any
// link, by WinSock's number.
int UInternetLink::GetLastError()
{
#ifdef WIN32
	return WSAGetLastError();
#else
	return WinSockError(LastError);
#endif
}

IpAddr UInternetLink::GetLocalIP()
{
	// The address this machine reaches the network from: a UDP socket
	// "connected" outward sends nothing and names its local end. The
	// original asks the resolver for its own host name, which on Linux often
	// gives a loopback address.
	IpAddr result = { 0x7f000001, 0 };
#ifdef __XSDK__
	// The Xbox 360's socket names no local end: the console's own address,
	// XAM's, as the net driver's PRIMARYNET takes it (bugs.md NET.48)
	struct in_addr own = {};
	if (xsdk_net_address(&own) == 0 && own.s_addr != 0)
		result.Addr = (int32_t)ntohl(own.s_addr);
#else
	socket_t s = socket(AF_INET, SOCK_DGRAM, 0);
	if (s == invalid_socket_value)
		return result;
	sockaddr_in remote = {};
	remote.sin_family = AF_INET;
	remote.sin_port = htons(53);
	remote.sin_addr.s_addr = htonl(0x08080808);
	if (connect(s, (const sockaddr*)&remote, sizeof(remote)) == 0)
	{
		sockaddr_in local = {};
#ifdef WIN32
		int size = sizeof(local);
#else
		socklen_t size = sizeof(local);
#endif
		if (getsockname(s, (sockaddr*)&local, &size) == 0 && local.sin_addr.s_addr != 0)
			result.Addr = (int32_t)ntohl(local.sin_addr.s_addr);
	}
	CloseSocket(s);
#endif
	return result;
}

bool UInternetLink::IsDataPending()
{
	return DataPending() != 0;
}

void UInternetLink::Resolve(const std::string& Domain)
{
	// A dotted address, as inet_addr reads one, is Resolved at once, within
	// the call; "255.255.255.255", which inet_addr cannot tell from no
	// address, fails at once; any other name is looked up on a thread and
	// answered from a later tick (IpDrv.dll AInternetLink::execResolve
	// 0x10702d70, 0x10702e03, 0x10702ebd). A lookup still going is left to
	// answer.
	in_addr_t dotted = inet_addr(Domain.c_str());
	if (dotted != INADDR_NONE)
	{
		IpAddr addr = { (int32_t)ntohl(dotted), 0 };
		UStructProperty prop({}, nullptr, ObjectFlags::NoFlags);
		CallEvent(this, EventName::Resolved, { IpAddrArg("Resolved", addr, prop) });
		return;
	}
	if (Domain == "255.255.255.255")
	{
		CallEvent(this, EventName::ResolveFailed);
		return;
	}

	auto state = std::make_shared<ResolveState>();
	state->Status = 1;
	Resolving = state;

	std::thread([state, Domain]()
	{
		IpAddr addr = { 0, 0 };
		bool found = false;
		addrinfo hints = {};
		hints.ai_family = AF_INET;
		addrinfo* info = nullptr;
		if (getaddrinfo(Domain.c_str(), nullptr, &hints, &info) == 0 && info)
		{
			addr.Addr = (int32_t)ntohl(((sockaddr_in*)info->ai_addr)->sin_addr.s_addr);
			found = true;
			freeaddrinfo(info);
		}
		std::unique_lock<std::mutex> lock(state->Mutex);
		state->Addr = addr;
		state->Status = found ? 2 : 3;
	}).detach();
}

bool UInternetLink::ParseURL(const std::string& URL, std::string& Addr, int& Port, std::string& LevelName, std::string& EntryName)
{
	UnrealURL url(URL);
	Addr = url.Host;
	Port = url.Port;
	LevelName = url.Map;
	EntryName = url.Portal;
	return true;
}

std::string UInternetLink::IpAddrToString(const IpAddr& Arg)
{
	uint32_t a = (uint32_t)Arg.Addr;
	return std::to_string((a >> 24) & 0xff) + "." + std::to_string((a >> 16) & 0xff) + "." +
		std::to_string((a >> 8) & 0xff) + "." + std::to_string(a & 0xff) + ":" + std::to_string(Arg.Port);
}

bool UInternetLink::StringToIpAddr(const std::string& Str, IpAddr& Addr)
{
	// The address alone: "a.b.c.d:port" is not one.
	in_addr_t a = inet_addr(Str.c_str());
	if (a == INADDR_NONE)
		return false;
	Addr.Addr = (int32_t)ntohl(a);
	Addr.Port = 0;
	return true;
}

std::string UInternetLink::Validate(const std::string& ValidationString, const std::string& GameName)
{
	// GameSpy's answer to a master server's challenge: the challenge's six
	// characters through RC4 -- GameSpy's variant, whose first index moves on
	// by each byte encrypted -- keyed by the game's secret, then in eight
	// characters of base 64. Only three games have a key; any other's is six
	// spaces.
	std::string key;
	if (GameName == "unreal")
		key = "DAncRK";
	else if (GameName == "ut")
		key = "Z5Nfb0";
	else if (GameName == "oldver")
		key = "EBodSL";
	else
		key = "      ";
	return GameSpyAnswer(ValidationString, key);
}

// The challenge's six characters through GameSpy's RC4 variant keyed by a
// game's secret, then in eight characters of base 64 (IpDrv.dll 0x107034c0;
// HX.dll's own copy, 0x10017610, for HX's key)
std::string UInternetLink::GameSpyAnswer(const std::string& ValidationString, const std::string& key)
{
	uint8_t state[256];
	for (int i = 0; i < 256; i++)
		state[i] = (uint8_t)i;
	uint8_t j = 0;
	for (int i = 0; i < 256; i++)
	{
		j = (uint8_t)(j + (uint8_t)key[i % key.size()] + state[i]);
		std::swap(state[i], state[j]);
	}

	uint8_t buf[6] = {};
	for (size_t i = 0; i < 6 && i < ValidationString.size(); i++)
		buf[i] = (uint8_t)ValidationString[i];

	uint8_t x = 0, y = 0;
	for (int i = 0; i < 6; i++)
	{
		x = (uint8_t)(x + buf[i] + 1);
		y = (uint8_t)(y + state[x]);
		std::swap(state[x], state[y]);
		buf[i] ^= state[(uint8_t)(state[x] + state[y])];
	}

	static const char* base64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	std::string result;
	for (int i = 0; i < 6; i += 3)
	{
		uint8_t a = buf[i], b = buf[i + 1], c = buf[i + 2];
		result += base64[a >> 2];
		result += base64[((a & 3) << 4) | (b >> 4)];
		result += base64[((b & 15) << 2) | (c >> 6)];
		result += base64[c & 63];
	}
	return result;
}

void UInternetLink::SetNonBlocking(socket_t s)
{
#ifdef WIN32
	u_long nonblocking = 1;
	ioctlsocket(s, FIONBIO, &nonblocking);
#else
	fcntl(s, F_SETFL, fcntl(s, F_GETFL) | O_NONBLOCK);
#endif
}

void UInternetLink::CloseSocket(socket_t s)
{
#ifdef WIN32
	closesocket(s);
#else
	close(s);
#endif
}

int UInternetLink::LastSocketError()
{
#ifdef WIN32
	return WSAGetLastError();
#else
	return errno;
#endif
}

int UInternetLink::BindSocket(socket_t s, int port, bool bUseNextAvailable)
{
	// At the game's socket's address, as the original's links bind
	// (getlocalbindaddr, IpDrv.dll 0x10708e40: UdpLink's BindPort 0x1070c8d4,
	// TcpLink's 0x10706a51), so a server with MULTIHOME= answers its beacon
	// and queries there alone and sends its uplink from it
	uint32_t local = NetLocalBindAddress();
	int tries = bUseNextAvailable ? 20 : 1;
	for (int i = 0; i < tries; i++)
	{
		sockaddr_in addr = {};
		addr.sin_family = AF_INET;
		addr.sin_addr.s_addr = htonl(local);
		addr.sin_port = htons((uint16_t)(port + i));
		if (bind(s, (const sockaddr*)&addr, sizeof(addr)) == 0)
		{
#ifdef WIN32
			int size = sizeof(addr);
#else
			socklen_t size = sizeof(addr);
#endif
			if (getsockname(s, (sockaddr*)&addr, &size) != 0)
				return 0;
			return ntohs(addr.sin_port);
		}
		if (port == 0)
			break;
	}
	return 0;
}
