// Custom missions the host has and the partner lacks. The host offers them on joining; the partner
// says yes once, gets the missing part of the mission from the host, and the mod puts it into their
// game at the next start (the game has its packages open while it runs), restarts the game and
// joins again. The host's start of such a mission waits for that.
#include "HitmanCoop.h"
#include "CoopText.h"
#include "SteamLink.h"

#include <Windows.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <functional>

#include "Glacier/ZApplicationEngineWin32.h"
#include "Glacier/ZHttp.h"
#include "Glacier/ZObject.h"
#include "Glacier/ZResource.h"
#include "Globals.h"
#include "Hooks.h"
#include "IconsMaterialDesign.h"
#include "UiKit.h"

namespace fs = std::filesystem;

// A mission start the game asked for, kept until the partner has the mission.
struct HitmanCoop::HeldPlay {
    ZString id, location;
    ZDynamicObject gameChangers;
    int difficulty;
    std::function<void(const ZDynamicObject&)> onOk;
    std::function<void(int)> onError;
    ZAsyncContext* context;
    SHttpRequestBehavior behavior;
    double since;
};

HitmanCoop::ShareWork::~ShareWork() {
    cancel = true;

    if (thread.joinable())
        thread.join();
}

namespace {
    std::string Lower(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    }

    std::string ReadText(const fs::path& p_File) {
        std::ifstream s_In(p_File, std::ios::binary);
        return { std::istreambuf_iterator<char>(s_In), {} };
    }

    // What Simple Mod Framework has installed, by name: "Traditions of the Trade".
    std::string InstalledMods(const fs::path& p_Game) {
        const fs::path s_Smf = p_Game / "Simple Mod Framework";
        const std::string s_Config = ReadText(s_Smf / "config.json");
        std::string s_Names;
        std::error_code s_Ec;

        for (const auto& s_Mod : fs::directory_iterator(s_Smf / "Mods", s_Ec)) {
            const std::string s_Manifest = ReadText(s_Mod.path() / "manifest.json");
            // The first "name" is the mod's own.
            size_t s_At = s_Manifest.find("\"name\"");
            s_At = s_At == std::string::npos ? s_At : s_Manifest.find('"', s_At + 6);
            const size_t s_End = s_At == std::string::npos ? s_At : s_Manifest.find('"', s_At + 1);

            if (s_End == std::string::npos || s_Config.find("\"" + s_Mod.path().filename().string() + "\"") == std::string::npos)
                continue;

            s_Names += (s_Names.empty() ? "" : ", ") + s_Manifest.substr(s_At + 1, s_End - s_At - 1);
        }

        return s_Names;
    }

    bool GameHas(const std::vector<uint64_t>& p_Resources) {
        const auto& s_Known = (*Globals::ResourceContainer)->m_indices;
        return !p_Resources.empty() && std::all_of(p_Resources.begin(), p_Resources.end(),
            [&](uint64_t r) { return s_Known.find(ZRuntimeResourceID(r)) != s_Known.end(); });
    }

    // Starts this same game again once it has closed.
    bool StartAgainWhenClosed() {
        const auto s_Quoted = [](std::wstring s) {
            for (size_t i = 0; (i = s.find(L'\'', i)) != std::wstring::npos; i += 2)
                s.insert(i, 1, L'\'');

            return L"'" + s + L"'";
        };
        wchar_t s_Exe[MAX_PATH] {}, s_System[MAX_PATH] {};
        GetModuleFileNameW(nullptr, s_Exe, MAX_PATH);
        GetSystemDirectoryW(s_System, MAX_PATH);
        std::wstring s_Command = L"\"" + std::wstring(s_System) + L"\\WindowsPowerShell\\v1.0\\powershell.exe\" -NoProfile -NonInteractive -Command \"Wait-Process -Id " +
            std::to_wstring(GetCurrentProcessId()) + L" -Timeout 120 -ErrorAction SilentlyContinue; Start-Sleep 2; Start-Process -FilePath " + s_Quoted(s_Exe) +
            L" -WorkingDirectory " + s_Quoted(fs::path(s_Exe).parent_path().wstring()) + L"\"";
        STARTUPINFOW s_Startup { sizeof(s_Startup) };
        PROCESS_INFORMATION s_Process {};

        if (!CreateProcessW(nullptr, s_Command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &s_Startup, &s_Process))
            return false;

        CloseHandle(s_Process.hProcess);
        CloseHandle(s_Process.hThread);
        return true;
    }

