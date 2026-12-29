#include "core/Platform.hpp"
#include <filesystem>
#include <cstdlib>

#include <fstream>

#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#include <psapi.h>
#else
#include <ctime>
#include <sys/utsname.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace SatyrAV{

std::string Platform::GetHomeDir(){
#ifdef _WIN32
	// Use USERPROFILE on Windows
	const char* home = std::getenv("USERPROFILE");
	if(home) return std::string(home);
	// Fallback: HOMEDRIVE + HOMEPATH
	const char* drive = std::getenv("HOMEDRIVE");
	const char* path = std::getenv("HOMEPATH");
	if(drive && path) return std::string(drive) + std::string(path);
	return "C:\\Users\\Default";
#else
	const char* home = std::getenv("HOME");
	if(home) return std::string(home);
	return "/tmp";
#endif
}

std::string Platform::GetDefaultProjectsDir(){
#ifdef _WIN32
	return GetHomeDir() + "\\Documents\\SatyrAV\\projects";
#else
	return GetHomeDir() + "/satyrav/projects";
#endif
}

std::string Platform::GetDefaultConfigPath(){
#ifdef _WIN32
	return GetHomeDir() + "\\Documents\\SatyrAV\\config.toml";
#else
	return GetHomeDir() + "/.config/satyrav/config.toml";
#endif
}

std::string Platform::GetDefaultFontsDir(){
#ifdef _WIN32
	return GetHomeDir() + "\\Documents\\SatyrAV\\FONTS";
#else
	return GetHomeDir() + "/satyrav/FONTS";
#endif
}

std::string Platform::GetDefaultLogsDir(){
#ifdef _WIN32
	return GetHomeDir() + "\\Documents\\SatyrAV\\log";
#else
	return GetHomeDir() + "/satyrav/log";
#endif
}

void Platform::EnsureDirectoryExists(const std::string& path){
	if(!fs::exists(path)){
		fs::create_directories(path);
	}
}

fs::path Platform::Utf8ToPath(const std::string& utf8){
#ifdef _WIN32
	if(utf8.empty()) return fs::path();
	int wlen = MultiByteToWideChar(CP_UTF8, 0,
		utf8.c_str(), (int)utf8.size(), nullptr, 0);
	if(wlen <= 0) return fs::path(utf8);
	std::wstring wide((size_t)wlen, L'\0');
	MultiByteToWideChar(CP_UTF8, 0,
		utf8.c_str(), (int)utf8.size(), wide.data(), wlen);
	return fs::path(wide);
#else
	return fs::path(utf8);
#endif
}

// ── (2.2.0) Performance log ─────────────────────────────────

#ifdef _WIN32
static double FileTimeSeconds(const FILETIME& t){
	ULARGE_INTEGER u;
	u.LowPart = t.dwLowDateTime;
	u.HighPart = t.dwHighDateTime;
	return (double)u.QuadPart / 1e7; // 100 ns units
}
#endif

long long Platform::ProcessMemoryBytes(){
#ifdef _WIN32
	PROCESS_MEMORY_COUNTERS pmc{};
	if(K32GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc)))
		return (long long)pmc.WorkingSetSize;
	return -1;
#else
	std::ifstream in("/proc/self/statm");
	long long pages = 0, resident = 0;
	if(!(in >> pages >> resident)) return -1;
	return resident * (long long)sysconf(_SC_PAGESIZE);
#endif
}

double Platform::ProcessCpuSeconds(){
#ifdef _WIN32
	FILETIME created, exited, kernel, user;
	if(!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) return -1;
	return FileTimeSeconds(kernel) + FileTimeSeconds(user);
#else
	timespec t{};
	if(clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t) != 0) return -1;
	return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
#endif
}

double Platform::ThreadCpuSeconds(){
#ifdef _WIN32
	FILETIME created, exited, kernel, user;
	if(!GetThreadTimes(GetCurrentThread(), &created, &exited, &kernel, &user)) return -1;
	return FileTimeSeconds(kernel) + FileTimeSeconds(user);
#else
	timespec t{};
	if(clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t) != 0) return -1;
	return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
#endif
}

static std::string TrimSpaces(std::string s){
	while(!s.empty() && (s.back() == ' ' || s.back() == '\0' || s.back() == '\n')) s.pop_back();
	size_t a = 0;
	while(a < s.size() && s[a] == ' ') a++;
	return s.substr(a);
}

std::string Platform::CpuModel(){
#ifdef _WIN32
	char buf[256] = {};
	DWORD size = sizeof(buf) - 1;
	if(RegGetValueA(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
		"ProcessorNameString", RRF_RT_REG_SZ, nullptr, buf, &size) == ERROR_SUCCESS)
		return TrimSpaces(buf);
	return "";
#else
	std::ifstream in("/proc/cpuinfo");
	std::string line;
	while(std::getline(in, line)){
		if(line.rfind("model name", 0) == 0){
			const size_t colon = line.find(':');
			if(colon != std::string::npos) return TrimSpaces(line.substr(colon + 1));
		}
	}
	return "";
#endif
}

std::string Platform::OsName(){
#ifdef _WIN32
	// GetVersionEx lies to programs without a manifest; ntdll does not.
	using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
	OSVERSIONINFOW v{};
	v.dwOSVersionInfoSize = sizeof(v);
	HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
	auto fn = ntdll ? (RtlGetVersionFn)(void*)GetProcAddress(ntdll, "RtlGetVersion") : nullptr;
	if(!fn || fn(&v) != 0) return "Windows";
	// Windows 11 still says 10.0; the build number tells them apart.
	const char* name = (v.dwMajorVersion == 10 && v.dwBuildNumber >= 22000) ? "Windows 11" : "Windows";
	return std::string(name) + " (" + std::to_string(v.dwMajorVersion) + "."
		+ std::to_string(v.dwMinorVersion) + " build " + std::to_string(v.dwBuildNumber) + ")";
#else
	utsname u{};
	std::string pretty;
	std::ifstream in("/etc/os-release");
	std::string line;
	while(std::getline(in, line)){
		if(line.rfind("PRETTY_NAME=", 0) == 0){
			pretty = line.substr(12);
			if(pretty.size() >= 2 && pretty.front() == '"') pretty = pretty.substr(1, pretty.size() - 2);
		}
	}
	if(uname(&u) != 0) return pretty;
	return (pretty.empty() ? std::string(u.sysname) : pretty) + " (" + u.sysname + " " + u.release + ")";
#endif
}

} // namespace SatyrAV
