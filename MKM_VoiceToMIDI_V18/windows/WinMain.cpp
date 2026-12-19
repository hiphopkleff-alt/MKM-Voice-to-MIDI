#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <memory>
#include <mmsystem.h>
#include <commctrl.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cwchar>
#include <cwctype>
#include <mutex>
#include <string>
#include <vector>
#include "mkm/PitchTracker.h"

#pragma comment(lib, "winmm.lib")

namespace {
ULONG_PTR g_gdiplusToken = 0;
std::unique_ptr<Gdiplus::Image> g_logoImage;
constexpr UINT ID_INPUT_DEVICE = 2001;
constexpr UINT ID_REFRESH_INPUTS = 2002;
constexpr UINT ID_TIMER = 2003;
constexpr UINT ID_MIDI_DEVICE = 2004;
constexpr UINT ID_REFRESH_MIDI = 2005;
constexpr UINT ID_MIC_MONITOR_TIMER = 2006;
constexpr int SAMPLE_RATE = 44100;
constexpr int FRAME_SIZE = 4096;
constexpr int HOP_SIZE = 441;

HWAVEIN g_waveIn = nullptr;
WAVEHDR g_headers[4]{};
short g_buffers[4][FRAME_SIZE]{};
std::mutex g_audioMutex;
std::vector<float> g_audio;
size_t g_readPosition = 0;
std::atomic<bool> g_capturing{false};
mkm::PitchTracker g_pitchTracker(SAMPLE_RATE);
double g_audioTime = 0.0;

HWND g_inputCombo = nullptr;
HWND g_midiCombo = nullptr;
HWND g_micStatus = nullptr;
HWND g_midiStatus = nullptr;
std::atomic<float> g_inputLevel{0.0f};
UINT g_selectedInput = WAVE_MAPPER;
UINT g_selectedMidiOutput = MIDI_MAPPER;
bool g_hasSelectedMidiOutput = false;

HMIDIOUT g_midiOut = nullptr;
int g_liveNote = -1;
int g_silenceHops = 0;
ULONGLONG g_lastMidiScan = 0;

void setStatus(HWND control, const wchar_t* value) {
    if (control) SetWindowTextW(control, value);
}

void sendMidi(BYTE status, BYTE note, BYTE velocity) {
    if (!g_midiOut) return;
    const DWORD message = DWORD(status) | (DWORD(note) << 8) | (DWORD(velocity) << 16);
    midiOutShortMsg(g_midiOut, message);
}

void releaseLiveNote() {
    if (g_liveNote >= 0) sendMidi(0x80, static_cast<BYTE>(g_liveNote), 0);
    g_liveNote = -1;
    g_silenceHops = 0;
}

void closeMidiBridge() {
    releaseLiveNote();
    if (g_midiOut) {
        midiOutReset(g_midiOut);
        midiOutClose(g_midiOut);
        g_midiOut = nullptr;
    }
}

bool openSelectedMidiOutput() {
    closeMidiBridge();
    if (!g_hasSelectedMidiOutput) {
        setStatus(g_midiStatus, L"MIDI output: select a device or create a virtual MIDI port");
        return false;
    }
    HMIDIOUT output = nullptr;
    if (midiOutOpen(&output, g_selectedMidiOutput, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
        setStatus(g_midiStatus, L"MIDI output: could not open selected device");
        return false;
    }
    g_midiOut = output;
    MIDIOUTCAPSW caps{};
    if (midiOutGetDevCapsW(g_selectedMidiOutput, &caps, sizeof(caps)) == MMSYSERR_NOERROR) {
        std::wstring status = L"MIDI output: CONNECTED — ";
        status += caps.szPname;
        setStatus(g_midiStatus, status.c_str());
    } else {
        setStatus(g_midiStatus, L"MIDI output: CONNECTED");
    }
    return true;
}

bool isVirtualMidiDeviceName(const wchar_t* name) {
    if (!name) return false;
    std::wstring value(name);
    std::transform(value.begin(), value.end(), value.begin(),
        [](wchar_t ch) { return static_cast<wchar_t>(towlower(ch)); });
    return value.find(L"mkm voice-to-midi") != std::wstring::npos ||
           value.find(L"loopmidi") != std::wstring::npos ||
           value.find(L"springbeats") != std::wstring::npos ||
           value.find(L"sbvmidi") != std::wstring::npos ||
           value.find(L"loopbe") != std::wstring::npos;
}

void populateMidiDevices() {
    if (!g_midiCombo) return;
    SendMessageW(g_midiCombo, CB_RESETCONTENT, 0, 0);
    const UINT count = midiOutGetNumDevs();
    int preferredMkm = -1;
    int preferredVirtual = -1;
    for (UINT id = 0; id < count; ++id) {
        MIDIOUTCAPSW caps{};
        if (midiOutGetDevCapsW(id, &caps, sizeof(caps)) != MMSYSERR_NOERROR) continue;
        LRESULT item = SendMessageW(g_midiCombo, CB_ADDSTRING, 0,
                                    reinterpret_cast<LPARAM>(caps.szPname));
        if (item < 0) continue;
        SendMessageW(g_midiCombo, CB_SETITEMDATA, static_cast<WPARAM>(item), id);
        if (wcsstr(caps.szPname, L"MKM Voice-to-MIDI"))
            preferredMkm = static_cast<int>(item);
        else if (preferredVirtual < 0 && isVirtualMidiDeviceName(caps.szPname))
            preferredVirtual = static_cast<int>(item);
    }

    // Never silently route voice notes to a physical synth or sound-card MIDI port.
    const int preferred = preferredMkm >= 0 ? preferredMkm : preferredVirtual;
    if (preferred >= 0) {
        SendMessageW(g_midiCombo, CB_SETCURSEL, preferred, 0);
        g_selectedMidiOutput = static_cast<UINT>(SendMessageW(
            g_midiCombo, CB_GETITEMDATA, static_cast<WPARAM>(preferred), 0));
        g_hasSelectedMidiOutput = true;
        openSelectedMidiOutput();
    } else {
        SendMessageW(g_midiCombo, CB_SETCURSEL, static_cast<WPARAM>(-1), 0);
        g_hasSelectedMidiOutput = false;
        closeMidiBridge();
        setStatus(g_midiStatus,
            L"MIDI output: no virtual cable found — install loopMIDI or Springbeats SBVMIDI");
    }
}

void refreshMidiDevices() {
    closeMidiBridge();
    populateMidiDevices();
}

void sendPitch(const mkm::PitchFrame& pitch) {
    if (!g_capturing.load(std::memory_order_acquire) || !g_midiOut) return;
    const bool voiced = pitch.midiNote >= 0 && pitch.confidence >= 0.68f;
    if (!voiced) {
        if (g_liveNote >= 0 && ++g_silenceHops >= 8) releaseLiveNote();
        return;
    }
    g_silenceHops = 0;
    if (pitch.midiNote == g_liveNote) return;
    releaseLiveNote();
    g_liveNote = std::clamp(pitch.midiNote, 0, 127);
    const int velocity = std::clamp(70 + static_cast<int>(pitch.rms * 180.0f), 70, 120);
    sendMidi(0x90, static_cast<BYTE>(g_liveNote), static_cast<BYTE>(velocity));
}

void CALLBACK waveInputCallback(HWAVEIN input, UINT message, DWORD_PTR, DWORD_PTR parameter, DWORD_PTR) {
    if (message != WIM_DATA) return;
    auto* header = reinterpret_cast<WAVEHDR*>(parameter);
    {
        std::lock_guard<std::mutex> lock(g_audioMutex);
        const auto* samples = reinterpret_cast<const short*>(header->lpData);
        const DWORD count = header->dwBytesRecorded / sizeof(short);
        float peak = 0.0f;
        for (DWORD i = 0; i < count; ++i) {
            const float sample = samples[i] / 32768.0f;
            g_audio.push_back(sample);
            peak = (std::max)(peak, std::abs(sample));
        }
        g_inputLevel.store(peak, std::memory_order_relaxed);
        if (g_audio.size() > SAMPLE_RATE * 8) {
            g_audio.erase(g_audio.begin(), g_audio.begin() + SAMPLE_RATE * 4);
            g_readPosition = g_readPosition > SAMPLE_RATE * 4 ? g_readPosition - SAMPLE_RATE * 4 : 0;
        }
    }
    header->dwBytesRecorded = 0;
    if (g_capturing.load(std::memory_order_acquire))
        waveInAddBuffer(input, header, sizeof(WAVEHDR));
}

void stopMicrophone() {
    releaseLiveNote();
    g_capturing.store(false, std::memory_order_release);
    if (!g_waveIn) return;
    HWAVEIN input = g_waveIn;
    waveInStop(input);
    waveInReset(input);
    for (int i = 0; i < 4; ++i) {
        if (g_headers[i].dwFlags & WHDR_PREPARED)
            waveInUnprepareHeader(input, &g_headers[i], sizeof(WAVEHDR));
    }
    waveInClose(input);
    g_waveIn = nullptr;
}

bool startMicrophone() {
    stopMicrophone();
    {
        std::lock_guard<std::mutex> lock(g_audioMutex);
        g_audio.clear();
        g_readPosition = 0;
    }
    g_audioTime = 0.0;

    WAVEFORMATEX format{};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = 1;
    format.nSamplesPerSec = SAMPLE_RATE;
    format.wBitsPerSample = 16;
    format.nBlockAlign = 2;
    format.nAvgBytesPerSec = SAMPLE_RATE * 2;

    if (waveInOpen(&g_waveIn, g_selectedInput, &format,
                   reinterpret_cast<DWORD_PTR>(waveInputCallback), 0,
                   CALLBACK_FUNCTION) != MMSYSERR_NOERROR) {
        setStatus(g_micStatus, L"Microphone: COULD NOT OPEN — check Windows microphone permission");
        g_waveIn = nullptr;
        return false;
    }

    for (int i = 0; i < 4; ++i) {
        g_headers[i] = {};
        g_headers[i].lpData = reinterpret_cast<LPSTR>(g_buffers[i]);
        g_headers[i].dwBufferLength = sizeof(g_buffers[i]);
        if (waveInPrepareHeader(g_waveIn, &g_headers[i], sizeof(WAVEHDR)) != MMSYSERR_NOERROR ||
            waveInAddBuffer(g_waveIn, &g_headers[i], sizeof(WAVEHDR)) != MMSYSERR_NOERROR) {
            setStatus(g_micStatus, L"Microphone: ERROR PREPARING INPUT");
            stopMicrophone();
            return false;
        }
    }

    g_capturing.store(true, std::memory_order_release);
    if (waveInStart(g_waveIn) != MMSYSERR_NOERROR) {
        setStatus(g_micStatus, L"Microphone: FAILED TO START");
        stopMicrophone();
        return false;
    }
    setStatus(g_micStatus, L"Microphone: LISTENING — sing or hum");
    return true;
}

void processAudioHop() {
    std::vector<float> frame;
    {
        std::lock_guard<std::mutex> lock(g_audioMutex);
        if (g_audio.size() - g_readPosition < FRAME_SIZE) return;
        frame.assign(g_audio.begin() + g_readPosition,
                     g_audio.begin() + g_readPosition + FRAME_SIZE);
        g_readPosition += HOP_SIZE;
    }
    const auto pitch = g_pitchTracker.analyze(frame.data(), static_cast<int>(frame.size()), g_audioTime);
    sendPitch(pitch);
    g_audioTime += static_cast<double>(HOP_SIZE) / SAMPLE_RATE;
}

void populateInputDevices(HWND window) {
    if (!g_inputCombo) return;
    SendMessageW(g_inputCombo, CB_RESETCONTENT, 0, 0);

    LRESULT item = SendMessageW(g_inputCombo, CB_ADDSTRING, 0,
                                reinterpret_cast<LPARAM>(L"Windows default microphone"));
    SendMessageW(g_inputCombo, CB_SETITEMDATA, static_cast<WPARAM>(item), WAVE_MAPPER);
    int defaultIndex = static_cast<int>(item);

    const UINT count = waveInGetNumDevs();
    for (UINT id = 0; id < count; ++id) {
        WAVEINCAPSW caps{};
        if (waveInGetDevCapsW(id, &caps, sizeof(caps)) != MMSYSERR_NOERROR) continue;
        item = SendMessageW(g_inputCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(caps.szPname));
        if (item >= 0) SendMessageW(g_inputCombo, CB_SETITEMDATA, static_cast<WPARAM>(item), id);
    }

    SendMessageW(g_inputCombo, CB_SETCURSEL, defaultIndex, 0);
    g_selectedInput = WAVE_MAPPER;
    if (window) InvalidateRect(window, nullptr, TRUE);
}

void refreshInputs(HWND window) {
    stopMicrophone();
    populateInputDevices(window);
    startMicrophone();
}

void paintWindow(HWND window) {
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(window, &ps);
    RECT client{};
    GetClientRect(window, &client);
    HBRUSH background = CreateSolidBrush(RGB(19, 31, 48));
    FillRect(dc, &client, background);
    DeleteObject(background);

    // Draw the existing MKM logo as a subtle full-window watermark.
    if (g_logoImage && g_logoImage->GetLastStatus() == Gdiplus::Ok) {
        Gdiplus::Graphics graphics(dc);
        graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        Gdiplus::ImageAttributes attributes;
        Gdiplus::ColorMatrix matrix = {{
            {1.0f, 0.0f, 0.0f, 0.0f, 0.0f},
            {0.0f, 1.0f, 0.0f, 0.0f, 0.0f},
            {0.0f, 0.0f, 1.0f, 0.0f, 0.0f},
            {0.0f, 0.0f, 0.0f, 0.30f, 0.0f},
            {0.0f, 0.0f, 0.0f, 0.0f, 1.0f}
        }};
        attributes.SetColorMatrix(&matrix, Gdiplus::ColorMatrixFlagsDefault,
                                  Gdiplus::ColorAdjustTypeBitmap);
        graphics.DrawImage(g_logoImage.get(),
            Gdiplus::Rect(0, 0, client.right - client.left, client.bottom - client.top),
            0, 0, g_logoImage->GetWidth(), g_logoImage->GetHeight(),
            Gdiplus::UnitPixel, &attributes);
    }
    SetBkMode(dc, TRANSPARENT);

    HFONT titleFont = CreateFontW(26, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                  DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                  CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HFONT normalFont = CreateFontW(16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                   DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                   CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    auto old = SelectObject(dc, titleFont);
    SetTextColor(dc, RGB(75, 218, 232));
    TextOutW(dc, 34, 28, L"MKM VOICE-TO-MIDI", 17);
    SelectObject(dc, normalFont);
    SetTextColor(dc, RGB(210, 222, 240));
    TextOutW(dc, 35, 70, L"MIC INPUT", 9);
    SetTextColor(dc, RGB(176, 196, 218));
    TextOutW(dc, 35, 355, L"Enable this MIDI input in FL Studio and select an instrument track.", 65);

    // Live scope is fed by samples captured by this app, independent of the DAW.
    RECT scope{36, 207, 590, 287};
    HBRUSH scopeBrush = CreateSolidBrush(RGB(12, 24, 39));
    FillRect(dc, &scope, scopeBrush);
    DeleteObject(scopeBrush);
    HPEN gridPen = CreatePen(PS_SOLID, 1, RGB(42, 65, 85));
    HPEN wavePen = CreatePen(PS_SOLID, 2, RGB(65, 224, 190));
    auto previousPen = SelectObject(dc, gridPen);
    const int mid = (scope.top + scope.bottom) / 2;
    MoveToEx(dc, scope.left, mid, nullptr);
    LineTo(dc, scope.right, mid);
    SelectObject(dc, wavePen);
    std::vector<float> samples;
    {
        std::lock_guard<std::mutex> lock(g_audioMutex);
        const size_t count = (std::min)(g_audio.size(), static_cast<size_t>(scope.right - scope.left));
        if (count) samples.assign(g_audio.end() - count, g_audio.end());
    }
    const int amplitude = (scope.bottom - scope.top) / 2 - 7;
    if (samples.size() > 1) {
        int x = scope.left + 2;
        const size_t stride = (std::max)(static_cast<size_t>(1), samples.size() / static_cast<size_t>(scope.right - scope.left));
        for (size_t i = 0; i < samples.size() && x < scope.right - 1; i += stride, ++x) {
            const int y = mid - static_cast<int>(samples[i] * amplitude * 3.0f);
            if (i == 0) MoveToEx(dc, x, y, nullptr); else LineTo(dc, x, y);
        }
    }
    SelectObject(dc, previousPen);
    DeleteObject(gridPen);
    DeleteObject(wavePen);
    wchar_t levelText[80]{};
    const float level = g_inputLevel.load(std::memory_order_relaxed);
    swprintf_s(levelText, L"MIC SIGNAL  %s  %.0f%%", level > 0.006f ? L"ACTIVE" : L"WAITING", (std::min)(100.0f, level * 100.0f));
    SetTextColor(dc, level > 0.006f ? RGB(85, 235, 190) : RGB(190, 194, 205));
    TextOutW(dc, 36, 291, levelText, static_cast<int>(wcslen(levelText)));
    SelectObject(dc, old);
    DeleteObject(titleFont);
    DeleteObject(normalFont);
    EndPaint(window, &ps);
}

LRESULT CALLBACK windowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_CREATE:
        CreateWindowW(L"STATIC", L"Mic Input", WS_CHILD | WS_VISIBLE,
                      36, 112, 260, 22, window, nullptr, nullptr, nullptr);
        g_inputCombo = CreateWindowW(WC_COMBOBOXW, L"",
            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
            36, 138, 430, 260, window, reinterpret_cast<HMENU>(ID_INPUT_DEVICE), nullptr, nullptr);
        CreateWindowW(L"BUTTON", L"Refresh", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                      478, 138, 112, 28, window, reinterpret_cast<HMENU>(ID_REFRESH_INPUTS), nullptr, nullptr);
        g_micStatus = CreateWindowW(L"STATIC", L"Microphone: starting...",
            WS_CHILD | WS_VISIBLE, 36, 178, 560, 24, window, nullptr, nullptr, nullptr);
        CreateWindowW(L"STATIC", L"MIDI BRIDGE", WS_CHILD | WS_VISIBLE,
                      36, 326, 260, 22, window, nullptr, nullptr, nullptr);
        g_midiCombo = CreateWindowW(WC_COMBOBOXW, L"",
            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
            36, 352, 430, 260, window, reinterpret_cast<HMENU>(ID_MIDI_DEVICE), nullptr, nullptr);
        CreateWindowW(L"BUTTON", L"Refresh", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                      478, 352, 112, 28, window, reinterpret_cast<HMENU>(ID_REFRESH_MIDI), nullptr, nullptr);
        g_midiStatus = CreateWindowW(L"STATIC", L"MIDI output: checking...",
            WS_CHILD | WS_VISIBLE, 36, 395, 560, 24, window, nullptr, nullptr, nullptr);
        populateInputDevices(window);
        populateMidiDevices();
        startMicrophone();
        SetTimer(window, ID_TIMER, 40, nullptr);
        SetTimer(window, ID_MIC_MONITOR_TIMER, 50, nullptr);
        return 0;

    case WM_COMMAND:
        if (LOWORD(wParam) == ID_INPUT_DEVICE && HIWORD(wParam) == CBN_SELCHANGE) {
            const LRESULT selected = SendMessageW(g_inputCombo, CB_GETCURSEL, 0, 0);
            if (selected >= 0) {
                g_selectedInput = static_cast<UINT>(SendMessageW(
                    g_inputCombo, CB_GETITEMDATA, static_cast<WPARAM>(selected), 0));
                startMicrophone();
            }
            return 0;
        }
        if (LOWORD(wParam) == ID_REFRESH_INPUTS) {
            refreshInputs(window);
            return 0;
        }
        if (LOWORD(wParam) == ID_MIDI_DEVICE && HIWORD(wParam) == CBN_SELCHANGE) {
            const LRESULT selected = SendMessageW(g_midiCombo, CB_GETCURSEL, 0, 0);
            if (selected >= 0) {
                g_selectedMidiOutput = static_cast<UINT>(SendMessageW(
                    g_midiCombo, CB_GETITEMDATA, static_cast<WPARAM>(selected), 0));
                g_hasSelectedMidiOutput = true;
                openSelectedMidiOutput();
            }
            return 0;
        }
        if (LOWORD(wParam) == ID_REFRESH_MIDI) {
            refreshMidiDevices();
            return 0;
        }
        break;

    case WM_TIMER:
        for (int i = 0; i < 5; ++i) processAudioHop();
        InvalidateRect(window, nullptr, FALSE);
        if (!g_midiOut && g_hasSelectedMidiOutput && GetTickCount64() - g_lastMidiScan > 2000) {
            g_lastMidiScan = GetTickCount64();
            openSelectedMidiOutput();
        }
        return 0;

    case WM_PAINT:
        paintWindow(window);
        return 0;

    case WM_DESTROY:
        KillTimer(window, ID_TIMER);
        KillTimer(window, ID_MIC_MONITOR_TIMER);
        stopMicrophone();
        closeMidiBridge();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int show) {
    Gdiplus::GdiplusStartupInput gdiplusInput;
    if (Gdiplus::GdiplusStartup(&g_gdiplusToken, &gdiplusInput, nullptr) == Gdiplus::Ok) {
        wchar_t modulePath[MAX_PATH]{};
        GetModuleFileNameW(nullptr, modulePath, MAX_PATH);
        std::wstring logoPath(modulePath);
        const size_t slash = logoPath.find_last_of(L"\\/");
        if (slash != std::wstring::npos) logoPath.resize(slash + 1);
        logoPath += L"logo.jpg";
        g_logoImage = std::make_unique<Gdiplus::Image>(logoPath.c_str());
        if (g_logoImage->GetLastStatus() != Gdiplus::Ok) g_logoImage.reset();
    }
    INITCOMMONCONTROLSEX controls{sizeof(INITCOMMONCONTROLSEX), ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&controls);

    WNDCLASSW windowClass{};
    windowClass.lpfnWndProc = windowProcedure;
    windowClass.hInstance = instance;
    windowClass.lpszClassName = L"MKMVoiceToMidiInputBridge";
    windowClass.hCursor = LoadCursor(nullptr, IDC_ARROW);
    windowClass.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(101));
    windowClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    if (!RegisterClassW(&windowClass)) return 1;

    HWND window = CreateWindowW(windowClass.lpszClassName,
        L"MKM Voice-to-MIDI — Input Bridge",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, 640, 490,
        nullptr, nullptr, instance, nullptr);
    if (!window) return 1;

    ShowWindow(window, show);
    UpdateWindow(window);

    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    g_logoImage.reset();
    if (g_gdiplusToken) Gdiplus::GdiplusShutdown(g_gdiplusToken);
    return static_cast<int>(message.wParam);
}