    // As the window's X does. (The engine's m_Hwnd isn't this window.)
    void CloseGame() {
        EnumWindows([](HWND p_Window, LPARAM) -> BOOL {
            DWORD s_Process = 0;
            GetWindowThreadProcessId(p_Window, &s_Process);

            if (s_Process == GetCurrentProcessId() && IsWindowVisible(p_Window) && !GetWindow(p_Window, GW_OWNER))
                PostMessageW(p_Window, WM_CLOSE, 0, 0);

            return TRUE;
        }, 0);
    }

    std::string Megabytes(double p_Bytes) {
        char s_Text[32];

        if (p_Bytes >= 1e9)
            snprintf(s_Text, sizeof(s_Text), "%.1f GB", p_Bytes / 1e9);
        else
            snprintf(s_Text, sizeof(s_Text), "%.0f MB", p_Bytes / 1e6);

        return s_Text;
    }

    const char* StageText(uint8_t p_Stage) {
        switch (p_Stage) {
            case coop::Share_Asked: return "hasn't said yes yet";
            case coop::Share_Loading: return "is downloading it";
            case coop::Share_Installing: return "is unpacking it";
            case coop::Share_Ready: return "has it and needs to restart the game";
            case coop::Share_Restarting: return "is restarting the game";
            default: return "is being asked";
        }
    }
}

// The game hasn't opened its packages yet: what was downloaded last time goes in now.
void HitmanCoop::ApplyShare() {
    const fs::path s_Mods(ModsFolder());
    m_ShareFolder = std::make_unique<coop::ShareFolder>(s_Mods / "hm-share", s_Mods.parent_path().parent_path().parent_path() / "Runtime");
    m_ShareApplied = m_ShareFolder->Apply();

    // Where to go back to: written just before we restarted the game ourselves.
    const fs::path s_File = s_Mods / "hm-share" / "rejoin.txt";
    std::error_code s_Ec;
    const auto s_Age = fs::file_time_type::clock::now() - fs::last_write_time(s_File, s_Ec);

    if (s_Ec)
        return;

    {
        std::ifstream s_In(s_File);
        JoinMemory s_Join;

        if (s_Age < std::chrono::minutes(15) && std::getline(s_In, s_Join.address) && std::getline(s_In, s_Join.name) && !s_Join.address.empty()) {
            std::getline(s_In, s_Join.relay);
            m_ShareRejoin = std::move(s_Join);
        }
    }

    fs::remove(s_File, s_Ec);
}

void HitmanCoop::StartSharePack() {
    if (m_SharePack || m_SharePackWork)
        return;

    m_SharePackWork = std::make_unique<ShareWork>();
    const fs::path s_Game = fs::path(ModsFolder()).parent_path().parent_path().parent_path();
    std::string s_Ours = m_ShareFolder->Installed();

    m_SharePackWork->thread = std::thread([w = m_SharePackWork.get(), s_Game, s_Ours] {
        try {
            const std::string s_Name = s_Ours.empty() ? InstalledMods(s_Game) : s_Ours;
            w->pack = coop::SharePack::Build(s_Game / "Runtime", s_Name.empty() ? "Custom missions" : s_Name, w->error, &w->cancel);
        }
        catch (const std::exception& e) {
            w->error = e.what();
        }

        w->done = true;
    });
}

// Closes the game and starts it again. False if it only closes.
bool HitmanCoop::RestartGame() {
    const bool s_Again = StartAgainWhenClosed();
    CloseGame();
    return s_Again;
}

