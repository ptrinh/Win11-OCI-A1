#pragma once
// Clean-room AppxManifest.xml reader, dependency graph resolver, and volatile WinRT registration.
#include <string>
#include <vector>

#include "nt.hpp"

namespace pn {

struct AppxActivatableClass {
    std::u16string id;
    u32 threading = 0;  // 0 = both, 1 = STA, 2 = MTA (ThreadingType)
};

struct AppxInProcServer {
    std::u16string dll_path;  // full DOS path (<pkg_dir>\<Path>)
    std::vector<AppxActivatableClass> classes;
};

struct AppxDependency {
    std::u16string name;
    std::u16string min_version;
    std::u16string publisher;
    std::u16string family;
};

struct AppxPackage {
    std::u16string full;
    std::u16string family;
    std::u16string app_id;
    std::u16string dir;  // NT path of manifest directory
    std::u16string version;
    std::u16string arch;
    std::vector<AppxDependency> deps;
    std::vector<AppxInProcServer> inproc_servers;
    std::vector<AppxPackage> resolved_deps;
};

// Resolves package identity (and optionally recursive framework dependencies + InProcessServer
// activatable classes) from AppxManifest.xml (or \WINDOWSAPPS\<dir>\ fallback when absent).
bool appx_resolve_package(const std::u16string& nt_exe_path, AppxPackage& out, bool resolve_graph = false);

// Registers <InProcessServer> activatable classes across pkg and its resolved dependencies as
// volatile keys under HKLM\SOFTWARE\Microsoft\WindowsRuntime\ActivatableClassId\<ClassId>.
// Returns the number of classes registered (and writes packages visited to out_packages if set).
size_t appx_register_activatable_classes(const AppxPackage& pkg, size_t* out_packages = nullptr);

}  // namespace pn
