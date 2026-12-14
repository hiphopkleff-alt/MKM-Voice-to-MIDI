#define NOMINMAX

#include <windows.h>
#include <mmsystem.h>
#include <cstdint>
#include <commdlg.h>
#include <commctrl.h>
#include <windowsx.h>

#include "mkm/PitchTracker.h"
#include "mkm/NoteAssembler.h"
#include "mkm/MidiWriter.h"
#include "mkm/MidiReader.h"

#include <vector>
#include <mutex>
#include <atomic>
#include <string>
#include <algorithm>
#include <cmath>
#include <cwchar>
#include <cstdlib>

#pragma comment(lib, "winmm.lib")

namespace
{
    constexpr UINT ID_START = 1001;
    constexpr UINT ID_STOP = 1002;
    constexpr UINT ID_EXPORT = 1003;
    constexpr UINT ID_TIMER = 10;
    constexpr UINT ID_BPM = 1004;
    constexpr UINT ID_ZOOM_IN = 1005;
    constexpr UINT ID_ZOOM_OUT = 1006;
    constexpr UINT ID_HOME = 1007;
    constexpr UINT ID_PLAY = 1008;
    constexpr UINT ID_PAUSE = 1009;
    constexpr UINT ID_PLAY_STOP = 1010;
    constexpr UINT ID_REWIND = 1011;
    constexpr UINT ID_SPEED = 1012;
    constexpr UINT ID_SEEK = 1013;
    constexpr UINT ID_IMPORT = 1014;

    constexpr int SR = 44100;
    constexpr int FRAME = 2048;

    HWAVEIN g_in = nullptr;
    WAVEHDR g_hdr[4]{};
    short g_buf[4][4096]{};

    std::mutex g_mutex;
    std::vector<float> g_audio;
    size_t g_read = 0;

    mkm::PitchTracker g_tracker(SR);
    mkm::NoteAssembler g_assembler;

    double g_time = 0;
    std::atomic<bool> g_running{false};
    int g_bpm = 120;
    int g_pixelsPerSecond = 100;
    int g_scrollPixels = 0;
    HWND g_bpmEdit = nullptr;
    HWND g_seekBar = nullptr;
    HWND g_speedCombo = nullptr;
    double g_playbackSpeed = 1.0;

    HMIDIOUT g_midiOut = nullptr;
    bool g_playing = false;
    bool g_paused = false;
    double g_playElapsed = 0.0;
    ULONGLONG g_playStartedAt = 0;
    std::vector<bool> g_noteActive;
    std::vector<mkm::MidiNote> g_notes;
    int g_selectedNote = -1;
    bool g_draggingNote = false;
    POINT g_dragOrigin{};
    mkm::MidiNote g_dragOriginal{};

    void midiMessage(unsigned char status, unsigned char data1, unsigned char data2)
    {
        if (g_midiOut)
            midiOutShortMsg(g_midiOut, status | (DWORD(data1) << 8) | (DWORD(data2) << 16));
    }

    void silenceMidi()
    {
        if (!g_midiOut) return;
        for (int note = 0; note < 128; ++note)
            midiMessage(0x80, static_cast<unsigned char>(note), 0);
        midiOutReset(g_midiOut);
        std::fill(g_noteActive.begin(), g_noteActive.end(), false);
    }

    void closeMidi()
    {
        if (g_midiOut) {
            silenceMidi();
            midiOutClose(g_midiOut);
            g_midiOut = nullptr;
        }
    }