// Looks for a new version of the mod, and restarts the game into it without asking: only from the
// menu and out of co-op, where nothing is lost.
void HitmanCoop::UpdateSelf(double p_Now) {
    if (!m_AutoUpdate) {
        m_UpdateRestartAt = -1.0;
        return;
    }

    if (p_Now >= m_UpdateCheckAt) {
        m_UpdateCheckAt = p_Now + 1800.0;
        // The build for another game version installed: the right one has the same version number.
        m_Updater.Start(GameFolder(), c_ModVersion, m_UpdateUrl, {}, !m_WrongGame.empty());
    }

    const Updater::Status s_Update = m_Updater.Get();

    const bool s_InMenu = m_World.CurrentScene().scene.find("/MainMenu.") != std::string::npos;

    // An Epic game can't be started from here: used from its next start.
    if (s_Update.state != Updater::State::Staged || !SteamLink::Available() || !s_InMenu || (m_Session && m_Session->Active()) || m_ShareWork) {
        m_UpdateRestartAt = -1.0;
        return;
    }

    if (m_UpdateRestartAt < 0.0) {
        m_UpdateRestartAt = p_Now + 10.0;
        m_World.Notify("HITMAN restarts in 10 seconds for HM Co-op " + s_Update.version + ".");
    }
    else if (p_Now >= m_UpdateRestartAt) {
        m_UpdateRestartAt = p_Now + 60.0; // closing takes a moment
        m_Test.Trace("update: restarting the game");
        RestartGame();
    }
}

void HitmanCoop::UpdateShareHost(double p_Now) {
    const auto& s = m_FrameStatus;

    if (m_SharePackWork && m_SharePackWork->done) {
        m_SharePack = std::move(m_SharePackWork->pack);

        if (m_SharePack)
            AppendLog("share: " + m_SharePack->Info().name + ", " + Megabytes(static_cast<double>(m_SharePack->Info().download)) + " to give, " +
                std::to_string(m_SharePack->Contracts().size()) + " missions");
        else if (!m_SharePackWork->error.empty())
            AppendLog("share: can't offer our custom missions: " + m_SharePackWork->error);

        m_SharePackWork.reset();

        if (m_SharePack && m_Session && s.role == coop::SessionRole::Host)
            m_Session->SetSharePack(m_SharePack);
    }

    const bool s_Here = s.role == coop::SessionRole::Host && s.state == coop::SessionState::Connected;

    if (s_Here) {
        if (s.peerShare.stage != m_SharePeer.stage) {
            AppendLog("share: " + s.peerName + " " + StageText(s.peerShare.stage) + " (" + std::to_string(s.peerShare.stage) + ")");
            m_SharePeerAt = p_Now;
        }

        m_SharePeer = s.peerShare;
        m_SharePeerName = s.peerName;

        // They restart by themselves: gone for a moment, not for good.
        m_SharePeerBackBy = s.peerShare.stage == coop::Share_Ready || s.peerShare.stage == coop::Share_Restarting ? p_Now + 300.0 : -1.0;
    }
    else if (s.role != coop::SessionRole::Host)
        m_SharePeerBackBy = -1.0;

    if (!m_HeldPlay)
        return;

    std::string s_Why;

    if (m_ShareSkip)
        s_Why = "Starting without " + m_SharePeerName + ".";
    else if (s_Here) {
        if (m_SharePeer.stage == coop::Share_Has)
            s_Why = m_SharePeerName + " has the mission. Go!";
        else if (m_SharePeer.stage == coop::Share_Declined)
            s_Why = m_SharePeerName + " doesn't want the mission: starting without them.";
        else if (m_SharePeer.stage == coop::Share_Failed)
            s_Why = m_SharePeerName + " couldn't get the mission: starting without them.";
        else if (m_SharePeer.stage == coop::Share_Unknown && p_Now - std::max(m_HeldPlay->since, m_SharePeerAt) > 15.0)
            s_Why = "No answer about the mission from " + m_SharePeerName + ": starting without them.";
    }
    else if (p_Now > m_SharePeerBackBy)
        s_Why = m_SharePeerName + " is gone: starting without them.";

    if (s_Why.empty())
        return;

    m_World.NotifyAs(SdkWorld::ToastKind::Partner, s_Why);
    AppendLog("share: " + s_Why);
    const auto s_Play = std::move(m_HeldPlay);
    Hooks::ZUserChannelContractsProxyBase_GetForPlay2->CallOriginal(s_Play->id, s_Play->location, s_Play->gameChangers, s_Play->difficulty,
        s_Play->onOk, s_Play->onError, s_Play->context, s_Play->behavior);
}

