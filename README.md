# CNLaunch · 中文友好的 Windows 启动器

> 按下 **Alt+Space**,输入 `txsp`,回车 —— 腾讯视频已经打开。

CNLaunch 是一个用纯 C(Win32 API)编写的轻量启动器,体验类似 macOS Spotlight / Alfred,
**专为中文用户打造:用拼音首字母、全拼或中文都能秒搜应用**。单文件、无依赖、常驻托盘,内存占用极小。

![icon](assets/icon.png)

## 中文搜索

不必切换输入法,也不必记英文名。只要会拼音,就能找到想要的应用:

| 你输入 | 找到 | 方式 |
| --- | --- | --- |
| `txsp` | 腾讯视频 | 拼音首字母 |
| `tengxun` / `tengxunshipin` | 腾讯视频 | 全拼 |
| `wx` | 微信 | 拼音首字母 |
| `wyyyy` | 网易云音乐 | 拼音首字母 |
| `视频` | 腾讯视频、哔哩哔哩… | 中文子串 |
| `cmd` / `命令行` | 命令提示符 | 内置别名 |
| `jsq` / `calc` | 计算器 | 拼音首字母 / 英文别名 |
| `chrome` / `gc` | Google Chrome | 英文名 / 单词首字母 |

特点:

- **拼音首字母 + 全拼 + 中文 + 英文**,同时支持前缀、子串匹配
- **覆盖 2.6 万+ 汉字**的拼音表(含生僻字),应用名里有什么字都能搜
- **中文别名**:常用系统工具、浏览器等自带「命令行」「谷歌浏览器」「记事本」等多种叫法
- **越用越准**:记住你的使用习惯,常用的应用自动排到最前;输入框为空时直接列出最常用的应用
- 索引范围:开始菜单、桌面、**UWP/商店应用**、常用系统工具

## 其他功能

- **Alt+Space** 全局热键呼出 / 隐藏(可在托盘菜单「快捷键管理」中自定义)
- 深色界面,圆角窗口,显示应用图标
- **Ctrl+Shift+Enter** 以管理员身份运行(会弹出 UAC)
- **系统设置与管理工具**:可搜索「设置」及其常用页面(WLAN、显示、蓝牙、应用和功能、Windows 更新等)、设备管理器、服务、磁盘管理、事件查看器、环境变量(系统属性)等,拼音和英文都能搜到(如 `sz`、`wifi`、`sbglq`、`services`)
- **自动扫描**:安装或卸载软件后自动更新应用列表,无需手动操作(监视开始菜单、桌面快捷方式、注册表卸载项和商店应用)
- 托盘图标:快捷键管理、开机自启开关、重新扫描应用、退出
- 单实例运行

### 快捷键

| 按键 | 作用 |
| --- | --- |
| Alt+Space | 呼出 / 隐藏 |
| ↑ / ↓ | 选择结果 |
| Enter / 双击 | 启动 |
| Ctrl+Shift+Enter | 以管理员身份启动 |
| Esc | 关闭 |

## 安装

到 [Releases](../../releases) 下载安装包 **`CNLaunch-Setup-x.y.z.exe`**,双击安装即可:

- 默认安装到当前用户目录,**无需管理员权限**
- 安装时可勾选 **开机自动启动**(默认勾选),也可勾选桌面快捷方式
- 安装完成后自动运行,在系统托盘出现图标
- 在「设置 → 应用」或开始菜单中可随时卸载,卸载时会一并移除开机启动项

不想安装?Release 里也提供免安装的 `CNLaunch-<版本>-portable.exe`,双击即可运行;
之后可在托盘图标右键菜单中勾选「开机自启」。

## 从源码构建

