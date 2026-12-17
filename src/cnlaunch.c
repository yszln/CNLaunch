/*
 * CNLaunch - Alt+Space launcher for Windows (Spotlight/Alfred-like), pure C / Win32.
 * Supports pinyin initials and full pinyin: "txsp" / "tengxun" -> 腾讯视频.
 *
 * Build (MinGW):  gcc -O2 -municode -mwindows -finput-charset=UTF-8 cnlaunch.c -o cnlaunch.exe -lshell32 -lole32 -luser32 -lgdi32 -lcomctl32
 */
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include <wctype.h>
#include <shlwapi.h>
#include <commctrl.h>
#include "version.h"
#include "cnlaunch.h"

#define HOTKEY_ID   1
#define WM_TRAY     (WM_USER + 1)
#define WM_ICONS    (WM_USER + 2)
#define WM_AUTOSCAN (WM_USER + 3)   /* posted by the watcher thread: apps may have changed */
#define TIMER_RESCAN 1
#define RESCAN_DELAY 3000           /* ms of quiet before an automatic rescan */
#define FOLLOWUP_DELAY 8000         /* ms until the one follow-up rescan */
#define ID_EDIT     101
#define ID_LIST     102
#define ID_EXIT     201
#define ID_RESCAN   202
#define ID_SETTINGS 203
#define ID_AUTOSTART 204
#define ID_ABOUT    205
#define WIDEN2(x)   L##x
#define WIDEN(x)    WIDEN2(x)
#define APP_VERSION_W WIDEN(APP_VERSION)
#define MAX_RESULTS 8
#define WIN_W       640
#define EDIT_H      32      /* search box height */
#define ROW_H       44
#define PAD         16      /* outer padding */
#define RADIUS      12      /* window corner radius */
#define LIST_Y      (PAD + EDIT_H + 17)
#define C_BG        RGB(32, 33, 38)
#define C_BORDER    RGB(64, 66, 74)
#define C_SEP       RGB(56, 58, 66)
#define C_TEXT      RGB(236, 237, 242)
#define C_SEL       RGB(52, 104, 235)
#ifndef EM_SETCUEBANNER
#define EM_SETCUEBANNER 0x1501
#endif

typedef struct {
    wchar_t *name;      /* display name */
    wchar_t *lname;     /* lower-cased name */
    wchar_t *initials;  /* pinyin initials, lower-case */
    wchar_t *full;      /* full pinyin, lower-case */
    wchar_t *path;      /* .lnk/.exe path or shell:AppsFolder\AUMID */
    wchar_t *alias;     /* extra search keywords, lower-case (may be NULL) */
    wchar_t *aliasIni;
    wchar_t *aliasFull;
    wchar_t *iconPath;  /* load the icon from here instead of `path` (may be NULL) */
    int      uses;      /* launch count (learned) */
    HICON    icon;
    int      iconTried;
} Item;

static Item   *g_items;
static int     g_count, g_cap;
static int     g_hits[MAX_RESULTS];
static int     g_hitCount;
static HWND    g_main, g_edit, g_list;
static HFONT   g_font;
static HBRUSH  g_bgBrush, g_selBrush;
static WNDPROC g_oldEditProc;
static NOTIFYICONDATAW g_nid;
static BOOL g_embedded;
static UINT g_msgOpen, g_msgSettings, g_msgRescan;
static int     g_followUp;      /* 1 while the follow-up rescan is pending */

/* ---------- pinyin ---------- */

#include "pytab.h"

/* first reading of a Han character, or NULL */
static const char *pinyin_of(wchar_t c)
{
    int lo = 0, hi = (int)(sizeof(g_pytab) / sizeof(g_pytab[0])) - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (g_pytab[mid].cp == c) return g_pytab[mid].py;
        if (g_pytab[mid].cp < c) lo = mid + 1; else hi = mid - 1;
    }
    return NULL;
}

/* Build initials ("txsp") and full pinyin ("tengxunshipin") of a name. */
static void make_keys(const wchar_t *s, wchar_t **initials, wchar_t **full)
{
    size_t n = wcslen(s);
    wchar_t *ini = (wchar_t *)calloc(n + 1, sizeof(wchar_t));
    wchar_t *ful = (wchar_t *)calloc(n * 8 + 1, sizeof(wchar_t));
    size_t k = 0, f = 0;
    int newWord = 1;
    for (size_t i = 0; i < n; i++) {
        wchar_t c = s[i];
        if (c < 0x80) {
            if (iswalnum(c)) {
                if (newWord || iswdigit(c)) ini[k++] = towlower(c);
                ful[f++] = towlower(c);
                newWord = 0;
            } else newWord = 1;
        } else {
            const char *py = pinyin_of(c);
            if (py) {
                ini[k++] = (wchar_t)py[0];
                for (; *py && *py != ','; py++) ful[f++] = (wchar_t)*py;
            }
            newWord = 1;
        }
    }
    ini[k] = 0; ful[f] = 0;
    *initials = ini; *full = ful;
}
/* ---------- index ---------- */

/* Extra keywords for well-known apps whose display name differs from what people type.
   `match` is a lower-case substring of the app name. */
static const struct { const wchar_t *match; const wchar_t *aliases; } g_alias[] = {
    { L"命令提示符",         L"cmd 命令行 command prompt 终端" },
    { L"windows powershell", L"powershell ps 命令行 终端" },
    { L"powershell",         L"powershell ps 命令行 终端" },
    { L"windows terminal",   L"terminal wt 终端 命令行" },
    { L"终端",               L"terminal wt 命令行 cmd" },
    { L"记事本",             L"notepad txt 文本" },
    { L"计算器",             L"calc calculator" },
    { L"画图",               L"mspaint paint" },
    { L"任务管理器",         L"taskmgr task manager" },
    { L"控制面板",           L"control panel" },
    { L"注册表编辑器",       L"regedit registry" },
    { L"资源管理器",         L"explorer 文件管理器 文件夹" },
    { L"设置",               L"settings ms-settings" },
    { L"远程桌面",           L"mstsc rdp remote desktop" },
    { L"截图工具",           L"snipping 截屏 截图 jt" },
    { L"微信",               L"wechat weixin" },
    { L"visual studio code", L"vscode code" },
    { L"google chrome",      L"chrome 谷歌浏览器" },
    { L"microsoft edge",     L"edge 浏览器" },
};