    void beginPlayback()
    {
        if (g_playing) return;
        if (g_notes.empty()) {
            MessageBoxW(nullptr, L"There are no notes to play yet. Record or import a transcription first.", L"MKM Playback", MB_ICONINFORMATION);
            return;
        }
        if (!g_midiOut && midiOutOpen(&g_midiOut, MIDI_MAPPER, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
            MessageBoxW(nullptr, L"No MIDI output device is available. Check your Windows MIDI output settings.", L"MKM Playback", MB_ICONERROR);
            g_midiOut = nullptr;
            return;
        }
        silenceMidi();
        g_noteActive.assign(g_notes.size(), false);
        g_playElapsed = 0.0;
        g_playing = true;
        g_paused = false;
        g_playStartedAt = GetTickCount64();
    }

    void pausePlayback()
    {
        if (!g_playing || g_paused) return;
        g_playElapsed += (GetTickCount64() - g_playStartedAt) / 1000.0 * g_playbackSpeed;
        g_paused = true;
        silenceMidi();
    }

    void stopPlayback()
    {
        silenceMidi();
        g_playing = false;
        g_paused = false;
        g_playElapsed = 0.0;
        g_playStartedAt = 0;
    }

    void updatePlayback()
    {
        if (!g_playing || g_paused || !g_midiOut) return;
        const double elapsed = g_playElapsed + (GetTickCount64() - g_playStartedAt) / 1000.0 * g_playbackSpeed;
        const auto& notes = g_notes;
        double endTime = 0.0;
        for (size_t i = 0; i < notes.size(); ++i) {
            const auto& note = notes[i];
            const bool active = elapsed >= note.start && elapsed < note.start + note.duration;
            if (active && !g_noteActive[i]) {
                midiMessage(0x90, static_cast<unsigned char>(std::clamp(note.pitch, 0, 127)), static_cast<unsigned char>(std::clamp(note.velocity, 1, 127)));
                g_noteActive[i] = true;
            } else if (!active && g_noteActive[i]) {
                midiMessage(0x80, static_cast<unsigned char>(std::clamp(note.pitch, 0, 127)), 0);
                g_noteActive[i] = false;
            }
            endTime = std::max(endTime, note.start + note.duration);
        }
        if (elapsed >= endTime && endTime > 0.0) stopPlayback();
    }

    void CALLBACK waveCallback(
        HWAVEIN h,
        UINT msg,
        DWORD_PTR,
        DWORD_PTR p1,
        DWORD_PTR
    )
    {
        if (msg != WIM_DATA)
            return;

        auto* hdr = reinterpret_cast<WAVEHDR*>(p1);

        {
            std::lock_guard<std::mutex> lock(g_mutex);

            short* samples =
                reinterpret_cast<short*>(hdr->lpData);

            for (DWORD i = 0;
                 i < hdr->dwBytesRecorded / 2;
                 ++i)
            {
                g_audio.push_back(
                    samples[i] / 32768.0f
                );
            }

            if (g_audio.size() > SR * 8)
            {
                g_audio.erase(
                    g_audio.begin(),
                    g_audio.begin() + SR * 4
                );

                g_read =
                    g_read > SR * 4
                    ? g_read - SR * 4
                    : 0;
            }
        }

        // Do not re-queue buffers once Stop has been requested. Re-queueing
        // during waveInReset can keep the capture device alive indefinitely.
        hdr->dwBytesRecorded = 0;
        if (g_running.load(std::memory_order_acquire))
        {
            waveInAddBuffer(h, hdr, sizeof(WAVEHDR));
        }
    }

    void process();

    void stop()
    {
        // Flip this before stopping/resetting the device so callbacks cannot
        // re-queue buffers while Windows is trying to drain the capture queue.
        const bool wasRunning = g_running.exchange(false, std::memory_order_acq_rel);
        if (g_in)
        {
            HWAVEIN input = g_in;
            waveInStop(input);
            waveInReset(input);

            // Reset returns all queued headers. They must be unprepared before
            // the input handle is closed.
            for (int i = 0; i < 4; ++i)
            {
                if (g_hdr[i].dwFlags & WHDR_PREPARED)
                    waveInUnprepareHeader(input, &g_hdr[i], sizeof(WAVEHDR));
            }

            waveInClose(input);
            g_in = nullptr;
        }

        if (wasRunning)
        {
            // Process any complete frames that arrived just before Stop.
            for (;;)
            {
                size_t available = 0;
                {
                    std::lock_guard<std::mutex> lock(g_mutex);
                    available = g_audio.size() - g_read;
                }
                if (available < FRAME) break;
                process();
            }

            // Analyse the final partial frame too, padding only the analysis
            // buffer; the note timeline advances by the real sample count.
            std::vector<float> tail;
            {
                std::lock_guard<std::mutex> lock(g_mutex);
                if (g_read < g_audio.size())
                    tail.assign(g_audio.begin() + g_read, g_audio.end());
                g_read = g_audio.size();
            }
            if (!tail.empty())
            {
                const double realDuration = static_cast<double>(tail.size()) / SR;
                tail.resize(FRAME, 0.0f);
                auto pitch = g_tracker.analyze(tail.data(), FRAME, g_time);
                g_assembler.push(pitch);
                g_time += realDuration;
            }

            g_assembler.finish();
            g_notes = g_assembler.notes();
        }
    }

    void start()
    {
        stop();

        g_assembler.clear();
        g_notes.clear();
        g_selectedNote = -1;
        g_time = 0;

        {
            std::lock_guard<std::mutex> lock(g_mutex);

            g_audio.clear();
            g_read = 0;
        }

        WAVEFORMATEX format{};

        format.wFormatTag = WAVE_FORMAT_PCM;
        format.nChannels = 1;
        format.nSamplesPerSec = SR;
        format.wBitsPerSample = 16;
        format.nBlockAlign = 2;
        format.nAvgBytesPerSec = SR * 2;
        format.cbSize = 0;

        if (waveInOpen(
            &g_in,
            WAVE_MAPPER,
            &format,
            reinterpret_cast<DWORD_PTR>(waveCallback),
            0,
            CALLBACK_FUNCTION
        ) != MMSYSERR_NOERROR)
        {
            MessageBoxW(
                nullptr,
                L"Could not open the microphone. Check your Windows microphone settings.",
                L"MKM Voice-to-MIDI",
                MB_ICONERROR
            );

            return;
        }

        for (int i = 0; i < 4; ++i)
        {
            g_hdr[i] = {};

            g_hdr[i].lpData =
                reinterpret_cast<LPSTR>(g_buf[i]);

            g_hdr[i].dwBufferLength =
                sizeof(g_buf[i]);

            waveInPrepareHeader(
                g_in,
                &g_hdr[i],
                sizeof(WAVEHDR)
            );

            waveInAddBuffer(
                g_in,
                &g_hdr[i],
                sizeof(WAVEHDR)
            );
        }

        // Mark capture active before starting the device: the first
        // callback may arrive immediately and must re-queue its buffer.
        g_running.store(true, std::memory_order_release);
        if (waveInStart(g_in) != MMSYSERR_NOERROR)
        {
            g_running.store(false, std::memory_order_release);
            stop();
            MessageBoxW(nullptr, L"Could not start microphone capture. Check that the microphone is available.", L"MKM Voice-to-MIDI", MB_ICONERROR);
            return;
        }
    }

    void process()
    {
        std::vector<float> frame;

        {
            std::lock_guard<std::mutex> lock(g_mutex);

            if (g_audio.size() - g_read < FRAME)
                return;

            frame.assign(
                g_audio.begin() + g_read,
                g_audio.begin() + g_read + FRAME
            );

            g_read += FRAME;
        }

        auto pitch = g_tracker.analyze(
            frame.data(),
            static_cast<int>(frame.size()),
            g_time
        );

        g_assembler.push(pitch);
        g_notes = g_assembler.notes();

        g_time += double(FRAME) / SR;
    }

    void draw(HWND window)
    {
        PAINTSTRUCT ps;

        HDC dc = BeginPaint(window, &ps);

        RECT rect;

        GetClientRect(window, &rect);

        HBRUSH background =
            CreateSolidBrush(RGB(14, 19, 34));

        FillRect(dc, &rect, background);

        DeleteObject(background);

        SetBkMode(dc, TRANSPARENT);

        SetTextColor(
            dc,
            RGB(240, 244, 255)
        );

        TextOutW(
            dc,
            24,
            18,
            L"MKM VOICE-TO-MIDI STUDIO",
            24
        );

        TextOutW(
            dc,
            24,
            48,
            L"Select START, then hum or sing. Notes appear as your voice is detected.",
            69
        );

        int left = 90;
        int top = 145;
        int row = 18;

        for (int k = 0; k < 25; ++k)
        {
            int y = top + k * row;

            HPEN pen = CreatePen(
                PS_SOLID,
                1,
                RGB(
                    k % 2 ? 39 : 52,
                    k % 2 ? 48 : 63,
                    75
                )
            );

            auto old =
                (HPEN)SelectObject(dc, pen);

            MoveToEx(dc, left, y, nullptr);

            LineTo(dc, rect.right - 20, y);

            SelectObject(dc, old);

            DeleteObject(pen);

            int pitch = 84 - k;

            wchar_t label[12];

            swprintf(
                label,
                12,
                L"%d",
                pitch
            );

            TextOutW(
                dc,
                42,
                y + 2,
                label,
                lstrlenW(label)
            );
        }

        const auto& notes = g_notes;

        for (const auto& note : notes)
        {
            int x = left +
                static_cast<int>(note.start * g_pixelsPerSecond) - g_scrollPixels;

            int y = top +
                (84 - note.pitch) * row + 2;

            RECT noteRect{
                x,
                y,
                x + std::max(
                    8,
                    static_cast<int>(note.duration * g_pixelsPerSecond)
                ),
                y + row - 4
            };

            HBRUSH noteBrush =
                CreateSolidBrush((&note - g_notes.data()) == g_selectedNote ? RGB(255, 185, 65) : RGB(35, 190, 220));

            FillRect(dc, &noteRect, noteBrush);

            DeleteObject(noteBrush);
        }

        const double playPosition = g_playElapsed + (g_playing && !g_paused ? (GetTickCount64() - g_playStartedAt) / 1000.0 * g_playbackSpeed : 0.0);
        if (g_playing || g_paused) {
            const int playX = left + static_cast<int>(playPosition * g_pixelsPerSecond) - g_scrollPixels;
            HPEN playPen = CreatePen(PS_SOLID, 2, RGB(255, 90, 105));
            auto oldPen = (HPEN)SelectObject(dc, playPen);
            MoveToEx(dc, playX, top - 8, nullptr);
            LineTo(dc, playX, top + 24 * row);
            SelectObject(dc, oldPen);
            DeleteObject(playPen);
        }

        wchar_t tempoText[80];
        swprintf(tempoText, 80, L"Tempo: %d BPM   |   Zoom: %d px/sec", g_bpm, g_pixelsPerSecond);
        SetTextColor(dc, RGB(180, 195, 220));
        TextOutW(dc, 24, 112, tempoText, lstrlenW(tempoText));

        if (g_playing) {
            SetTextColor(dc, g_paused ? RGB(255, 190, 80) : RGB(80, 230, 140));
            const wchar_t* playbackState = g_paused ? L"PLAYBACK PAUSED" : L"PLAYING MIDI NOTES";
            TextOutW(dc, 170, 82, playbackState, lstrlenW(playbackState));
        }

        if (g_running)
        {
            SetTextColor(
                dc,
                RGB(80, 230, 140)
            );

            TextOutW(
                dc,
                24,
                82,
                L"LISTENING...",
                12
            );
        }
        else
        {
            SetTextColor(
                dc,
                RGB(255, 190, 80)
            );

            TextOutW(
                dc,
                24,
                82,
                L"READY",
                5
            );
        }

        EndPaint(window, &ps);
    }

    LRESULT CALLBACK wnd(
        HWND window,
        UINT message,
        WPARAM wParam,
        LPARAM lParam
    )
    {
        switch (message)
        {
            case WM_CREATE:

                CreateWindowW(L"BUTTON", L"PLAY", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                    24, 610, 78, 38, window, (HMENU)ID_PLAY, nullptr, nullptr);
                CreateWindowW(L"BUTTON", L"PAUSE", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                    108, 610, 78, 38, window, (HMENU)ID_PAUSE, nullptr, nullptr);
                CreateWindowW(L"BUTTON", L"STOP PLAYBACK", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                    192, 610, 120, 38, window, (HMENU)ID_PLAY_STOP, nullptr, nullptr);
                CreateWindowW(L"BUTTON", L"START LIVE", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                    318, 610, 110, 38, window, (HMENU)ID_START, nullptr, nullptr);
                CreateWindowW(L"BUTTON", L"STOP CAPTURE", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                    434, 610, 112, 38, window, (HMENU)ID_STOP, nullptr, nullptr);
                CreateWindowW(L"BUTTON", L"IMPORT MIDI", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                    552, 610, 110, 38, window, (HMENU)ID_IMPORT, nullptr, nullptr);
                CreateWindowW(L"BUTTON", L"EXPORT MIDI", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                    670, 610, 110, 38, window, (HMENU)ID_EXPORT, nullptr, nullptr);
                CreateWindowW(L"STATIC", L"BPM", WS_CHILD | WS_VISIBLE,
                    24, 660, 35, 24, window, nullptr, nullptr, nullptr);
                g_bpmEdit = CreateWindowW(L"EDIT", L"120",
                    WS_CHILD | WS_VISIBLE | WS_BORDER | ES_NUMBER,
                    60, 656, 55, 28, window, (HMENU)ID_BPM, nullptr, nullptr);
                CreateWindowW(L"BUTTON", L"Zoom +", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                    130, 656, 70, 30, window, (HMENU)ID_ZOOM_IN, nullptr, nullptr);
                CreateWindowW(L"BUTTON", L"Zoom -", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                    205, 656, 70, 30, window, (HMENU)ID_ZOOM_OUT, nullptr, nullptr);
                CreateWindowW(L"BUTTON", L"Timeline Start", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                    280, 656, 110, 30, window, (HMENU)ID_HOME, nullptr, nullptr);
                CreateWindowW(L"BUTTON", L"REWIND", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                    400, 656, 78, 30, window, (HMENU)ID_REWIND, nullptr, nullptr);
                CreateWindowW(L"STATIC", L"Speed", WS_CHILD | WS_VISIBLE,
                    490, 660, 42, 24, window, nullptr, nullptr, nullptr);
                g_speedCombo = CreateWindowW(WC_COMBOBOXW, L"",
                    WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
                    535, 656, 85, 150, window, (HMENU)ID_SPEED, nullptr, nullptr);
                for (const wchar_t* speed : {L"0.5x", L"0.75x", L"1.0x", L"1.25x", L"1.5x", L"2.0x"})
                    SendMessageW(g_speedCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(speed));
                SendMessageW(g_speedCombo, CB_SETCURSEL, 2, 0);
                g_seekBar = CreateWindowW(TRACKBAR_CLASSW, L"",
                    WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS,
                    24, 700, 640, 28, window, (HMENU)ID_SEEK, nullptr, nullptr);
                SendMessageW(g_seekBar, TBM_SETRANGE, TRUE, MAKELONG(0, 1000));
                SendMessageW(g_seekBar, TBM_SETPOS, TRUE, 0);

                SetScrollRange(window, SB_HORZ, 0, 3000, FALSE);
                SetTimer(
                    window,
                    ID_TIMER,
                    40,
                    nullptr
                );

                return 0;

            case WM_COMMAND:

                if (LOWORD(wParam) == ID_PLAY) { if (g_paused) { g_paused = false; g_playStartedAt = GetTickCount64(); } else beginPlayback(); InvalidateRect(window, nullptr, FALSE); }
                if (LOWORD(wParam) == ID_PAUSE) { pausePlayback(); InvalidateRect(window, nullptr, FALSE); }
                if (LOWORD(wParam) == ID_PLAY_STOP) { stopPlayback(); InvalidateRect(window, nullptr, FALSE); }

                if (LOWORD(wParam) == ID_REWIND) { stopPlayback(); InvalidateRect(window, nullptr, FALSE); }
                if (LOWORD(wParam) == ID_SPEED && HIWORD(wParam) == CBN_SELCHANGE) {
                    if (g_playing && !g_paused) {
                        g_playElapsed += (GetTickCount64() - g_playStartedAt) / 1000.0 * g_playbackSpeed;
                        g_playStartedAt = GetTickCount64();
                    }
                    const int selected = static_cast<int>(SendMessageW(g_speedCombo, CB_GETCURSEL, 0, 0));
                    const double speeds[] = {0.5, 0.75, 1.0, 1.25, 1.5, 2.0};
                    if (selected >= 0 && selected < 6) g_playbackSpeed = speeds[selected];
                }

                if (LOWORD(wParam) == ID_START)
                {
                    start();

                    InvalidateRect(
                        window,
                        nullptr,
                        FALSE
                    );
                }

                if (LOWORD(wParam) == ID_STOP)
                {
                    stop();

                    InvalidateRect(
                        window,
                        nullptr,
                        FALSE
                    );
                }

                if (LOWORD(wParam) == ID_ZOOM_IN)
                {
                    g_pixelsPerSecond = std::min(400, g_pixelsPerSecond + 25);
                    InvalidateRect(window, nullptr, FALSE);
                }
                if (LOWORD(wParam) == ID_ZOOM_OUT)
                {
                    g_pixelsPerSecond = std::max(25, g_pixelsPerSecond - 25);
                    InvalidateRect(window, nullptr, FALSE);
                }
                if (LOWORD(wParam) == ID_HOME)
                {
                    g_scrollPixels = 0;
                    SetScrollPos(window, SB_HORZ, 0, TRUE);
                    InvalidateRect(window, nullptr, FALSE);
                }
                if (LOWORD(wParam) == ID_BPM && HIWORD(wParam) == EN_KILLFOCUS)
                {
                    wchar_t value[16]{};
                    GetWindowTextW(g_bpmEdit, value, 16);
                    int parsed = _wtoi(value);
                    if (parsed >= 30 && parsed <= 300) g_bpm = parsed;
                    else {
                        g_bpm = 120;
                        SetWindowTextW(g_bpmEdit, L"120");
                    }
                    InvalidateRect(window, nullptr, FALSE);
                }

                if (LOWORD(wParam) == ID_IMPORT)
                {
                    OPENFILENAMEW file{}; wchar_t path[MAX_PATH] = L"";
                    file.lStructSize = sizeof(file); file.hwndOwner = window;
                    file.lpstrFilter = L"MIDI files\0*.mid;*.midi\0All files\0*.*\0";
                    file.lpstrFile = path; file.nMaxFile = MAX_PATH; file.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
                    if (GetOpenFileNameW(&file)) {
                        int n = WideCharToMultiByte(CP_UTF8, 0, path, -1, nullptr, 0, nullptr, nullptr);
                        std::string inputPath(n, '\0');
                        WideCharToMultiByte(CP_UTF8, 0, path, -1, inputPath.data(), n, nullptr, nullptr);
                        std::vector<mkm::MidiNote> imported; int importedBpm = g_bpm;
                        if (mkm::readMidiFile(inputPath, imported, &importedBpm)) {
                            stop(); stopPlayback(); g_notes = std::move(imported); g_selectedNote = -1;
                            g_bpm = importedBpm; wchar_t bpmText[16]; swprintf(bpmText, 16, L"%d", g_bpm); SetWindowTextW(g_bpmEdit, bpmText);
                            g_scrollPixels = 0; SetScrollPos(window, SB_HORZ, 0, TRUE);
                            MessageBoxW(window, L"MIDI file imported. Select a note to move it; drag its right edge to change its length. Press Delete to remove the selected note.", L"MKM", MB_ICONINFORMATION);
                        } else MessageBoxW(window, L"Could not read this MIDI file. Use a valid Standard MIDI file (format 0 or 1, PPQ timing).", L"MKM Import", MB_ICONERROR);
                    }
                    InvalidateRect(window, nullptr, FALSE);
                }

                if (LOWORD(wParam) == ID_EXPORT)
                {
                    stop();

                    OPENFILENAMEW file{};

                    wchar_t path[MAX_PATH] =
                        L"Voice_Conversion.mid";

                    file.lStructSize = sizeof(file);
                    file.hwndOwner = window;

                    file.lpstrFilter =
                        L"MIDI files\0*.mid\0All files\0*.*\0";

                    file.lpstrFile = path;
                    file.nMaxFile = MAX_PATH;

                    file.Flags =
                        OFN_OVERWRITEPROMPT |
                        OFN_PATHMUSTEXIST;

                    file.lpstrDefExt = L"mid";

                    if (GetSaveFileNameW(&file))
                    {
                        int length =
                            WideCharToMultiByte(
                                CP_UTF8,
                                0,
                                path,
                                -1,
                                nullptr,
                                0,
                                nullptr,
                                nullptr
                            );

                        std::string outputPath(
                            length,
                            '\0'
                        );

                        WideCharToMultiByte(
                            CP_UTF8,
                            0,
                            path,
                            -1,
                            outputPath.data(),
                            length,
                            nullptr,
                            nullptr
                        );

                        if (!mkm::writeMidiFile(
                            outputPath,
                            g_notes,
                            g_bpm
                        ))
                        {
                            MessageBoxW(
                                window,
                                L"MIDI export failed.",
                                L"MKM",
                                MB_ICONERROR
                            );
                        }
                        else
                        {
                            MessageBoxW(
                                window,
                                L"MIDI exported successfully.",
                                L"MKM",
                                MB_ICONINFORMATION
                            );
                        }
                    }

                    InvalidateRect(
                        window,
                        nullptr,
                        FALSE
                    );
                }

                return 0;

            case WM_HSCROLL:
            {
                if (reinterpret_cast<HWND>(lParam) == g_seekBar && g_seekBar) {
                    double endTime = 0.0;
                    for (const auto& note : g_notes) endTime = std::max(endTime, note.start + note.duration);
                    const int value = static_cast<int>(SendMessageW(g_seekBar, TBM_GETPOS, 0, 0));
                    silenceMidi();
                    g_playElapsed = endTime * static_cast<double>(value) / 1000.0;
                    if (g_playing && !g_paused) g_playStartedAt = GetTickCount64();
                    InvalidateRect(window, nullptr, FALSE);
                    return 0;
                }
                int position = g_scrollPixels;
                switch (LOWORD(wParam))
                {
                    case SB_LINELEFT: position -= 30; break;
                    case SB_LINERIGHT: position += 30; break;
                    case SB_PAGELEFT: position -= 250; break;
                    case SB_PAGERIGHT: position += 250; break;
                    case SB_THUMBPOSITION:
                    case SB_THUMBTRACK: position = HIWORD(wParam); break;
                    case SB_LEFT: position = 0; break;
                    case SB_RIGHT: position = 3000; break;
                }
                g_scrollPixels = std::clamp(position, 0, 3000);
                SetScrollPos(window, SB_HORZ, g_scrollPixels, TRUE);
                InvalidateRect(window, nullptr, FALSE);
                return 0;
            }

            case WM_TIMER:

                updatePlayback();
                if (g_seekBar) {
                    double endTime = 0.0;
                    for (const auto& note : g_notes) endTime = std::max(endTime, note.start + note.duration);
                    const double elapsed = g_playElapsed + (g_playing && !g_paused ? (GetTickCount64() - g_playStartedAt) / 1000.0 * g_playbackSpeed : 0.0);
                    const int slider = endTime > 0.0 ? static_cast<int>(std::clamp(elapsed / endTime, 0.0, 1.0) * 1000.0) : 0;
                    SendMessageW(g_seekBar, TBM_SETPOS, TRUE, slider);
                }
                if (g_playing || g_paused) InvalidateRect(window, nullptr, FALSE);

                if (g_running)
                {
                    for (int i = 0; i < 3; ++i)
                        process();

                    InvalidateRect(
                        window,
                        nullptr,
                        FALSE
                    );
                }

                return 0;

            case WM_LBUTTONDBLCLK:
            {
                // Double-click an empty piano-roll cell to create a quarter-second note.
                const int left = 90, top = 145, row = 18;
                const int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
                if (x >= left && y >= top && y < top + 25 * row) {
                    bool onExisting = false;
                    for (const auto& existing : g_notes) {
                        const int nx = left + static_cast<int>(existing.start * g_pixelsPerSecond) - g_scrollPixels;
                        const int ny = top + (84 - existing.pitch) * row + 2;
                        const int nw = std::max(8, static_cast<int>(existing.duration * g_pixelsPerSecond));
                        if (x >= nx && x <= nx + nw && y >= ny && y <= ny + row - 4) { onExisting = true; break; }
                    }
                    if (!onExisting) {
                        mkm::MidiNote note{};
                        note.start = std::max(0.0, double(x - left + g_scrollPixels) / g_pixelsPerSecond);
                        note.duration = 0.25;
                        note.pitch = std::clamp(84 - (y - top) / row, 0, 127);
                        note.velocity = 100;
                        g_notes.push_back(note);
                        std::sort(g_notes.begin(), g_notes.end(), [](const auto& a, const auto& b) { return a.start < b.start; });
                        g_selectedNote = -1;
                        for (size_t i = 0; i < g_notes.size(); ++i)
                            if (std::abs(g_notes[i].start - note.start) < 0.0001 && g_notes[i].pitch == note.pitch) g_selectedNote = static_cast<int>(i);
                        stopPlayback();
                        InvalidateRect(window, nullptr, FALSE);
                    }
                }
                return 0;
            }

            case WM_LBUTTONDOWN:
            {
                const int left = 90, top = 145, row = 18;
                int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
                g_selectedNote = -1;
                for (int i = static_cast<int>(g_notes.size()) - 1; i >= 0; --i) {
                    const auto& note = g_notes[static_cast<size_t>(i)];
                    int nx = left + static_cast<int>(note.start * g_pixelsPerSecond) - g_scrollPixels;
                    int ny = top + (84 - note.pitch) * row + 2;
                    int nw = std::max(8, static_cast<int>(note.duration * g_pixelsPerSecond));
                    if (x >= nx && x <= nx + nw && y >= ny && y <= ny + row - 4) {
                        g_selectedNote = i; g_draggingNote = true; g_dragOrigin = {x,y}; g_dragOriginal = note; SetCapture(window); break;
                    }
                }
                InvalidateRect(window, nullptr, FALSE); return 0;
            }
            case WM_MOUSEMOVE:
                if (g_draggingNote && g_selectedNote >= 0 && (wParam & MK_LBUTTON)) {
                    int dx = GET_X_LPARAM(lParam) - g_dragOrigin.x;
                    int dy = GET_Y_LPARAM(lParam) - g_dragOrigin.y;
                    auto& note = g_notes[static_cast<size_t>(g_selectedNote)];
                    const int originalWidth = std::max(8, static_cast<int>(g_dragOriginal.duration * g_pixelsPerSecond));
                    if (g_dragOrigin.x >= 90 + static_cast<int>(g_dragOriginal.start * g_pixelsPerSecond) - g_scrollPixels + originalWidth - 8)
                        note.duration = std::max(0.04, g_dragOriginal.duration + double(dx) / g_pixelsPerSecond);
                    else { note.start = std::max(0.0, g_dragOriginal.start + double(dx) / g_pixelsPerSecond); note.pitch = std::clamp(g_dragOriginal.pitch - static_cast<int>(std::round(double(dy) / 18.0)), 0, 127); }
                    InvalidateRect(window, nullptr, FALSE); return 0;
                }
                break;
            case WM_LBUTTONUP:
                if (g_draggingNote) { g_draggingNote = false; ReleaseCapture(); InvalidateRect(window, nullptr, FALSE); return 0; }
                break;
            case WM_KEYDOWN:
                if (wParam == VK_SPACE) {
                    if (g_playing && !g_paused) pausePlayback();
                    else if (g_paused) { g_paused = false; g_playStartedAt = GetTickCount64(); }
                    else beginPlayback();
                    InvalidateRect(window, nullptr, FALSE);
                    return 0;
                }
                if (wParam == VK_ESCAPE) { stopPlayback(); InvalidateRect(window, nullptr, FALSE); return 0; }
                if (g_selectedNote >= 0 && g_selectedNote < static_cast<int>(g_notes.size()) && (wParam == VK_LEFT || wParam == VK_RIGHT || wParam == VK_UP || wParam == VK_DOWN)) {
                    auto& note = g_notes[static_cast<size_t>(g_selectedNote)];
                    if (wParam == VK_LEFT) note.start = std::max(0.0, note.start - 0.05);
                    if (wParam == VK_RIGHT) note.start += 0.05;
                    if (wParam == VK_UP) note.pitch = std::min(127, note.pitch + 1);
                    if (wParam == VK_DOWN) note.pitch = std::max(0, note.pitch - 1);
                    stopPlayback(); InvalidateRect(window, nullptr, FALSE); return 0;
                }
                if ((GetKeyState(VK_CONTROL) & 0x8000) && wParam == 'D' && g_selectedNote >= 0 && g_selectedNote < static_cast<int>(g_notes.size())) {
                    auto copy = g_notes[static_cast<size_t>(g_selectedNote)];
                    copy.start += std::max(0.05, copy.duration);
                    g_notes.push_back(copy);
                    std::sort(g_notes.begin(), g_notes.end(), [](const auto& a, const auto& b) { return a.start < b.start; });
                    g_selectedNote = -1; stopPlayback(); InvalidateRect(window, nullptr, FALSE); return 0;
                }
                if (wParam == VK_DELETE && g_selectedNote >= 0 && g_selectedNote < static_cast<int>(g_notes.size())) { g_notes.erase(g_notes.begin() + g_selectedNote); g_selectedNote = -1; stopPlayback(); InvalidateRect(window, nullptr, FALSE); return 0; }
                break;

            case WM_PAINT:

                draw(window);

                return 0;

            case WM_DESTROY:

                KillTimer(window, ID_TIMER);

                stop();
                stopPlayback();
                closeMidi();

                PostQuitMessage(0);

                return 0;
        }

        return DefWindowProcW(
            window,
            message,
            wParam,
            lParam
        );
    }
}

// CORRECTED WINDOWS ENTRY POINT FOR MINGW

int WINAPI WinMain(
    HINSTANCE instance,
    HINSTANCE,
    LPSTR,
    int show
)
{
    INITCOMMONCONTROLSEX controls{sizeof(INITCOMMONCONTROLSEX), ICC_BAR_CLASSES};
    InitCommonControlsEx(&controls);

    WNDCLASSW windowClass{};

    windowClass.lpfnWndProc = wnd;
    windowClass.style = CS_DBLCLKS;
    windowClass.hInstance = instance;

    windowClass.lpszClassName =
        L"MKMVoiceToMidiWindow";

    windowClass.hCursor =
        LoadCursor(nullptr, IDC_ARROW);

    windowClass.hbrBackground =
        (HBRUSH)(COLOR_WINDOW + 1);

    RegisterClassW(&windowClass);

    HWND window = CreateWindowW(
        windowClass.lpszClassName,
        L"MKM Voice-to-MIDI Studio - Live Microphone",
        WS_OVERLAPPEDWINDOW | WS_HSCROLL | WS_VISIBLE,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        920,
        760,
        nullptr,
        nullptr,
        instance,
        nullptr
    );

    if (!window)
        return 1;

    ShowWindow(window, show);

    MSG message{};

    while (GetMessageW(
        &message,
        nullptr,
        0,
        0
    ) > 0)
    {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }

    return static_cast<int>(message.wParam);
}