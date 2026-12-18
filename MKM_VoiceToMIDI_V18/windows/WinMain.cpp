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
    constexpr UINT ID_INSTRUMENT = 1015;
    constexpr UINT ID_MIDI_DEVICE = 1016;
    constexpr int KEY_X = 24;
    constexpr int KEY_W = 118;
    constexpr int ROLL_X = 154;
    constexpr int ROLL_Y = 214;
    constexpr int NOTE_ROW = 12;
    constexpr int VISIBLE_KEYS = 36;
    constexpr int TOOLBAR_Y = 18;
    constexpr int TOOLBAR_H = 58;

    constexpr int SR = 44100;
    constexpr int FRAME = 4096;
    constexpr int HOP = 441; // 10 ms analysis hop (75% overlap)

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
    int g_octaveScroll = 0;
    int g_instrument = 0;
    int g_auditionPitch = -1;
    HWND g_instrumentCombo = nullptr;
    HWND g_midiDeviceCombo = nullptr;
    UINT g_midiOutDevice = MIDI_MAPPER;
    int g_midiChannel = 0;
    int g_livePitch = -1;
    int g_liveSilenceHops = 0;
    bool g_loopEnabled = false;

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
            midiOutShortMsg(g_midiOut, (status & 0xF0) | DWORD(g_midiChannel) | (DWORD(data1) << 8) | (DWORD(data2) << 16));
    }

    void silenceMidi()
    {
        if (!g_midiOut) return;
        for (int note = 0; note < 128; ++note)
            midiMessage(0x80, static_cast<unsigned char>(note), 0);
        midiOutReset(g_midiOut);
        std::fill(g_noteActive.begin(), g_noteActive.end(), false);
    }

    void closeMidi();
    void selectInstrument(int selection);

    void stopLiveMidiNote()
    {
        if (g_livePitch >= 0)
            midiMessage(0x80, static_cast<unsigned char>(g_livePitch), 0);
        g_livePitch = -1;
        g_liveSilenceHops = 0;
    }

    void updateLiveMidi(const mkm::PitchFrame& pitch)
    {
        if (!g_running.load(std::memory_order_acquire) || !g_midiOut) return;
        const bool voiced = pitch.midiNote >= 0 && pitch.confidence >= 0.68f;
        if (!voiced) {
            if (g_livePitch >= 0 && ++g_liveSilenceHops >= 8)
                stopLiveMidiNote();
            return;
        }
        g_liveSilenceHops = 0;
        if (pitch.midiNote == g_livePitch) return;
        stopLiveMidiNote();
        g_livePitch = std::clamp(pitch.midiNote, 0, 127);
        const int velocity = std::clamp(70 + static_cast<int>(pitch.rms * 180.0f), 70, 120);
        midiMessage(0x90, static_cast<unsigned char>(g_livePitch), static_cast<unsigned char>(velocity));
    }

    bool openMidiOutput(UINT deviceId)
    {
        if (g_midiOut && g_midiOutDevice == deviceId) return true;
        stopLiveMidiNote();
        closeMidi();
        HMIDIOUT output = nullptr;
        if (midiOutOpen(&output, deviceId, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR)
            return false;
        g_midiOut = output;
        g_midiOutDevice = deviceId;
        selectInstrument(g_instrument);
        return true;
    }

    void closeMidi()
    {
        if (g_midiOut) {
            silenceMidi();
            midiOutClose(g_midiOut);
            g_midiOut = nullptr;
        }
    }

    void selectInstrument(int selection)
    {
        g_instrument = std::clamp(selection, 0, 6);
        g_midiChannel = (g_instrument == 6) ? 9 : 0;
        if (g_midiOut) {
            const unsigned char programs[] = {0, 4, 16, 81, 24, 32, 0};
            midiOutShortMsg(g_midiOut, 0xC0 | DWORD(g_midiChannel) | (DWORD(programs[g_instrument]) << 8));
        }
    }

    void beginPlayback()
    {
        if (g_playing) return;
        if (g_notes.empty()) {
            MessageBoxW(nullptr, L"There are no notes to play yet. Record or import a transcription first.", L"MKM Playback", MB_ICONINFORMATION);
            return;
        }
        if (!g_midiOut && !openMidiOutput(g_midiOutDevice)) {
            MessageBoxW(nullptr, L"No MIDI output device is available. Check your Windows MIDI output settings.", L"MKM Playback", MB_ICONERROR);
            g_midiOut = nullptr;
            return;
        }
        selectInstrument(g_instrument);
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
        if (elapsed >= endTime && endTime > 0.0) { if (g_loopEnabled) { g_playElapsed=0.0; g_playStartedAt=GetTickCount64(); } else stopPlayback(); }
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
        stopLiveMidiNote();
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
        if (!g_midiOut && !openMidiOutput(g_midiOutDevice)) {
            // Audio transcription remains available even if no MIDI output is configured.
        }
        g_livePitch = -1;
        g_liveSilenceHops = 0;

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

            g_read += HOP;
        }

        auto pitch = g_tracker.analyze(
            frame.data(),
            static_cast<int>(frame.size()),
            g_time
        );

        g_assembler.push(pitch);
        updateLiveMidi(pitch);
        g_notes = g_assembler.notes();

        g_time += double(HOP) / SR;
    }

    void draw(HWND window){
        PAINTSTRUCT ps;HDC dc=BeginPaint(window,&ps);RECT client{};GetClientRect(window,&client);const int width=client.right,height=client.bottom;
        HBRUSH bg=CreateSolidBrush(RGB(8,13,24));FillRect(dc,&client,bg);DeleteObject(bg);SetBkMode(dc,TRANSPARENT);
        auto fill=[&](int l,int t,int r,int b,COLORREF color,int radius=6){HBRUSH br=CreateSolidBrush(color);HPEN pn=CreatePen(PS_SOLID,1,color);auto ob=SelectObject(dc,br);auto op=SelectObject(dc,pn);RoundRect(dc,l,t,r,b,radius,radius);SelectObject(dc,op);SelectObject(dc,ob);DeleteObject(pn);DeleteObject(br);};
        auto txt=[&](int x,int y,const wchar_t*s,COLORREF color,int size=9,bool bold=false){SetTextColor(dc,color);HFONT ft=CreateFontW(-size,0,0,0,bold?FW_SEMIBOLD:FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");auto old=SelectObject(dc,ft);TextOutW(dc,x,y,s,lstrlenW(s));SelectObject(dc,old);DeleteObject(ft);};
        fill(12,10,width-12,76,RGB(20,30,49),9);txt(27,22,L"MKM",RGB(73,211,238),18,true);txt(83,25,L"VOICE-TO-MIDI",RGB(240,244,252),12,true);txt(27,51,L"MR. KLEFF MUSIK STUDIO  /  MIDI WORKSPACE",RGB(139,159,189),8);
        // The two-part transport strip mirrors the Studio Section layout.
        fill(12,82,width-12,146,RGB(19,29,46),7);fill(19,88,185,140,RGB(27,40,61),5);
        txt(27,93,L"TEMPO",RGB(135,159,190),7,true);wchar_t bpmText[16];swprintf(bpmText,16,L"%d",g_bpm);fill(74,90,118,111,RGB(9,18,32),3);txt(78,95,L"−",RGB(170,190,215),9,true);txt(88,94,bpmText,RGB(245,249,255),10,true);txt(108,95,L"+",RGB(170,190,215),9,true);
        txt(121,93,L"TIME",RGB(135,159,190),7,true);fill(151,90,178,111,RGB(9,18,32),3);txt(157,94,L"4/4",RGB(245,249,255),9,true);
        fill(27,116,83,135,g_loopEnabled?RGB(23,119,98):RGB(46,63,87),4);txt(39,120,g_loopEnabled?L"LOOP ON":L"LOOP",RGB(238,247,255),8,true);txt(95,120,L"BAR / BEAT",RGB(137,158,188),7);
        const int by=91,bh=43,bw=76,gap=7,xPlay=201,xPause=xPlay+bw+gap,xStop=xPause+bw+gap,xRec=xStop+bw+gap;
        fill(xPlay,by,xPlay+bw,by+bh,g_playing&&!g_paused?RGB(22,111,91):RGB(35,65,96),5);txt(xPlay+15,by+7,L"▶",RGB(232,248,255),15,true);txt(xPlay+34,by+15,L"PLAY",RGB(238,245,255),9,true);
        fill(xPause,by,xPause+bw,by+bh,g_paused?RGB(49,91,137):RGB(35,49,70),5);txt(xPause+12,by+8,L"Ⅱ",RGB(232,241,251),14,true);txt(xPause+33,by+15,L"PAUSE",RGB(232,241,251),8,true);
        fill(xStop,by,xStop+bw,by+bh,RGB(72,45,58),5);txt(xStop+13,by+9,L"■",RGB(255,228,233),13,true);txt(xStop+34,by+15,L"STOP",RGB(255,237,240),9,true);
        fill(xRec,by,xRec+84,by+bh,g_running?RGB(166,45,57):RGB(75,42,54),5);txt(xRec+11,by+8,L"●",RGB(255,95,111),15,true);txt(xRec+33,by+15,g_running?L"RECORDING":L"RECORD",RGB(255,235,239),8,true);
        const int timeX=xRec+98;fill(timeX,by,timeX+126,by+bh,RGB(8,17,30),5);const double pos=g_playElapsed+(g_playing&&!g_paused?(GetTickCount64()-g_playStartedAt)/1000.0*g_playbackSpeed:0.0);
        wchar_t timeText[32];swprintf(timeText,32,L"%02d:%02d.%02d",int(pos/60),int(pos)%60,int((pos-int(pos))*100));txt(timeX+12,by+7,timeText,RGB(79,224,242),13,true);txt(timeX+13,by+27,L"POSITION",RGB(126,149,180),6);
        txt(690,by-5,L"MIDI OUTPUT DEVICE",RGB(135,159,190),7,true);const bool midiConnected=g_midiOut!=nullptr;txt(690,by+31,midiConnected?L"● CONNECTED":L"○ NOT CONNECTED",midiConnected?RGB(82,229,168):RGB(255,177,112),7,true);
        fill(12,153,KEY_X+KEY_W+8,height-16,RGB(17,26,42),7);txt(25,160,L"INSTRUMENT",RGB(143,165,194),8,true);txt(25,198,L"PIANO KEYS",RGB(143,165,194),8,true);
        const int topPitch=84-g_octaveScroll;const wchar_t* solfege[12]={L"Do",L"Do#",L"Re",L"Re#",L"Mi",L"Fa",L"Fa#",L"Sol",L"Sol#",L"La",L"La#",L"Ti"};const bool blackPc[12]={false,true,false,true,false,false,true,false,true,false,true,false};
        // Draw white keys first and overlay shorter black keys.
        for(int row=0;row<VISIBLE_KEYS;++row){const int pitch=topPitch-row,pc=((pitch%12)+12)%12,y=ROLL_Y+row*NOTE_ROW;if(blackPc[pc])continue;RECT kr{KEY_X,y,KEY_X+KEY_W,y+NOTE_ROW-1};HBRUSH kb=CreateSolidBrush(pc==0?RGB(205,222,239):RGB(233,239,247));FillRect(dc,&kr,kb);DeleteObject(kb);HPEN kp=CreatePen(PS_SOLID,1,RGB(139,155,177));auto old=SelectObject(dc,kp);MoveToEx(dc,KEY_X,y+NOTE_ROW-1,nullptr);LineTo(dc,KEY_X+KEY_W,y+NOTE_ROW-1);SelectObject(dc,old);DeleteObject(kp);txt(KEY_X+7,y+1,solfege[pc],RGB(28,42,62),8,true);if(pc==0){wchar_t oct[12];swprintf(oct,12,L"%d",pitch/12-1);txt(KEY_X+69,y+1,oct,RGB(40,61,88),7,true);}}
        for(int row=0;row<VISIBLE_KEYS;++row){const int pitch=topPitch-row,pc=((pitch%12)+12)%12,y=ROLL_Y+row*NOTE_ROW;if(!blackPc[pc])continue;fill(KEY_X+43,y,KEY_X+KEY_W,y+NOTE_ROW-1,RGB(27,38,56),2);txt(KEY_X+49,y+1,solfege[pc],RGB(231,240,251),7,true);}
        const int rollRight=std::max(ROLL_X+200,width-18);fill(ROLL_X,153,rollRight,height-16,RGB(13,21,35),7);txt(ROLL_X+12,160,L"MIDI PIANO ROLL",RGB(143,165,194),8,true);txt(ROLL_X+160,160,L"BEAT GRID  •  SNAP-ALIGNED NOTES",RGB(91,119,154),7);
        const int gridTop=ROLL_Y,gridBottom=height-34;
        for(int row=0;row<VISIBLE_KEYS;++row){const int pitch=topPitch-row,pc=((pitch%12)+12)%12,y=gridTop+row*NOTE_ROW;if(blackPc[pc]){HBRUSH sh=CreateSolidBrush(RGB(18,29,45));RECT band{ROLL_X,y,rollRight,y+NOTE_ROW};FillRect(dc,&band,sh);DeleteObject(sh);}HPEN pen=CreatePen(PS_SOLID,pc==0?2:1,pc==0?RGB(79,101,135):RGB(37,51,72));auto old=SelectObject(dc,pen);MoveToEx(dc,ROLL_X,y,nullptr);LineTo(dc,rollRight,y);SelectObject(dc,old);DeleteObject(pen);}
        const double beatWidth=std::max(8.0,g_pixelsPerSecond*60.0/std::max(30,g_bpm));for(int beat=0;beat<200;++beat){const int x=ROLL_X+static_cast<int>(beat*beatWidth)-g_scrollPixels;if(x<ROLL_X||x>rollRight)continue;const bool bar=(beat%4)==0;HPEN pen=CreatePen(PS_SOLID,bar?2:1,bar?RGB(75,97,132):RGB(39,54,76));auto old=SelectObject(dc,pen);MoveToEx(dc,x,gridTop,nullptr);LineTo(dc,x,gridBottom);SelectObject(dc,old);DeleteObject(pen);if(bar){wchar_t n[12];swprintf(n,12,L"%d",beat/4+1);txt(x+3,gridTop-13,n,RGB(116,141,174),7);}}
        for(size_t i=0;i<g_notes.size();++i){const auto& note=g_notes[i];const int x=ROLL_X+static_cast<int>(note.start*g_pixelsPerSecond)-g_scrollPixels;const int y=gridTop+(topPitch-note.pitch)*NOTE_ROW+2;if(y<gridTop-NOTE_ROW||y>gridBottom)continue;const int nw=std::max(8,static_cast<int>(note.duration*g_pixelsPerSecond));fill(x,y,x+nw,y+NOTE_ROW-3,static_cast<int>(i)==g_selectedNote?RGB(255,184,74):RGB(35,181,215),3);if(nw>28){const int pc=((note.pitch%12)+12)%12;txt(x+4,y+1,solfege[pc],RGB(8,28,43),7,true);}}
        if(g_playing||g_paused){const int x=ROLL_X+static_cast<int>(pos*g_pixelsPerSecond)-g_scrollPixels;HPEN pen=CreatePen(PS_SOLID,2,RGB(255,87,108));auto old=SelectObject(dc,pen);MoveToEx(dc,x,gridTop-2,nullptr);LineTo(dc,x,gridBottom);SelectObject(dc,old);DeleteObject(pen);}
        fill(22,height-43,80,height-17,RGB(38,55,78),5);txt(31,height-35,L"IMPORT",RGB(220,233,249),8,true);fill(86,height-43,145,height-17,RGB(38,55,78),5);txt(95,height-35,L"EXPORT",RGB(220,233,249),8,true);txt(ROLL_X+12,height-29,L"DOUBLE-CLICK: ADD NOTE     DRAG: MOVE / RESIZE     SPACE: PLAY / PAUSE     DELETE: REMOVE NOTE",RGB(117,139,169),8);
        EndPaint(window,&ps);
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
            {
                g_instrumentCombo = CreateWindowW(WC_COMBOBOXW,L"",
                    WS_CHILD|WS_VISIBLE|CBS_DROPDOWNLIST|WS_VSCROLL,
                    24,174,118,190,window,(HMENU)ID_INSTRUMENT,nullptr,nullptr);
                for(const wchar_t* item : {L"Grand Piano",L"Electric Piano",L"Organ",L"Synth Lead",L"Guitar",L"Bass",L"Drum Kit"})
                    SendMessageW(g_instrumentCombo,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(item));
                SendMessageW(g_instrumentCombo,CB_SETCURSEL,0,0);
                g_midiDeviceCombo = CreateWindowW(WC_COMBOBOXW,L"",WS_CHILD|WS_VISIBLE|CBS_DROPDOWNLIST|WS_VSCROLL,690,98,195,180,window,(HMENU)ID_MIDI_DEVICE,nullptr,nullptr);
                SendMessageW(g_midiDeviceCombo,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"Windows default output"));
                SendMessageW(g_midiDeviceCombo,CB_SETITEMDATA,0,static_cast<LPARAM>(MIDI_MAPPER));
                const UINT midiDeviceCount=midiOutGetNumDevs();
                for(UINT device=0;device<midiDeviceCount;++device){MIDIOUTCAPSW caps{};if(midiOutGetDevCapsW(device,&caps,sizeof(caps))==MMSYSERR_NOERROR){const LRESULT item=SendMessageW(g_midiDeviceCombo,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(caps.szPname));if(item>=0)SendMessageW(g_midiDeviceCombo,CB_SETITEMDATA,static_cast<WPARAM>(item),static_cast<LPARAM>(device));}}
                SendMessageW(g_midiDeviceCombo,CB_SETCURSEL,0,0);
                SetScrollRange(window,SB_HORZ,0,3000,FALSE);
                SetTimer(window,ID_TIMER,40,nullptr);
                return 0;
            }

            case WM_COMMAND:

                if (LOWORD(wParam) == ID_PLAY) { if (g_paused) { g_paused = false; g_playStartedAt = GetTickCount64(); } else beginPlayback(); InvalidateRect(window, nullptr, FALSE); }
                if (LOWORD(wParam) == ID_PAUSE) { pausePlayback(); InvalidateRect(window, nullptr, FALSE); }
                if (LOWORD(wParam) == ID_PLAY_STOP) { stopPlayback(); InvalidateRect(window, nullptr, FALSE); }

                if (LOWORD(wParam) == ID_REWIND) { stopPlayback(); InvalidateRect(window, nullptr, FALSE); }
                if (LOWORD(wParam) == ID_INSTRUMENT && HIWORD(wParam) == CBN_SELCHANGE) {
                    const int selected=static_cast<int>(SendMessageW(g_instrumentCombo,CB_GETCURSEL,0,0));
                    selectInstrument(selected);
                }
                if (LOWORD(wParam) == ID_MIDI_DEVICE && HIWORD(wParam) == CBN_SELCHANGE) {
                    const LRESULT selected=SendMessageW(g_midiDeviceCombo,CB_GETCURSEL,0,0);
                    if(selected>=0){const UINT deviceId=static_cast<UINT>(SendMessageW(g_midiDeviceCombo,CB_GETITEMDATA,static_cast<WPARAM>(selected),0));stopPlayback();if(!openMidiOutput(deviceId)){wchar_t message[256]{};const int n=GetWindowTextW(g_midiDeviceCombo,message,255);(void)n;MessageBoxW(window,L"Windows could not open this MIDI output. If this is a virtual port, check that its MIDI routing application is running.",L"MKM MIDI Output",MB_ICONWARNING);closeMidi();}InvalidateRect(window,nullptr,FALSE);}
                }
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
                    g_pixelsPerSecond=std::min(400,g_pixelsPerSecond+25);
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
                    for (int i = 0; i < 5; ++i)
                        process(); // drain the 10 ms overlapping analysis hops at 40 ms timer cadence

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
                const int left=ROLL_X, top=ROLL_Y, row=NOTE_ROW;
                const int x=GET_X_LPARAM(lParam), y=GET_Y_LPARAM(lParam);
                const int topPitch=84-g_octaveScroll;
                if(x>=left && y>=top && y<top+VISIBLE_KEYS*row) {
                    bool onExisting = false;
                    for (const auto& existing : g_notes) {
                        const int nx=left+static_cast<int>(existing.start*g_pixelsPerSecond)-g_scrollPixels;
                        const int ny=top+(topPitch-existing.pitch)*row+2;
                        const int nw = std::max(8, static_cast<int>(existing.duration * g_pixelsPerSecond));
                        if (x >= nx && x <= nx + nw && y >= ny && y <= ny + row - 4) { onExisting = true; break; }
                    }
                    if (!onExisting) {
                        mkm::MidiNote note{};
                        note.start = std::max(0.0, double(x - left + g_scrollPixels) / g_pixelsPerSecond);
                        note.duration = 0.25;
                        note.pitch=std::clamp(topPitch-(y-top)/row,0,127);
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
                const int x=GET_X_LPARAM(lParam), y=GET_Y_LPARAM(lParam);
                // Studio transport hit areas
                if(y>=88&&y<=140) { const int xp=201,bw=76,gap=7,xq=xp+bw+gap,xs=xq+bw+gap,xr=xs+bw+gap; if(x>=27&&x<84&&y>=116&&y<=135)g_loopEnabled=!g_loopEnabled; else if(x>=74&&x<118&&y>=90&&y<112)g_bpm=std::clamp(g_bpm+(x<96?-1:1),30,300); else if(x>=xp&&x<xp+bw){if(g_paused){g_paused=false;g_playStartedAt=GetTickCount64();}else beginPlayback();}else if(x>=xq&&x<xq+bw)pausePlayback();else if(x>=xs&&x<xs+bw)stopPlayback();else if(x>=xr&&x<xr+84){if(g_running)stop();else start();}InvalidateRect(window,nullptr,FALSE);return 0;}
                // Audition the selected instrument from the left piano keyboard.
                if(x>=KEY_X&&x<=KEY_X+KEY_W&&y>=ROLL_Y&&y<ROLL_Y+VISIBLE_KEYS*NOTE_ROW) {
                    const int pitch=std::clamp(84-g_octaveScroll-(y-ROLL_Y)/NOTE_ROW,0,127);
                    if(!g_midiOut && midiOutOpen(&g_midiOut,MIDI_MAPPER,0,0,CALLBACK_NULL)!=MMSYSERR_NOERROR) g_midiOut=nullptr;
                    if(g_midiOut) {
                        selectInstrument(g_instrument);
                        g_auditionPitch=pitch;
                        midiMessage(0x90,static_cast<unsigned char>(pitch),100);
                    }
                    SetCapture(window); return 0;
                }
                RECT client{}; GetClientRect(window,&client);
                if(y>=client.bottom-43&&y<=client.bottom-17) {
                    if(x>=22&&x<80) SendMessageW(window,WM_COMMAND,ID_IMPORT,0);
                    else if(x>=86&&x<145) SendMessageW(window,WM_COMMAND,ID_EXPORT,0);
                    return 0;
                }
                const int topPitch=84-g_octaveScroll;
                g_selectedNote=-1;
                for(int i=static_cast<int>(g_notes.size())-1;i>=0;--i) {
                    const auto& note=g_notes[static_cast<size_t>(i)];
                    const int nx=ROLL_X+static_cast<int>(note.start*g_pixelsPerSecond)-g_scrollPixels;
                    const int ny=ROLL_Y+(topPitch-note.pitch)*NOTE_ROW+2;
                    const int nw=std::max(8,static_cast<int>(note.duration*g_pixelsPerSecond));
                    if(x>=nx&&x<=nx+nw&&y>=ny&&y<=ny+NOTE_ROW-4) {
                        g_selectedNote=i; g_draggingNote=true; g_dragOrigin={x,y}; g_dragOriginal=note; SetCapture(window); break;
                    }
                }
                InvalidateRect(window,nullptr,FALSE); return 0;
            }
            case WM_MOUSEMOVE:
                if(g_auditionPitch>=0 && (wParam&MK_LBUTTON)) return 0;
                if (g_draggingNote && g_selectedNote >= 0 && (wParam & MK_LBUTTON)) {
                    int dx = GET_X_LPARAM(lParam) - g_dragOrigin.x;
                    int dy = GET_Y_LPARAM(lParam) - g_dragOrigin.y;
                    auto& note = g_notes[static_cast<size_t>(g_selectedNote)];
                    const int originalWidth = std::max(8, static_cast<int>(g_dragOriginal.duration * g_pixelsPerSecond));
                    if (g_dragOrigin.x >= ROLL_X + static_cast<int>(g_dragOriginal.start * g_pixelsPerSecond) - g_scrollPixels + originalWidth - 8)
                        note.duration = std::max(0.04, g_dragOriginal.duration + double(dx) / g_pixelsPerSecond);
                    else { note.start = std::max(0.0, g_dragOriginal.start + double(dx) / g_pixelsPerSecond); note.pitch = std::clamp(g_dragOriginal.pitch - static_cast<int>(std::round(double(dy) / NOTE_ROW)), 0, 127); }
                    InvalidateRect(window, nullptr, FALSE); return 0;
                }
                break;
            case WM_LBUTTONUP:
                if(g_auditionPitch>=0) { midiMessage(0x80,static_cast<unsigned char>(g_auditionPitch),0); g_auditionPitch=-1; ReleaseCapture(); return 0; }
                if (g_draggingNote) { g_draggingNote = false; ReleaseCapture(); InvalidateRect(window, nullptr, FALSE); return 0; }
                break;
            case WM_MOUSEWHEEL:
                g_octaveScroll=std::clamp(g_octaveScroll+(GET_WHEEL_DELTA_WPARAM(wParam)>0?12:-12),-36,48);
                InvalidateRect(window,nullptr,FALSE); return 0;
            case WM_KEYDOWN:
                if (wParam == VK_SPACE) {
                    if (g_playing && !g_paused) pausePlayback();
                    else if (g_paused) { g_paused = false; g_playStartedAt = GetTickCount64(); }
                    else beginPlayback();
                    InvalidateRect(window, nullptr, FALSE);
                    return 0;
                }
                if (wParam == VK_ESCAPE) { stopPlayback(); InvalidateRect(window, nullptr, FALSE); return 0; }
                if(wParam==VK_PRIOR||wParam==VK_NEXT) { g_octaveScroll=std::clamp(g_octaveScroll+(wParam==VK_PRIOR?12:-12),-36,48); InvalidateRect(window,nullptr,FALSE); return 0; }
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