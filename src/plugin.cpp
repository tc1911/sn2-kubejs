// kubejs - scriptable recipe layer for Subnautica 2 (SN2Loader plugin).
//
// Phase 0: discover the crafting recipe registry and dump what the game has.
// The script engine is added once the recipe structure is known.
#include <windows.h>

#include <sn2/sn2.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <algorithm>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <cstdio>
#include <cstdio>
#include <string>
#include <vector>

#include "recipe_layout.h"

#include "../third_party/duktape/duktape.h"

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
using ConstructObjectFn = void* (*)(const void* params);
using MallocFn = void* (*)(std::size_t size, std::uint32_t alignment);
using GetNetModeFn = int (*)(void* world);
using FNameCtorFn = void (*)(void* out, const wchar_t* text);

// A 16-byte struct is passed in two registers by MSVC but as a hidden pointer
// by MinGW, so declare the two halves as plain pointers: that matches the
// game's calling convention exactly.
using StartCraftingFn = void (*)(void* self, void* recipe, void* iface_object,
                                 void* iface_ptr, void* crafting_component,
                                 bool force);
GetAllRecipesFn g_getAllRecipes = nullptr;
void** g_engineSlot = nullptr;
GetPathNameFn g_getPathName = nullptr;
FreeFn g_free = nullptr;
GetAssetNameFn g_getAssetName = nullptr;
GetAllRecipesFn g_originalGetAllRecipes = nullptr;
ConstructObjectFn g_constructObject = nullptr;
MallocFn g_malloc = nullptr;
GetNetModeFn g_getNetMode = nullptr;
FNameCtorFn g_fnameCtor = nullptr;
std::vector<const void*> g_added_recipes;
StartCraftingFn g_originalStartCrafting = nullptr;
void* g_startCraftingTarget = nullptr;
bool g_has_tick_callbacks = false;
bool g_has_craft_callbacks = false;
thread_local bool g_inGetAll = false;
std::vector<std::string> g_removed_recipes;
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

std::string objectPath(const void* object);

