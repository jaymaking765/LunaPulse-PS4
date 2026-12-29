#include <stdbool.h>
#include "updater.h"
#include "anilist.h"
#include <SDL.h>
#include <orbis/Bgft.h>
#include <orbis/AppInstUtil.h>
#include <orbis/Sysmodule.h>
#include <orbis/UserService.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef LP_BUILD_SHA
#define LP_BUILD_SHA "unknown"
#endif

#define LP_RELEASE_JSON_CAPACITY 65536u
#define LP_BGFT_HEAP_SIZE (1024u * 1024u)
#define LP_UPDATE_CONTENT_ID "IV0000-LUNA00001_00-LUNAPULSE0000000"
#define LP_UPDATE_TITLE_ID "LUNA00001"
#define LP_UPDATE_PACKAGE_TYPE "PS4GD"

static SDL_mutex *g_update_mutex;
static SDL_Thread *g_update_thread;
static LpUpdateSnapshot g_update;
static int g_exit_requested;

static void set_state(LpUpdateState state, int error_code)
{
    if (!g_update_mutex || SDL_LockMutex(g_update_mutex) != 0) return;
    g_update.state = state;
    g_update.error_code = error_code;
    SDL_UnlockMutex(g_update_mutex);
}

static int json_string_value(const char *json, const char *key,
                             char *out, size_t capacity)
{
    char token[80];
    const char *p;
    size_t used = 0;
    if (!json || !key || !out || capacity < 2) return -1;
    snprintf(token, sizeof(token), "\"%s\"", key);
    p = strstr(json, token);
    if (!p || !(p = strchr(p + strlen(token), ':'))) return -1;
    while (*++p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {}
    if (*p != '"') return -1;
    ++p;
    while (*p && *p != '"' && used + 1 < capacity) {
        unsigned char c = (unsigned char)*p++;
        if (c == '\\' && *p) {
            c = (unsigned char)*p++;
            if (c == 'n') c = '\n';
            else if (c == 'r') c = '\r';
            else if (c == 't') c = '\t';
        }
        if (c >= 0x20 || c == '\n' || c == '\t') out[used++] = (char)c;
    }
    out[used] = '\0';
    return (*p == '"' || used + 1 >= capacity) ? 0 : -1;
}

static unsigned int json_unsigned_value(const char *json, const char *key)
{
    char token[80];
    const char *p;
    unsigned long value;
    char *end;
    snprintf(token, sizeof(token), "\"%s\"", key);
    p = strstr(json, token);
    if (!p || !(p = strchr(p + strlen(token), ':'))) return 0;
    value = strtoul(p + 1, &end, 10);
    return end == p + 1 || value > 0xffffffffUL ? 0u : (unsigned int)value;
}


static const char *json_matching_object_end(const char *start)
{
    int depth = 0, in_string = 0, escaped = 0;
    if (!start || *start != '{') return NULL;
    for (const char *p = start; *p; ++p) {
        if (in_string) {
            if (escaped) escaped = 0;
            else if (*p == '\\') escaped = 1;
            else if (*p == '"') in_string = 0;
            continue;
        }
        if (*p == '"') in_string = 1;
        else if (*p == '{') ++depth;
        else if (*p == '}' && --depth == 0) return p;
    }
    return NULL;
}

static int parse_release(const char *json)
{
    char asset_name[64];
    char *asset;
    char *asset_start;
    const char *asset_end;
    char asset_block[4096];
    size_t block_len;
    if (!json) return -1;

    if (json_string_value(json, "target_commitish",
                          g_update.release_commit,
                          sizeof(g_update.release_commit)) != 0)
        return -2;
    if (json_string_value(json, "tag_name", g_update.release_tag,
                          sizeof(g_update.release_tag)) != 0)
        return -3;
    if (json_string_value(json, "name", g_update.release_name,
                          sizeof(g_update.release_name)) != 0)
        snprintf(g_update.release_name, sizeof(g_update.release_name),
                 "LunaPulse update");
    if (json_string_value(json, "body", g_update.release_notes,
                          sizeof(g_update.release_notes)) != 0)
        g_update.release_notes[0] = '\0';

    asset = strstr(json, "\"assets\"");
    if (!asset) return -4;
    asset = strstr(asset, "\"name\"");
    while (asset) {
        if (json_string_value(asset, "name", asset_name,
                              sizeof(asset_name)) == 0 &&
            strcmp(asset_name, "LunaPulse.pkg") == 0)
            break;
        asset = strstr(asset + 6, "\"name\"");
    }
    if (!asset) return -5;
    asset_start = asset;
    while (asset_start > json && *asset_start != '{') --asset_start;
    if (*asset_start != '{') return -6;
    asset_end = json_matching_object_end(asset_start);
    if (!asset_end) return -6;
    block_len = (size_t)(asset_end - asset_start) + 1;
    if (block_len >= sizeof(asset_block)) return -7;
    memcpy(asset_block, asset_start, block_len);
    asset_block[block_len] = '\0';
    if (json_string_value(asset_block, "browser_download_url",
                          g_update.download_url,
                          sizeof(g_update.download_url)) != 0)
        return -8;
    g_update.package_size = json_unsigned_value(asset_block, "size");
    if (!g_update.package_size) return -9;
    if (strncmp(g_update.download_url,
        "https://github.com/jaymaking765/LunaPulse-PS4/releases/download/",
        64) != 0 || !strstr(g_update.download_url, "LunaPulse.pkg"))
        return -10;
    return 0;
}

static int check_release(void)
{
    char response[LP_RELEASE_JSON_CAPACITY];
    size_t response_size = 0;
    int result = anilist_fetch_latest_release(response, sizeof(response),
                                              &response_size);
    if (result < 0) return result;
    if (response_size < 32 || response[0] != '{') return -20;
    if (!g_update_mutex || SDL_LockMutex(g_update_mutex) != 0) return -21;
    result = parse_release(response);
    if (result < 0) {
        SDL_UnlockMutex(g_update_mutex);
        return result;
    }
    result = strcmp(g_update.release_commit, LP_BUILD_SHA) == 0 ?
             LP_UPDATE_CURRENT : LP_UPDATE_AVAILABLE;
    g_update.state = (LpUpdateState)result;
    g_update.error_code = 0;
    SDL_UnlockMutex(g_update_mutex);
    return 0;
}

static int check_worker(void *unused)
{
    int result;
    (void)unused;
    result = check_release();
    if (result < 0) set_state(LP_UPDATE_ERROR, result);
    return 0;
}

static int initialize_installer(void **heap_out)
{
    OrbisBgftInitParams params;
    int result;
    void *heap;
    if (sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_SYSCORE) != 0)
        return -100;
    if (sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_SYSTEM_SERVICE) != 0)
        return -101;
    if (sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_USER_SERVICE) != 0)
        return -102;
    if (sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_NETCTL) != 0)
        return -103;
    if (sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_APP_INST_UTIL) != 0)
        return -104;
    if (sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_BGFT) != 0)
        return -105;
    if (sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_NP_COMMON) != 0)
        return -106;
    result = sceAppInstUtilInitialize();
    if (result < 0) return result;
    heap = malloc(LP_BGFT_HEAP_SIZE);
    if (!heap) {
        sceAppInstUtilTerminate();
        return -103;
    }
    memset(heap, 0, LP_BGFT_HEAP_SIZE);
    memset(&params, 0, sizeof(params));
    params.heap = heap;
    params.heapSize = LP_BGFT_HEAP_SIZE;
    result = sceBgftServiceIntInit(&params);
    if (result < 0) {
        free(heap);
        sceAppInstUtilTerminate();
        return result;
    }
    *heap_out = heap;
    return 0;
}

