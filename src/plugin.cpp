// kubejs - scriptable recipe layer for Subnautica 2 (SN2Loader plugin).
//
// Phase 0: discover the crafting recipe registry and dump what the game has.
// The script engine is added once the recipe structure is known.
#include <windows.h>

#include <sn2/sn2.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <cstdio>
#include <string>
#include <vector>

#include "recipe_layout.h"

namespace {

const Sn2Api* g_api = nullptr;

// UE container layouts (UE 5.6, Win64). Only the head of each is used.
struct FString {
    wchar_t* data;
    int32_t num;
    int32_t max;
};

struct FArray {
    void* data;
    int32_t num;
    int32_t max;
};

using GetAllRecipesFn = void (*)(FArray* out);
// MSVC x64 member function with a non-trivial return type: `this` stays in
// RCX, the hidden FString buffer goes in RDX, the outer object in R8.
using GetPathNameFn = void (*)(const void* self, FString* out, const void* outer);
using FreeFn = void (*)(void* memory);
// Member function returning FString: this in RCX, hidden buffer in RDX.
using GetAssetNameFn = void (*)(const void* self, FString* out);
GetAllRecipesFn g_getAllRecipes = nullptr;
void** g_engineSlot = nullptr;
GetPathNameFn g_getPathName = nullptr;
FreeFn g_free = nullptr;
GetAssetNameFn g_getAssetName = nullptr;
int32_t g_recipeCount = 0;
std::atomic<bool> g_dumped{false};
bool g_verbose = false;

bool readablePointer(const void* pointer) {
    if (pointer == nullptr) {
        return false;
    }
    MEMORY_BASIC_INFORMATION info{};
    if (VirtualQuery(pointer, &info, sizeof(info)) == 0) {
        return false;
    }
    if (info.State != MEM_COMMIT || (info.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0) {
        return false;
    }
    return true;
}

std::string fstringToUtf8(const FString& text) {
    if (text.data == nullptr || text.num <= 1 || text.num > 65536 ||
        !readablePointer(text.data)) {
        return {};
    }
    const int length = text.num - 1;
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data, length, nullptr, 0,
                                         nullptr, nullptr);
    if (size <= 0) {
        return {};
    }
    std::string out(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data, length, out.data(), size, nullptr,
                        nullptr);
    return out;
}

void logLine(int level, const std::string& message) {
    if (g_api != nullptr && g_api->log != nullptr) {
        g_api->log(level, message.c_str());
    }
}

void logFormat(int level, const char* fmt, ...) {
    char buffer[1024];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    logLine(level, buffer);
}

std::string objectPath(const void* object) {
    if (object == nullptr || g_getPathName == nullptr) {
        return {};
    }
    FString text{};
    g_getPathName(object, &text, nullptr);
    std::string path = fstringToUtf8(text);
    if (text.data != nullptr && g_free != nullptr) {
        g_free(text.data);
    }
    return path;
}

std::vector<std::string> gatherRecipes() {
    std::vector<std::string> paths;
    if (g_getAllRecipes == nullptr) {
        return paths;
    }
    FArray recipes{};
    g_getAllRecipes(&recipes);
    if (recipes.data == nullptr || recipes.num < 0 || recipes.num > 1000000 ||
        !readablePointer(recipes.data)) {
        logLine(SN2_LOG_ERROR, "recipes: registry returned a suspicious array");
        if (recipes.data != nullptr && readablePointer(recipes.data) && g_free != nullptr) {
            g_free(recipes.data);
        }
        return paths;
    }
    paths.reserve(static_cast<std::size_t>(recipes.num));
    for (int32_t i = 0; i < recipes.num; ++i) {
        auto** items = static_cast<void**>(recipes.data);
        if (!readablePointer(items[i])) {
            paths.push_back("<unreadable>");
            continue;
        }
        paths.push_back(objectPath(items[i]));
    }
    if (recipes.data != nullptr && g_free != nullptr) {
        g_free(recipes.data);
    }
    return paths;
}

std::wstring pluginDirectory() {
    HMODULE self = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&pluginDirectory), &self)) {
        return L".";
    }
    wchar_t path[MAX_PATH] = {0};
    if (GetModuleFileNameW(self, path, MAX_PATH) == 0) {
        return L".";
    }
    std::wstring dir(path);
    const std::size_t slash = dir.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"." : dir.substr(0, slash);
}

void writeRecipeList(const std::vector<std::string>& paths) {
    std::wstring file = pluginDirectory();
    file += L"\\recipes.txt";
    FILE* handle = _wfopen(file.c_str(), L"wb");
    if (handle == nullptr) {
        logLine(SN2_LOG_WARN, "probe: cannot write recipes.txt");
        return;
    }
    for (const std::string& path : paths) {
        std::fprintf(handle, "%s\n", path.c_str());
    }
    std::fclose(handle);
    logFormat(SN2_LOG_INFO, "probe: wrote %zu recipe names to recipes.txt",
              paths.size());
}

void dumpRecipeDetails(int limit);