DEFINE_PLUGIN_DETOUR(HitmanCoop, void, OnGetForPlay, const ZString& p_Id, const ZString& p_Location, const ZDynamicObject& p_GameChangers, int p_Difficulty,
    const std::function<void(const ZDynamicObject&)>& p_OnOk, const std::function<void(int)>& p_OnError, ZAsyncContext* p_Context,
    const SHttpRequestBehavior& p_Behavior) {
    std::lock_guard s_Lock(m_SessionMutex);
    const std::string s_Id = Lower(std::string(p_Id.c_str(), p_Id.size()));
    const auto& s = m_FrameStatus;
    const bool s_Ours = m_SharePack && std::ranges::find(m_SharePack->Contracts(), s_Id) != m_SharePack->Contracts().end();
    const bool s_Partner = s.role == coop::SessionRole::Host && (s.state == coop::SessionState::Connected || Now() < m_SharePeerBackBy);
    m_Test.Trace("play contract " + s_Id + (s_Ours ? " (custom)" : ""));

    if (!s_Ours || !s_Partner || m_SharePeer.stage == coop::Share_Has || m_SharePeer.stage == coop::Share_Declined || m_SharePeer.stage == coop::Share_Failed)
        return HookResult<void>(HookAction::Continue());

    AppendLog("share: the mission waits for " + m_SharePeerName);
    m_ShareSkip = false;
    m_HeldPlay = std::make_shared<HeldPlay>(ZString(s_Id), ZString(std::string(p_Location.c_str(), p_Location.size())), p_GameChangers, p_Difficulty, p_OnOk, p_OnError,
        p_Context, p_Behavior, Now());
    return HookResult<void>(HookAction::Return());
}

void HitmanCoop::SetShare(coop::ShareStage p_Stage, const std::string& p_Error) {
    if (m_ShareStage != p_Stage)
        AppendLog("share: we are at " + std::to_string(p_Stage) + (p_Error.empty() ? "" : ": " + p_Error));

    m_ShareStage = p_Stage;
    m_ShareError = p_Error;
}

void HitmanCoop::BeginShare() {
    std::error_code s_Ec;
    const fs::path s_File = m_ShareFolder->Download(m_ShareInfo);
    fs::create_directories(s_File.parent_path(), s_Ec);

    // What is left of a download of something else is of no use any more.
    for (const auto& s_Old : fs::directory_iterator(s_File.parent_path(), s_Ec))
        if (s_Old.path().extension() == ".part" && s_Old.path() != s_File) {
            std::error_code s_Ignored;
            fs::remove(s_Old.path(), s_Ignored);
        }

    const auto s_Path = s_File.u8string();

    if (m_Session && m_Session->StartShare(std::string(s_Path.begin(), s_Path.end())))
        SetShare(coop::Share_Loading);
}