/* Built-in system tools, added if the Start Menu didn't already provide them. */
static const struct { const wchar_t *name; const wchar_t *exe; } g_builtin[] = {
    { L"命令提示符", L"cmd.exe" },
    { L"Windows PowerShell", L"powershell.exe" },
    { L"记事本", L"notepad.exe" },
    { L"计算器", L"calc.exe" },
    { L"画图", L"mspaint.exe" },
    { L"任务管理器", L"taskmgr.exe" },
    { L"注册表编辑器", L"regedit.exe" },
    { L"远程桌面连接", L"mstsc.exe" },
    { L"控制面板", L"control.exe" },
};

/* System entries that have no Start Menu shortcut: Windows Settings (and its pages),
   admin consoles and control panel applets. `target` is either an "ms-settings:" URI
   or a file found on PATH / in System32. Indexed before the Start Menu so the real
   Windows Settings wins over same-named shortcuts of third-party apps. */
#define SETTINGS_ICON L"shell:AppsFolder\\windows.immersivecontrolpanel_cw5n1h2txyewy!microsoft.windows.immersivecontrolpanel"
static const struct { const wchar_t *name; const wchar_t *target; const wchar_t *alias; } g_system[] = {
    /* Windows Settings */
    { L"设置",             L"ms-settings:",                 L"系统设置 settings windows setting xtsz" },
    { L"WLAN 设置",        L"ms-settings:network-wifi",     L"wifi wi-fi wlan 无线网络 无线 无线网" },
    { L"网络和 Internet",  L"ms-settings:network",          L"network internet 网络 上网" },
    { L"飞行模式",         L"ms-settings:network-airplanemode", L"airplane 飞行 flight" },
    { L"VPN 设置",         L"ms-settings:network-vpn",      L"vpn" },
    { L"代理服务器设置",   L"ms-settings:network-proxy",    L"proxy 代理" },
    { L"蓝牙和设备",       L"ms-settings:bluetooth",        L"bluetooth 蓝牙 lanya devices 设备" },
    { L"打印机和扫描仪",   L"ms-settings:printers",         L"printer scanner 打印机 扫描仪 打印" },
    { L"鼠标设置",         L"ms-settings:mousetouchpad",    L"mouse touchpad 鼠标 触摸板" },
    { L"显示设置",         L"ms-settings:display",          L"display screen 屏幕 分辨率 亮度 显示器 缩放" },
    { L"声音设置",         L"ms-settings:sound",            L"sound audio volume 音量 声音 扬声器 麦克风" },
    { L"电源和电池设置",   L"ms-settings:powersleep",       L"power battery sleep 电源 睡眠 电池 节能" },
    { L"存储设置",         L"ms-settings:storagesense",     L"storage disk 存储 磁盘空间 存储感知" },
    { L"个性化设置",       L"ms-settings:personalization",  L"personalization 个性化 壁纸 主题 背景 锁屏 颜色" },
    { L"应用和功能",       L"ms-settings:appsfeatures",     L"apps features 应用 卸载 uninstall 程序" },
    { L"默认应用",         L"ms-settings:defaultapps",      L"default apps 默认程序 默认浏览器" },
    { L"开机启动应用",     L"ms-settings:startupapps",      L"startup 启动项 开机自启 自启动" },
    { L"账户设置",         L"ms-settings:yourinfo",         L"account 账号 用户 登录" },
    { L"时间和语言",       L"ms-settings:dateandtime",      L"time date language 日期 时间 时区" },
    { L"语言和区域",       L"ms-settings:regionlanguage",   L"language region 语言 区域 输入法 键盘" },
    { L"隐私设置",         L"ms-settings:privacy",          L"privacy 隐私 权限" },
    { L"Windows 更新",     L"ms-settings:windowsupdate",    L"windows update 更新 升级 检查更新" },
    { L"关于本机",         L"ms-settings:about",            L"about 系统信息 版本 电脑名称 设备规格 配置" },
    /* admin consoles and tools */
    { L"设备管理器",       L"devmgmt.msc",   L"device manager devmgmt 驱动 硬件" },
    { L"服务",             L"services.msc",  L"services 服务管理 windows服务" },
    { L"磁盘管理",         L"diskmgmt.msc",  L"disk management 分区 磁盘 diskmgmt" },
    { L"事件查看器",       L"eventvwr.msc",  L"event viewer 日志 eventvwr" },
    { L"计算机管理",       L"compmgmt.msc",  L"computer management compmgmt" },
    { L"任务计划程序",     L"taskschd.msc",  L"task scheduler 计划任务 定时任务 taskschd" },
    { L"本地组策略编辑器", L"gpedit.msc",    L"group policy 组策略 gpedit" },
    { L"本地用户和组",     L"lusrmgr.msc",   L"local users groups 用户 用户组 lusrmgr" },
    { L"性能监视器",       L"perfmon.msc",   L"performance monitor 性能 perfmon" },
    { L"资源监视器",       L"resmon.exe",    L"resource monitor 资源 resmon" },
    { L"系统配置",         L"msconfig.exe",  L"system configuration msconfig 启动 引导" },
    { L"系统信息",         L"msinfo32.exe",  L"system information msinfo msinfo32" },
    { L"DirectX 诊断工具", L"dxdiag.exe",    L"dxdiag directx 显卡 诊断" },
    { L"磁盘清理",         L"cleanmgr.exe",  L"disk cleanup cleanmgr 清理 垃圾" },
    { L"关于 Windows",     L"winver.exe",    L"winver about windows 版本号 系统版本" },
    { L"字符映射表",       L"charmap.exe",   L"character map charmap 特殊符号" },
    { L"屏幕键盘",         L"osk.exe",       L"on-screen keyboard osk 软键盘 虚拟键盘" },
    { L"放大镜",           L"magnify.exe",   L"magnifier magnify 放大" },
    { L"文件资源管理器",   L"explorer.exe",  L"explorer file explorer 资源管理器 文件管理器 我的电脑 此电脑" },
    /* control panel applets */
    { L"程序和功能",       L"appwiz.cpl",    L"programs features appwiz 卸载程序 uninstall 卸载" },
    { L"网络连接",         L"ncpa.cpl",      L"network connections ncpa 网卡 适配器 网络适配器" },
    { L"系统属性",         L"sysdm.cpl",     L"system properties sysdm 环境变量 environment variables 高级系统设置" },
    { L"电源选项",         L"powercfg.cpl",  L"power options powercfg 电源计划 电源" },
    { L"Internet 选项",    L"inetcpl.cpl",   L"internet options inetcpl ie浏览器设置" },
    { L"Windows 防火墙",   L"firewall.cpl",  L"firewall 防火墙 windows defender firewall" },
};

static void add_item_ex(const wchar_t *file, const wchar_t *full, int stripExt,
                        const wchar_t *alias, const wchar_t *iconSrc);