void probeRecipes() {
    if (g_engineSlot != nullptr && *g_engineSlot != nullptr) {
        const std::string engine_path = objectPath(*g_engineSlot);
        logFormat(SN2_LOG_INFO, "probe: GEngine path '%s'", engine_path.c_str());
    } else {
        logLine(SN2_LOG_WARN, "probe: GEngine not resolved");
    }
    logLine(SN2_LOG_INFO, "probe: calling GetAllCraftingRecipes");
    FArray recipes{};
    g_getAllRecipes(&recipes);
    logFormat(SN2_LOG_INFO, "probe: data=%p num=%d max=%d", recipes.data, recipes.num,
              recipes.max);
    if (recipes.data == nullptr || recipes.num <= 0) {
        logLine(SN2_LOG_WARN, "probe: empty result");
        return;
    }
    auto** items = static_cast<void**>(recipes.data);
    const void* first = items[0];
    logFormat(SN2_LOG_INFO, "probe: first=%p readable=%d", first,
              readablePointer(first) ? 1 : 0);
    if (readablePointer(first)) {
        const std::string path = objectPath(first);
        logFormat(SN2_LOG_INFO, "probe: first path '%s'", path.c_str());
    }
    logLine(SN2_LOG_INFO, "probe: freeing array");
    if (g_free != nullptr) {
        g_free(recipes.data);
    }
    writeRecipeList(gatherRecipes());
    dumpRecipeDetails(5);
    logLine(SN2_LOG_INFO, "probe: done");
}

void worldTickProbe(void* /*world*/, int32_t /*tick_type*/, float /*delta*/,
                    void* /*user*/) {
    static std::atomic<bool> done{false};
    if (!done.exchange(true)) {
        probeRecipes();
    }
}

void commandProbe(int, const char* const*, void*) {
    probeRecipes();
}

std::string readFStringRaw(const void* base, std::uint32_t offset) {
    const auto* bytes = static_cast<const unsigned char*>(base) + offset;
    FString text{};
    std::memcpy(&text, bytes, sizeof(text));
    std::string value = fstringToUtf8(text);
    return value;
}

std::string softObjectName(const void* soft_ptr) {
    if (soft_ptr == nullptr || g_getAssetName == nullptr) {
        return {};
    }
    FString text{};
    g_getAssetName(soft_ptr, &text);
    std::string name = fstringToUtf8(text);
    if (text.data != nullptr && g_free != nullptr) {
        g_free(text.data);
    }
    return name;
}

struct RecipeSummary {
    std::string name;
    double crafting_time = 0.0;
    std::vector<std::pair<std::string, int>> outputs;
    std::vector<std::pair<std::string, int>> requirements;
};

bool readRecipe(const void* recipe, RecipeSummary* out) {
    if (recipe == nullptr || !readablePointer(recipe)) {
        return false;
    }
    const std::string path = objectPath(recipe);
    const std::size_t dot = path.rfind('.');
    out->name = dot == std::string::npos ? path : path.substr(dot + 1);
    const auto* bytes = static_cast<const unsigned char*>(recipe);
    float seconds = 0.0f;
    std::memcpy(&seconds, bytes + sn2kube::layout::UUWECraftingRecipe::CraftingTime,
                sizeof(seconds));
    out->crafting_time = seconds;

    auto readArray = [](const void* base, std::uint32_t offset, std::uint32_t stride,
                        int32_t max_entries,
                        std::vector<std::pair<std::string, int>>* items) {
        const auto* field = static_cast<const unsigned char*>(base) + offset;
        FArray array{};
        std::memcpy(&array, field, sizeof(array));
        if (array.data == nullptr || array.num < 0 || array.num > max_entries ||
            !readablePointer(array.data)) {
            return;
        }
        for (int32_t i = 0; i < array.num; ++i) {
            const auto* element = static_cast<const unsigned char*>(array.data) +
                                  static_cast<std::size_t>(i) * stride;
            if (!readablePointer(element)) {
                break;
            }
            std::string item = softObjectName(element);
            int count = 0;
            std::memcpy(&count, element + 0x28, sizeof(count));
            if (count <= 0) {
                // Requirement count lives after FSoftObjectPath (0x28 is
                // NumItems for both structs; keep the guard cheap).
                count = 0;
            }
            items->emplace_back(item, count);
        }
    };
    readArray(recipe, sn2kube::layout::UUWECraftingRecipe::Output,
              sn2kube::layout::FCraftingRecipeOutput::Size, 256, &out->outputs);
    readArray(recipe, sn2kube::layout::UUWECraftingRecipe::Requirements,
              sn2kube::layout::FCraftingRecipeRequirement::Size, 256, &out->requirements);
    return true;
}