void HitmanCoop::UpdateShare(double p_Now) {
    using namespace coop;
    UpdateShareHost(p_Now);
    const auto& s = m_FrameStatus;
    const bool s_Offered = s.state == SessionState::Connected && s.shareOffer.has_value();

    if (!m_ShareApplied.empty()) {
        AppendLog("share: " + m_ShareApplied);
        m_World.Notify("Custom missions: " + m_ShareApplied + "." +
            (m_ShareApplied.starts_with("installed") ? " You find them under Destinations while HITMAN is offline." : ""));
        m_ShareApplied.clear();
    }

    // Back to the host after the restart for the mission, once the menu is up.
    if (m_ShareRejoin && *Globals::ApplicationEngineWin32 && (*Globals::ApplicationEngineWin32)->m_bSceneLoaded) {
        if (m_ShareRejoinAt < 0.0)
            m_ShareRejoinAt = p_Now + 3.0;

        uint64_t s_Friend = 0;
        const bool s_NeedsSteam = SteamLink::ParseAddress(m_ShareRejoin->address, s_Friend) && !SteamLink::Available();

        if (p_Now >= m_ShareRejoinAt && (!s_NeedsSteam || p_Now > m_ShareRejoinAt + 60.0)) {
            const JoinMemory s_Join = *std::exchange(m_ShareRejoin, std::nullopt);

            if (!m_Session || !m_Session->Active()) {
                m_LastJoin = s_Join;
                m_ReconnectAttempt = 0;
                m_ReconnectAt = 0.0;
                m_Reconnecting = m_JoinedOnce = true;
                PushCommand({ Command::Kind::Join, s_Join.address, 0, s_Join.name, s_Join.relay });
            }
        }
    }

    // An offer is about this connection; what we have on disk isn't.
    if (!s_Offered && (m_ShareStage == Share_Has || m_ShareStage == Share_Asked || m_ShareStage == Share_Declined || m_ShareStage == Share_Failed ||
        m_ShareStage == Share_Loading))
        SetShare(Share_Unknown);

    if (s_Offered && m_ShareStage == Share_Unknown) {
        m_ShareInfo = *s.shareOffer;

        if (GameHas(m_ShareInfo.probes))
            SetShare(Share_Has);
        else if (const std::string s_Why = m_ShareFolder->Blocked(m_ShareInfo); !s_Why.empty()) {
            SetShare(Share_Failed, s_Why);
            m_World.NotifyAs(SdkWorld::ToastKind::Warning, s.peerName + " has a mission you don't have (" + m_ShareInfo.name + "). " + s_Why);
        }
        else if (m_ShareAccepted == m_ShareInfo.id)
            BeginShare(); // the link broke on the way: it goes on where it was
        else {
            SetShare(m_ShareDeclined == m_ShareInfo.id ? Share_Declined : Share_Asked);

            if (m_ShareStage == Share_Asked) {
                m_World.NotifyAs(SdkWorld::ToastKind::Partner, s.peerName + " can give you a mission: " + m_ShareInfo.name + ". Press " + WindowKey() + ".");
                m_ShareOpenWindow = !m_World.IsInScene() || !SdkWorld::IsMissionScene(m_World.CurrentScene().scene);
            }
        }
    }

    int s_Percent = 0;

    if (m_ShareStage == Share_Loading) {
        s_Percent = static_cast<int>(s.shareHave * 100 / std::max<uint64_t>(1, m_ShareInfo.download));
        bool s_Failed = false;

        if (m_Session && m_Session->TakeShare(s_Failed)) {
            if (s_Failed)
                SetShare(Share_Failed, "The download can't be saved. Is the disk full?");
            else {
                SetShare(Share_Installing);
                m_ShareWork = std::make_unique<ShareWork>();
                m_ShareWork->thread = std::thread([w = m_ShareWork.get(), f = *m_ShareFolder, i = m_ShareInfo,
                    s_Runtime = fs::path(ModsFolder()).parent_path().parent_path().parent_path() / "Runtime"]() mutable {
                    std::error_code s_Ec;

                    try {
                        fs::remove_all(f.Unpacked(), s_Ec);
                        fs::create_directories(f.Unpacked(), s_Ec);
                        std::vector<std::string> s_Files;

                        if (UnpackShare(f.Download(i), i, s_Runtime, f.Unpacked(), s_Files, w->error, &w->percent, &w->cancel) && !f.Stage(i, s_Files))
                            w->error = "the mission can't be saved. Is the disk full?";
                    }
                    catch (const std::exception& e) {
                        w->error = e.what();
                    }

                    if (!w->cancel)
                        fs::remove(f.Download(i), s_Ec);

                    w->done = true;
                });
            }
        }
    }

    if (m_ShareStage == Share_Installing && m_ShareWork) {
        s_Percent = m_ShareWork->percent;

        if (m_ShareWork->done) {
            const std::string s_Error = m_ShareWork->error;
            m_ShareWork.reset();
            m_ShareAccepted.clear();

            if (!s_Error.empty())
                SetShare(Share_Failed, "It didn't work: " + s_Error);
            else {
                SetShare(Share_Ready);
                m_ShareRestartAt = m_World.IsInScene() && SdkWorld::IsMissionScene(m_World.CurrentScene().scene) || !SteamLink::Available() ? -1.0 : p_Now + 10.0;
                m_World.Notify(m_ShareInfo.name + " is ready. " + (m_ShareRestartAt > 0.0 ? "HITMAN restarts now, then you are taken back to the host." :
                    "Restart HITMAN to play it: you are taken back to the host by itself."));
            }
        }
    }

    if (m_ShareStage == Share_Ready && m_ShareRestartAt > 0.0 && p_Now >= m_ShareRestartAt) {
        if (m_LastJoin) {
            std::ofstream s_Out(fs::path(ModsFolder()) / "hm-share" / "rejoin.txt");
            s_Out << m_LastJoin->address << '\n' << m_LastJoin->name << '\n' << m_LastJoin->relay << '\n';
        }

        SetShare(Share_Restarting);
        m_ShareRestartAt = p_Now + 0.7; // the host hears it first
    }
    else if (m_ShareStage == Share_Restarting && m_ShareRestartAt > 0.0 && p_Now >= m_ShareRestartAt) {
        m_ShareRestartAt = -1.0;

        if (m_Session && m_Session->Active())
            m_Session->Leave("Restarting for the new mission", p_Now);

        if (!RestartGame())
            m_World.Notify("Start HITMAN again: you are taken back to the host by itself.");
    }

    if (m_Session && s_Offered && m_ShareStage != Share_Unknown)
        m_Session->SendShareState(m_ShareStage, s_Percent);

    std::lock_guard s_Lock(m_StatusMutex);
    m_ShareView = { m_ShareStage, m_ShareInfo, s_Percent, s.shareHave, s.shareRate, m_ShareError, m_ShareRestartAt > 0.0 ? std::max(0.0, m_ShareRestartAt - p_Now) : -1.0,
        m_SharePack ? m_SharePack->Info().name : std::string(), m_SharePeer, m_SharePeerName, m_HeldPlay != nullptr,
        s.role == SessionRole::Host && m_SharePack && (s.state == SessionState::Connected || p_Now < m_SharePeerBackBy) };
}