static void add_system_items(void)
{
    for (size_t i = 0; i < sizeof(g_system) / sizeof(g_system[0]); i++) {
        wchar_t full[MAX_PATH];
        int isUri = _wcsnicmp(g_system[i].target, L"ms-settings:", 12) == 0;
        if (isUri) {
            add_item_ex(g_system[i].name, g_system[i].target, 0, g_system[i].alias, SETTINGS_ICON);
        } else if (SearchPathW(NULL, g_system[i].target, NULL, MAX_PATH, full, NULL)) {
            add_item_ex(g_system[i].name, full, 0, g_system[i].alias, NULL);
        }
    }
}

static int is_junk(const wchar_t *n)
{
    wchar_t l[MAX_PATH];
    wcsncpy(l, n, MAX_PATH - 1); l[MAX_PATH - 1] = 0;
    _wcslwr(l);
    return wcsstr(l, L"uninstall") || wcsstr(l, L"卸载") || wcsstr(l, L"readme");
}

/* `alias` (lower-case keywords) overrides the g_alias lookup when not NULL.
   `iconSrc` is what the icon is loaded from when `full` has none of its own (may be NULL). */
static void add_item_ex(const wchar_t *file, const wchar_t *full, int stripExt,
                        const wchar_t *alias, const wchar_t *iconSrc)
{
    wchar_t name[MAX_PATH];
    wchar_t *dot;
    wcsncpy(name, file, MAX_PATH - 1); name[MAX_PATH - 1] = 0;
    dot = stripExt ? wcsrchr(name, L'.') : NULL;
    if (dot) *dot = 0;
    if (is_junk(name)) return;
    for (int i = 0; i < g_count; i++)           /* de-dup by name */
        if (_wcsicmp(g_items[i].name, name) == 0) return;
    if (g_count == g_cap) {
        g_cap = g_cap ? g_cap * 2 : 256;
        g_items = (Item *)realloc(g_items, g_cap * sizeof(Item));
    }
    Item *it = &g_items[g_count++];
    memset(it, 0, sizeof(*it));
    it->name = _wcsdup(name);
    it->lname = _wcsdup(name); _wcslwr(it->lname);
    make_keys(name, &it->initials, &it->full);
    it->path = _wcsdup(full);
    if (iconSrc) it->iconPath = _wcsdup(iconSrc);
    if (!alias) {
        for (size_t i = 0; i < sizeof(g_alias) / sizeof(g_alias[0]); i++) {
            if (wcsstr(it->lname, g_alias[i].match)) { alias = g_alias[i].aliases; break; }
        }
    }
    if (alias) {
        it->alias = _wcsdup(alias);
        _wcslwr(it->alias);
        make_keys(it->alias, &it->aliasIni, &it->aliasFull);
    }
}

static void add_item(const wchar_t *file, const wchar_t *full, int stripExt)
{
    add_item_ex(file, full, stripExt, NULL, NULL);
}