void dumpRecipeDetails(int limit) {
    if (g_getAllRecipes == nullptr) {
        return;
    }
    FArray recipes{};
    g_getAllRecipes(&recipes);
    if (recipes.data == nullptr || recipes.num < 0 || recipes.num > 1000000 ||
        !readablePointer(recipes.data)) {
        logLine(SN2_LOG_ERROR, "recipes: registry returned a suspicious array");
        return;
    }
    g_recipeCount = recipes.num;
    auto** items = static_cast<void**>(recipes.data);
    const int shown = limit <= 0 ? recipes.num : std::min(recipes.num, limit);
    for (int i = 0; i < shown; ++i) {
        RecipeSummary summary;
        if (!readRecipe(items[i], &summary)) {
            continue;
        }
        std::string text = summary.name + " ->";
        for (const auto& [item, count] : summary.outputs) {
            text += " " + item + " x" + std::to_string(count);
        }
        text += " <-";
        for (const auto& [item, count] : summary.requirements) {
            text += " " + item + " x" + std::to_string(count);
        }
        char time_buf[64];
        std::snprintf(time_buf, sizeof(time_buf), " (%.2fs)", summary.crafting_time);
        text += time_buf;
        logLine(SN2_LOG_INFO, "recipe " + text);
    }
    if (g_free != nullptr) {
        g_free(recipes.data);
    }
}

void commandRecipeDetails(int argc, const char* const* argv, void*) {
    int limit = 10;
    if (argc > 1 && argv[1] != nullptr) {
        limit = std::atoi(argv[1]);
    }
    dumpRecipeDetails(limit);
}

void commandRecipes(int argc, const char* const* argv, void*) {
    std::string filter;
    if (argc > 1 && argv[1] != nullptr) {
        filter = argv[1];
    }
    const std::vector<std::string> paths = gatherRecipes();
    if (paths.empty()) {
        if (g_api->print != nullptr) {
            g_api->print("no recipes (registry empty or symbol missing)");
        }
        return;
    }

    std::size_t shown = 0;
    std::size_t matched = 0;
    for (const std::string& path : paths) {
        if (!filter.empty() && path.find(filter) == std::string::npos) {
            continue;
        }
        ++matched;
        if (shown < 40) {
            logFormat(SN2_LOG_INFO, "recipe %s", path.c_str());
            ++shown;
        }
    }
    if (g_api->print != nullptr) {
        const std::string message = std::to_string(matched) + " recipe(s) match '" +
                                    filter + "' (" + std::to_string(paths.size()) +
                                    " total), showing " + std::to_string(shown);
        g_api->print(message.c_str());
    }
}

void commandRecipeCount(int, const char* const*, void*) {
    const std::vector<std::string> paths = gatherRecipes();
    if (g_api->print != nullptr) {
        const std::string message =
            "crafting recipes: " + std::to_string(paths.size());
        g_api->print(message.c_str());
    }
}

bool envFlag(const wchar_t* name) {
    wchar_t value[8] = {0};
    const DWORD length = GetEnvironmentVariableW(name, value, 8);
    return length > 0 && value[0] == L'1';
}

}  // namespace

SN2_PLUGIN_ENTRY(api) {
    if (api == nullptr || api->struct_size < sizeof(Sn2Api) ||
        api->abi_version != SN2_ABI_VERSION) {
        return 1;
    }
    if (api->log == nullptr || api->register_command == nullptr) {
        return 2;
    }
    g_api = api;

    g_getAllRecipes = reinterpret_cast<GetAllRecipesFn>(
        api->resolve_symbol("USN2AssetRegistry::GetAllCraftingRecipes"));
    g_getPathName = reinterpret_cast<GetPathNameFn>(
        api->resolve_symbol("UObject::GetPathName"));
    g_free = reinterpret_cast<FreeFn>(api->resolve_symbol("FMemory::Free"));
    g_getAssetName = reinterpret_cast<GetAssetNameFn>(
        api->resolve_symbol("FSoftObjectPath::GetAssetName"));
    g_engineSlot = reinterpret_cast<void**>(api->resolve_symbol("GEngine"));
    if (g_getAllRecipes == nullptr || g_getPathName == nullptr || g_free == nullptr) {
        logLine(SN2_LOG_ERROR, "kubejs: recipe symbols missing from the loader table");
        return 3;
    }

    // Always log the recipe count once the world exists; the full list needs
    // SN2_KUBEJS_VERBOSE=1 (or the recipes command).
    g_verbose = envFlag(L"SN2_KUBEJS_VERBOSE");
    // One-shot staged probe on the game thread: each step logs before doing,
    // so a crash in the registry call is obvious in the log.
    if (api->register_world_tick == nullptr ||
        api->register_world_tick(&worldTickProbe, nullptr) != 0) {
        logLine(SN2_LOG_WARN, "kubejs: cannot register the probe callback");
    }

    api->register_command("recipe-probe", "probe the recipe registry", &commandProbe,
                          nullptr);
    api->register_command("recipe-detail", "print recipe items (optional count)",
                          &commandRecipeDetails, nullptr);
    api->register_command("recipes", "list crafting recipes (optional filter)",
                          &commandRecipes, nullptr);
    api->register_command("recipe-count", "print the crafting recipe count",
                          &commandRecipeCount, nullptr);

    logLine(SN2_LOG_INFO, "kubejs 0.1.0 loaded (phase 0: recipe discovery)");
    return 0;
}