需要 MinGW-w64(例如通过 [MSYS2](https://www.msys2.org/) 安装 `mingw-w64-ucrt-x86_64-gcc`):

```sh
make
# 或手动:
mkdir build
windres -O coff src/app.rc -o build/app.o
gcc -O2 -Wall -municode -mwindows -finput-charset=UTF-8 -fexec-charset=UTF-8 \
    src/main.c src/cnlaunch.c build/app.o -o build/cnlaunch.exe \
    -lshell32 -lole32 -luser32 -lgdi32 -lshlwapi -luuid -lcomctl32 -ladvapi32
```

编译产物输出到 `build/`,该目录已被 git 忽略。

### 生成安装包

安装包使用 [Inno Setup 6](https://jrsoftware.org/isinfo.php) 制作(需先构建好 `build/cnlaunch.exe`):

```sh
iscc /DAppVersion=<与 src/version.h 中 APP_VERSION 相同> installer\cnlaunch.iss
```

输出到 `dist/CNLaunch-Setup-<版本>.exe`(已被 git 忽略)。

## 项目结构

| 路径 | 说明 |
| --- | --- |
| `src/cnlaunch.c` | 主程序 |
| `src/pytab.h` | 汉字 → 拼音表(自动生成) |
| `src/version.h` | 版本号(唯一来源) |
| `src/app.rc`, `src/app.manifest` | Windows 资源文件(嵌入图标和 Common Controls v6 清单) |
| `assets/icon.ico`, `assets/icon.png` | 程序图标 |
| `installer/cnlaunch.iss` | Inno Setup 安装脚本 |
| `installer/ChineseSimplified.isl` | 安装向导简体中文语言文件 |
| `tools/genpy.ps1` | 由 [mozillazg/pinyin-data](https://github.com/mozillazg/pinyin-data) 的 `pinyin.txt` 生成 `src/pytab.h` |
| `tools/genicon.ps1` | 生成图标 |
| `Makefile` | 本地构建 |
| `build/`, `dist/` | 编译产物 / 安装包(不入库) |
| `.github/workflows/build.yml` | GitHub Actions 构建与发布 |

重新生成拼音表:把 `pinyin.txt` 保存为 `tools/pinyin.txt`(已被 git 忽略),然后运行 `powershell -File tools/genpy.ps1`。

## 自定义

- 别名:编辑 `src/cnlaunch.c` 中的 `g_alias`(应用名子串 → 额外关键词)
- 内置系统工具:编辑 `g_builtin`
- 热键:托盘右键「快捷键管理」,配置保存在 `%APPDATA%\CNLaunch\config.txt`
- 使用记录保存在 `%APPDATA%\CNLaunch\usage.txt`,删除即可重置

## 已知限制

- 多音字只取第一个读音(如「重庆」)
- 暂不支持全拼与首字母混写(如 `tengxsp`)
- UWP 应用不支持管理员方式启动
- 系统设置/管理工具列表在 `src/cnlaunch.c` 的 `g_system` 中,可自行增删;名为「设置」的第三方快捷方式(如搜狗输入法的「设置」)会因与 Windows 设置同名而不再单独出现
- 自动扫描在检测到变化后约 3 秒执行;若此时搜索框正显示,会等它关闭后再扫描

## 发布

版本号只在 `src/version.h` 中维护(`APP_VERSION` 与 `APP_VERSION_NUM`),它会同时用于:

- exe 的文件属性(详细信息 → 文件版本 / 产品版本)
- 托盘图标的提示文字和右键菜单「关于 CNLaunch vX.Y.Z」
- 安装包文件名

发布新版本:

```sh
# 1. 修改 src/version.h 中的版本号并提交
# 2. 打 tag 并推送(tag 必须与 APP_VERSION 一致,否则 CI 会失败)
git tag v1.0.1
git push origin v1.0.1
```

GitHub Actions 每次构建都会同时产出 **免安装 exe** 和 **安装包**(在 Actions 的 Artifacts 中下载);
推送 `v*` tag 时还会自动创建 Release 并附上:

- `CNLaunch-Setup-<版本>.exe`:安装包
- `CNLaunch-<版本>-portable.exe`:免安装版

## 许可证

MIT