bool HitmanCoop::ShareCommand(const Command& p_Command, double p_Now) {
    using Kind = Command::Kind;

    switch (p_Command.kind) {
        case Kind::ShareAccept:
            if (m_ShareStage == coop::Share_Asked || m_ShareStage == coop::Share_Declined || m_ShareStage == coop::Share_Failed) {
                m_ShareAccepted = m_ShareInfo.id;
                m_ShareDeclined.clear();
                SetShare(coop::Share_Unknown); // looked at afresh, and begun
            }

            return true;

        case Kind::ShareDecline:
            if (m_ShareStage == coop::Share_Asked || m_ShareStage == coop::Share_Loading) {
                m_ShareDeclined = m_ShareInfo.id;
                m_ShareAccepted.clear();

                if (m_Session)
                    m_Session->StopShare();

                SetShare(coop::Share_Declined);
            }

            return true;

        case Kind::ShareRestart:
            if (m_ShareStage == coop::Share_Ready)
                m_ShareRestartAt = p_Now;

            return true;

        case Kind::ShareLater:
            if (m_ShareStage == coop::Share_Ready)
                m_ShareRestartAt = -1.0;

            return true;

        case Kind::ShareSkip:
            m_ShareSkip = true;
            return true;

        case Kind::ShareRemove:
            m_World.Notify(m_ShareFolder->RemoveNext() ? "The missions you were given are removed the next time HITMAN starts." :
                "That didn't work: the mod's folder can't be written to.");
            return true;

        default:
            return false;
    }
}