// The game's getter returns the constructed array (sret buffer) in RAX as
// well; callers rely on that, so the detour must preserve it.
FArray* detourGetAllRecipes(FArray* out) {
    if (g_originalGetAllRecipes == nullptr || out == nullptr) {
        return out;
    }
    if (g_inGetAll) {
        g_originalGetAllRecipes(out);
        return out;
    }
    g_inGetAll = true;
    g_originalGetAllRecipes(out);
    g_inGetAll = false;

    if (g_removed_recipes.empty() || out->data == nullptr || out->num <= 0) {
        return out;
    }
    auto** items = static_cast<void**>(out->data);
    int32_t kept = 0;
    for (int32_t i = 0; i < out->num; ++i) {
        const std::string path = objectPath(items[i]);
        bool removed = false;
        for (const std::string& filter : g_removed_recipes) {
            if (path.find(filter) != std::string::npos) {
                removed = true;
                break;
            }
        }
        if (!removed) {
            items[kept++] = items[i];
        }
    }
    out->num = kept;

    if (!g_added_recipes.empty() && g_malloc != nullptr) {
        const int32_t total = kept + static_cast<int32_t>(g_added_recipes.size());
        auto** data = static_cast<void**>(g_malloc(
            static_cast<std::size_t>(total) * sizeof(void*), 8));
        if (data != nullptr) {
            for (int32_t i = 0; i < kept; ++i) {
                data[i] = items[i];
            }
            for (std::size_t i = 0; i < g_added_recipes.size(); ++i) {
                data[kept + i] = const_cast<void*>(g_added_recipes[i]);
            }
            if (g_free != nullptr) {
                g_free(out->data);
            }
            out->data = data;
            out->num = total;
            out->max = total;
        }
    }
    return out;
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

template <typename T>
bool writeField(const void* element, std::uint32_t offset, const T& value) {
    if (element == nullptr || !readablePointer(element)) {
        return false;
    }
    auto* target = const_cast<unsigned char*>(
        static_cast<const unsigned char*>(element) + offset);
    if (!readablePointer(target)) {
        return false;
    }
    std::memcpy(target, &value, sizeof(T));
    return true;
}

template <typename T>
T readField(const void* base, std::uint32_t offset) {
    T value{};
    std::memcpy(&value, static_cast<const unsigned char*>(base) + offset, sizeof(T));
    return value;
}

void dumpRecipeDetails(int limit);
void initScripts();
void runScripts();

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
    if (recipes.num > 0) {
        const auto* first = static_cast<const unsigned char*>(recipes.data);
        const void* recipe = *reinterpret_cast<void* const*>(first);
        if (recipe != nullptr) {
            const void* output = nullptr;
            FArray array{};
            std::memcpy(&array, static_cast<const unsigned char*>(recipe) +
                                    sn2kube::layout::UUWECraftingRecipe::Output,
                        sizeof(array));
            logFormat(SN2_LOG_INFO, "probe: write test array data=%p num=%d",
                      array.data, array.num);
            if (array.data != nullptr && array.num > 0) {
                output = array.data;
            }
            if (output == nullptr) {
                logLine(SN2_LOG_WARN, "probe: write test skipped (no output)");
            } else {
                const int original = readField<int>(
                    output, sn2kube::layout::FCraftingRecipeOutput::NumItems);
                const bool wrote = writeField<int>(
                    output, sn2kube::layout::FCraftingRecipeOutput::NumItems,
                    original + 1);
                const int after = readField<int>(
                    output, sn2kube::layout::FCraftingRecipeOutput::NumItems);
                writeField<int>(output, sn2kube::layout::FCraftingRecipeOutput::NumItems,
                                original);
                logFormat(SN2_LOG_INFO,
                          "probe: write test %s (count %d -> %d, restored)",
                          wrote && after == original + 1 ? "ok" : "FAILED", original,
                          after);
            }
        }
    }
    logLine(SN2_LOG_INFO, "probe: freeing array");
    if (g_free != nullptr) {
        g_free(recipes.data);
    }
    writeRecipeList(gatherRecipes());
    dumpRecipeDetails(5);
    initScripts();
    runScripts();
    logLine(SN2_LOG_INFO, "probe: done");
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

const void* findRecipeByFilter(const std::string& filter) {
    if (g_getAllRecipes == nullptr) {
        return nullptr;
    }
    FArray recipes{};
    g_getAllRecipes(&recipes);
    if (recipes.data == nullptr || recipes.num <= 0 || !readablePointer(recipes.data)) {
        return nullptr;
    }
    const void* found = nullptr;
    auto** items = static_cast<void**>(recipes.data);
    for (int32_t i = 0; i < recipes.num && found == nullptr; ++i) {
        const std::string path = objectPath(items[i]);
        if (path.find(filter) != std::string::npos) {
            found = items[i];
        }
    }
    if (g_free != nullptr) {
        g_free(recipes.data);
    }
    return found;
}

bool writeArrayCount(const void* recipe, std::uint32_t array_offset,
                     std::uint32_t stride, int index, int count) {
    const auto* field = static_cast<const unsigned char*>(recipe) + array_offset;
    FArray array{};
    std::memcpy(&array, field, sizeof(array));
    if (array.data == nullptr || index < 0 || index >= array.num) {
        return false;
    }
    const auto* element = static_cast<const unsigned char*>(array.data) +
                          static_cast<std::size_t>(index) * stride;
    return writeField<int>(element, 0x28, count);
}

// --- script layer ------------------------------------------------------
duk_context* g_ctx = nullptr;
bool g_scripts_ran = false;
std::string g_scripts_dir;

std::string jsString(duk_context* ctx, duk_idx_t index) {
    const char* text = duk_safe_to_string(ctx, index);
    return text != nullptr ? text : "";
}

void pushFunction(duk_context* ctx, const char* name, duk_c_function fn, duk_idx_t nargs) {
    duk_push_c_function(ctx, fn, nargs);
    duk_put_prop_string(ctx, -2, name);
}

std::string pluginDirUtf8() {
    const std::wstring dir = pluginDirectory();
    const int size = WideCharToMultiByte(CP_UTF8, 0, dir.c_str(), -1, nullptr, 0,
                                         nullptr, nullptr);
    if (size <= 1) {
        return {};
    }
    std::string out(static_cast<std::size_t>(size - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, dir.c_str(), -1, out.data(), size, nullptr,
                        nullptr);
    return out;
}

void pushRecipeObject(duk_context* ctx, const RecipeSummary& summary) {
    duk_push_object(ctx);
    duk_push_string(ctx, summary.name.c_str());
    duk_put_prop_string(ctx, -2, "name");
    duk_push_number(ctx, summary.crafting_time);
    duk_put_prop_string(ctx, -2, "time");
    auto pushItems = [&](const char* key,
                         const std::vector<std::pair<std::string, int>>& items) {
        duk_push_array(ctx);
        for (duk_uarridx_t i = 0; i < items.size(); ++i) {
            duk_push_object(ctx);
            duk_push_string(ctx, items[i].first.c_str());
            duk_put_prop_string(ctx, -2, "item");
            duk_push_int(ctx, items[i].second);
            duk_put_prop_string(ctx, -2, "count");
            duk_put_prop_index(ctx, -2, i);
        }
        duk_put_prop_string(ctx, -2, key);
    };
    pushItems("outputs", summary.outputs);
    pushItems("requirements", summary.requirements);
}

int collectRecipes(std::vector<const void*>* recipes) {
    if (g_getAllRecipes == nullptr) {
        return -1;
    }
    FArray array{};
    g_getAllRecipes(&array);
    if (array.data == nullptr || array.num < 0 || array.num > 1000000 ||
        !readablePointer(array.data)) {
        return -1;
    }
    auto** items = static_cast<void**>(array.data);
    recipes->assign(items, items + array.num);
    if (g_free != nullptr) {
        g_free(array.data);
    }
    return array.num;
}

duk_ret_t jsLog(duk_context* ctx) {
    if (duk_get_top(ctx) >= 1) {
        logLine(SN2_LOG_INFO, jsString(ctx, 0));
    }
    return 0;
}

duk_ret_t jsRecipeCount(duk_context* ctx) {
    std::vector<const void*> recipes;
    const int count = collectRecipes(&recipes);
    duk_push_int(ctx, count < 0 ? 0 : count);
    return 1;
}

duk_ret_t jsRecipes(duk_context* ctx) {
    const std::string filter = duk_get_top(ctx) >= 1 ? jsString(ctx, 0) : "";
    std::vector<const void*> recipes;
    if (collectRecipes(&recipes) < 0) {
        duk_push_array(ctx);
        return 1;
    }
    duk_push_array(ctx);
    duk_uarridx_t out = 0;
    for (const void* recipe : recipes) {
        RecipeSummary summary;
        if (!readRecipe(recipe, &summary)) {
            continue;
        }
        if (!filter.empty() && summary.name.find(filter) == std::string::npos) {
            continue;
        }
        pushRecipeObject(ctx, summary);
        duk_put_prop_index(ctx, -2, out++);
    }
    return 1;
}

duk_ret_t jsSetOutput(duk_context* ctx) {
    if (duk_get_top(ctx) < 3) {
        duk_push_false(ctx);
        return 1;
    }
    const std::string filter = jsString(ctx, 0);
    const int index = duk_get_int(ctx, 1);
    const int count = duk_get_int(ctx, 2);
    const void* recipe = findRecipeByFilter(filter);
    duk_push_boolean(ctx, recipe != nullptr &&
                          writeArrayCount(recipe, sn2kube::layout::UUWECraftingRecipe::Output,
                                          sn2kube::layout::FCraftingRecipeOutput::Size,
                                          index, count));
    return 1;
}

duk_ret_t jsSetRequirement(duk_context* ctx) {
    if (duk_get_top(ctx) < 3) {
        duk_push_false(ctx);
        return 1;
    }
    const std::string filter = jsString(ctx, 0);
    const int index = duk_get_int(ctx, 1);
    const int count = duk_get_int(ctx, 2);
    const void* recipe = findRecipeByFilter(filter);
    duk_push_boolean(ctx, recipe != nullptr &&
                          writeArrayCount(recipe,
                                          sn2kube::layout::UUWECraftingRecipe::Requirements,
                                          sn2kube::layout::FCraftingRecipeRequirement::Size,
                                          index, count));
    return 1;
}

const void* cloneRecipe(const void* template_recipe, const std::string& new_name) {
    if (template_recipe == nullptr || g_constructObject == nullptr ||
        g_malloc == nullptr) {
        return nullptr;
    }
    const auto* bytes = static_cast<const unsigned char*>(template_recipe);
    void* object_class = *reinterpret_cast<void* const*>(bytes + 0x10);
    void* outer = *reinterpret_cast<void* const*>(bytes + 0x20);
    if (object_class == nullptr) {
        return nullptr;
    }

    alignas(16) unsigned char params[128] = {0};
    *reinterpret_cast<void**>(params + 0x00) = object_class;  // Class
    *reinterpret_cast<void**>(params + 0x08) = outer;         // Outer
    if (g_fnameCtor != nullptr && !new_name.empty()) {
        std::wstring wide(new_name.begin(), new_name.end());
        g_fnameCtor(params + 0x10, wide.c_str());
    } else {
        *reinterpret_cast<void**>(params + 0x10) = nullptr;  // NAME_None
    }
    *reinterpret_cast<std::uint32_t*>(params + 0x18) =
        0x88;  // RF_Transactional | RF_MarkAsRootSet
    *reinterpret_cast<std::uint32_t*>(params + 0x1C) = 0;
    *reinterpret_cast<void**>(params + 0x28) = nullptr;  // Template

    const void* clone = g_constructObject(params);
    if (clone == nullptr) {
        return nullptr;
    }

    // Copy the recipe's own members; leave the UObject header alone.
    std::memcpy(const_cast<unsigned char*>(static_cast<const unsigned char*>(clone)) +
                    sn2kube::layout::UUWECraftingRecipe::Name,
                bytes + sn2kube::layout::UUWECraftingRecipe::Name,
                sn2kube::layout::UUWECraftingRecipe::Size -
                    sn2kube::layout::UUWECraftingRecipe::Name);

    auto deepCopyArray = [&](std::uint32_t offset, std::uint32_t stride) {
        auto* field = const_cast<unsigned char*>(
                          static_cast<const unsigned char*>(clone)) + offset;
        FArray source{};
        std::memcpy(&source, static_cast<const unsigned char*>(template_recipe) + offset,
                    sizeof(source));
        if (source.data == nullptr || source.num <= 0) {
            std::memset(field, 0, sizeof(FArray));
            return;
        }
        auto* data = static_cast<unsigned char*>(
            g_malloc(static_cast<std::size_t>(source.num) * stride, 8));
        if (data == nullptr) {
            std::memset(field, 0, sizeof(FArray));
            return;
        }
        std::memcpy(data, source.data, static_cast<std::size_t>(source.num) * stride);
        FArray copy{data, source.num, source.num};
        std::memcpy(field, &copy, sizeof(copy));
    };
    deepCopyArray(sn2kube::layout::UUWECraftingRecipe::Output,
                  sn2kube::layout::FCraftingRecipeOutput::Size);
    deepCopyArray(sn2kube::layout::UUWECraftingRecipe::Requirements,
                  sn2kube::layout::FCraftingRecipeRequirement::Size);
    return clone;
}

duk_ret_t jsAddRecipe(duk_context* ctx) {
    if (duk_get_top(ctx) < 1) {
        duk_push_false(ctx);
        return 1;
    }
    const std::string filter = jsString(ctx, 0);
    const std::string new_name =
        duk_get_top(ctx) >= 2 ? jsString(ctx, 1) : ("KubeJS_" + filter);
    const void* template_recipe = findRecipeByFilter(filter);
    if (template_recipe == nullptr) {
        logLine(SN2_LOG_WARN, "addRecipe: template not found: " + filter);
        duk_push_false(ctx);
        return 1;
    }
    const void* clone = cloneRecipe(template_recipe, new_name);
    if (clone == nullptr) {
        logLine(SN2_LOG_ERROR, "addRecipe: clone failed");
        duk_push_false(ctx);
        return 1;
    }
    g_added_recipes.push_back(clone);
    logLine(SN2_LOG_INFO, "addRecipe: cloned " + filter + " path '" +
                              objectPath(clone) + "'");
    duk_push_boolean(ctx, true);
    return 1;
}

// --- JS callback storage (duktape stash) ---------------------------------
const char* kTickStash = "sn2_tick";
const char* kCraftStash = "sn2_craft";

void stashCallback(duk_context* ctx, const char* key) {
    const duk_idx_t fn_index = duk_get_top(ctx) - 1;
    if (fn_index < 0 || !duk_is_function(ctx, fn_index)) {
        return;
    }
    duk_push_heap_stash(ctx);
    duk_get_prop_string(ctx, -1, key);
    if (!duk_is_array(ctx, -1)) {
        duk_pop(ctx);
        duk_push_array(ctx);
        duk_dup(ctx, -1);
        duk_put_prop_string(ctx, -3, key);
    }
    const duk_uarridx_t index =
        static_cast<duk_uarridx_t>(duk_get_length(ctx, -1));
    duk_dup(ctx, fn_index);
    duk_put_prop_index(ctx, -2, index);
    duk_pop_2(ctx);  // array, stash
}

int callStashed(duk_context* ctx, const char* key) {
    if (!duk_check_stack(ctx, 8)) {
        return 0;
    }
    const duk_idx_t top = duk_get_top(ctx);
    duk_push_heap_stash(ctx);
    duk_get_prop_string(ctx, -1, key);
    if (!duk_is_array(ctx, -1)) {
        duk_pop_2(ctx);
        return 0;
    }
    const duk_size_t count = duk_get_length(ctx, -1);
    int called = 0;
    for (duk_size_t i = 0; i < count; ++i) {
        duk_get_prop_index(ctx, -1, static_cast<duk_uarridx_t>(i));
        if (!duk_is_function(ctx, -1)) {
            duk_pop(ctx);
            continue;
        }
        // Copy whatever the caller prepared on the stack.
        for (duk_idx_t a = 0; a < top; ++a) {
            duk_dup(ctx, a);
        }
        if (duk_pcall(ctx, top) == 0) {
            ++called;
        } else {
            logLine(SN2_LOG_ERROR, std::string("js callback error: ") +
                                       jsString(ctx, -1));
        }
        duk_pop(ctx);  // result
    }
    duk_set_top(ctx, 0);
    return called;
}

void fireCraftStart(const void* recipe) {
    if (!g_has_craft_callbacks || g_ctx == nullptr || recipe == nullptr) {
        return;
    }
    RecipeSummary summary;
    if (!readRecipe(recipe, &summary)) {
        return;
    }
    duk_set_top(g_ctx, 0);
    pushRecipeObject(g_ctx, summary);
    callStashed(g_ctx, kCraftStash);
}

void detourStartCrafting(void* self, void* recipe, void* iface_object,
                         void* iface_ptr, void* crafting_component, bool force) {
    if (g_originalStartCrafting != nullptr) {
        g_originalStartCrafting(self, recipe, iface_object, iface_ptr,
                                crafting_component, force);
    }
    try {
        fireCraftStart(recipe);
    } catch (...) {
    }
}

duk_ret_t jsOnTick(duk_context* ctx) {
    if (duk_get_top(ctx) >= 1) {
        stashCallback(ctx, kTickStash);
        g_has_tick_callbacks = true;
    }
    return 0;
}

duk_ret_t jsOnCraftStart(duk_context* ctx) {
    if (duk_get_top(ctx) >= 1) {
        stashCallback(ctx, kCraftStash);
        g_has_craft_callbacks = true;
    }
    return 0;
}

duk_ret_t jsRemoveRecipe(duk_context* ctx) {
    if (duk_get_top(ctx) < 1) {
        duk_push_false(ctx);
        return 1;
    }
    const std::string filter = jsString(ctx, 0);
    if (!filter.empty()) {
        g_removed_recipes.push_back(filter);
        logLine(SN2_LOG_INFO, "remove recipe filter: " + filter);
    }
    duk_push_boolean(ctx, !filter.empty());
    return 1;
}

duk_ret_t jsSetTime(duk_context* ctx) {
    if (duk_get_top(ctx) < 2) {
        duk_push_false(ctx);
        return 1;
    }
    const std::string filter = jsString(ctx, 0);
    const float seconds = static_cast<float>(duk_get_number(ctx, 1));
    const void* recipe = findRecipeByFilter(filter);
    duk_push_boolean(ctx, recipe != nullptr &&
                          writeField<float>(recipe,
                                            sn2kube::layout::UUWECraftingRecipe::CraftingTime,
                                            seconds));
    return 1;
}

void runScripts() {
    if (g_ctx == nullptr) {
        return;
    }
    g_scripts_ran = false;
    const std::wstring dir = pluginDirectory() + L"\\scripts";
    std::error_code ec;
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (ec) {
            break;
        }
        const auto& path = entry.path();
        if (path.extension() == L".js" && entry.is_regular_file()) {
            files.push_back(path);
        }
    }
    std::sort(files.begin(), files.end());
    if (files.empty()) {
        logLine(SN2_LOG_INFO, "scripts: no .js files in mods/kubejs/scripts");
        return;
    }
    for (const auto& path : files) {
        std::ifstream in(path, std::ios::binary);
        if (!in) {
            continue;
        }
        std::string source((std::istreambuf_iterator<char>(in)),
                           std::istreambuf_iterator<char>());
        const std::string name = path.filename().string();
        duk_push_string(g_ctx, name.c_str());
        const int rc = duk_pcompile_lstring_filename(g_ctx, 0, source.c_str(),
                                                     source.size());
        if (rc != 0) {
            logLine(SN2_LOG_ERROR, "script compile error in " + name + ": " +
                                       jsString(g_ctx, -1));
            duk_pop(g_ctx);
            continue;
        }
        const int call = duk_pcall(g_ctx, 0);
        if (call != 0) {
            logLine(SN2_LOG_ERROR, "script error in " + name + ": " +
                                       jsString(g_ctx, -1));
            duk_pop(g_ctx);
        } else {
            duk_pop(g_ctx);
            logFormat(SN2_LOG_INFO, "script %s ran", name.c_str());
        }
    }
    g_scripts_ran = true;
    logFormat(SN2_LOG_INFO, "scripts: ran %zu file(s)", files.size());
}

void worldTickProbe(void* world, int32_t /*tick_type*/, float /*delta*/,
                    void* /*user*/) {
    static std::atomic<int> ticks{0};
    const int n = ticks.fetch_add(1, std::memory_order_relaxed) + 1;
    // Only touch the asset registry while the game is in a standalone world
    // (main menu). Doing it during a level load crashes on 0.2.0.2.
    if (n >= 600 && !g_scripts_ran && world != nullptr && g_getNetMode != nullptr &&
        g_getNetMode(world) == 0) {
        static bool hookTried = false;
        if (!hookTried && g_api != nullptr && g_api->hook_install != nullptr &&
            g_originalGetAllRecipes == nullptr && g_getAllRecipes != nullptr) {
            hookTried = true;
            void* original = nullptr;
            if (g_api->hook_install("USN2AssetRegistry::GetAllCraftingRecipes",
                                    reinterpret_cast<void*>(g_getAllRecipes),
                                    reinterpret_cast<void*>(&detourGetAllRecipes),
                                    &original) == 0) {
                g_originalGetAllRecipes = reinterpret_cast<GetAllRecipesFn>(original);
                logLine(SN2_LOG_INFO, "recipe registry hook installed (late)");
            } else {
                logLine(SN2_LOG_WARN, "cannot hook GetAllCraftingRecipes");
            }
        }
        probeRecipes();
    }
    if (!g_scripts_ran) {
        return;
    }
    if (g_scripts_ran && g_has_tick_callbacks && g_ctx != nullptr) {
        duk_set_top(g_ctx, 0);
        callStashed(g_ctx, kTickStash);
    }
}

void initScripts() {
    if (g_ctx != nullptr) {
        return;
    }
    g_ctx = duk_create_heap_default();
    if (g_ctx == nullptr) {
        logLine(SN2_LOG_ERROR, "cannot create the JavaScript heap");
        return;
    }
    duk_push_global_object(g_ctx);
    duk_push_object(g_ctx);
    pushFunction(g_ctx, "log", &jsLog, 1);
    pushFunction(g_ctx, "recipeCount", &jsRecipeCount, 0);
    pushFunction(g_ctx, "recipes", &jsRecipes, 1);
    pushFunction(g_ctx, "setOutput", &jsSetOutput, 3);
    pushFunction(g_ctx, "setRequirement", &jsSetRequirement, 3);
    pushFunction(g_ctx, "setTime", &jsSetTime, 2);
    pushFunction(g_ctx, "removeRecipe", &jsRemoveRecipe, 1);
    pushFunction(g_ctx, "addRecipe", &jsAddRecipe, 2);
    pushFunction(g_ctx, "onTick", &jsOnTick, 1);
    pushFunction(g_ctx, "onCraftStart", &jsOnCraftStart, 1);
    duk_put_prop_string(g_ctx, -2, "sn2");
    duk_pop(g_ctx);
    logLine(SN2_LOG_INFO, "script engine ready (duktape)");
}

void say(const std::string& text) {
    if (g_api != nullptr && g_api->print != nullptr) {
        g_api->print(text.c_str());
    }
}

void commandKubejs(int argc, const char* const* argv, void*) {
    const std::string sub = argc > 1 && argv[1] != nullptr ? argv[1] : "";
    if (sub == "reload") {
        initScripts();
        runScripts();
        say("scripts reloaded");
        return;
    }
    say("kubejs: use 'kubejs reload' after editing mods/kubejs/scripts/*.js");
}

void commandRecipeSet(int argc, const char* const* argv, void*) {
    if (argc < 5 || argv[1] == nullptr) {
        say("usage: recipe-set <filter> out|req <index> <count>");
        say("       recipe-set <filter> time <seconds>");
        return;
    }
    const std::string filter = argv[1];
    const std::string field = argv[2] != nullptr ? argv[2] : "";
    const void* recipe = findRecipeByFilter(filter);
    if (recipe == nullptr) {
        say("no recipe matches '" + filter + "'");
        return;
    }
    if (field == "time") {
        const double seconds = std::atof(argv[3]);
        const auto value = static_cast<float>(seconds);
        if (writeField<float>(recipe, sn2kube::layout::UUWECraftingRecipe::CraftingTime,
                              value)) {
            say("crafting time set");
        } else {
            say("write failed");
        }
        return;
    }
    if (argc < 5) {
        say("usage: recipe-set <filter> out|req <index> <count>");
        return;
    }
    const int index = std::atoi(argv[3]);
    const int count = std::atoi(argv[4]);
    const bool outputs = field == "out";
    const std::uint32_t offset = outputs ? sn2kube::layout::UUWECraftingRecipe::Output
                                         : sn2kube::layout::UUWECraftingRecipe::Requirements;
    const std::uint32_t stride = outputs ? sn2kube::layout::FCraftingRecipeOutput::Size
                                         : sn2kube::layout::FCraftingRecipeRequirement::Size;
    if (writeArrayCount(recipe, offset, stride, index, count)) {
        say("recipe updated");
    } else {
        say("write failed (index out of range?)");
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
    g_constructObject = reinterpret_cast<ConstructObjectFn>(
        api->resolve_symbol("StaticConstructObject_Internal"));
    g_malloc = reinterpret_cast<MallocFn>(api->resolve_symbol("FMemory::Malloc"));
    g_fnameCtor = reinterpret_cast<FNameCtorFn>(api->resolve_symbol("FName::FName"));
    g_getNetMode = reinterpret_cast<GetNetModeFn>(
        api->resolve_symbol("UWorld::InternalGetNetMode"));
    g_engineSlot = reinterpret_cast<void**>(api->resolve_symbol("GEngine"));
    if (g_getAllRecipes == nullptr || g_getPathName == nullptr || g_free == nullptr) {
        logLine(SN2_LOG_ERROR, "kubejs: recipe symbols missing from the loader table");
        return 3;
    }
    if (api->hook_install != nullptr) {
        // The craft-start hook is disabled until its calling convention is
        // confirmed against the game; it crashed world load when enabled.
        constexpr bool kEnableCraftHook = true;
        void* crafting =
            kEnableCraftHook ? api->resolve_symbol("UUWECrafterComponent::StartCrafting")
                             : nullptr;
        if (crafting != nullptr) {
            void* original = nullptr;
            if (api->hook_install("UUWECrafterComponent::StartCrafting", crafting,
                                  reinterpret_cast<void*>(&detourStartCrafting),
                                  &original) == 0) {
                g_startCraftingTarget = crafting;
                g_originalStartCrafting =
                    reinterpret_cast<StartCraftingFn>(original);
                logLine(SN2_LOG_INFO, "crafting hook installed");
            } else {
                logLine(SN2_LOG_WARN, "cannot hook StartCrafting");
            }
        }
        // Recipe filtering hook is disabled while isolating a load-time crash.
        constexpr bool kEnableRecipeHook = false;
        void* original = nullptr;
        if (kEnableRecipeHook && api->hook_install("USN2AssetRegistry::GetAllCraftingRecipes",
                              reinterpret_cast<void*>(g_getAllRecipes),
                              reinterpret_cast<void*>(&detourGetAllRecipes),
                              &original) == 0) {
            g_originalGetAllRecipes =
                reinterpret_cast<GetAllRecipesFn>(original);
            logLine(SN2_LOG_INFO, "recipe registry hook installed");
        } else {
            logLine(SN2_LOG_WARN,
                    "cannot hook GetAllCraftingRecipes; removal disabled");
        }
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
    api->register_command("kubejs", "kubejs reload - re-run scripts",
                          &commandKubejs, nullptr);
    api->register_command("recipe-set",
                          "edit a recipe: recipe-set <filter> out|req <i> <n>, or time <s>",
                          &commandRecipeSet, nullptr);
    api->register_command("recipes", "list crafting recipes (optional filter)",
                          &commandRecipes, nullptr);
    api->register_command("recipe-count", "print the crafting recipe count",
                          &commandRecipeCount, nullptr);

    logLine(SN2_LOG_INFO, "kubejs 0.1.0 loaded (phase 0: recipe discovery)");
    return 0;
}