static int register_update_task(int user_id, int *task_id)
{
    OrbisBgftDownloadParam params;
    memset(&params, 0, sizeof(params));
    params.userId = user_id;
    params.entitlementType = 5;
    params.id = LP_UPDATE_CONTENT_ID;
    params.contentUrl = g_update.download_url;
    params.contentName = "LunaPulse update";
    params.iconPath = "";
    params.option = ORBIS_BGFT_TASK_OPT_DISABLE_CDN_QUERY_PARAM |
                    ORBIS_BGFT_TASK_OPT_FORCE_UPDATE;
    params.playgoScenarioId = "0";
    params.packageType = LP_UPDATE_PACKAGE_TYPE;
    params.packageSubType = "";
    params.packageSize = g_update.package_size;
    return sceBgftServiceIntDownloadRegisterTask(&params, task_id);
}

static int install_worker(void *argument)
{
    int confirm_replace = (int)(intptr_t)argument;
    int result, user_id = -1, task_id = -1;
    void *heap = NULL;
    OrbisBgftTaskProgress progress;
    int duplicate;
    int completed = 0;
    result = initialize_installer(&heap);
    if (result < 0) {
        set_state(LP_UPDATE_ERROR, result);
        return 0;
    }
    result = sceUserServiceGetForegroundUser(&user_id);
    if (result < 0 || user_id < 0) {
        set_state(LP_UPDATE_ERROR, result < 0 ? result : -104);
        goto cleanup;
    }
    result = register_update_task(user_id, &task_id);
    duplicate = result == (int32_t)0x80990088u ||
                result == (int32_t)0x80990015u;
    if (duplicate && !confirm_replace) {
        set_state(LP_UPDATE_NEEDS_REPLACE_CONFIRMATION, result);
        goto cleanup;
    }
    if (duplicate && confirm_replace) {
        result = sceAppInstUtilAppUnInstall(LP_UPDATE_TITLE_ID);
        if (result < 0) {
            set_state(LP_UPDATE_ERROR, result);
            goto cleanup;
        }
        result = register_update_task(user_id, &task_id);
    }
    if (result != 0 || task_id < 0) {
        set_state(LP_UPDATE_ERROR, result < 0 ? result : -105);
        goto cleanup;
    }
    result = sceBgftServiceDownloadStartTask(task_id);
    if (result < 0) {
        set_state(LP_UPDATE_ERROR, result);
        goto cleanup;
    }
    set_state(LP_UPDATE_INSTALLING, 0);
    for (;;) {
        uint32_t total, transferred;
        memset(&progress, 0, sizeof(progress));
        result = sceBgftServiceDownloadGetProgress(task_id, &progress);
        if (result != 0 || progress.errorResult != 0) {
            set_state(LP_UPDATE_ERROR,
                      result < 0 ? result : progress.errorResult);
            goto cleanup;
        }
        total = progress.length ? progress.length : progress.lengthTotal;
        transferred = progress.length ? progress.transferred :
                                         progress.transferredTotal;
        if (g_update_mutex && SDL_LockMutex(g_update_mutex) == 0) {
            if (total) {
                int percent = (int)(((uint64_t)transferred * 100u) / total);
                g_update.progress_percent = percent > 100 ? 100 : percent;
            }
            SDL_UnlockMutex(g_update_mutex);
        }
        if (total && transferred >= total) break;
        SDL_Delay(500);
    }
    if (g_update_mutex && SDL_LockMutex(g_update_mutex) == 0) {
        g_update.progress_percent = 100;
        g_update.state = LP_UPDATE_INSTALLED;
        g_exit_requested = 1;
        completed = 1;
        SDL_UnlockMutex(g_update_mutex);
    }
cleanup:
    if (!completed) {
        sceBgftServiceIntTerm();
        sceAppInstUtilTerminate();
        free(heap);
    }
    return 0;
}