// The card on the Play page: the partner's side of a mission they lack, or the host's view of it.
void HitmanCoop::DrawShareCard(const std::string& p_Host) {
    ShareView v;

    {
        std::lock_guard s_Lock(m_StatusMutex);
        v = m_ShareView;
    }

    const auto s_Title = [](const std::string& p_Text) {
        Kit::PushFont(Kit::Weight::Bold, 1.15f);
        ImGui::PushTextWrapPos(0.f);
        ImGui::TextUnformatted(p_Text.c_str());
        ImGui::PopTextWrapPos();
        Kit::PopFont();
    };
    const auto s_Bar = [](int p_Percent, const std::string& p_Text) {
        Kit::Gap(4.f);
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, Kit::c_You);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, Kit::c_Night);
        ImGui::ProgressBar(static_cast<float>(p_Percent) / 100.f, ImVec2(-1.f, Kit::S(10.f)), "");
        ImGui::PopStyleColor(2);
        Kit::Caption("%s", p_Text.c_str());
    };

    if (v.offering) {
        if (v.peer.stage == coop::Share_Has || v.peer.stage == coop::Share_Unknown)
            return;

        const bool s_Without = v.peer.stage == coop::Share_Declined || v.peer.stage == coop::Share_Failed;
        Kit::BeginCard("##HitmanCoopShareHost", s_Without ? Kit::c_Warn : Kit::c_Gold);
        s_Title(v.peerName + " doesn't have " + v.packName + " yet");

        if (s_Without)
            Kit::Body("%s", v.peer.stage == coop::Share_Declined ? "They said no to the download. They can still start it on their Play page." :
                "They couldn't get it. Their Play page says why.");
        else {
            const std::string s_Line = v.peerName + " " + StageText(v.peer.stage) + (v.peer.stage == coop::Share_Loading || v.peer.stage == coop::Share_Installing ?
                ": " + std::to_string(v.peer.percent) + "%" : ".");
            s_Bar(v.peer.stage >= coop::Share_Ready ? 100 : v.peer.stage == coop::Share_Loading ? v.peer.percent : v.peer.stage == coop::Share_Installing ? 100 : 0, s_Line);
            Kit::Body("%s", v.held ? "Your mission starts as soon as they have it." : "If you start one of its missions, it waits for them.");

            if (v.held && Kit::Button("Start without them"))
                PushCommand({ Command::Kind::ShareSkip });
        }

        Kit::EndCard();
        Kit::Gap(8.f);
        return;
    }

    if (v.stage == coop::Share_Unknown || v.stage == coop::Share_Has)
        return;

    const std::string s_Host = p_Host.empty() ? "the host" : p_Host;
    Kit::BeginCard("##HitmanCoopShare", v.stage == coop::Share_Failed ? Kit::c_Red : Kit::c_Partner);

    switch (v.stage) {
        case coop::Share_Asked:
        case coop::Share_Declined:
            s_Title("Get " + v.info.name + " from " + s_Host + "?");
            Kit::Body("It's a mission your game doesn't have. %s to download straight from their PC, %s on your disk. Then HITMAN restarts once and takes you back to %s.",
                Megabytes(static_cast<double>(v.info.download)).c_str(), Megabytes(static_cast<double>(v.info.install)).c_str(), s_Host.c_str());
            Kit::Caption("Only take missions from someone you know. It adds mission files to your game, no programs. You can remove them in Settings.");
            Kit::Gap(4.f);

            if (Kit::Button(ICON_MD_FILE_DOWNLOAD " Download", Kit::Style::Primary))
                PushCommand({ Command::Kind::ShareAccept });

            if (v.stage == coop::Share_Asked) {
                ImGui::SameLine();

                if (Kit::Button("Not now", Kit::Style::Ghost))
                    PushCommand({ Command::Kind::ShareDecline });
            }

            break;

        case coop::Share_Loading: {
            s_Title("Downloading " + v.info.name);
            std::string s_Line = Megabytes(static_cast<double>(v.have)) + " of " + Megabytes(static_cast<double>(v.info.download));

            if (v.rate > 1000.0) {
                const double s_Left = static_cast<double>(v.info.download - std::min(v.info.download, v.have)) / v.rate;
                char s_Rate[64];
                snprintf(s_Rate, sizeof(s_Rate), ", %.1f MB/s, ", v.rate / 1e6);
                s_Line += s_Rate + (s_Left < 60.0 ? std::string("less than a minute left") : "about " + std::to_string(static_cast<int>(s_Left / 60.0 + 0.5)) + " min left");
            }

            s_Bar(v.percent, s_Line);

            if (Kit::Button("Stop"))
                PushCommand({ Command::Kind::ShareDecline });

            break;
        }

        case coop::Share_Installing:
            s_Title("Unpacking " + v.info.name);
            s_Bar(v.percent, "Checking every file and putting it together: " + std::to_string(v.percent) + "%");
            break;

        case coop::Share_Ready:
        case coop::Share_Restarting:
            s_Title(v.info.name + " is ready");

            Kit::Caption("You find it under Destinations while HITMAN is offline: online, the game only shows the missions from its server.");

            if (v.restartIn >= 0.0)
                Kit::Body("HITMAN restarts in %.0f s and takes you back to %s.", v.restartIn, s_Host.c_str());
            else
                Kit::Body("Restart HITMAN to play it. You are taken back to %s by itself.", s_Host.c_str());

            // Another store's game can't be started from here.
            if (v.stage == coop::Share_Ready && SteamLink::Available()) {
                if (Kit::Button("Restart now", Kit::Style::Primary))
                    PushCommand({ Command::Kind::ShareRestart });

                if (v.restartIn >= 0.0) {
                    ImGui::SameLine();

                    if (Kit::Button("Later", Kit::Style::Ghost))
                        PushCommand({ Command::Kind::ShareLater });
                }
            }

            break;

        default:
            s_Title("No " + v.info.name + " for you yet");
            Kit::Body("%s", v.error.c_str());

            if (Kit::Button("Try again"))
                PushCommand({ Command::Kind::ShareAccept });
    }

    Kit::EndCard();
    Kit::Gap(8.f);
}

