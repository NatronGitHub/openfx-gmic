// OpenMP builds with MSVC or on Linux (CMakeLists.txt): keeps the OpenMP runtime (the bundle's
// vcomp140.dll, the system's libgomp) loaded until the process exits. Without this, a host that
// unloads GMIC.ofx after a render unloads the runtime too, while the threads of its pool still
// run in it, and the host crashes (master's gmic_plugin_call.cpp does the same, openfx-gmic issue
// #213). Pinning it when GMIC.ofx is loaded is harmless: an idle runtime stays in memory, nothing
// else changes. The module is found from the address of one of its functions, so it is the copy
// that GMIC.ofx uses. Separate from the plug-in's sources, which stay those of Natron 2.5.0.
//
// It runs at load: the initializer below is that of an otherwise unused variable, which MSVC's
// C runtime (_initterm, in DllMain) and the ELF loader (.init_array) run when the binary is
// loaded. That is safe there, under the loader lock: the runtime, an import of GMIC.ofx, is
// already loaded and initialized, and neither GetModuleHandleExW nor dlopen(RTLD_NOLOAD) loads
// anything; they only mark it. A failure only brings the crash at unload back (no logging: no
// host is there to tell).
#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif
#include <omp.h>

namespace {

const bool openMpRuntimePinned = [] {
#ifdef _WIN32
	HMODULE module = nullptr;
	return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
	                          reinterpret_cast<LPCWSTR>(&omp_get_max_threads), &module) != 0;
#else
	Dl_info info;
	return dladdr(reinterpret_cast<void*>(&omp_get_max_threads), &info) != 0 && info.dli_fname &&
	       *info.dli_fname && dlopen(info.dli_fname, RTLD_LAZY | RTLD_NOLOAD | RTLD_NODELETE) != nullptr;
#endif
}();

} // namespace