int lp_updater_init(void)
{
    memset(&g_update, 0, sizeof(g_update));
    g_update.state = LP_UPDATE_IDLE;
    g_update_mutex = SDL_CreateMutex();
    return g_update_mutex ? 0 : -1;
}

static void reap_worker(void)
{
    LpUpdateState state;
    if (!g_update_thread) return;
    if (g_update_mutex && SDL_LockMutex(g_update_mutex) == 0) {
        state = g_update.state;
        SDL_UnlockMutex(g_update_mutex);
    } else return;
    if (state == LP_UPDATE_CHECKING || state == LP_UPDATE_INSTALLING) return;
    SDL_WaitThread(g_update_thread, NULL);
    g_update_thread = NULL;
}

void lp_updater_check_async(void)
{
    if (!g_update_mutex) return;
    reap_worker();
    if (g_update_mutex && SDL_LockMutex(g_update_mutex) == 0) {
        LpUpdateState state = g_update.state;
        if (state == LP_UPDATE_CHECKING || state == LP_UPDATE_INSTALLING ||
            state == LP_UPDATE_AVAILABLE ||
            state == LP_UPDATE_NEEDS_REPLACE_CONFIRMATION) {
            SDL_UnlockMutex(g_update_mutex);
            return;
        }
        g_update.state = LP_UPDATE_CHECKING;
        g_update.error_code = 0;
        SDL_UnlockMutex(g_update_mutex);
    }
    g_update_thread = SDL_CreateThread(check_worker, "LunaPulseUpdateCheck", NULL);
    if (!g_update_thread) set_state(LP_UPDATE_ERROR, -106);
}

void lp_updater_start_install(int confirm_replace)
{
    if (!g_update_mutex) return;
    reap_worker();
    if (g_update_mutex && SDL_LockMutex(g_update_mutex) == 0) {
        if (g_update.state != LP_UPDATE_AVAILABLE &&
            !(confirm_replace &&
              g_update.state == LP_UPDATE_NEEDS_REPLACE_CONFIRMATION)) {
            SDL_UnlockMutex(g_update_mutex);
            return;
        }
        g_update.progress_percent = 0;
        g_update.error_code = 0;
        g_update.state = LP_UPDATE_INSTALLING;
        SDL_UnlockMutex(g_update_mutex);
    }
    g_update_thread = SDL_CreateThread(install_worker, "LunaPulseUpdateInstall",
                                       (void *)(intptr_t)confirm_replace);
    if (!g_update_thread) set_state(LP_UPDATE_ERROR, -107);
}

void lp_updater_get_snapshot(LpUpdateSnapshot *snapshot)
{
    if (!snapshot) return;
    memset(snapshot, 0, sizeof(*snapshot));
    if (!g_update_mutex) return;
    if (SDL_LockMutex(g_update_mutex) == 0) {
        *snapshot = g_update;
        SDL_UnlockMutex(g_update_mutex);
    }
}

int lp_updater_should_exit(void)
{
    int result = 0;
    if (g_update_mutex && SDL_LockMutex(g_update_mutex) == 0) {
        result = g_exit_requested;
        SDL_UnlockMutex(g_update_mutex);
    }
    return result;
}

void lp_updater_shutdown(void)
{
    if (g_update_thread) {
        SDL_WaitThread(g_update_thread, NULL);
        g_update_thread = NULL;
    }
    if (g_update_mutex) {
        SDL_DestroyMutex(g_update_mutex);
        g_update_mutex = NULL;
    }
}
