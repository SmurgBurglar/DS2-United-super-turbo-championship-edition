// Dead Space 2 United by Richard Hafer.
// 0.1.3.374: Master Volume on the game's Audio page. The game has no master
// level of its own (its rows are Music, Voice and SFX, each 0-100), so this
// sets the level of the game's own audio session: the per-app volume Windows
// shows in its mixer. Every render device gets it, since the game plays on
// whichever one is the default. COM runs on a short worker thread, never on
// the game thread. Log: "native settings: master volume N% (why): ...".
#pragma comment(lib, "ole32.lib")

std::mutex volumeLock;
std::atomic<int> volumeWanted{-1};
std::atomic<bool> volumeWorker{false};

int SetSessionVolumes(float level, int& devices) {
    devices = 0;
    IMMDeviceEnumerator* enumerator = nullptr;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator))) || !enumerator)
        return 0;
    int set = 0;
    IMMDeviceCollection* list = nullptr;
    if (SUCCEEDED(enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &list)) && list) {
        UINT count = 0;
        list->GetCount(&count);
        for (UINT i = 0; i < count && i < 32; ++i) {
            IMMDevice* device = nullptr;
            if (FAILED(list->Item(i, &device)) || !device) continue;
            ++devices;
            IAudioSessionManager* manager = nullptr;
            if (SUCCEEDED(device->Activate(__uuidof(IAudioSessionManager), CLSCTX_ALL, nullptr,
                                           reinterpret_cast<void**>(&manager))) && manager) {
                ISimpleAudioVolume* volume = nullptr;
                // GUID_NULL, not cross-process: this process's default session,
                // the one the game's streams join.
                if (SUCCEEDED(manager->GetSimpleAudioVolume(nullptr, FALSE, &volume)) && volume) {
                    if (SUCCEEDED(volume->SetMasterVolume(level, nullptr))) ++set;
                    volume->Release();
                }
                manager->Release();
            }
            device->Release();
        }
        list->Release();
    }
    enumerator->Release();
    return set;
}

DWORD WINAPI VolumeThread(void*) {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    for (;;) {
        const int percent = volumeWanted.exchange(-1);
        if (percent < 0) break;
        int devices = 0;
        const int set = SetSessionVolumes(percent / 100.0f, devices);
        if (settingsLog) {
            std::lock_guard<std::mutex> guard(volumeLock);
            std::fprintf(settingsLog, "native settings: master volume %d%%: set on %d of %d render device(s)%s\n",
                         percent, set, devices, set ? "" : " (no session volume could be set)");
            std::fflush(settingsLog);
        }
    }
    volumeWorker.store(false);
    // a change that landed between the last exchange and the flag going down
    if (volumeWanted.load() >= 0 && !volumeWorker.exchange(true)) {
        if (HANDLE thread = CreateThread(nullptr, 0, VolumeThread, nullptr, 0, nullptr)) CloseHandle(thread);
        else volumeWorker.store(false);
    }
    if (SUCCEEDED(com)) CoUninitialize();
    return 0;
}

void ApplyMasterVolume(int percent, const char* why) {
    percent = std::clamp(percent, 0, 100);
    if (settingsLog) {
        std::lock_guard<std::mutex> guard(volumeLock);
        std::fprintf(settingsLog, "native settings: master volume %d%% (%s)\n", percent, why);
        std::fflush(settingsLog);
    }
    volumeWanted.store(percent);
    if (volumeWorker.exchange(true)) return;   // the running worker picks it up
    if (HANDLE thread = CreateThread(nullptr, 0, VolumeThread, nullptr, 0, nullptr)) CloseHandle(thread);
    else volumeWorker.store(false);
}