static void scan_dir(const wchar_t *dir, int depth)
{
    wchar_t pat[MAX_PATH], full[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    swprintf(pat, MAX_PATH, L"%ls\\*", dir);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.cFileName[0] == L'.') continue;
        swprintf(full, MAX_PATH, L"%ls\\%ls", dir, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (depth < 4) scan_dir(full, depth + 1);
        } else {
            wchar_t *ext = wcsrchr(fd.cFileName, L'.');
            if (ext && (!_wcsicmp(ext, L".lnk") || !_wcsicmp(ext, L".exe") ||
                        !_wcsicmp(ext, L".url") || !_wcsicmp(ext, L".appref-ms")))
                add_item(fd.cFileName, full, 1);
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static void free_items(void)
{
    for (int i = 0; i < g_count; i++) {
        free(g_items[i].name); free(g_items[i].lname);
        free(g_items[i].initials); free(g_items[i].full); free(g_items[i].path);
        free(g_items[i].alias); free(g_items[i].aliasIni); free(g_items[i].aliasFull);
        free(g_items[i].iconPath);
        if (g_items[i].icon) DestroyIcon(g_items[i].icon);
    }
    free(g_items); g_items = NULL; g_count = g_cap = 0;
}

/* ---------- UWP / Store apps via shell:AppsFolder ---------- */

static void scan_apps_folder(void)
{
    IShellFolder *desk = NULL, *apps = NULL;
    LPITEMIDLIST pidl = NULL, child = NULL;
    IEnumIDList *en = NULL;
    ULONG got;
    if (FAILED(SHGetDesktopFolder(&desk))) return;
    if (SUCCEEDED(SHParseDisplayName(L"shell:AppsFolder", NULL, &pidl, 0, NULL))) {
        if (SUCCEEDED(desk->lpVtbl->BindToObject(desk, pidl, NULL, &IID_IShellFolder, (void **)&apps))) {
            if (SUCCEEDED(apps->lpVtbl->EnumObjects(apps, NULL, SHCONTF_NONFOLDERS, &en))) {
                while (en->lpVtbl->Next(en, 1, &child, &got) == S_OK && got == 1) {
                    STRRET sr;
                    wchar_t name[MAX_PATH], parse[MAX_PATH], full[MAX_PATH + 32];
                    if (SUCCEEDED(apps->lpVtbl->GetDisplayNameOf(apps, child, SHGDN_NORMAL, &sr)) &&
                        SUCCEEDED(StrRetToBufW(&sr, child, name, MAX_PATH)) &&
                        SUCCEEDED(apps->lpVtbl->GetDisplayNameOf(apps, child, SHGDN_FORPARSING, &sr)) &&
                        SUCCEEDED(StrRetToBufW(&sr, child, parse, MAX_PATH))) {
                        swprintf(full, MAX_PATH + 32, L"shell:AppsFolder\\%ls", parse);
                        add_item(name, full, 0);
                    }
                    CoTaskMemFree(child);
                }
                en->lpVtbl->Release(en);
            }
            apps->lpVtbl->Release(apps);
        }
        CoTaskMemFree(pidl);
    }
    desk->lpVtbl->Release(desk);
}

/* ---------- usage learning ---------- */

static void usage_path(wchar_t *out)
{
    SHGetFolderPathW(NULL, CSIDL_APPDATA, NULL, 0, out);
    wcscat(out, L"\\CNLaunch");
    CreateDirectoryW(out, NULL);
    wcscat(out, L"\\usage.txt");
}

static void load_usage(void)
{
    wchar_t p[MAX_PATH], line[512];
    FILE *f;
    usage_path(p);
    f = _wfopen(p, L"r, ccs=UTF-8");
    if (!f) return;
    while (fgetws(line, 512, f)) {
        wchar_t *tab = wcschr(line, L'\t'), *e;
        if (!tab) continue;
        *tab++ = 0;
        if ((e = wcschr(tab, L'\n'))) *e = 0;
        if ((e = wcschr(tab, L'\r'))) *e = 0;
        for (int i = 0; i < g_count; i++)
            if (!_wcsicmp(g_items[i].name, tab)) { g_items[i].uses = _wtoi(line); break; }
    }
    fclose(f);
}

static void save_usage(void)
{
    wchar_t p[MAX_PATH];
    FILE *f;
    usage_path(p);
    f = _wfopen(p, L"w, ccs=UTF-8");
    if (!f) return;
    for (int i = 0; i < g_count; i++)
        if (g_items[i].uses > 0) fwprintf(f, L"%d\t%ls\n", g_items[i].uses, g_items[i].name);
    fclose(f);
}

/* ---------- icons ---------- */

/* Icons are loaded by a background thread so typing never blocks on the shell. */
static volatile LONG g_stopIcons;
static HANDLE        g_iconThread;

static void load_icon(Item *it)
{
    SHFILEINFOW fi;
    LPITEMIDLIST pidl = NULL;
    HICON ic = NULL;
    const wchar_t *src = it->iconPath ? it->iconPath : it->path;
    if (SUCCEEDED(SHParseDisplayName(src, NULL, &pidl, 0, NULL))) {
        if (SHGetFileInfoW((LPCWSTR)pidl, 0, &fi, sizeof(fi), SHGFI_PIDL | SHGFI_ICON | SHGFI_LARGEICON))
            ic = fi.hIcon;
        CoTaskMemFree(pidl);
    }
    if (!ic && SHGetFileInfoW(src, 0, &fi, sizeof(fi), SHGFI_ICON | SHGFI_LARGEICON))
        ic = fi.hIcon;
    it->icon = ic;
    MemoryBarrier();
    it->iconTried = 1;
}

static DWORD WINAPI icon_worker(LPVOID unused)
{
    int loaded = 0;
    (void)unused;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    for (int pass = 0; pass < 2; pass++) {          /* frequently used apps first */
        for (int i = 0; i < g_count && !g_stopIcons; i++) {
            Item *it = &g_items[i];
            if (it->iconTried || ((it->uses > 0) != (pass == 0))) continue;
            load_icon(it);
            if (g_main && (++loaded % 16) == 0) PostMessageW(g_main, WM_ICONS, 0, 0);
        }
    }
    if (g_main) PostMessageW(g_main, WM_ICONS, 0, 0);
    CoUninitialize();
    return 0;
}

static void stop_icons(void)
{
    if (!g_iconThread) return;
    InterlockedExchange(&g_stopIcons, 1);
    WaitForSingleObject(g_iconThread, INFINITE);
    CloseHandle(g_iconThread);
    g_iconThread = NULL;
}

static void start_icons(void)
{
    g_stopIcons = 0;
    g_iconThread = CreateThread(NULL, 0, icon_worker, NULL, 0, NULL);
}

/* Cached icon only; NULL while the worker has not reached this item yet. */
static HICON item_icon(Item *it)
{
    return it->iconTried ? it->icon : NULL;
}

static void build_index(void)
{
    static const int folders[] = { CSIDL_PROGRAMS, CSIDL_COMMON_PROGRAMS,
                                   CSIDL_DESKTOPDIRECTORY, CSIDL_COMMON_DESKTOPDIRECTORY };
    wchar_t dir[MAX_PATH];
    stop_icons();
    free_items();
    add_system_items();
    for (int i = 0; i < 4; i++)
        if (SUCCEEDED(SHGetFolderPathW(NULL, folders[i], NULL, 0, dir)))
            scan_dir(dir, 0);
    scan_apps_folder();
    for (size_t i = 0; i < sizeof(g_builtin) / sizeof(g_builtin[0]); i++) {
        wchar_t full[MAX_PATH];
        if (SearchPathW(NULL, g_builtin[i].exe, NULL, MAX_PATH, full, NULL))
            add_item(g_builtin[i].name, full, 0);
    }
    load_usage();
    start_icons();
}

/* ---------- automatic rescan on install / uninstall ---------- */

/* A background thread waits for Start menu / desktop shortcut changes and for
   changes to the Uninstall and Store package registry keys, then notifies the
   main window. The main window debounces the notifications (see WM_AUTOSCAN). */
static HANDLE g_watchStop;
static HANDLE g_watchThread;
static volatile LONG g_watchPending;

static DWORD WINAPI watch_worker(LPVOID unused)
{
    static const int folders[] = { CSIDL_PROGRAMS, CSIDL_COMMON_PROGRAMS,
                                   CSIDL_DESKTOPDIRECTORY, CSIDL_COMMON_DESKTOPDIRECTORY };
    static const struct { HKEY root; const wchar_t *sub; } regs[] = {
        { HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall" },
        { HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall" },
        { HKEY_CURRENT_USER,  L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall" },
        { HKEY_CURRENT_USER,  L"Software\\Classes\\Local Settings\\Software\\Microsoft\\Windows\\CurrentVersion\\AppModel\\Repository\\Packages" },
    };
    enum { ND = 4, NR = 4 };
    HANDLE h[1 + ND + NR];
    HKEY keys[NR] = {0};
    int n = 0, regStart;
    wchar_t dir[MAX_PATH];
    (void)unused;

    h[n++] = g_watchStop;
    for (int i = 0; i < ND; i++) {
        HANDLE c;
        if (FAILED(SHGetFolderPathW(NULL, folders[i], NULL, 0, dir))) continue;
        c = FindFirstChangeNotificationW(dir, TRUE, FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME);
        if (c != INVALID_HANDLE_VALUE) h[n++] = c;
    }
    regStart = n;
    for (int i = 0; i < NR; i++) {
        HANDLE ev = CreateEventW(NULL, FALSE, FALSE, NULL);
        if (!ev) continue;
        if (RegOpenKeyExW(regs[i].root, regs[i].sub, 0, KEY_NOTIFY, &keys[n - regStart]) == ERROR_SUCCESS &&
            RegNotifyChangeKeyValue(keys[n - regStart], TRUE, REG_NOTIFY_CHANGE_NAME, ev, TRUE) == ERROR_SUCCESS) {
            h[n++] = ev;
        } else {
            if (keys[n - regStart]) { RegCloseKey(keys[n - regStart]); keys[n - regStart] = NULL; }
            CloseHandle(ev);
        }
    }

    for (;;) {
        DWORD r = WaitForMultipleObjects(n, h, FALSE, INFINITE);
        int i = (int)(r - WAIT_OBJECT_0);
        if (r == WAIT_FAILED || i <= 0 || i >= n) break;        /* stop event or error */
        if (i < regStart) FindNextChangeNotification(h[i]);
        else RegNotifyChangeKeyValue(keys[i - regStart], TRUE, REG_NOTIFY_CHANGE_NAME, h[i], TRUE);
        g_watchPending = 1;             /* seen by wWinMain if the window does not exist yet */
        MemoryBarrier();
        if (g_main) PostMessageW(g_main, WM_AUTOSCAN, 0, 0);
    }

    for (int i = 1; i < regStart; i++) FindCloseChangeNotification(h[i]);
    for (int i = regStart; i < n; i++) { RegCloseKey(keys[i - regStart]); CloseHandle(h[i]); }
    return 0;
}

static void start_watch(void)
{
    g_watchStop = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (g_watchStop) g_watchThread = CreateThread(NULL, 0, watch_worker, NULL, 0, NULL);
}

static void stop_watch(void)
{
    if (g_watchThread) {
        SetEvent(g_watchStop);
        WaitForSingleObject(g_watchThread, INFINITE);
        CloseHandle(g_watchThread);
        g_watchThread = NULL;
    }
    if (g_watchStop) { CloseHandle(g_watchStop); g_watchStop = NULL; }
}

/* ---------- search ---------- */

static int score(const Item *it, const wchar_t *q)
{
    const wchar_t *p;
    if (!wcscmp(it->initials, q)) return 100;
    if (!wcsncmp(it->lname, q, wcslen(q))) return 95;
    if (!wcsncmp(it->initials, q, wcslen(q))) return 90;
    p = wcsstr(it->lname, q);
    if (p) return 70;
    if (!wcsncmp(it->full, q, wcslen(q))) return 85;
    if (wcsstr(it->initials, q)) return 60;
    if (wcsstr(it->full, q)) return 50;
    if (it->alias) {
        if (wcsstr(it->alias, q)) {
            /* prefer a match at the start of an alias word */
            const wchar_t *a = it->alias;
            for (; (a = wcsstr(a, q)); a++)
                if (a == it->alias || a[-1] == L' ') return 88;
            return 65;
        }
        if (!wcsncmp(it->aliasIni, q, wcslen(q)) || !wcsncmp(it->aliasFull, q, wcslen(q))) return 55;
    }
    return 0;
}

static void do_search(void)
{
    wchar_t q[128];
    int sc[MAX_RESULTS];
    GetWindowTextW(g_edit, q, 128);
    /* trim spaces */
    {
        wchar_t *s = q, *e;
        while (*s == L' ') s++;
        memmove(q, s, (wcslen(s) + 1) * sizeof(wchar_t));
        e = q + wcslen(q);
        while (e > q && e[-1] == L' ') *--e = 0;
    }
    _wcslwr(q);
    g_hitCount = 0;
    SendMessageW(g_list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(g_list, LB_RESETCONTENT, 0, 0);
    {
        for (int i = 0; i < g_count; i++) {
            int s = q[0] ? score(&g_items[i], q) : (g_items[i].uses ? 100 : 0);
            if (!s) continue;
            s = s * 100 + (g_items[i].uses > 60 ? 60 : g_items[i].uses) * 10
                - (int)wcslen(g_items[i].name);   /* frequency boost; shorter names first on tie */
            int pos = g_hitCount;
            if (pos == MAX_RESULTS) {
                if (s <= sc[MAX_RESULTS - 1]) continue;
                pos = MAX_RESULTS - 1;
            } else g_hitCount++;
            while (pos > 0 && sc[pos - 1] < s) {
                sc[pos] = sc[pos - 1]; g_hits[pos] = g_hits[pos - 1]; pos--;
            }
            sc[pos] = s; g_hits[pos] = i;
        }
        for (int i = 0; i < g_hitCount; i++)
            SendMessageW(g_list, LB_ADDSTRING, 0, (LPARAM)g_items[g_hits[i]].name);
        if (g_hitCount) SendMessageW(g_list, LB_SETCURSEL, 0, 0);
    }
    {
        static int lastCount = -1;
        if (lastCount != g_hitCount) {      /* resize only when the row count changes */
            lastCount = g_hitCount;
            int H = g_hitCount ? LIST_Y + g_hitCount * ROW_H + PAD : PAD + EDIT_H + PAD;
            SetWindowPos(g_main, NULL, 0, 0, WIN_W, H, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            MoveWindow(g_list, PAD, LIST_Y, WIN_W - 2 * PAD, g_hitCount * ROW_H, FALSE);
            SetWindowRgn(g_main, CreateRoundRectRgn(0, 0, WIN_W + 1, H + 1, 2 * RADIUS, 2 * RADIUS), TRUE);
            InvalidateRect(g_main, NULL, TRUE);
        }
    }
    SendMessageW(g_list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_list, NULL, FALSE);
}

/* ---------- UI ---------- */

static void hide_window(void) { ShowWindow(g_main, SW_HIDE); }

static void launch_selected(int admin)
{
    int sel = (int)SendMessageW(g_list, LB_GETCURSEL, 0, 0);
    if (sel < 0 || sel >= g_hitCount) return;
    g_items[g_hits[sel]].uses++;
    save_usage();
    {
        const wchar_t *path = g_items[g_hits[sel]].path;
        /* UWP/Store apps (shell:AppsFolder) cannot be elevated this way */
        int uwp = _wcsnicmp(path, L"shell:", 6) == 0 || _wcsnicmp(path, L"ms-settings:", 12) == 0;
        ShellExecuteW(NULL, (admin && !uwp) ? L"runas" : L"open", path, NULL, NULL, SW_SHOWNORMAL);
    }
    hide_window();
}

static void show_window(void)
{
    RECT wa;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    SetWindowTextW(g_edit, L"");
    do_search();
    SetWindowPos(g_main, HWND_TOPMOST, (wa.right - wa.left - WIN_W) / 2,
                 (wa.bottom - wa.top) / 4, 0, 0, SWP_NOSIZE | SWP_SHOWWINDOW);
    /* make sure we can grab foreground */
    {
        HWND fg = GetForegroundWindow();
        DWORD ft = GetWindowThreadProcessId(fg, NULL), me = GetCurrentThreadId();
        AttachThreadInput(ft, me, TRUE);
        SetForegroundWindow(g_main);
        AttachThreadInput(ft, me, FALSE);
    }
    SetFocus(g_edit);
}

static LRESULT CALLBACK EditProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_KEYDOWN) {
        int sel = (int)SendMessageW(g_list, LB_GETCURSEL, 0, 0);
        switch (w) {
        case VK_ESCAPE: hide_window(); return 0;
        case VK_RETURN:
            /* Ctrl+Shift+Enter = run as administrator (like Windows Start menu) */
            launch_selected((GetKeyState(VK_CONTROL) & 0x8000) && (GetKeyState(VK_SHIFT) & 0x8000));
            return 0;
        case VK_DOWN:
            if (g_hitCount) SendMessageW(g_list, LB_SETCURSEL, (sel + 1) % g_hitCount, 0);
            return 0;
        case VK_UP:
            if (g_hitCount) SendMessageW(g_list, LB_SETCURSEL, (sel - 1 + g_hitCount) % g_hitCount, 0);
            return 0;
        }
    }
    if (m == WM_CHAR && (w == VK_RETURN || w == VK_ESCAPE || w == 10)) return 0;
    return CallWindowProcW(g_oldEditProc, h, m, w, l);
}

/* ---------- hotkey configuration ---------- */

static UINT g_launchMod = MOD_ALT, g_launchVk = VK_SPACE;
static int  g_launchOk;
static HWND g_settings;

static UINT hk_to_mod(UINT hm)
{
    UINT m = 0;
    if (hm & HOTKEYF_SHIFT)   m |= MOD_SHIFT;
    if (hm & HOTKEYF_CONTROL) m |= MOD_CONTROL;
    if (hm & HOTKEYF_ALT)     m |= MOD_ALT;
    return m;
}

static UINT mod_to_hk(UINT m)
{
    UINT h = 0;
    if (m & MOD_SHIFT)   h |= HOTKEYF_SHIFT;
    if (m & MOD_CONTROL) h |= HOTKEYF_CONTROL;
    if (m & MOD_ALT)     h |= HOTKEYF_ALT;
    return h;
}

static void hotkey_text(UINT mod, UINT vk, wchar_t *out, int n)
{
    wchar_t key[64] = L"";
    LONG sc = (LONG)MapVirtualKeyW(vk, MAPVK_VK_TO_VSC) << 16;
    out[0] = 0;
    if (mod & MOD_CONTROL) wcscat(out, L"Ctrl+");
    if (mod & MOD_ALT)     wcscat(out, L"Alt+");
    if (mod & MOD_SHIFT)   wcscat(out, L"Shift+");
    if (mod & MOD_WIN)     wcscat(out, L"Win+");
    if ((vk >= 0x21 && vk <= 0x2E) || vk == VK_DIVIDE || vk == VK_NUMLOCK) sc |= 1 << 24;
    if (!GetKeyNameTextW(sc, key, 64)) swprintf(key, 64, L"0x%02X", vk);
    wcsncat(out, key, n - wcslen(out) - 1);
}

static void register_all(void)
{
    UnregisterHotKey(g_main, HOTKEY_ID);
    g_launchOk = RegisterHotKey(g_main, HOTKEY_ID, g_launchMod | MOD_NOREPEAT, g_launchVk) != 0;
}

static void config_path(wchar_t *out)
{
    SHGetFolderPathW(NULL, CSIDL_APPDATA, NULL, 0, out);
    wcscat(out, L"\\CNLaunch");
    CreateDirectoryW(out, NULL);
    wcscat(out, L"\\config.txt");
}

/* format: "launcher<TAB>mod<TAB>vk" (other/legacy lines are ignored) */
static void load_config(void)
{
    wchar_t p[MAX_PATH], line[512];
    FILE *f;
    config_path(p);
    f = _wfopen(p, L"r, ccs=UTF-8");
    if (!f) return;
    while (fgetws(line, 512, f)) {
        wchar_t *e, *a, *b, *c;
        if ((e = wcschr(line, L'\n'))) *e = 0;
        if ((e = wcschr(line, L'\r'))) *e = 0;
        a = wcschr(line, L'\t'); if (!a) continue; *a++ = 0;
        b = wcschr(a, L'\t');    if (!b) continue; *b++ = 0;
        c = wcschr(b, L'\t');    if (c) *c++ = 0;
        if (!wcscmp(line, L"launcher")) {
            UINT vk = (UINT)wcstoul(b, NULL, 10);
            if (vk) { g_launchMod = (UINT)wcstoul(a, NULL, 10); g_launchVk = vk; }
        }
    }
    fclose(f);
}

static void save_config(void)
{
    wchar_t p[MAX_PATH];
    FILE *f;
    config_path(p);
    f = _wfopen(p, L"w, ccs=UTF-8");
    if (!f) return;
    fwprintf(f, L"launcher\t%u\t%u\n", g_launchMod, g_launchVk);
    fclose(f);
}

/* ---------- hotkey manager window ---------- */

#define IDC_LAUNCH_HK   301
#define IDC_LAUNCH_SET  302
#define IDC_LAUNCH_DEF  303
#define IDC_STATUS      315

static HFONT g_uiFont;

static void set_status(const wchar_t *msg) { SetDlgItemTextW(g_settings, IDC_STATUS, msg); }

static void apply_launcher(UINT mod, UINT vk)
{
    UINT om = g_launchMod, ov = g_launchVk;
    wchar_t key[64], msg[160];
    g_launchMod = mod; g_launchVk = vk;
    register_all();
    hotkey_text(mod, vk, key, 64);
    if (!g_launchOk) {
        g_launchMod = om; g_launchVk = ov;
        register_all();
        swprintf(msg, 160, L"无法注册 %ls(被系统或其他程序占用),已保持原设置。", key);
        set_status(msg);
        hotkey_text(om, ov, key, 64);
    } else {
        save_config();
        swprintf(msg, 160, L"呼出热键已设置为 %ls。", key);
        set_status(msg);
    }
}

static HWND mk(HWND p, const wchar_t *cls, const wchar_t *txt, DWORD style, int x, int y, int w, int h, int id)
{
    HWND c = CreateWindowExW(cls[0] == L'L' && cls[1] == L'i' ? WS_EX_CLIENTEDGE :
                             (!wcscmp(cls, L"EDIT") ? WS_EX_CLIENTEDGE : 0),
                             cls, txt, WS_CHILD | WS_VISIBLE | style, x, y, w, h, p, (HMENU)(INT_PTR)id, NULL, NULL);
    SendMessageW(c, WM_SETFONT, (WPARAM)g_uiFont, TRUE);
    return c;
}

static LRESULT CALLBACK SettingsProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_CREATE: {
        HWND hk;
        g_settings = h;
        g_uiFont = CreateFontW(-16, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                               CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
        mk(h, L"STATIC", L"呼出启动器的热键:", 0, 16, 16, 300, 22, 0);
        hk = mk(h, HOTKEY_CLASSW, L"", WS_TABSTOP | WS_BORDER, 16, 44, 240, 28, IDC_LAUNCH_HK);
        SendMessageW(hk, HKM_SETRULES, HKCOMB_NONE | HKCOMB_S, HOTKEYF_ALT);
        SendMessageW(hk, HKM_SETHOTKEY, MAKEWORD(g_launchVk, mod_to_hk(g_launchMod)), 0);
        mk(h, L"BUTTON", L"应用", WS_TABSTOP | BS_PUSHBUTTON, 268, 44, 70, 28, IDC_LAUNCH_SET);
        mk(h, L"BUTTON", L"恢复默认 (Alt+Space)", WS_TABSTOP | BS_PUSHBUTTON, 346, 44, 138, 28, IDC_LAUNCH_DEF);

        mk(h, L"STATIC", L"", 0, 16, 90, 468, 38, IDC_STATUS);
        if (!g_launchOk) set_status(L"当前呼出热键注册失败(可能被占用),请更换。");
        return 0;
    }
    case WM_COMMAND:
        switch (LOWORD(w)) {
        case IDC_LAUNCH_SET: {
            LRESULT r = SendDlgItemMessageW(h, IDC_LAUNCH_HK, HKM_GETHOTKEY, 0, 0);
            if (!LOBYTE(r)) { set_status(L"请先按下要设置的快捷键。"); break; }
            apply_launcher(hk_to_mod(HIBYTE(r)), LOBYTE(r));
            break;
        }
        case IDC_LAUNCH_DEF:
            SendDlgItemMessageW(h, IDC_LAUNCH_HK, HKM_SETHOTKEY, MAKEWORD(VK_SPACE, HOTKEYF_ALT), 0);
            apply_launcher(MOD_ALT, VK_SPACE);
            break;
        }
        return 0;
    case WM_CLOSE:
        DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        g_settings = NULL;
        if (g_uiFont) { DeleteObject(g_uiFont); g_uiFont = NULL; }
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void open_settings(void)
{
    static int registered;
    RECT r = { 0, 0, 500, 144 };
    int x, y;
    if (g_settings) {
        ShowWindow(g_settings, SW_SHOWNORMAL);
        SetForegroundWindow(g_settings);
        return;
    }
    if (!registered) {
        WNDCLASSW wc = {0};
        wc.lpfnWndProc = SettingsProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
        wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(1));
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = L"CNLaunchSettings";
        RegisterClassW(&wc);
        registered = 1;
    }
    AdjustWindowRect(&r, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, FALSE);
    x = (GetSystemMetrics(SM_CXSCREEN) - (r.right - r.left)) / 2;
    y = (GetSystemMetrics(SM_CYSCREEN) - (r.bottom - r.top)) / 2;
    CreateWindowExW(0, L"CNLaunchSettings", L"CNLaunch - 快捷键管理",
                    WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                    x, y, r.right - r.left, r.bottom - r.top, NULL, NULL, GetModuleHandleW(NULL), NULL);
    if (g_settings) SetForegroundWindow(g_settings);
}

/* ---------- auto-start (HKCU\...\Run) ---------- */

#define RUN_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"

static int autostart_enabled(void)
{
    return RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, L"CNLaunch", RRF_RT_REG_SZ, NULL, NULL, NULL) == ERROR_SUCCESS;
}

static void set_autostart(int on)
{
    if (on) {
        wchar_t exe[MAX_PATH], val[MAX_PATH + 4];
        GetModuleFileNameW(NULL, exe, MAX_PATH);
        swprintf(val, MAX_PATH + 4, L"\"%ls\"", exe);
        RegSetKeyValueW(HKEY_CURRENT_USER, RUN_KEY, L"CNLaunch", REG_SZ, val,
                        (DWORD)((wcslen(val) + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_KEY, L"CNLaunch");
    }
}

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_CREATE:
        g_font = CreateFontW(-22, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                             CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
        g_edit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                 PAD, PAD, WIN_W - 2 * PAD, EDIT_H, h, (HMENU)ID_EDIT, NULL, NULL);
        SendMessageW(g_edit, EM_SETCUEBANNER, TRUE, (LPARAM)L"搜索应用…  支持拼音,如 txsp");
        g_list = CreateWindowExW(0, L"LISTBOX", L"", WS_CHILD | WS_VISIBLE | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS,
                                 PAD, LIST_Y, WIN_W - 2 * PAD, 0, h, (HMENU)ID_LIST, NULL, NULL);
        SendMessageW(g_edit, WM_SETFONT, (WPARAM)g_font, TRUE);
        SendMessageW(g_list, WM_SETFONT, (WPARAM)g_font, TRUE);
        SendMessageW(g_list, LB_SETITEMHEIGHT, 0, ROW_H);
        g_oldEditProc = (WNDPROC)SetWindowLongPtrW(g_edit, GWLP_WNDPROC, (LONG_PTR)EditProc);
        return 0;
    case WM_COMMAND:
        if (LOWORD(w) == ID_EDIT && HIWORD(w) == EN_CHANGE) do_search();
        else if (LOWORD(w) == ID_LIST && HIWORD(w) == LBN_DBLCLK) launch_selected(0);
        else if (LOWORD(w) == ID_EXIT) DestroyWindow(h);
        else if (LOWORD(w) == ID_RESCAN) build_index();
        else if (LOWORD(w) == ID_SETTINGS) open_settings();
        else if (LOWORD(w) == ID_AUTOSTART) set_autostart(!autostart_enabled());
        else if (LOWORD(w) == ID_ABOUT)
            MessageBoxW(h, L"CNLaunch v" APP_VERSION_W L"\n\n中文友好的 Windows 启动器,支持拼音搜索。\n默认热键 Alt+Space,可在「快捷键管理」中修改。", L"关于 CNLaunch", MB_OK | MB_ICONINFORMATION);
        return 0;
    case WM_MEASUREITEM:
        ((MEASUREITEMSTRUCT *)l)->itemHeight = ROW_H;
        return TRUE;
    case WM_DRAWITEM: {
        DRAWITEMSTRUCT *d = (DRAWITEMSTRUCT *)l;
        if (d->CtlID == ID_LIST && (int)d->itemID >= 0 && (int)d->itemID < g_hitCount) {
            Item *it = &g_items[g_hits[d->itemID]];
            int sel = (d->itemState & ODS_SELECTED) != 0;
            RECT r = d->rcItem, tr = d->rcItem;
            HICON ic = item_icon(it);
            HGDIOBJ old = SelectObject(d->hDC, g_font);
            FillRect(d->hDC, &r, g_bgBrush);
            if (sel) {      /* rounded selection highlight */
                HGDIOBJ ob = SelectObject(d->hDC, g_selBrush);
                HGDIOBJ op = SelectObject(d->hDC, GetStockObject(NULL_PEN));
                RoundRect(d->hDC, r.left, r.top + 2, r.right + 1, r.bottom - 1, 16, 16);
                SelectObject(d->hDC, ob);
                SelectObject(d->hDC, op);
            }
            if (ic) DrawIconEx(d->hDC, r.left + 12, r.top + (ROW_H - 28) / 2, ic, 28, 28, 0, NULL, DI_NORMAL);
            tr.left += 52; tr.right -= 12;
            SetBkMode(d->hDC, TRANSPARENT);
            SetTextColor(d->hDC, sel ? RGB(255, 255, 255) : C_TEXT);
            DrawTextW(d->hDC, it->name, -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
            SelectObject(d->hDC, old);
        }
        return TRUE;
    }
    case WM_CTLCOLOREDIT:
        if ((HWND)l == g_edit) {
            SetTextColor((HDC)w, C_TEXT);
            SetBkColor((HDC)w, C_BG);
            return (LRESULT)g_bgBrush;
        }
        break;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        HPEN pen = CreatePen(PS_SOLID, 1, C_BORDER);
        HGDIOBJ op = SelectObject(dc, pen), ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
        GetClientRect(h, &rc);
        RoundRect(dc, 0, 0, rc.right, rc.bottom, 2 * RADIUS, 2 * RADIUS);
        if (g_hitCount) {   /* separator between search box and results */
            HPEN sp = CreatePen(PS_SOLID, 1, C_SEP);
            SelectObject(dc, sp);
            MoveToEx(dc, PAD, PAD + EDIT_H + 8, NULL);
            LineTo(dc, WIN_W - PAD, PAD + EDIT_H + 8);
            SelectObject(dc, pen);
            DeleteObject(sp);
        }
        SelectObject(dc, op); SelectObject(dc, ob);
        DeleteObject(pen);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_HOTKEY:
        if (IsWindowVisible(h)) hide_window(); else show_window();
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(w) == WA_INACTIVE) hide_window();
        return 0;
    case WM_ICONS:
        InvalidateRect(g_list, NULL, FALSE);
        return 0;
    case WM_AUTOSCAN:
        g_followUp = 0;
        SetTimer(h, TIMER_RESCAN, RESCAN_DELAY, NULL);   /* restart the quiet period */
        return 0;
    case WM_TIMER:
        if (w == TIMER_RESCAN) {
            /* never swap the index under an open result list; try again shortly */
            if (IsWindowVisible(h)) { SetTimer(h, TIMER_RESCAN, 1000, NULL); return 0; }
            KillTimer(h, TIMER_RESCAN);
            build_index();
            /* shell:AppsFolder lags behind shortcut deletions, so scan once more */
            if (!g_followUp) { g_followUp = 1; SetTimer(h, TIMER_RESCAN, FOLLOWUP_DELAY, NULL); }
            else g_followUp = 0;
            return 0;
        }
        break;
    case WM_TRAY:
        if (l == WM_RBUTTONUP || l == WM_LBUTTONUP) {
            POINT pt; HMENU menu = CreatePopupMenu();
            GetCursorPos(&pt);
            AppendMenuW(menu, MF_STRING, ID_ABOUT, L"关于 CNLaunch  v" APP_VERSION_W);
            AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
            AppendMenuW(menu, MF_STRING | (autostart_enabled() ? MF_CHECKED : 0), ID_AUTOSTART, L"开机自启");
            AppendMenuW(menu, MF_STRING, ID_SETTINGS, L"快捷键管理...");
            AppendMenuW(menu, MF_STRING, ID_RESCAN, L"重新扫描应用");
            AppendMenuW(menu, MF_STRING, ID_EXIT, L"退出");
            SetForegroundWindow(h);
            TrackPopupMenu(menu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, h, NULL);
            DestroyMenu(menu);
        }
        return 0;
    default:
        if (m == g_msgOpen) { show_window(); return 0; }
        if (m == g_msgSettings) { open_settings(); return 0; }
        if (m == g_msgRescan) { build_index(); return 0; }
        break;
    case WM_DESTROY:
        Shell_NotifyIconW(NIM_DELETE, &g_nid);
        UnregisterHotKey(h, HOTKEY_ID);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

int CNLaunch_Run(HINSTANCE hi, BOOL embedded)
{
    WNDCLASSW wc = {0};
    MSG msg;
    HANDLE mutex = CreateMutexW(NULL, TRUE, L"CNLaunch_SingleInstance");
    g_embedded = embedded;
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;

    g_msgOpen = RegisterWindowMessageW(CNLAUNCH_MSG_OPEN);
    g_msgSettings = RegisterWindowMessageW(CNLAUNCH_MSG_SETTINGS);
    g_msgRescan = RegisterWindowMessageW(CNLAUNCH_MSG_RESCAN);
    {   INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_HOTKEY_CLASS };
        InitCommonControlsEx(&icc); }
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    start_watch();      /* before the first scan, so changes made during it are not missed */
    build_index();

    wc.lpfnWndProc = WndProc;
    wc.hInstance = hi;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hIcon = LoadIconW(hi, MAKEINTRESOURCEW(1));
    g_bgBrush = CreateSolidBrush(C_BG);
    g_selBrush = CreateSolidBrush(C_SEL);
    wc.hbrBackground = g_bgBrush;
    wc.lpszClassName = L"CNLaunchWnd";
    RegisterClassW(&wc);

    g_main = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, wc.lpszClassName, L"CNLaunch",
                             WS_POPUP | WS_CLIPCHILDREN, 0, 0, WIN_W, PAD + EDIT_H + PAD, NULL, NULL, hi, NULL);

    load_config();
    if (!g_embedded && autostart_enabled()) set_autostart(1);     /* refresh path in case the exe was moved */
    register_all();
    if (!g_launchOk) {
        MessageBoxW(NULL, L"无法注册呼出热键(可能被其他程序占用)。\n请在托盘图标右键菜单的「快捷键管理」中更换。",
                    L"CNLaunch", MB_ICONWARNING);
    }
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = g_main;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAY;
    g_nid.hIcon = (HICON)LoadImageW(hi, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                    GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    if (!g_nid.hIcon) g_nid.hIcon = LoadIconW(NULL, IDI_APPLICATION);
    wcscpy(g_nid.szTip, L"CNLaunch v" APP_VERSION_W);
    if (!g_embedded) Shell_NotifyIconW(NIM_ADD, &g_nid);
    MemoryBarrier();
    if (g_watchPending) PostMessageW(g_main, WM_AUTOSCAN, 0, 0);   /* change arrived before the window existed */

    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (g_settings && IsDialogMessageW(g_settings, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    stop_watch();
    stop_icons();
    free_items();
    CloseHandle(mutex);
    return 0;
}
