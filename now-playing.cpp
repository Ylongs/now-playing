#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <tlhelp32.h>

#include <array>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <string>
#include <thread>

namespace {
struct Player {
    const wchar_t* executable;
    const wchar_t* filename;
    std::wstring title;
    std::wstring last_written;
};

using Players = std::array<Player, 3>;
using PlayerProcesses = std::map<DWORD, Player*>;

bool find_players(Players& players, PlayerProcesses& processes) {
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return false;

    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL found = Process32FirstW(snapshot, &entry); found;
         found = Process32NextW(snapshot, &entry)) {
        for (auto& player : players) {
            if (_wcsicmp(entry.szExeFile, player.executable) == 0) {
                processes.emplace(entry.th32ProcessID, &player);
                break;
            }
        }
    }
    const bool complete = GetLastError() == ERROR_NO_MORE_FILES;
    CloseHandle(snapshot);
    return complete;
}

BOOL CALLBACK read_player_window(HWND window, LPARAM context) {
    const auto& processes = *reinterpret_cast<const PlayerProcesses*>(context);
    DWORD pid = 0;
    if (!GetWindowThreadProcessId(window, &pid)) return TRUE;
    const auto match = processes.find(pid);
    if (match == processes.end()) return TRUE;

    auto& player = *match->second;
    if (!player.title.empty() || !IsWindowVisible(window) || GetWindow(window, GW_OWNER)
        || (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)) {
        return TRUE;
    }

    // Window handles can be reused. Only publish a title from the same owner.
    const int capacity = GetWindowTextLengthW(window);
    if (capacity <= 0 || capacity == std::numeric_limits<int>::max()) return TRUE;
    std::wstring title(capacity + 1, L'\0');
    const int length = GetWindowTextW(window, title.data(), capacity + 1);
    DWORD owner = 0;
    if (length > 0 && GetWindowThreadProcessId(window, &owner) && owner == pid) {
        title.resize(length);
        player.title.swap(title);
    }
    return TRUE;
}

bool write_title(const wchar_t* filename, const std::wstring& title) {
    const int length = static_cast<int>(title.size());
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, title.data(), length, nullptr, 0, nullptr, nullptr);
    if (!bytes) return false;
    std::string text(bytes, '\0');
    if (!WideCharToMultiByte(CP_UTF8, 0, title.data(), length, text.data(), bytes, nullptr, nullptr)) {
        return false;
    }

    std::ofstream output(std::filesystem::path(filename), std::ios::binary);
    output << text << ' ';
    output.close();
    if (!output) return false;
    std::printf("%s\n", text.c_str());
    return true;
}

void refresh(Players& players) {
    PlayerProcesses processes;
    if (!find_players(players, processes)) return;
    for (auto& player : players) player.title.clear();
    if (!processes.empty() && !EnumWindows(read_player_window, reinterpret_cast<LPARAM>(&processes))) {
        return;
    }

    for (auto& player : players) {
        if (player.title.empty()) {
            if (player.last_written.empty()) continue;
            player.title = L"当前未播放歌曲";
        }
        if (player.title == player.last_written) continue;
        if (write_title(player.filename, player.title)) {
            player.last_written = player.title;
        } else {
            std::fprintf(stderr, "Failed to update output for %ls\n", player.executable);
        }
    }
}
} // namespace

int main() {
    SetConsoleOutputCP(CP_UTF8);
    std::puts("支持网易云音乐、QQ音乐和 Spotify。请保持播放器窗口打开，可最小化。");
    std::puts("歌曲名将写入当前工作目录下对应的文本文件。");
    Players players{{
        {L"cloudmusic.exe", L"网易云.txt"},
        {L"qqmusic.exe", L"QQ音乐.txt"},
        {L"Spotify.exe", L"Spotify.txt"},
    }};
    while (true) {
        refresh(players);
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
}