// One line for the HUD; empty: nothing going on.
std::string HitmanCoop::ShareLine() {
    std::lock_guard s_Lock(m_StatusMutex);
    const auto& v = m_ShareView;

    if (v.offering) {
        if (v.peer.stage == coop::Share_Loading || v.peer.stage == coop::Share_Installing)
            return v.peerName + " " + StageText(v.peer.stage) + ": " + std::to_string(v.peer.percent) + "%";

        return v.peer.stage == coop::Share_Asked || v.peer.stage == coop::Share_Ready || v.peer.stage == coop::Share_Restarting ?
            v.peerName + " " + StageText(v.peer.stage) : std::string();
    }

    if (v.stage == coop::Share_Asked)
        return "A mission to download: " + WindowKey();

    if (v.stage == coop::Share_Loading)
        return "Downloading the mission: " + std::to_string(v.percent) + "%";

    if (v.stage == coop::Share_Installing)
        return "Unpacking the mission: " + std::to_string(v.percent) + "%";

    if (v.restartIn >= 0.0)
        return "HITMAN restarts in " + std::to_string(static_cast<int>(v.restartIn + 0.5)) + " s";

    return v.stage == coop::Share_Ready ? "The mission needs a restart: " + WindowKey() : std::string();
}

void HitmanCoop::DrawShareSettings() {
    const std::string s_Name = m_ShareFolder->Installed(); // read again only while this page is open

    if (s_Name.empty())
        return;

    Kit::Heading("Missions from a host");
    Kit::Body("%s", s_Name.c_str());

    if (m_ShareFolder->Pending())
        Kit::Caption("Changes take effect the next time HITMAN starts.");
    else if (Kit::Button("Remove", Kit::Style::Danger))
        PushCommand({ Command::Kind::ShareRemove });
}
